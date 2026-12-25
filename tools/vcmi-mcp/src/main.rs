mod bridge;
mod discovery;
mod format;
mod js;
mod mcp;
mod store;
mod tools;

use anyhow::Result;
use clap::Parser;
use discovery::RuntimeConfig;
use std::net::SocketAddr;
use std::path::PathBuf;
use tools::AppState;

#[derive(Parser, Debug)]
#[command(
    name = "vcmi-mcp",
    version,
    about = "Code-Mode MCP server for VCMI (Heroes of Might and Magic III)"
)]
struct Cli {
    /// Path to vcmiclient binary (auto-discovered if omitted)
    #[arg(long, env = "VCMI_CLIENT_BIN")]
    vcmiclient: Option<PathBuf>,

    /// Override VCMI user config directory (contains mcp/control.json)
    #[arg(long, env = "VCMI_CONFIG_DIR")]
    vcmi_config: Option<PathBuf>,

    /// Serve Streamable HTTP on ADDR (e.g. 127.0.0.1:8766) instead of stdio
    #[arg(long)]
    http: Option<SocketAddr>,

    /// Lock server to read-only advisor mode (blocks homm3_eval(mode='act'))
    #[arg(long)]
    read_only: bool,

    /// Opt-in debug visibility bypassing Fog-of-War (automatically disabled in multiplayer)
    #[arg(long)]
    omniscient: bool,
}

#[tokio::main]
async fn main() -> Result<()> {
    let cli = Cli::parse();
    let cfg = RuntimeConfig::resolve(
        cli.vcmiclient,
        cli.vcmi_config,
        cli.read_only,
        cli.omniscient,
    );
    let state = AppState::new(cfg);

    if let Some(addr) = cli.http {
        mcp::run_http(state, addr).await
    } else {
        mcp::run_stdio(state).await
    }
}
