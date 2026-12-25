use crate::tools::{
    call_tool, get_prompt, list_prompts, list_resources, list_tools, read_resource, AppState,
};
use anyhow::Result;
use axum::{
    extract::State,
    http::{HeaderMap, StatusCode},
    routing::post,
    Json, Router,
};
use serde_json::{json, Value};
use std::collections::HashSet;
use std::net::SocketAddr;
use std::sync::Arc;
use tokio::io::{AsyncBufReadExt, AsyncWriteExt, BufReader};
use tokio::sync::Mutex;

const PROTOCOL_VERSION: &str = "2025-03-26";

pub struct McpDispatcher {
    state: AppState,
    subscribed_uris: Arc<Mutex<HashSet<String>>>,
}

impl McpDispatcher {
    pub fn new(state: AppState) -> Self {
        Self {
            state,
            subscribed_uris: Arc::new(Mutex::new(HashSet::new())),
        }
    }

    pub async fn handle(&self, req: Value) -> Option<Value> {
        let id = req.get("id").cloned();
        let method = req.get("method").and_then(|v| v.as_str()).unwrap_or("");
        let params = req.get("params").cloned().unwrap_or_else(|| json!({}));

        id.as_ref()?;
        let id_val = id.unwrap();

        let result: Result<Value> = match method {
            "initialize" => Ok(json!({
                "protocolVersion": PROTOCOL_VERSION,
                "capabilities": {
                    "tools": { "listChanged": false },
                    "resources": { "subscribe": true, "listChanged": false },
                    "prompts": { "listChanged": false }
                },
                "serverInfo": {
                    "name": "vcmi-mcp",
                    "version": env!("CARGO_PKG_VERSION")
                },
                "instructions": "VCMI (Heroes of Might and Magic III) Code-Mode MCP assistant (5 tools). Start with homm3_brief (RAM pre-fetched digest). Use homm3_eval to run sandboxed JS against the fair-play 'h3' SDK for deep queries, pathfinding, combat damage/spell math, map/battle annotations, or atomic order batches (mode='act' + expected_state_version). Use homm3_setup for lifecycle/scenarios/saves, homm3_wait_turn to await AI turns, and homm3_plan for persistent strategy notes/reminders."
            })),
            "ping" => Ok(json!({})),
            "tools/list" => Ok(json!({ "tools": list_tools() })),
            "tools/call" => {
                let name = params.get("name").and_then(|v| v.as_str()).unwrap_or("");
                let args = params
                    .get("arguments")
                    .cloned()
                    .unwrap_or_else(|| json!({}));
                match call_tool(&self.state, name, args).await {
                    Ok(v) => Ok(v),
                    Err(e) => Ok(json!({
                        "isError": true,
                        "content": [{ "type": "text", "text": format!("Error: {e}") }]
                    })),
                }
            }
            "resources/list" => Ok(json!({ "resources": list_resources() })),
            "resources/read" => {
                let uri = params.get("uri").and_then(|v| v.as_str()).unwrap_or("");
                read_resource(&self.state, uri).await
            }
            "resources/subscribe" => {
                if let Some(uri) = params.get("uri").and_then(|v| v.as_str()) {
                    self.subscribed_uris.lock().await.insert(uri.to_string());
                }
                Ok(json!({}))
            }
            "resources/unsubscribe" => {
                if let Some(uri) = params.get("uri").and_then(|v| v.as_str()) {
                    self.subscribed_uris.lock().await.remove(uri);
                }
                Ok(json!({}))
            }
            "prompts/list" => Ok(json!({ "prompts": list_prompts() })),
            "prompts/get" => {
                let name = params.get("name").and_then(|v| v.as_str()).unwrap_or("");
                let args = params
                    .get("arguments")
                    .cloned()
                    .unwrap_or_else(|| json!({}));
                get_prompt(name, &args)
            }
            _ => {
                return Some(json!({
                    "jsonrpc": "2.0",
                    "id": id_val,
                    "error": { "code": -32601, "message": format!("Method not found: {method}") }
                }));
            }
        };

        Some(match result {
            Ok(res) => json!({ "jsonrpc": "2.0", "id": id_val, "result": res }),
            Err(e) => json!({ "jsonrpc": "2.0", "id": id_val, "error": { "code": -32000, "message": e.to_string() } }),
        })
    }
}

pub async fn run_stdio(state: AppState) -> Result<()> {
    let dispatcher = Arc::new(McpDispatcher::new(state.clone()));
    let stdout = Arc::new(Mutex::new(tokio::io::stdout()));

    // Forward VCMI live events to subscribed MCP resources
    let mut events_rx = state.bridge.subscribe();
    let subs = dispatcher.subscribed_uris.clone();
    let stdout_ev = stdout.clone();
    tokio::spawn(async move {
        while let Ok(ev) = events_rx.recv().await {
            let uris: &[&str] = match ev.event.as_str() {
                "turn_started" | "battle_turn" | "dialog_opened" | "dialog_resolved" => {
                    &["homm3://game/turn-brief"]
                }
                "battle_started" | "battle_ended" | "game_over" => {
                    &["homm3://game/turn-brief", "homm3://session/status"]
                }
                "phase_changed" => &["homm3://session/status"],
                _ => continue,
            };
            let locked_subs = subs.lock().await;
            for &uri in uris {
                if locked_subs.contains(uri) {
                    let notif = json!({
                        "jsonrpc": "2.0",
                        "method": "notifications/resources/updated",
                        "params": { "uri": uri }
                    });
                    if let Ok(line) = serde_json::to_string(&notif) {
                        let mut out = stdout_ev.lock().await;
                        let _ = out.write_all(format!("{line}\n").as_bytes()).await;
                        let _ = out.flush().await;
                    }
                }
            }
        }
    });

    let stdin = tokio::io::stdin();
    let mut reader = BufReader::new(stdin);
    let mut line = String::new();

    loop {
        line.clear();
        let n = reader.read_line(&mut line).await?;
        if n == 0 {
            break;
        }
        let trimmed = line.trim();
        if trimmed.is_empty() {
            continue;
        }
        let req: Value = match serde_json::from_str(trimmed) {
            Ok(v) => v,
            Err(e) => {
                let err = json!({
                    "jsonrpc": "2.0",
                    "id": Value::Null,
                    "error": { "code": -32700, "message": format!("Parse error: {e}") }
                });
                let mut out = stdout.lock().await;
                out.write_all(format!("{}\n", serde_json::to_string(&err)?).as_bytes())
                    .await?;
                out.flush().await?;
                continue;
            }
        };

        if let Some(resp) = dispatcher.handle(req).await {
            let mut out = stdout.lock().await;
            out.write_all(format!("{}\n", serde_json::to_string(&resp)?).as_bytes())
                .await?;
            out.flush().await?;
        }
    }
    Ok(())
}

pub async fn run_http(state: AppState, addr: SocketAddr) -> Result<()> {
    let dispatcher = Arc::new(McpDispatcher::new(state));

    async fn handle_mcp(
        State(disp): State<Arc<McpDispatcher>>,
        _headers: HeaderMap,
        Json(payload): Json<Value>,
    ) -> (StatusCode, Json<Value>) {
        match disp.handle(payload).await {
            Some(resp) => (StatusCode::OK, Json(resp)),
            None => (StatusCode::ACCEPTED, Json(json!({}))),
        }
    }

    let app = Router::new()
        .route("/mcp", post(handle_mcp))
        .with_state(dispatcher);

    eprintln!("vcmi-mcp listening on http://{addr}/mcp");
    let listener = tokio::net::TcpListener::bind(addr).await?;
    axum::serve(listener, app).await?;
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::discovery::RuntimeConfig;

    #[tokio::test]
    async fn mcp_initialize_and_list_5_tools_and_resources() {
        let cfg = RuntimeConfig::resolve(None, None, false, false);
        let disp = McpDispatcher::new(AppState::new(cfg));

        let init = disp
            .handle(json!({ "jsonrpc": "2.0", "id": 1, "method": "initialize", "params": {} }))
            .await
            .unwrap();
        assert_eq!(init["result"]["serverInfo"]["name"], "vcmi-mcp");

        let tools = disp
            .handle(json!({ "jsonrpc": "2.0", "id": 2, "method": "tools/list", "params": {} }))
            .await
            .unwrap();
        let arr = tools["result"]["tools"].as_array().unwrap();
        assert_eq!(arr.len(), 5);
        let names: Vec<&str> = arr.iter().map(|t| t["name"].as_str().unwrap()).collect();
        assert_eq!(
            names,
            vec!["homm3_brief", "homm3_eval", "homm3_setup", "homm3_wait_turn", "homm3_plan"]
        );

        let eval = disp
            .handle(json!({
                "jsonrpc": "2.0",
                "id": 3,
                "method": "tools/call",
                "params": {
                    "name": "homm3_eval",
                    "arguments": { "code": "const x = 6 * 7; return { answer: x, hasH3: typeof h3.map.reachable === 'function' };" }
                }
            }))
            .await
            .unwrap();
        let text = eval["result"]["content"][0]["text"].as_str().unwrap();
        let parsed: Value = serde_json::from_str(text).unwrap();
        assert_eq!(parsed["result"]["answer"], 42);
        assert_eq!(parsed["result"]["hasH3"], true);
    }
}
