use crate::discovery::RuntimeConfig;
use anyhow::{anyhow, Context, Result};
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::collections::HashMap;
use std::fs;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::Arc;
use std::time::Duration;
use tokio::io::{AsyncBufReadExt, AsyncWriteExt, BufReader};
use tokio::net::TcpStream;
use tokio::process::Command;
use tokio::sync::{broadcast, oneshot, Mutex};

#[derive(Debug, Clone, Deserialize, Serialize)]
pub struct DiscoveryInfo {
    pub pid: u64,
    pub port: u16,
    pub token: String,
    #[serde(default)]
    pub version: String,
    #[serde(default)]
    pub mode: String,
    #[serde(default)]
    pub mods: Vec<String>,
}

#[derive(Debug, Clone)]
pub struct BridgeEvent {
    pub event: String,
    #[allow(dead_code)]
    pub params: Value,
}

struct ActiveConn {
    pid: u64,
    port: u16,
    writer: Arc<Mutex<tokio::net::tcp::OwnedWriteHalf>>,
    pending: Arc<Mutex<HashMap<u64, oneshot::Sender<Result<Value>>>>>,
    reader_task: tokio::task::JoinHandle<()>,
}

impl ActiveConn {
    fn is_alive(&self) -> bool {
        !self.reader_task.is_finished()
    }
}

#[derive(Clone)]
pub struct BridgeClient {
    config: RuntimeConfig,
    conn: Arc<Mutex<Option<ActiveConn>>>,
    next_id: Arc<AtomicU64>,
    events_tx: broadcast::Sender<BridgeEvent>,
}

impl BridgeClient {
    pub fn new(config: RuntimeConfig) -> Self {
        let (events_tx, _) = broadcast::channel(64);
        Self {
            config,
            conn: Arc::new(Mutex::new(None)),
            next_id: Arc::new(AtomicU64::new(1)),
            events_tx,
        }
    }

    pub fn subscribe(&self) -> broadcast::Receiver<BridgeEvent> {
        self.events_tx.subscribe()
    }

    pub fn read_discovery(&self) -> Option<DiscoveryInfo> {
        let txt = fs::read_to_string(self.config.control_json_path()).ok()?;
        let info: DiscoveryInfo = serde_json::from_str(&txt).ok()?;
        if !is_pid_alive(info.pid) {
            return None;
        }
        Some(info)
    }

    async fn connect_from_discovery(&self) -> Result<ActiveConn> {
        let info = self.read_discovery().ok_or_else(|| {
            anyhow!(
                "no running vcmiclient found (start `vcmiclient --mcp`, or launch via homm3_setup)"
            )
        })?;
        self.connect_direct(info.pid, info.port, &info.token).await
    }

    async fn connect_direct(&self, pid: u64, port: u16, token: &str) -> Result<ActiveConn> {
        let stream = TcpStream::connect(("127.0.0.1", port))
            .await
            .with_context(|| format!("failed to connect to vcmiclient on 127.0.0.1:{port}"))?;
        let _ = stream.set_nodelay(true);
        let (read_half, write_half) = stream.into_split();
        let writer = Arc::new(Mutex::new(write_half));
        let pending: Arc<Mutex<HashMap<u64, oneshot::Sender<Result<Value>>>>> =
            Arc::new(Mutex::new(HashMap::new()));

        let pending_bg = pending.clone();
        let events_tx = self.events_tx.clone();
        let reader_task = tokio::spawn(async move {
            let mut reader = BufReader::new(read_half);
            let mut line = String::new();
            loop {
                line.clear();
                match reader.read_line(&mut line).await {
                    Ok(0) | Err(_) => break,
                    Ok(_) => {
                        let trimmed = line.trim();
                        if trimmed.is_empty() {
                            continue;
                        }
                        if let Ok(val) = serde_json::from_str::<Value>(trimmed) {
                            if let Some(ev) = val.get("event").and_then(|v| v.as_str()) {
                                let _ = events_tx.send(BridgeEvent {
                                    event: ev.to_string(),
                                    params: val.get("params").cloned().unwrap_or(Value::Null),
                                });
                                continue;
                            }
                            if let Some(id) = val.get("id").and_then(|v| v.as_u64()) {
                                if let Some(tx) = pending_bg.lock().await.remove(&id) {
                                    if let Some(err) = val.get("error") {
                                        let code = err
                                            .get("code")
                                            .and_then(|v| v.as_str())
                                            .unwrap_or("RPC_ERROR");
                                        let msg = err
                                            .get("message")
                                            .and_then(|v| v.as_str())
                                            .unwrap_or("unknown error");
                                        let _ = tx.send(Err(anyhow!("{code}: {msg}")));
                                    } else {
                                        let _ = tx.send(Ok(
                                            val.get("result").cloned().unwrap_or(Value::Null)
                                        ));
                                    }
                                }
                            }
                        }
                    }
                }
            }
            let mut map = pending_bg.lock().await;
            for (_, tx) in map.drain() {
                let _ = tx.send(Err(anyhow!("vcmiclient connection closed")));
            }
        });

        let conn = ActiveConn {
            pid,
            port,
            writer,
            pending,
            reader_task,
        };

        let auth_res = self
            .send_on(&conn, "auth", json!({ "token": token }), Duration::from_secs(5))
            .await?;
        if auth_res.get("ok").and_then(|v| v.as_bool()) != Some(true) {
            conn.reader_task.abort();
            return Err(anyhow!("vcmiclient rejected auth token"));
        }
        Ok(conn)
    }

    async fn send_on(
        &self,
        conn: &ActiveConn,
        method: &str,
        params: Value,
        timeout: Duration,
    ) -> Result<Value> {
        let id = self.next_id.fetch_add(1, Ordering::Relaxed);
        let (tx, rx) = oneshot::channel();
        conn.pending.lock().await.insert(id, tx);

        let line = format!(
            "{}\n",
            serde_json::to_string(&json!({ "id": id, "method": method, "params": params }))?
        );
        {
            let mut w = conn.writer.lock().await;
            if let Err(e) = w.write_all(line.as_bytes()).await {
                conn.pending.lock().await.remove(&id);
                return Err(anyhow!("write to vcmiclient failed: {e}"));
            }
        }

        match tokio::time::timeout(timeout, rx).await {
            Ok(Ok(res)) => res,
            Ok(Err(_)) => Err(anyhow!("vcmiclient dropped request")),
            Err(_) => {
                conn.pending.lock().await.remove(&id);
                Err(anyhow!("timeout waiting for vcmiclient method '{method}'"))
            }
        }
    }

    async fn ensure_connected(&self) -> Result<()> {
        let mut guard = self.conn.lock().await;
        if let Some(ref c) = *guard {
            if c.is_alive() {
                if let Some(disc) = self.read_discovery() {
                    if disc.pid == c.pid && disc.port == c.port {
                        return Ok(());
                    }
                    c.reader_task.abort();
                    *guard = None;
                } else {
                    return Ok(());
                }
            } else {
                *guard = None;
            }
        }
        let fresh = self.connect_from_discovery().await?;
        *guard = Some(fresh);
        Ok(())
    }

    pub async fn call(&self, method: &str, params: Value) -> Result<Value> {
        self.call_timeout(method, params, Duration::from_secs(20))
            .await
    }

    pub async fn call_timeout(
        &self,
        method: &str,
        params: Value,
        timeout: Duration,
    ) -> Result<Value> {
        self.ensure_connected().await?;
        let (writer, pending, pid, port) = {
            let guard = self.conn.lock().await;
            let c = guard.as_ref().ok_or_else(|| anyhow!("not connected"))?;
            (c.writer.clone(), c.pending.clone(), c.pid, c.port)
        };
        let id = self.next_id.fetch_add(1, Ordering::Relaxed);
        let (tx, rx) = oneshot::channel();
        pending.lock().await.insert(id, tx);

        let line = format!(
            "{}\n",
            serde_json::to_string(&json!({ "id": id, "method": method, "params": params }))?
        );
        {
            let mut w = writer.lock().await;
            if let Err(e) = w.write_all(line.as_bytes()).await {
                pending.lock().await.remove(&id);
                return Err(anyhow!("write to vcmiclient ({pid}:{port}) failed: {e}"));
            }
        }

        match tokio::time::timeout(timeout, rx).await {
            Ok(Ok(res)) => res,
            Ok(Err(_)) => Err(anyhow!("vcmiclient dropped request '{method}'")),
            Err(_) => {
                pending.lock().await.remove(&id);
                Err(anyhow!("timeout waiting for vcmiclient method '{method}'"))
            }
        }
    }

    pub async fn try_status(&self) -> Value {
        match self.call_timeout("session.status", json!({}), Duration::from_secs(3)).await {
            Ok(v) => v,
            Err(_) => json!({
                "running": false,
                "phase": "not_running",
                "state_version": ""
            }),
        }
    }

    /// Launches `vcmiclient --mcp` on demand and waits until `control.json` is ready.
    /// Returns `Ok(true)` if a new process was spawned, or `Ok(false)` if already running.
    pub async fn launch_if_needed(&self, headless: bool) -> Result<bool> {
        if self.ensure_connected().await.is_ok() {
            if let Some(disc) = self.read_discovery() {
                let running_headless =
                    disc.mode.eq_ignore_ascii_case("headless") || is_pid_dummy_video(disc.pid);
                if !headless && running_headless {
                    // Replace background headless/dummy instance with a visible GUI window.
                    let _ = self
                        .call_timeout("setup.quit", json!({}), Duration::from_secs(2))
                        .await;
                    {
                        let mut guard = self.conn.lock().await;
                        if let Some(c) = guard.take() {
                            c.reader_task.abort();
                        }
                    }
                    terminate_pid(disc.pid).await;
                } else {
                    if !headless {
                        bring_pid_to_front(disc.pid);
                    }
                    return Ok(false);
                }
            } else {
                return Ok(false);
            }
        }
        let raw_bin = self
            .config
            .vcmiclient_bin
            .clone()
            .ok_or_else(|| anyhow!("vcmiclient binary not found; pass --vcmiclient or set VCMI_CLIENT_BIN"))?;
        // Resolve symlinks (e.g. ~/.local/bin/vcmiclient -> /Applications/VCMI.app/Contents/MacOS/vcmiclient)
        // so macOS registers the launched process with its .app bundle and WindowServer.
        let bin = fs::canonicalize(&raw_bin).unwrap_or(raw_bin);

        let mut cmd = Command::new(&bin);
        cmd.arg("--mcp").arg("--nointro");
        if headless {
            cmd.arg("--mcp-headless")
                .env("SDL_VIDEODRIVER", "dummy")
                .env("SDL_AUDIODRIVER", "dummy");
        } else {
            cmd.env_remove("SDL_VIDEODRIVER")
                .env_remove("SDL_AUDIODRIVER");
        }
        cmd.stdin(std::process::Stdio::null())
            .stdout(std::process::Stdio::null())
            .stderr(std::process::Stdio::null());
        #[cfg(unix)]
        unsafe {
            cmd.pre_exec(|| {
                if libc::setsid() == -1 {
                    return Err(std::io::Error::last_os_error());
                }
                Ok(())
            });
        }
        let mut child = cmd
            .spawn()
            .with_context(|| format!("failed to launch {}", bin.display()))?;
        let spawned_pid = child.id().map(u64::from);

        let deadline = tokio::time::Instant::now() + Duration::from_secs(30);
        while tokio::time::Instant::now() < deadline {
            if self.ensure_connected().await.is_ok() {
                if !headless {
                    if let Some(pid) = self.read_discovery().map(|d| d.pid).or(spawned_pid) {
                        bring_pid_to_front(pid);
                    }
                }
                return Ok(true);
            }
            if let Ok(Some(status)) = child.try_wait() {
                return Err(anyhow!(
                    "vcmiclient ({}) exited early with status {status}",
                    bin.display()
                ));
            }
            tokio::time::sleep(Duration::from_millis(250)).await;
        }
        Err(anyhow!("timed out waiting for launched vcmiclient control.json"))
    }

    pub async fn quit_game(&self, force: bool) -> Result<Value> {
        let disc = self.read_discovery();
        let conn_pid = {
            let guard = self.conn.lock().await;
            guard.as_ref().map(|c| c.pid)
        };
        let target_pid = disc.as_ref().map(|d| d.pid).or(conn_pid);

        if target_pid.is_none() {
            let mut guard = self.conn.lock().await;
            if let Some(c) = guard.take() {
                c.reader_task.abort();
            }
            return Ok(json!({
                "ok": true,
                "was_running": false,
                "exited": true,
                "message": "vcmiclient is not running"
            }));
        }

        let pid = target_pid.unwrap();
        let mut used_force = force;
        if !force {
            let _ = self
                .call_timeout("setup.quit", json!({}), Duration::from_secs(3))
                .await;
        }

        {
            let mut guard = self.conn.lock().await;
            if let Some(c) = guard.take() {
                c.reader_task.abort();
            }
        }

        if !force {
            let deadline = tokio::time::Instant::now() + Duration::from_secs(4);
            while tokio::time::Instant::now() < deadline && is_pid_alive(pid) {
                tokio::time::sleep(Duration::from_millis(100)).await;
            }
        }

        if is_pid_alive(pid) {
            used_force = true;
            terminate_pid(pid).await;
        }

        let exited = !is_pid_alive(pid);
        if exited {
            self.remove_stale_control_json(pid);
        }

        Ok(json!({
            "ok": exited,
            "was_running": true,
            "pid": pid,
            "forced": used_force,
            "exited": exited,
            "session": {
                "running": !exited,
                "phase": if exited { "not_running" } else { "unknown" }
            }
        }))
    }

    pub async fn restart_game(&self, headless: Option<bool>, force: bool) -> Result<Value> {
        let prev_headless = self
            .read_discovery()
            .map(|d| d.mode.eq_ignore_ascii_case("headless") || is_pid_dummy_video(d.pid))
            .unwrap_or(false);
        let target_headless = headless.unwrap_or(prev_headless);

        let quit_res = self.quit_game(force).await?;
        if quit_res.get("ok").and_then(|v| v.as_bool()) != Some(true) {
            return Err(anyhow!("failed to stop running vcmiclient before restart: {quit_res}"));
        }

        let _ = self.launch_if_needed(target_headless).await?;
        let status = self.try_status().await;
        Ok(json!({
            "ok": true,
            "restarted": true,
            "headless": target_headless,
            "session": status,
        }))
    }

    fn remove_stale_control_json(&self, pid: u64) {
        let path = self.config.control_json_path();
        let Ok(txt) = fs::read_to_string(&path) else {
            return;
        };
        let Ok(info) = serde_json::from_str::<DiscoveryInfo>(&txt) else {
            return;
        };
        if info.pid == pid {
            let _ = fs::remove_file(&path);
        }
    }
}

fn is_pid_dummy_video(pid: u64) -> bool {
    #[cfg(target_os = "macos")]
    {
        if pid == 0 {
            return false;
        }
        if let Ok(out) = std::process::Command::new("ps")
            .args(["eww", "-p", &pid.to_string()])
            .output()
        {
            if out.status.success() {
                let s = String::from_utf8_lossy(&out.stdout);
                return s.contains("SDL_VIDEODRIVER=dummy");
            }
        }
        false
    }
    #[cfg(not(target_os = "macos"))]
    {
        let _ = pid;
        false
    }
}

async fn terminate_pid(pid: u64) {
    #[cfg(unix)]
    {
        if pid == 0 || pid > i32::MAX as u64 {
            return;
        }
        unsafe {
            libc::kill(pid as libc::pid_t, libc::SIGTERM);
        }
        let deadline = tokio::time::Instant::now() + Duration::from_secs(3);
        while tokio::time::Instant::now() < deadline {
            if !is_pid_alive(pid) {
                return;
            }
            tokio::time::sleep(Duration::from_millis(100)).await;
        }
        unsafe {
            libc::kill(pid as libc::pid_t, libc::SIGKILL);
        }
        tokio::time::sleep(Duration::from_millis(150)).await;
    }
    #[cfg(not(unix))]
    {
        let _ = pid;
    }
}

fn bring_pid_to_front(pid: u64) {
    #[cfg(target_os = "macos")]
    {
        if pid == 0 {
            return;
        }
        let script = format!(
            "tell application \"System Events\" to set frontmost of first process whose unix id is {pid} to true"
        );
        let _ = std::process::Command::new("osascript")
            .args(["-e", &script])
            .stdin(std::process::Stdio::null())
            .stdout(std::process::Stdio::null())
            .stderr(std::process::Stdio::null())
            .spawn();
    }
    #[cfg(not(target_os = "macos"))]
    {
        let _ = pid;
    }
}

fn is_pid_alive(pid: u64) -> bool {
    #[cfg(unix)]
    {
        if pid == 0 || pid > i32::MAX as u64 {
            return false;
        }
        unsafe { libc::kill(pid as libc::pid_t, 0) == 0 }
    }
    #[cfg(not(unix))]
    {
        pid > 0
    }
}
