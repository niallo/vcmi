# `vcmi-mcp` — VCMI (HoMM3) Code-Mode MCP Server

Standalone Rust Code-Mode MCP server for **VCMI (Heroes of Might and Magic III)**, mirroring OpenCiv4's `oc4-mcp` architecture and integrating directly with **Warroom** (`profiles/homm3-vcmi.toml`).

## Build

```sh
cd tools/vcmi-mcp
cargo build --release
# Binary: tools/vcmi-mcp/target/release/vcmi-mcp
```

## Quick Start with VCMI & Warroom

```sh
# 1. Launch VCMI with the embedded localhost MCP control server
./build/bin/vcmiclient --mcp

# 2. Verify connectivity from Warroom
cd ~/proj/warroom
cargo run --release -- --profile homm3-vcmi --mcp-command ~/proj/vcmi/tools/vcmi-mcp/target/release/vcmi-mcp mcp-check

# 3. Launch Warroom desktop HUD (or `repl` for headless text mode)
cargo run --release -- --profile homm3-vcmi --mcp-command ~/proj/vcmi/tools/vcmi-mcp/target/release/vcmi-mcp run
```

## Tools (5 Code-Mode Tools)

1. `homm3_brief` — Zero-code adventure/battle digest (~400 tokens, RAM pre-fetched).
2. `homm3_eval` — Sandboxed QuickJS ES2020 against the fair-play `h3` SDK (adventure map, pathfinder, towns, heroes, tactical battle, exact damage/spell estimation, mod-aware pedia, overlays, atomic orders).
3. `homm3_setup` — Lifecycle, scenarios, RMG templates, saves, and on-demand `vcmiclient` launch.
4. `homm3_wait_turn` — Wait for AI/opponent turns or combat/dialog interrupt.
5. `homm3_plan` — Persistent per-game strategy notes, day/week reminders, and `copilot`/`advisor` mode.
