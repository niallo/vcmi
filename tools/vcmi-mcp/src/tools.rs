use crate::bridge::BridgeClient;
use crate::discovery::RuntimeConfig;
use crate::format::compact_region_value;
use crate::js::{check_mode_allows_orders, run_homm3_eval};
use crate::store::{DayReminder, LocalStore};
use anyhow::{anyhow, Result};
use serde_json::{json, Value};
use std::sync::Arc;
use std::time::Duration;
use tokio::sync::RwLock;

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AgentMode {
    Copilot,
    Advisor,
}

impl AgentMode {
    pub fn as_str(self) -> &'static str {
        match self {
            AgentMode::Copilot => "copilot",
            AgentMode::Advisor => "advisor",
        }
    }
}

#[derive(Clone)]
pub struct AppState {
    pub config: RuntimeConfig,
    pub bridge: BridgeClient,
    pub store: LocalStore,
    pub mode: Arc<RwLock<AgentMode>>,
    pub brief_cache: Arc<RwLock<Option<(String, Value)>>>,
}

impl AppState {
    pub fn new(config: RuntimeConfig) -> Self {
        let store = LocalStore::new(config.mcp_dir());
        let bridge = BridgeClient::new(config.clone());
        let initial_mode = if config.read_only_locked {
            AgentMode::Advisor
        } else {
            AgentMode::Copilot
        };
        let state = Self {
            config,
            bridge,
            store,
            mode: Arc::new(RwLock::new(initial_mode)),
            brief_cache: Arc::new(RwLock::new(None)),
        };

        // Background pre-fetcher warms brief_cache in RAM on turn/battle/dialog events for <1 ms reads
        let bg = state.clone();
        tokio::spawn(async move {
            let mut rx = bg.bridge.subscribe();
            while let Ok(ev) = rx.recv().await {
                if matches!(
                    ev.event.as_str(),
                    "turn_started"
                        | "battle_started"
                        | "battle_turn"
                        | "battle_ended"
                        | "dialog_opened"
                        | "dialog_resolved"
                ) {
                    if let Ok(raw) = bg
                        .bridge
                        .call("game.turn_brief", bg.with_visibility(json!({})))
                        .await
                    {
                        let sv = raw
                            .get("state_version")
                            .and_then(|v| v.as_str())
                            .unwrap_or("")
                            .to_string();
                        if !sv.is_empty() {
                            let enriched = bg.enrich_brief(raw);
                            *bg.brief_cache.write().await = Some((sv, enriched));
                        }
                    }
                }
            }
        });

        state
    }

    pub async fn current_mode(&self) -> AgentMode {
        if self.config.read_only_locked {
            return AgentMode::Advisor;
        }
        *self.mode.read().await
    }

    pub(crate) fn with_visibility(&self, mut params: Value) -> Value {
        if self.config.omniscient {
            if let Some(obj) = params.as_object_mut() {
                obj.insert("omniscient".into(), json!(true));
            }
        }
        params
    }

    pub async fn enriched_status(&self) -> Value {
        let mut st = self.bridge.try_status().await;
        if let Some(obj) = st.as_object_mut() {
            obj.insert("agent_mode".into(), json!(self.current_mode().await.as_str()));
            obj.insert("read_only_locked".into(), json!(self.config.read_only_locked));
            obj.insert(
                "visibility".into(),
                json!(if self.config.omniscient {
                    "omniscient"
                } else {
                    "fair_play"
                }),
            );
        }
        st
    }

    fn game_key_from_brief(&self, brief: &Value) -> Option<String> {
        let faction = brief.pointer("/player/faction").and_then(|v| v.as_str())?;
        let color = brief.pointer("/player/color").and_then(|v| v.as_str())?;
        let hero = brief
            .pointer("/player/leader_name")
            .and_then(|v| v.as_str())
            .unwrap_or("hero");
        Some(LocalStore::game_key(faction, color, hero))
    }

    fn enrich_brief(&self, mut brief: Value) -> Value {
        if let Some(key) = self.game_key_from_brief(&brief) {
            let delta = self.store.record_snapshot(&key, &brief);
            let day = brief.get("turn").and_then(|v| v.as_i64()).unwrap_or(1);
            let reminders: Vec<Value> = self
                .store
                .due_reminders(&key, day)
                .into_iter()
                .filter_map(|r| serde_json::to_value(r).ok())
                .collect();
            if let Some(obj) = brief.as_object_mut() {
                if let Some(d) = delta {
                    obj.insert("delta".into(), d);
                }
                if !reminders.is_empty() {
                    obj.insert("reminders".into(), json!(reminders));
                }
            }
        }
        // Compact any bundled local_map so brief never duplicates grid/_tiles/notables/ascii
        if let Some(obj) = brief.as_object_mut() {
            if let Some(lm) = obj.get("local_map").cloned() {
                obj.insert("local_map".into(), compact_region_value(&lm));
            }
        }
        brief
    }
}

const HOMM3_EVAL_DESC: &str = "\
Execute sandboxed ES2020 JavaScript against the fair-play `h3` SDK in a single round-trip (QuickJS: no FS/net, 16 MiB RAM, 150 ms CPU cap). Filter/aggregate locally and `return` only the compact answer you need. Annotations, camera focus, and orders are buffered and committed atomically ONLY if the script finishes without throwing.\n\
\n\
`h3` SDK:\n\
- h3.status() -> {running, phase, day, state_version, in_game, my_turn, in_battle}\n\
- h3.brief(opts?) -> current adventure or battle brief\n\
- h3.resources() -> {resources, income}\n\
- h3.towns(opts?) | h3.town(townId) -> built/buildable buildings + costs, dwellings, tavern, mage guild\n\
- h3.heroes(opts?) | h3.hero(heroId) -> stats, secondary_skills, army, spells, artifacts, mp/mana\n\
- h3.mines() | h3.quests() | h3.thievesGuild() | h3.dialog()\n\
- h3.tsv('towns'|'heroes'|'mines'|'battle_stacks', opts?) -> compact TSV table\n\
- h3.tile(x, y, z?, heroId?) | h3.plotHelp(x, y, z?, heroId?) -> structured rule fields (terrain, move_cost, road, passable, interactable, is_footprint, is_water, is_coast_embark, owner, visited, weekly_available, guard, hover_text)\n\
- h3.map.region(x?, y?, z?, radius?) -> cropped spaced grid + 1:1 X-ruler + dynamic legend + fair-play topology + high-signal notables, with lazy reg.at(x,y)/reg.tiles() and deduplicated toJSON()\n\
- h3.map.reachable(heroId, maxDays?) | h3.map.path(heroId, x, y, z?)\n\
- h3.map.objects(opts?) | h3.map.threats() | h3.map.mines() | h3.map.dwellings()\n\
- h3.battle.state(includeAscii?) | h3.battle.ascii() | h3.battle.reachable(stackId?)\n\
- h3.battle.estimateDamage(attackerId, defenderId, {from_hex?, ranged?}?) | h3.battle.estimateSpell(spell, targetHexOrObj)\n\
- h3.pedia(query, category?) -> creatures|spells|artifacts|skills from active VCMI LIBRARY (mod-aware)\n\
- h3.annotate({action:'add_pin'|'add_line'|'highlight_hex'|'clear', x?, y?, z?, hex?, to_x?, to_y?, label?, color?, focus?, clear_previous?, replace_group?, group?, scope?:'all'|'map'|'battle', ttl?:'turn'|'days'|'week'|'until_visited'|'manual'|'stack_turn'|'round'|'battle', days?, clear_on_visit?, toast?}) — map pins/lines default to ttl:'turn' + clear_on_visit:true (Esc also clears map hints); battle hexes default to ttl:'stack_turn'\n\
- h3.focusCamera(x, y, z?) | h3.focusEntity('hero'|'town'|'object', id)\n\
- h3.order(obj) -> queue game order (requires mode='act' + expected_state_version, or dry_run=true). Kinds: move_hero, build_building, recruit_creatures, upgrade_creature, recruit_hero, swap_garrison_hero, buy_artifact, dismiss_hero, dismiss_creature, dig_grail, cast_adventure_spell, army_move/swap/split/merge, swap_artifacts, answer_dialog, end_turn, battle_move, battle_melee, battle_shoot, battle_wait, battle_defend, battle_hero_spell, battle_heal, battle_catapult, battle_tactics_move, battle_tactics_end, battle_retreat, battle_surrender, battle_autocombat.";

pub fn list_tools() -> Value {
    json!([
        {
            "name": "homm3_brief",
            "description": "Zero-code per-day or per-battle-turn strategic digest (~400 tokens, RAM pre-fetched on turn_started/battle_turn/dialog_opened): M/W/D date, 7 resources + daily income, towns (built_today), heroes (MP/mana/army), active blocking dialog or tactical battle state, alerts, reminders, delta, and state_version.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "include": {
                        "type": "array",
                        "items": { "type": "string", "enum": ["towns", "heroes", "threats", "battle", "local_map"] }
                    }
                }
            }
        },
        {
            "name": "homm3_eval",
            "description": HOMM3_EVAL_DESC,
            "inputSchema": {
                "type": "object",
                "properties": {
                    "code": { "type": "string", "description": "JS snippet (expression or function body ending in `return ...`)." },
                    "mode": { "type": "string", "enum": ["read", "act"], "default": "read" },
                    "expected_state_version": { "type": "string", "description": "Required when mode='act' commits orders." },
                    "dry_run": { "type": "boolean", "default": false, "description": "Validate queued orders client-side without mutating game state." },
                    "wait_next_turn": { "type": "boolean", "default": false, "description": "If orders include end_turn, wait for next human turn and return its brief." }
                },
                "required": ["code"]
            }
        },
        {
            "name": "homm3_setup",
            "description": "Session lifecycle & setup: inspect status, launch/quit/restart VCMI (`launch`, `quit`, `restart`), list installed scenarios/campaigns/RMG templates/factions/mods/saves, start a scenario (`start_new_game`) or campaign (`start_campaign`), or load/save .vgm1 files.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "action": { "type": "string", "enum": ["status", "launch", "quit", "restart", "list_options", "validate", "start_new_game", "start_campaign", "list_saves", "load_save", "save_game"] },
                    "category": { "type": "string", "enum": ["overview", "maps", "campaigns", "rmg_templates", "factions", "difficulties", "mods", "saves"] },
                    "map": { "type": "string", "description": "Scenario map path/name for start_new_game." },
                    "campaign": { "type": "string", "description": "Campaign file URI (e.g. 'DATA/GOOD1') or name (e.g. 'Long Live the Queen') for start_campaign or filtering list_options(category='campaigns')." },
                    "campaign_set": { "type": "string", "description": "Optional campaign set key (e.g. 'roe', 'ab', 'sod', 'chr'); auto-detected when omitted." },
                    "scenario": { "type": ["integer", "string"], "description": "Optional starting scenario index or name (e.g. 0 or 'Homecoming') for start_campaign; defaults to the first available scenario." },
                    "difficulty": { "type": ["string", "integer"], "description": "Optional difficulty ('easy'|'normal'|'hard'|'expert'|'impossible' or 0..4) for start_campaign." },
                    "bonus": { "type": "integer", "description": "Optional starting bonus index (0-based) for start_campaign; defaults to 0 when bonuses exist." },
                    "path": { "type": "string", "description": "Save URI (e.g. 'Saves/Long Live the Queen 1/my_save') or save name for load_save / save_game." },
                    "name": { "type": "string", "description": "Alias for 'path': short save name (e.g. 'turn1_before_fight') for save_game / load_save." },
                    "headless": { "type": "boolean", "default": false },
                    "force": { "type": "boolean", "default": false, "description": "For quit/restart: skip graceful RPC and terminate vcmiclient immediately." }
                },
                "required": ["action"]
            }
        },
        {
            "name": "homm3_wait_turn",
            "description": "Wait for AI/opponent turns to finish (or an interrupt such as combat start or blocking dialog) and return the fresh brief.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "min_day": { "type": "integer", "description": "Wait until day >= min_day." },
                    "timeout_ms": { "type": "integer", "default": 30000 }
                }
            }
        },
        {
            "name": "homm3_plan",
            "description": "Read/update persistent per-game advisor strategy notes & day/week reminders, or switch between copilot and read-only advisor mode.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "action": { "type": "string", "enum": ["get", "set", "clear", "set_mode"] },
                    "strategy_summary": { "type": "string" },
                    "goals": { "type": "array", "items": { "type": "string" } },
                    "reminders": {
                        "type": "array",
                        "items": {
                            "type": "object",
                            "properties": {
                                "day": { "type": "integer" },
                                "note": { "type": "string" }
                            },
                            "required": ["day", "note"]
                        }
                    },
                    "notes": { "type": "array", "items": { "type": "string" } },
                    "mode": { "type": "string", "enum": ["copilot", "advisor"] }
                },
                "required": ["action"]
            }
        }
    ])
}

pub fn list_resources() -> Value {
    json!([
        {
            "uri": "homm3://session/status",
            "name": "Session Status",
            "description": "Live vcmiclient session, phase, day, and state_version",
            "mimeType": "application/json"
        },
        {
            "uri": "homm3://game/turn-brief",
            "name": "Current Turn or Battle Brief",
            "description": "Live adventure day or tactical combat brief (pushed automatically on turn/battle/dialog events)",
            "mimeType": "application/json"
        },
        {
            "uri": "homm3://catalog/setup",
            "name": "Setup Catalog",
            "description": "Installed factions, difficulties, RMG templates, saves, and active VCMI mods",
            "mimeType": "application/json"
        },
        {
            "uri": "homm3://catalog/rules/creatures",
            "name": "Creatures Catalog",
            "description": "Mod-aware creature stats & costs from active VCMI LIBRARY",
            "mimeType": "application/json"
        },
        {
            "uri": "homm3://catalog/rules/spells",
            "name": "Spells Catalog",
            "description": "Mod-aware spell definitions from active VCMI LIBRARY",
            "mimeType": "application/json"
        },
        {
            "uri": "homm3://catalog/rules/artifacts",
            "name": "Artifacts Catalog",
            "description": "Mod-aware artifact definitions from active VCMI LIBRARY",
            "mimeType": "application/json"
        }
    ])
}

pub async fn read_resource(state: &AppState, uri: &str) -> Result<Value> {
    let payload: Value = match uri {
        "homm3://session/status" => state.enriched_status().await,
        "homm3://game/turn-brief" => fetch_brief(state, &json!({})).await?,
        "homm3://catalog/setup" => state.bridge.call("setup.catalog", json!({ "category": "overview" })).await?,
        "homm3://catalog/rules/creatures" => {
            state
                .bridge
                .call("game.simulate", json!({ "kind": "pedia", "category": "creatures", "query": "" }))
                .await?
        }
        "homm3://catalog/rules/spells" => {
            state
                .bridge
                .call("game.simulate", json!({ "kind": "pedia", "category": "spells", "query": "" }))
                .await?
        }
        "homm3://catalog/rules/artifacts" => {
            state
                .bridge
                .call("game.simulate", json!({ "kind": "pedia", "category": "artifacts", "query": "" }))
                .await?
        }
        _ => return Err(anyhow!("Unknown resource URI: {uri}")),
    };
    Ok(json!({
        "contents": [{
            "uri": uri,
            "mimeType": "application/json",
            "text": serde_json::to_string(&payload)?
        }]
    }))
}

pub fn list_prompts() -> Value {
    json!([
        { "name": "configure_new_game", "description": "Configure and launch a new HoMM3 scenario or RMG match" },
        { "name": "turn_advisor", "description": "Analyze current day: town builds, 7-resource bottlenecks, hero chains, and threats" },
        { "name": "week1_opening", "description": "Optimize Week 1 Day 1-7 opening build order and hero scouting routes" },
        { "name": "battle_tactician", "description": "Analyze active tactical combat: turn order, Wait/retaliation lines, spells, and damage math" }
    ])
}

pub fn get_prompt(name: &str, _args: &Value) -> Result<Value> {
    let text = match name {
        "configure_new_game" => "Use homm3_setup(action='list_options') (or category='campaigns' / 'maps') to inspect installed campaigns, scenarios, RMG templates, factions, and active mods, then start with start_campaign or start_new_game.",
        "turn_advisor" => "Read homm3_brief and use one homm3_eval(mode='read') call to evaluate build options via h3.town(), reachable targets via h3.map.reachable(), and visible threats via h3.map.threats().",
        "week1_opening" => "Audit all 7 resources, Day 1-7 build prerequisites toward Citadel/top dwellings, hero speeds, and Wood/Ore mines using h3.town() and h3.map.reachable().",
        "battle_tactician" => "Inspect h3.battle.state(true), turn order, and exact h3.battle.estimateDamage() / estimateSpell() math; highlight key hexes with h3.annotate({action:'highlight_hex', ...}).",
        _ => return Err(anyhow!("Unknown prompt: {name}")),
    };
    Ok(json!({
        "messages": [{
            "role": "user",
            "content": { "type": "text", "text": text }
        }]
    }))
}

async fn fetch_brief(state: &AppState, args: &Value) -> Result<Value> {
    let st = state.bridge.try_status().await;
    let cur_sv = st
        .get("state_version")
        .and_then(|v| v.as_str())
        .unwrap_or("");
    let has_include = args
        .get("include")
        .and_then(|v| v.as_array())
        .is_some_and(|a| !a.is_empty());

    if !cur_sv.is_empty() && !has_include {
        if let Some((cached_sv, cached_val)) = state.brief_cache.read().await.as_ref() {
            if cached_sv == cur_sv {
                return Ok(cached_val.clone());
            }
        }
    }

    let raw = state
        .bridge
        .call("game.turn_brief", state.with_visibility(args.clone()))
        .await?;
    let enriched = state.enrich_brief(raw);
    let sv = enriched
        .get("state_version")
        .and_then(|v| v.as_str())
        .unwrap_or("")
        .to_string();
    if !sv.is_empty() && !has_include {
        *state.brief_cache.write().await = Some((sv, enriched.clone()));
    }
    Ok(enriched)
}

pub async fn call_tool(state: &AppState, name: &str, args: Value) -> Result<Value> {
    let res = match name {
        "homm3_brief" => fetch_brief(state, &args).await?,
        "homm3_eval" => handle_eval(state, args).await?,
        "homm3_setup" => handle_setup(state, args).await?,
        "homm3_wait_turn" => handle_wait_turn(state, args).await?,
        "homm3_plan" => handle_plan(state, args).await?,
        _ => return Err(anyhow!("Unknown tool: {name}")),
    };
    Ok(json!({
        "content": [{
            "type": "text",
            "text": serde_json::to_string(&res)?
        }]
    }))
}

async fn handle_eval(state: &AppState, args: Value) -> Result<Value> {
    let code = args
        .get("code")
        .and_then(|v| v.as_str())
        .ok_or_else(|| anyhow!("missing required string argument 'code'"))?
        .to_string();
    let mode_str = args.get("mode").and_then(|v| v.as_str()).unwrap_or("read");
    let dry_run = args.get("dry_run").and_then(|v| v.as_bool()).unwrap_or(false);
    let wait_next = args
        .get("wait_next_turn")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let expected_sv = args
        .get("expected_state_version")
        .and_then(|v| v.as_str())
        .unwrap_or("")
        .to_string();

    let cur_mode = state.current_mode().await;
    let allow_orders = check_mode_allows_orders(cur_mode, mode_str, dry_run)?;
    let outcome = run_homm3_eval(state.clone(), code, allow_orders, dry_run).await?;

    // Commit visual annotations & camera focus (allowed in both read and act modes)
    for ann in &outcome.annotations {
        let _ = state.bridge.call("game.annotate", ann.clone()).await;
    }
    if let Some(ref foc) = outcome.camera_focus {
        let _ = state.bridge.call("game.focus", foc.clone()).await;
    }

    let mut resp = json!({
        "ok": true,
        "result": outcome.value,
    });
    if !outcome.logs.is_empty() {
        resp["logs"] = json!(outcome.logs);
    }

    if !outcome.queued_orders.is_empty() {
        if !dry_run && expected_sv.is_empty() {
            return Err(anyhow!(
                "expected_state_version is required when mode='act' commits orders"
            ));
        }
        let exec = state
            .bridge
            .call_timeout(
                "game.execute_orders",
                json!({
                    "orders": outcome.queued_orders,
                    "dry_run": dry_run,
                    "expected_state_version": expected_sv,
                }),
                Duration::from_secs(45),
            )
            .await?;
        resp["orders"] = exec.clone();

        if !dry_run && wait_next && exec.get("ok").and_then(|v| v.as_bool()) == Some(true) {
            let next_brief = handle_wait_turn(state, json!({ "timeout_ms": 30000 })).await?;
            resp["next_turn_brief"] = next_brief;
        }
    }

    Ok(resp)
}

async fn handle_setup(state: &AppState, args: Value) -> Result<Value> {
    let action = args
        .get("action")
        .and_then(|v| v.as_str())
        .ok_or_else(|| anyhow!("missing 'action'"))?;
    let headless = args
        .get("headless")
        .and_then(|v| v.as_bool())
        .unwrap_or(false);
    let force = args.get("force").and_then(|v| v.as_bool()).unwrap_or(false);

    match action {
        "status" => Ok(state.enriched_status().await),
        "launch" => {
            let launched = state.bridge.launch_if_needed(headless).await?;
            let status = state.enriched_status().await;
            Ok(json!({
                "ok": true,
                "launched": launched,
                "already_running": !launched,
                "session": status,
            }))
        }
        "quit" => {
            *state.brief_cache.write().await = None;
            state.bridge.quit_game(force).await
        }
        "restart" => {
            *state.brief_cache.write().await = None;
            let headless_opt = args.get("headless").and_then(|v| v.as_bool());
            state.bridge.restart_game(headless_opt, force).await
        }
        "list_options" => {
            let _ = state.bridge.launch_if_needed(headless).await?;
            let cat = args
                .get("category")
                .and_then(|v| v.as_str())
                .unwrap_or("overview");
            let mut req = json!({ "category": cat });
            if let Some(camp) = args.get("campaign").and_then(|v| v.as_str()) {
                req["campaign"] = json!(camp);
            }
            state.bridge.call("setup.catalog", req).await
        }
        "list_saves" => {
            let _ = state.bridge.launch_if_needed(headless).await?;
            state
                .bridge
                .call("setup.catalog", json!({ "category": "saves" }))
                .await
        }
        "validate" => {
            let _ = state.bridge.launch_if_needed(headless).await?;
            state.bridge.call("setup.validate", args).await
        }
        "start_new_game" => {
            let _ = state.bridge.launch_if_needed(headless).await?;
            *state.brief_cache.write().await = None;
            let start_res = state.bridge.call("setup.start_game", args).await?;
            finish_game_start(state, start_res).await
        }
        "start_campaign" => {
            let _ = state.bridge.launch_if_needed(headless).await?;
            *state.brief_cache.write().await = None;
            let start_res = state.bridge.call("setup.start_campaign", args).await?;
            finish_game_start(state, start_res).await
        }
        "load_save" => {
            let _ = state.bridge.launch_if_needed(headless).await?;
            *state.brief_cache.write().await = None;
            let start_res = state.bridge.call("setup.load_save", args).await?;
            finish_game_start(state, start_res).await
        }
        "save_game" => {
            let res = state.bridge.call("setup.save_game", args).await?;
            // SaveGame is written asynchronously on the local server thread; give it a brief settle window
            // so an immediate list_saves or load_save sees the file on disk.
            tokio::time::sleep(Duration::from_millis(200)).await;
            Ok(res)
        }
        _ => Err(anyhow!("Unsupported setup action: {action}")),
    }
}

async fn finish_game_start(state: &AppState, start_res: Value) -> Result<Value> {
    let mut rx = state.bridge.subscribe();
    let deadline = tokio::time::Instant::now() + Duration::from_secs(25);
    let mut latest_status = state.bridge.try_status().await;

    while tokio::time::Instant::now() < deadline {
        latest_status = state.bridge.try_status().await;
        let phase = latest_status
            .get("phase")
            .and_then(|v| v.as_str())
            .unwrap_or("");
        if matches!(
            phase,
            "adventure" | "battle" | "battle_tactics" | "dialog" | "game_over"
        ) {
            break;
        }
        let rem = (deadline - tokio::time::Instant::now()).min(Duration::from_millis(300));
        let _ = tokio::time::timeout(rem, rx.recv()).await;
    }

    let brief = fetch_brief(state, &json!({})).await.ok();
    let mut out = json!({
        "ok": true,
        "starting": start_res.get("starting").cloned().unwrap_or(Value::Null),
        "session": latest_status,
    });
    if let Some(obj) = out.as_object_mut() {
        for key in [
            "campaign",
            "campaign_set",
            "scenario_id",
            "scenario",
            "difficulty",
            "player_selected_difficulty",
            "bonus_index",
        ] {
            if let Some(val) = start_res.get(key) {
                obj.insert(key.into(), val.clone());
            }
        }
    }
    if let Some(b) = brief {
        out["turn_brief"] = b;
    }
    Ok(out)
}

async fn handle_wait_turn(state: &AppState, args: Value) -> Result<Value> {
    let min_day = args.get("min_day").and_then(|v| v.as_i64());
    let timeout_ms = args
        .get("timeout_ms")
        .and_then(|v| v.as_u64())
        .unwrap_or(30_000);
    let mut rx = state.bridge.subscribe();
    let deadline = tokio::time::Instant::now() + Duration::from_millis(timeout_ms);

    loop {
        let st = state.bridge.try_status().await;
        let phase = st.get("phase").and_then(|v| v.as_str()).unwrap_or("");
        let day = st.get("day").and_then(|v| v.as_i64()).unwrap_or(0);
        let ready = matches!(phase, "adventure" | "battle" | "battle_tactics" | "dialog" | "game_over")
            && min_day.map(|m| day >= m).unwrap_or(true);
        if ready {
            return fetch_brief(state, &json!({})).await;
        }
        let now = tokio::time::Instant::now();
        if now >= deadline {
            return Ok(json!({
                "ok": false,
                "error": "WAIT_TURN_TIMEOUT",
                "status": st
            }));
        }
        let rem = (deadline - now).min(Duration::from_millis(500));
        let _ = tokio::time::timeout(rem, rx.recv()).await;
    }
}

async fn handle_plan(state: &AppState, args: Value) -> Result<Value> {
    let action = args
        .get("action")
        .and_then(|v| v.as_str())
        .ok_or_else(|| anyhow!("missing 'action'"))?;

    if action == "set_mode" {
        if state.config.read_only_locked {
            return Err(anyhow!("server is locked to --read-only advisor mode"));
        }
        let m = args.get("mode").and_then(|v| v.as_str()).unwrap_or("advisor");
        let next = if m == "copilot" {
            AgentMode::Copilot
        } else {
            AgentMode::Advisor
        };
        *state.mode.write().await = next;
        return Ok(json!({ "ok": true, "mode": next.as_str() }));
    }

    let brief = fetch_brief(state, &json!({})).await?;
    let key = state
        .game_key_from_brief(&brief)
        .unwrap_or_else(|| "default_homm3".to_string());

    match action {
        "get" => {
            let plan = state.store.load_game(&key);
            Ok(json!({
                "ok": true,
                "mode": state.current_mode().await.as_str(),
                "plan": plan
            }))
        }
        "clear" => {
            state.store.save_game(&key, &Default::default())?;
            Ok(json!({ "ok": true, "cleared": true }))
        }
        "set" => {
            let mut plan = state.store.load_game(&key);
            if let Some(s) = args.get("strategy_summary").and_then(|v| v.as_str()) {
                plan.strategy_summary = s.to_string();
            }
            if let Some(arr) = args.get("goals").and_then(|v| v.as_array()) {
                plan.goals = arr
                    .iter()
                    .filter_map(|v| v.as_str().map(String::from))
                    .collect();
            }
            if let Some(arr) = args.get("notes").and_then(|v| v.as_array()) {
                plan.notes = arr
                    .iter()
                    .filter_map(|v| v.as_str().map(String::from))
                    .collect();
            }
            if let Some(arr) = args.get("reminders").and_then(|v| v.as_array()) {
                plan.reminders = arr
                    .iter()
                    .filter_map(|v| serde_json::from_value::<DayReminder>(v.clone()).ok())
                    .collect();
            }
            state.store.save_game(&key, &plan)?;
            Ok(json!({ "ok": true, "plan": plan }))
        }
        _ => Err(anyhow!("Unsupported plan action: {action}")),
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use std::path::PathBuf;

    fn test_state(omniscient: bool) -> Arc<AppState> {
        let cfg = RuntimeConfig {
            vcmiclient_bin: None,
            vcmi_config_dir: PathBuf::from("/nonexistent-vcmi-test-dir"),
            read_only_locked: false,
            omniscient,
        };
        Arc::new(AppState::new(cfg))
    }

    #[tokio::test]
    async fn session_status_reports_visibility_mode() {
        let fair = test_state(false);
        let fair_res = read_resource(&fair, "homm3://session/status").await.unwrap();
        let fair_txt = fair_res["contents"][0]["text"].as_str().unwrap();
        let fair_json: Value = serde_json::from_str(fair_txt).unwrap();
        assert_eq!(fair_json["visibility"], "fair_play");

        let omni = test_state(true);
        let omni_res = read_resource(&omni, "homm3://session/status").await.unwrap();
        let omni_txt = omni_res["contents"][0]["text"].as_str().unwrap();
        let omni_json: Value = serde_json::from_str(omni_txt).unwrap();
        assert_eq!(omni_json["visibility"], "omniscient");
    }
}
