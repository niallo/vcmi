use std::env;
use std::path::PathBuf;

#[derive(Debug, Clone)]
pub struct RuntimeConfig {
    pub vcmiclient_bin: Option<PathBuf>,
    pub vcmi_config_dir: PathBuf,
    pub read_only_locked: bool,
    pub omniscient: bool,
}

impl RuntimeConfig {
    pub fn resolve(
        vcmiclient_override: Option<PathBuf>,
        config_override: Option<PathBuf>,
        read_only_locked: bool,
        omniscient: bool,
    ) -> Self {
        let vcmi_config_dir = config_override.unwrap_or_else(default_vcmi_config_dir);
        let vcmiclient_bin = vcmiclient_override.or_else(auto_discover_vcmiclient);
        Self {
            vcmiclient_bin,
            vcmi_config_dir,
            read_only_locked,
            omniscient,
        }
    }

    pub fn mcp_dir(&self) -> PathBuf {
        self.vcmi_config_dir.join("mcp")
    }

    pub fn control_json_path(&self) -> PathBuf {
        self.mcp_dir().join("control.json")
    }
}

fn default_vcmi_config_dir() -> PathBuf {
    let home = env::var("HOME")
        .map(PathBuf::from)
        .unwrap_or_else(|_| PathBuf::from("."));
    #[cfg(target_os = "macos")]
    {
        home.join("Library")
            .join("Application Support")
            .join("vcmi")
            .join("config")
    }
    #[cfg(not(target_os = "macos"))]
    {
        env::var("XDG_CONFIG_HOME")
            .map(PathBuf::from)
            .unwrap_or_else(|_| home.join(".config"))
            .join("vcmi")
    }
}

fn auto_discover_vcmiclient() -> Option<PathBuf> {
    let mut candidates = Vec::new();
    if let Ok(exe) = env::current_exe() {
        if let Some(dir) = exe.parent() {
            candidates.push(dir.join("vcmiclient"));
            // Walk up from tools/vcmi-mcp/target/release to repo root build/bin/vcmiclient
            let mut cur = dir.to_path_buf();
            for _ in 0..6 {
                candidates.push(cur.join("build").join("bin").join("vcmiclient"));
                candidates.push(
                    cur.join("build")
                        .join("bin")
                        .join("vcmiclient.app")
                        .join("Contents")
                        .join("MacOS")
                        .join("vcmiclient"),
                );
                if !cur.pop() {
                    break;
                }
            }
        }
    }
    #[cfg(target_os = "macos")]
    {
        candidates.push(PathBuf::from(
            "/Applications/VCMI.app/Contents/MacOS/vcmiclient",
        ));
        candidates.push(PathBuf::from(
            "/Applications/vcmi.app/Contents/MacOS/vcmiclient",
        ));
    }
    if let Ok(home) = env::var("HOME") {
        candidates.push(PathBuf::from(home).join(".local").join("bin").join("vcmiclient"));
    }
    if let Some(path_var) = env::var_os("PATH") {
        for dir in env::split_paths(&path_var) {
            candidates.push(dir.join("vcmiclient"));
        }
    }
    for c in candidates {
        if c.is_file() {
            return Some(c);
        }
    }
    None
}
