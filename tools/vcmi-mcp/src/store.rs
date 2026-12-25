use anyhow::Result;
use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::collections::BTreeMap;
use std::fs;
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct DayReminder {
    pub day: i64,
    pub note: String,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct DaySnapshot {
    pub day: i64,
    pub gold: i64,
    pub towns: i64,
    pub heroes: i64,
}

#[derive(Debug, Clone, Default, Serialize, Deserialize)]
pub struct GamePlan {
    #[serde(default)]
    pub strategy_summary: String,
    #[serde(default)]
    pub goals: Vec<String>,
    #[serde(default)]
    pub reminders: Vec<DayReminder>,
    #[serde(default)]
    pub notes: Vec<String>,
    #[serde(default)]
    pub history: BTreeMap<i64, DaySnapshot>,
}

#[derive(Clone)]
pub struct LocalStore {
    root: PathBuf,
}

impl LocalStore {
    pub fn new(root: PathBuf) -> Self {
        Self { root }
    }

    pub fn game_key(faction: &str, color: &str, lead_hero: &str) -> String {
        let raw = format!("{faction}_{color}_{lead_hero}");
        raw.chars()
            .map(|c| {
                if c.is_ascii_alphanumeric() {
                    c.to_ascii_lowercase()
                } else {
                    '_'
                }
            })
            .collect()
    }

    fn game_path(&self, key: &str) -> PathBuf {
        self.root.join("games").join(format!("{key}.json"))
    }

    pub fn load_game(&self, key: &str) -> GamePlan {
        let p = self.game_path(key);
        fs::read_to_string(p)
            .ok()
            .and_then(|s| serde_json::from_str(&s).ok())
            .unwrap_or_default()
    }

    pub fn save_game(&self, key: &str, plan: &GamePlan) -> Result<()> {
        let p = self.game_path(key);
        if let Some(parent) = p.parent() {
            fs::create_dir_all(parent)?;
        }
        let data = serde_json::to_string_pretty(plan)?;
        write_atomic(&p, data.as_bytes())
    }

    pub fn record_snapshot(&self, key: &str, brief: &Value) -> Option<Value> {
        let day = brief.get("turn").and_then(|v| v.as_i64())?;
        let gold = brief.pointer("/economy/gold").and_then(|v| v.as_i64()).unwrap_or(0);
        let towns = brief.pointer("/player/towns").and_then(|v| v.as_i64()).unwrap_or(0);
        let heroes = brief.pointer("/player/heroes").and_then(|v| v.as_i64()).unwrap_or(0);

        let mut plan = self.load_game(key);
        let prev = plan
            .history
            .range(..day)
            .next_back()
            .map(|(_, s)| s.clone());
        let cur = DaySnapshot {
            day,
            gold,
            towns,
            heroes,
        };
        plan.history.insert(day, cur.clone());
        let _ = self.save_game(key, &plan);

        prev.map(|p| {
            json!({
                "since_day": p.day,
                "gold_delta": cur.gold - p.gold,
                "towns_delta": cur.towns - p.towns,
                "heroes_delta": cur.heroes - p.heroes,
            })
        })
    }

    pub fn due_reminders(&self, key: &str, day: i64) -> Vec<DayReminder> {
        let plan = self.load_game(key);
        plan.reminders
            .into_iter()
            .filter(|r| r.day <= day)
            .collect()
    }
}

pub fn write_atomic(path: &Path, bytes: &[u8]) -> Result<()> {
    let tmp = path.with_extension("tmp");
    fs::write(&tmp, bytes)?;
    fs::rename(tmp, path)?;
    Ok(())
}
