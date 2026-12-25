use serde_json::{json, Value};

/// Renders a HoMM3 map region response into a compact, zero-drift hybrid text block:
/// - Cropped to the revealed bounding box (no outer shroud waste)
/// - 1:1 aligned X-axis ruler directly above space-separated grid columns (prevents BPE merging)
/// - Dynamic legend containing only glyphs present in the cropped grid
/// - Fair-play revealed-only topology summary (connected land zones, water bodies, chokepoints)
/// - 1-line terrain/obstacle/visited summary
/// - High-signal actionable Notables only
pub fn format_map_text(val: &Value) -> String {
    let mode = val.get("mode").and_then(|v| v.as_str()).unwrap_or("");
    if mode != "region" {
        return serde_json::to_string(val).unwrap_or_default();
    }

    let mut s = String::new();
    let z = val.get("z").and_then(|v| v.as_i64()).unwrap_or(0);
    let cx = val.pointer("/center/x").and_then(|v| v.as_i64()).unwrap_or(0);
    let cy = val.pointer("/center/y").and_then(|v| v.as_i64()).unwrap_or(0);
    let rad = val.get("radius").and_then(|v| v.as_i64()).unwrap_or(6);
    let sv = val
        .get("state_version")
        .and_then(|v| v.as_str())
        .unwrap_or("");
    let x0 = val.pointer("/bounds/x_min").and_then(|v| v.as_i64()).unwrap_or(cx);
    let x1 = val.pointer("/bounds/x_max").and_then(|v| v.as_i64()).unwrap_or(cx);
    let y0 = val.pointer("/bounds/y_min").and_then(|v| v.as_i64()).unwrap_or(cy);
    let y1 = val.pointer("/bounds/y_max").and_then(|v| v.as_i64()).unwrap_or(cy);

    let layer_tag = if z == 0 { "surface" } else { "underground" };
    s.push_str(&format!(
        "Map region z={z}({layer_tag}) center=({cx},{cy}) r={rad} bounds=({x0}..{x1},{y0}..{y1}) [{sv}]\n"
    ));

    if let Some(leg) = val.get("legend").and_then(|v| v.as_str()) {
        if !leg.is_empty() {
            s.push_str(&format!("Legend: {leg}\n"));
        }
    }

    // Parse grid rows to compute exact y-label padding width for 1:1 column alignment
    let mut parsed_rows: Vec<(String, String)> = Vec::new();
    let mut y_width: usize = 2;
    if let Some(rows) = val.get("grid").and_then(|v| v.as_array()) {
        for r in rows {
            if let Some(line) = r.as_str() {
                if let Some((y_part, cells)) = line.split_once(": ") {
                    let yt = y_part.trim().to_string();
                    y_width = y_width.max(yt.len());
                    parsed_rows.push((yt, cells.to_string()));
                } else {
                    parsed_rows.push((String::new(), line.to_string()));
                }
            }
        }
    }

    let x_coords: Vec<i64> = val
        .get("x_coords")
        .and_then(|v| v.as_array())
        .map(|arr| arr.iter().filter_map(|v| v.as_i64()).collect())
        .filter(|v: &Vec<i64>| !v.is_empty())
        .unwrap_or_else(|| if parsed_rows.is_empty() { Vec::new() } else { (x0..=x1).collect() });

    if !x_coords.is_empty() {
        let digits: Vec<String> = x_coords
            .iter()
            .map(|x| format!("{}", x.rem_euclid(10)))
            .collect();
        let xf = x_coords.first().copied().unwrap_or(0);
        let xl = x_coords.last().copied().unwrap_or(0);
        let prefix = format!("{:>width$}: ", "X", width = y_width);
        s.push_str(&format!("{prefix}{} ({xf}..{xl})\n", digits.join(" ")));
    }

    for (yt, cells) in &parsed_rows {
        let spaced: Vec<String> = cells.chars().map(|c| c.to_string()).collect();
        if yt.is_empty() {
            s.push_str(&spaced.join(" "));
        } else {
            s.push_str(&format!("{yt:>width$}: {}", spaced.join(" "), width = y_width));
        }
        s.push('\n');
    }

    // Deterministic fair-play topology summary (2-3 compact lines max)
    if let Some(topo) = val.get("topology").and_then(|v| v.as_object()) {
        let mut tparts = Vec::new();
        if let Some(zones) = topo.get("land_zones").and_then(|v| v.as_array()) {
            for znode in zones {
                let id = znode.get("id").and_then(|v| v.as_i64()).unwrap_or(1);
                let tiles = znode.get("tiles").and_then(|v| v.as_i64()).unwrap_or(0);
                let bx0 = znode.pointer("/bbox/0").and_then(|v| v.as_i64()).unwrap_or(0);
                let by0 = znode.pointer("/bbox/1").and_then(|v| v.as_i64()).unwrap_or(0);
                let bx1 = znode.pointer("/bbox/2").and_then(|v| v.as_i64()).unwrap_or(0);
                let by1 = znode.pointer("/bbox/3").and_then(|v| v.as_i64()).unwrap_or(0);
                let shroud = znode
                    .get("touches_shroud")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let coast = znode
                    .get("coast_tiles")
                    .and_then(|v| v.as_i64())
                    .unwrap_or(0);
                let mut tags = Vec::new();
                if shroud {
                    tags.push("touches_shroud".to_string());
                }
                if coast > 0 {
                    tags.push(format!("{coast} coast"));
                }
                let tag_s = if tags.is_empty() {
                    String::new()
                } else {
                    format!(", {}", tags.join(", "))
                };
                tparts.push(format!("Land#{id} {tiles}t ({bx0}..{bx1},{by0}..{by1}{tag_s})"));
            }
        }
        if let Some(waters) = topo.get("water_bodies").and_then(|v| v.as_array()) {
            for wnode in waters {
                let id = wnode.get("id").and_then(|v| v.as_i64()).unwrap_or(1);
                let tiles = wnode.get("tiles").and_then(|v| v.as_i64()).unwrap_or(0);
                let bx0 = wnode.pointer("/bbox/0").and_then(|v| v.as_i64()).unwrap_or(0);
                let by0 = wnode.pointer("/bbox/1").and_then(|v| v.as_i64()).unwrap_or(0);
                let bx1 = wnode.pointer("/bbox/2").and_then(|v| v.as_i64()).unwrap_or(0);
                let by1 = wnode.pointer("/bbox/3").and_then(|v| v.as_i64()).unwrap_or(0);
                let shroud = wnode
                    .get("touches_shroud")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let ship = wnode
                    .get("has_shipyard")
                    .and_then(|v| v.as_bool())
                    .unwrap_or(false);
                let mut tags = Vec::new();
                if shroud {
                    tags.push("touches_shroud");
                }
                if ship {
                    tags.push("shipyard");
                }
                let tag_s = if tags.is_empty() {
                    String::new()
                } else {
                    format!(", {}", tags.join(", "))
                };
                tparts.push(format!("Water#{id} {tiles}t ({bx0}..{bx1},{by0}..{by1}{tag_s})"));
            }
        }
        if !tparts.is_empty() {
            s.push_str(&format!("Topology: {}\n", tparts.join("; ")));
        }
        if let Some(chokes) = topo.get("chokepoints").and_then(|v| v.as_array()) {
            if !chokes.is_empty() {
                let cstrs: Vec<String> = chokes
                    .iter()
                    .filter_map(|c| {
                        let x = c.get("x")?.as_i64()?;
                        let y = c.get("y")?.as_i64()?;
                        let r = c.get("reason").and_then(|v| v.as_str()).unwrap_or("choke");
                        Some(format!("({x},{y}) {r}"))
                    })
                    .collect();
                if !cstrs.is_empty() {
                    s.push_str(&format!("Chokepoints: {}\n", cstrs.join("; ")));
                }
            }
        }
    }

    // Compact 1-line terrain/obstacle/visited cover summary
    if let Some(sum) = val.get("summary").and_then(|v| v.as_object()) {
        let mut sparts = Vec::new();
        for (k, v) in sum {
            if let Some(n) = v.as_i64().filter(|&n| n > 0) {
                sparts.push(format!("{k}={n}"));
            }
        }
        if !sparts.is_empty() {
            s.push_str(&format!("Summary: {}\n", sparts.join(" ")));
        }
    }

    // High-signal actionable Notables only
    if let Some(notables) = val.get("notables").and_then(|v| v.as_array()) {
        if !notables.is_empty() {
            s.push_str("Notables:\n");
            for n in notables {
                let x = n.get("x").and_then(|v| v.as_i64()).unwrap_or(0);
                let y = n.get("y").and_then(|v| v.as_i64()).unwrap_or(0);
                let nz = n.get("z").and_then(|v| v.as_i64()).unwrap_or(z);
                let g = n.get("glyph").and_then(|v| v.as_str()).unwrap_or("O");
                let name = n.get("name").and_then(|v| v.as_str()).unwrap_or("Object");
                let id = n.get("id").and_then(|v| v.as_i64()).unwrap_or(-1);
                let mut tags = Vec::new();
                if let Some(ow) = n
                    .get("owner")
                    .and_then(|v| v.as_str())
                    .filter(|o| !o.is_empty() && *o != "none")
                {
                    tags.push(ow.to_string());
                }
                if let Some(res) = n.get("resource").and_then(|v| v.as_str()) {
                    tags.push(res.to_string());
                }
                if let Some(bt) = n.get("built_today").and_then(|v| v.as_bool()) {
                    tags.push(if bt { "built".into() } else { "unbuilt".into() });
                }
                if let Some(lvl) = n.get("level").and_then(|v| v.as_i64()) {
                    let mp = n.get("mp").and_then(|v| v.as_i64()).unwrap_or(0);
                    let mmp = n.get("max_mp").and_then(|v| v.as_i64()).unwrap_or(0);
                    tags.push(format!("lvl{lvl} MP {mp}/{mmp}"));
                }
                if n.get("weekly_available").and_then(|v| v.as_bool()) == Some(true) {
                    tags.push("weekly".into());
                } else if n.get("visited").and_then(|v| v.as_bool()) == Some(true) {
                    tags.push("visited".into());
                }
                if let Some(gd) = n.get("guard").and_then(|v| v.as_str()).filter(|s| !s.is_empty()) {
                    tags.push(format!("guard:{gd}"));
                }
                let tag_s = if tags.is_empty() {
                    String::new()
                } else {
                    format!(" [{}]", tags.join(", "))
                };
                s.push_str(&format!("- ({x},{y},{nz}) {g} {name} #{id}{tag_s}\n"));
            }
        }
    }

    s
}

/// Returns a deduplicated compact region object containing ONLY `{state_version, mode, z, center, radius, bounds, ascii}`.
pub fn compact_region_value(raw: &Value) -> Value {
    let ascii = raw
        .get("ascii")
        .and_then(|v| v.as_str())
        .map(String::from)
        .unwrap_or_else(|| format_map_text(raw));
    json!({
        "state_version": raw.get("state_version").cloned().unwrap_or(Value::Null),
        "mode": raw.get("mode").cloned().unwrap_or_else(|| json!("region")),
        "z": raw.get("z").cloned().unwrap_or_else(|| json!(0)),
        "center": raw.get("center").cloned().unwrap_or(Value::Null),
        "radius": raw.get("radius").cloned().unwrap_or_else(|| json!(6)),
        "bounds": raw.get("bounds").cloned().unwrap_or(Value::Null),
        "ascii": ascii,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn x_ruler_aligns_1_to_1_across_1_2_and_3_digit_y_coords() {
        for (y_min, y_max, x_min, x_max) in [(4, 6, 8, 13), (27, 29, 8, 13), (99, 101, 98, 103)] {
            let x_coords: Vec<i64> = (x_min..=x_max).collect();
            let row_str: String = std::iter::repeat('g').take(x_coords.len()).collect();
            let grid: Vec<String> = (y_min..=y_max).map(|y| format!("{y}: {row_str}")).collect();
            let raw = json!({
                "mode": "region",
                "state_version": "p0.d5.v2",
                "z": 0,
                "center": { "x": x_min + 2, "y": y_min + 1, "z": 0 },
                "radius": 2,
                "bounds": { "x_min": x_min, "x_max": x_max, "y_min": y_min, "y_max": y_max },
                "x_coords": x_coords,
                "legend": "g=grass(100)",
                "grid": grid,
                "topology": {
                    "land_zones": [{ "id": 1, "tiles": 18, "bbox": [x_min, y_min, x_max, y_max], "touches_shroud": true }],
                    "water_bodies": [],
                    "chokepoints": []
                },
                "summary": { "grass": 18 },
                "notables": []
            });
            let txt = format_map_text(&raw);
            let lines: Vec<&str> = txt.lines().collect();
            let x_line = lines.iter().find(|l| l.trim_start().starts_with("X:")).unwrap();
            let y_line = lines
                .iter()
                .find(|l| l.trim_start().starts_with(&format!("{y_min}:")))
                .unwrap();

            // Colon positions MUST match identically
            assert_eq!(x_line.find(':'), y_line.find(':'), "colon misalignment:\n{x_line}\n{y_line}");
            let col0 = x_line.find(':').unwrap() + 2;
            for (i, x) in x_coords.iter().enumerate() {
                let col = col0 + i * 2;
                let expected_digit = char::from_digit((x.rem_euclid(10)) as u32, 10).unwrap();
                assert_eq!(x_line.as_bytes()[col] as char, expected_digit);
                assert_eq!(y_line.as_bytes()[col] as char, 'g');
            }

            let compact = compact_region_value(&raw);
            assert!(compact.get("grid").is_none());
            assert!(compact.get("_tiles").is_none());
            assert!(compact.get("notables").is_none());
            assert!(compact.get("ascii").and_then(|v| v.as_str()).unwrap().contains("Legend: g=grass(100)"));
        }
    }
}
