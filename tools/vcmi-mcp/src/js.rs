use crate::format::format_map_text;
use crate::tools::{AgentMode, AppState};
use anyhow::{anyhow, Result};
use rquickjs::{Context, Function, Runtime};
use serde_json::{json, Value};
use std::collections::HashMap;
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};

const MAX_MEMORY_BYTES: usize = 16 * 1024 * 1024; // 16 MiB
const MAX_STACK_BYTES: usize = 512 * 1024; // 512 KiB
const MAX_EXEC_MS: u64 = 3_000;
const MAX_PURE_JS_MS: u64 = 150;

#[derive(Debug, Clone)]
pub struct EvalOutcome {
    pub value: Value,
    pub logs: Vec<String>,
    pub annotations: Vec<Value>,
    pub camera_focus: Option<Value>,
    pub queued_orders: Vec<Value>,
}

pub fn check_mode_allows_orders(mode: AgentMode, requested_mode: &str, dry_run: bool) -> Result<bool> {
    if requested_mode != "act" {
        return Ok(false);
    }
    if dry_run {
        return Ok(true);
    }
    if mode == AgentMode::Advisor {
        return Err(anyhow!(
            "ORDERS_DISABLED_IN_ADVISOR_MODE: switch to copilot mode via homm3_plan(action='set_mode', mode='copilot')"
        ));
    }
    Ok(true)
}

/// Runs sandboxed ES2020 JavaScript in QuickJS against the fair-play `h3` SDK.
pub async fn run_homm3_eval(
    state: AppState,
    code: String,
    allow_orders: bool,
    dry_run: bool,
) -> Result<EvalOutcome> {
    let handle = tokio::runtime::Handle::current();
    tokio::task::spawn_blocking(move || run_blocking(handle, state, code, allow_orders, dry_run))
        .await
        .map_err(|e| anyhow!("eval worker panicked: {e}"))?
}

fn run_blocking(
    handle: tokio::runtime::Handle,
    state: AppState,
    code: String,
    allow_orders: bool,
    dry_run: bool,
) -> Result<EvalOutcome> {
    let rt = Runtime::new().map_err(|e| anyhow!("QuickJS init failed: {e}"))?;
    rt.set_memory_limit(MAX_MEMORY_BYTES);
    rt.set_max_stack_size(MAX_STACK_BYTES);

    let start_wall = Instant::now();
    let rpc_time_ms = Arc::new(Mutex::new(0u64));
    let rpc_time_for_guard = rpc_time_ms.clone();

    rt.set_interrupt_handler(Some(Box::new(move || {
        let wall_ms = start_wall.elapsed().as_millis() as u64;
        if wall_ms > MAX_EXEC_MS {
            return true;
        }
        let spent_rpc = *rpc_time_for_guard.lock().unwrap();
        wall_ms.saturating_sub(spent_rpc) > MAX_PURE_JS_MS
    })));

    let ctx = Context::full(&rt).map_err(|e| anyhow!("QuickJS context failed: {e}"))?;

    let logs: Arc<Mutex<Vec<String>>> = Arc::new(Mutex::new(Vec::new()));
    let annotations: Arc<Mutex<Vec<Value>>> = Arc::new(Mutex::new(Vec::new()));
    let camera_focus: Arc<Mutex<Option<Value>>> = Arc::new(Mutex::new(None));
    let queued_orders: Arc<Mutex<Vec<Value>>> = Arc::new(Mutex::new(Vec::new()));
    let rpc_memo: Arc<Mutex<HashMap<String, String>>> = Arc::new(Mutex::new(HashMap::new()));

    let result_json: Result<String> = ctx.with(|ctx| {
        let globals = ctx.globals();

        let h_rpc = handle.clone();
        let st_rpc = state.clone();
        let memo_rpc = rpc_memo.clone();
        let rpc_timer = rpc_time_ms.clone();
        let rpc_fn = Function::new(
            ctx.clone(),
            move |method: String, params_json: String| -> rquickjs::Result<String> {
                let t0 = Instant::now();
                let cache_key = format!("{method}::{params_json}");
                if let Some(hit) = memo_rpc.lock().unwrap().get(&cache_key) {
                    return Ok(hit.clone());
                }
                let params: Value =
                    serde_json::from_str(&params_json).unwrap_or_else(|_| json!({}));
                let res: Result<Value> = h_rpc.block_on(async {
                    if method == "session.status" {
                        return Ok(st_rpc.bridge.try_status().await);
                    }
                    let mut v = st_rpc
                        .bridge
                        .call_timeout(&method, st_rpc.with_visibility(params), Duration::from_secs(15))
                        .await?;
                    if method == "game.map" && v.get("mode").and_then(|m| m.as_str()) == Some("region") {
                        let ascii = format_map_text(&v);
                        if let Some(obj) = v.as_object_mut() {
                            obj.insert("ascii".into(), json!(ascii));
                        }
                    }
                    Ok(v)
                });
                *rpc_timer.lock().unwrap() += t0.elapsed().as_millis() as u64;
                match res {
                    Ok(val) => {
                        let s = serde_json::to_string(&val).unwrap_or_else(|_| "null".into());
                        memo_rpc.lock().unwrap().insert(cache_key, s.clone());
                        Ok(s)
                    }
                    Err(e) => Ok(
                        serde_json::to_string(&json!({ "__rpc_error": e.to_string() }))
                            .unwrap_or_else(|_| "{\"__rpc_error\":\"rpc failed\"}".into()),
                    ),
                }
            },
        )
        .map_err(|e| anyhow!("bind __rpc: {e}"))?;
        globals
            .set("__rpc", rpc_fn)
            .map_err(|e| anyhow!("set __rpc: {e}"))?;

        let logs_cb = logs.clone();
        let log_fn = Function::new(ctx.clone(), move |msg: String| {
            let mut l = logs_cb.lock().unwrap();
            if l.len() < 100 {
                l.push(msg);
            }
        })
        .map_err(|e| anyhow!("bind __log: {e}"))?;
        globals
            .set("__log", log_fn)
            .map_err(|e| anyhow!("set __log: {e}"))?;

        let ann_cb = annotations.clone();
        let ann_fn = Function::new(ctx.clone(), move |raw: String| -> rquickjs::Result<bool> {
            if let Ok(v) = serde_json::from_str::<Value>(&raw) {
                ann_cb.lock().unwrap().push(v);
                return Ok(true);
            }
            Ok(false)
        })
        .map_err(|e| anyhow!("bind __annotate: {e}"))?;
        globals
            .set("__annotate", ann_fn)
            .map_err(|e| anyhow!("set __annotate: {e}"))?;

        let foc_cb = camera_focus.clone();
        let foc_fn = Function::new(ctx.clone(), move |raw: String| -> rquickjs::Result<bool> {
            if let Ok(v) = serde_json::from_str::<Value>(&raw) {
                *foc_cb.lock().unwrap() = Some(v);
                return Ok(true);
            }
            Ok(false)
        })
        .map_err(|e| anyhow!("bind __focus: {e}"))?;
        globals
            .set("__focus", foc_fn)
            .map_err(|e| anyhow!("set __focus: {e}"))?;

        let ord_cb = queued_orders.clone();
        let ord_fn = Function::new(ctx.clone(), move |raw: String| -> rquickjs::Result<String> {
            if !allow_orders && !dry_run {
                return Ok("ORDERS_DISABLED_IN_READ_MODE".into());
            }
            match serde_json::from_str::<Value>(&raw) {
                Ok(v) if v.is_object() => {
                    ord_cb.lock().unwrap().push(v);
                    Ok(String::new())
                }
                _ => Ok("order must be a JSON object".into()),
            }
        })
        .map_err(|e| anyhow!("bind __order: {e}"))?;
        globals
            .set("__order", ord_fn)
            .map_err(|e| anyhow!("set __order: {e}"))?;

        let bootstrap = r#"
const console = {
  log: (...args) => __log(args.map(a => typeof a === 'string' ? a : JSON.stringify(a)).join(' ')),
  warn: (...args) => __log('[warn] ' + args.map(a => typeof a === 'string' ? a : JSON.stringify(a)).join(' ')),
  error: (...args) => __log('[error] ' + args.map(a => typeof a === 'string' ? a : JSON.stringify(a)).join(' ')),
};

function _call(method, params) {
  const raw = __rpc(method, JSON.stringify(params || {}));
  const parsed = JSON.parse(raw);
  if (parsed && typeof parsed === 'object' && parsed.__rpc_error) {
    throw new Error(method + ': ' + parsed.__rpc_error);
  }
  return parsed;
}

function _toTsv(rows, cols) {
  if (!rows || !rows.length) return '';
  const head = cols.join('\t');
  const body = rows.map(r => cols.map(c => r[c] === undefined || r[c] === null ? '' : String(r[c])).join('\t'));
  return [head, ...body].join('\n');
}

function _unpackTile(p, z) {
  const f = p[6] || 0;
  return {
    x: p[0],
    y: p[1],
    z: z || 0,
    terrain: p[2],
    move_cost: p[3],
    road: p[4],
    effective_move_cost: p[5],
    passable: !!(f & 1),
    interactable: !!(f & 2),
    is_footprint: !!(f & 4),
    is_water: !!(f & 8),
    is_rock: !!(f & 16),
    is_coast_embark: !!(f & 32),
    visited: !!(f & 64),
    weekly_available: !!(f & 128),
    guarded: !!(f & 256),
    blocked_visitable: !!(f & 512),
    owner: p[7],
    object_id: p[8] >= 0 ? p[8] : null,
    object_kind: p[9] || null,
    object_name: p[10] || null,
    guard: p[11] || null,
  };
}

function _wrapRegion(raw) {
  if (!raw || typeof raw !== 'object') return raw;
  const packed = Array.isArray(raw._tiles) ? raw._tiles : [];
  const z = raw.z || 0;
  let unpacked = null;
  let index = null;
  function ensure() {
    if (unpacked !== null) return;
    unpacked = new Array(packed.length);
    index = Object.create(null);
    for (let i = 0; i < packed.length; i++) {
      const t = _unpackTile(packed[i], z);
      unpacked[i] = t;
      index[t.x + ',' + t.y] = t;
    }
  }
  return {
    state_version: raw.state_version,
    mode: raw.mode,
    z,
    map_size: raw.map_size,
    center: raw.center,
    radius: raw.radius,
    bounds: raw.bounds,
    x_coords: raw.x_coords || [],
    legend: raw.legend || '',
    grid: raw.grid || [],
    topology: raw.topology || {},
    summary: raw.summary || {},
    notables: raw.notables || [],
    ascii: raw.ascii || '',
    at: (x, y, qz) => {
      if (qz !== undefined && qz !== null && qz !== z) return null;
      ensure();
      return index[x + ',' + y] || null;
    },
    tiles: () => { ensure(); return unpacked.slice(); },
    // Serialize compactly without duplicating grid + notables + topology + _tiles + ascii
    toJSON: () => ({
      state_version: raw.state_version,
      mode: raw.mode,
      z,
      center: raw.center,
      radius: raw.radius,
      bounds: raw.bounds,
      ascii: raw.ascii || '',
    }),
  };
}

const h3 = {
  status: () => _call('session.status', {}),
  brief: (opts) => _call('game.turn_brief', opts || {}),
  tile: (x, y, z, heroId) => {
    const p = { x, y, z: z || 0 };
    if (heroId !== undefined && heroId !== null) p.hero_id = heroId;
    return _call('game.tile', p);
  },
  plotHelp: (x, y, z, heroId) => h3.tile(x, y, z, heroId),
  resources: () => _call('game.empire', { scope: 'resources' }),
  towns: (opts) => {
    const o = Object.assign({ scope: 'towns', detail: 'summary' }, opts || {});
    if (opts && opts.full) o.detail = 'full';
    return _call('game.empire', o).towns || [];
  },
  town: (townId) => _call('game.town', { town_id: townId }),
  heroes: (opts) => {
    const o = Object.assign({ scope: 'heroes', detail: 'summary' }, opts || {});
    if (opts && opts.full) o.detail = 'full';
    return _call('game.empire', o).heroes || [];
  },
  hero: (heroId) => _call('game.hero', { hero_id: heroId }),
  mines: () => _call('game.empire', { scope: 'mines' }).mines || [],
  quests: () => _call('game.empire', { scope: 'quests' }).quests || [],
  thievesGuild: () => _call('game.empire', { scope: 'thieves_guild' }),
  dialog: () => _call('game.dialog', {}),
  tsv: (scope, opts) => {
    if (scope === 'towns') {
      return _toTsv(h3.towns(opts), ['id', 'name', 'faction', 'built_today', 'hall', 'fort', 'mage_guild', 'daily_gold', 'recruitable_total']);
    }
    if (scope === 'heroes') {
      return _toTsv(h3.heroes(opts), ['id', 'name', 'level', 'x', 'y', 'z', 'mp', 'max_mp', 'mana', 'max_mana', 'army_summary']);
    }
    if (scope === 'mines') {
      return _toTsv(h3.mines(), ['id', 'resource', 'daily', 'x', 'y', 'z']);
    }
    if (scope === 'battle_stacks') {
      const b = h3.battle.state();
      return _toTsv(b.stacks || [], ['id', 'side', 'creature', 'count', 'hp_left', 'hex', 'speed', 'shots', 'can_retaliate']);
    }
    return '';
  },
  map: {
    region: (x, y, z, radius) => {
      const p = { mode: 'region', radius: radius || 6 };
      if (x !== undefined && x !== null) p.x = x;
      if (y !== undefined && y !== null) p.y = y;
      if (z !== undefined && z !== null) p.z = z;
      return _wrapRegion(_call('game.map', p));
    },
    reachable: (heroId, maxDays) => _call('game.map', { mode: 'reachable', hero_id: heroId, max_days: maxDays || 2 }).reachable || [],
    path: (heroId, x, y, z) => _call('game.simulate', { kind: 'path', hero_id: heroId, x, y, z: z || 0 }),
    objects: (opts) => _call('game.map', Object.assign({ mode: 'objects' }, opts || {})).objects || [],
    threats: () => _call('game.map', { mode: 'threats' }).threats || [],
    mines: () => _call('game.map', { mode: 'mines' }).objects || [],
    dwellings: () => _call('game.map', { mode: 'dwellings' }).objects || [],
  },
  battle: {
    state: (includeAscii) => _call('game.battle', { mode: 'state', include_ascii: !!includeAscii }),
    ascii: () => _call('game.battle', { mode: 'ascii' }).ascii || '',
    reachable: (stackId) => {
      const p = { mode: 'reachable' };
      if (stackId !== undefined && stackId !== null) p.stack_id = stackId;
      return _call('game.battle', p).hexes || [];
    },
    estimateDamage: (attackerId, defenderId, opts) => _call('game.simulate', Object.assign({
      kind: 'battle_damage',
      attacker_id: attackerId,
      defender_id: defenderId,
    }, opts || {})),
    estimateSpell: (spell, target) => {
      const p = { kind: 'battle_spell', spell };
      if (typeof target === 'object' && target !== null) Object.assign(p, target);
      else if (typeof target === 'number') p.target_hex = target;
      return _call('game.simulate', p);
    },
  },
  pedia: (query, category) => {
    const p = { kind: 'pedia', query: query || '' };
    if (category) p.category = category;
    return _call('game.simulate', p).results || [];
  },
  annotate: (opts) => { __annotate(JSON.stringify(opts || {})); },
  focusCamera: (x, y, z) => { __focus(JSON.stringify({ x, y, z: z || 0 })); },
  focusEntity: (entityKind, entityId) => { __focus(JSON.stringify({ entity_kind: entityKind, entity_id: entityId })); },
  order: (o) => {
    const err = __order(JSON.stringify(o));
    if (err) throw new Error(err);
  },
};
"#;
        ctx.eval::<(), _>(bootstrap)
            .map_err(|e| format_js_error(&ctx, e))?;

        let trimmed = code.trim();
        let looks_like_stmt = trimmed.contains('\n')
            || trimmed.contains(';')
            || trimmed.starts_with("return ")
            || trimmed.starts_with("const ")
            || trimmed.starts_with("let ")
            || trimmed.starts_with("var ")
            || trimmed.starts_with("for ")
            || trimmed.starts_with("for(")
            || trimmed.starts_with("while ")
            || trimmed.starts_with("while(")
            || trimmed.starts_with("if ")
            || trimmed.starts_with("if(")
            || trimmed.starts_with("try ")
            || trimmed.starts_with("throw ")
            || trimmed.starts_with("function ");

        let wrapped = if !looks_like_stmt {
            format!("JSON.stringify((function() {{ return ({trimmed}); }})())")
        } else {
            format!("JSON.stringify((function() {{\n{code}\n}})())")
        };

        let out_val: rquickjs::Value = ctx
            .eval(wrapped.as_bytes())
            .map_err(|e| format_js_error(&ctx, e))?;

        if out_val.is_undefined() || out_val.is_null() {
            Ok("null".to_string())
        } else if let Some(s) = out_val.as_string() {
            Ok(s.to_string().unwrap_or_else(|_| "null".into()))
        } else {
            Ok("null".to_string())
        }
    });

    let raw_json = result_json?;
    let value: Value = serde_json::from_str(&raw_json).unwrap_or(Value::Null);

    let out_logs = logs.lock().unwrap().clone();
    let out_annotations = annotations.lock().unwrap().clone();
    let out_focus = camera_focus.lock().unwrap().clone();
    let out_orders = queued_orders.lock().unwrap().clone();

    Ok(EvalOutcome {
        value,
        logs: out_logs,
        annotations: out_annotations,
        camera_focus: out_focus,
        queued_orders: out_orders,
    })
}

fn format_js_error(ctx: &rquickjs::Ctx<'_>, err: rquickjs::Error) -> anyhow::Error {
    if matches!(err, rquickjs::Error::Exception) {
        let exc = ctx.catch();
        if let Some(obj) = exc.as_object() {
            let name = obj
                .get::<_, String>("name")
                .unwrap_or_else(|_| "Error".into());
            let msg = obj
                .get::<_, String>("message")
                .unwrap_or_else(|_| "JS exception".into());
            return anyhow!("JS {name}: {msg}");
        }
        return anyhow!("JS exception: {exc:?}");
    }
    anyhow!("JS error: {err}")
}
