// Settings and controls of an installed game. The files belong to the engine
// and are shared with the in-game menu, so edits touch one line at a time and
// leave comments, unknown keys and other sections exactly as they were.
use serde_json::{json, Map, Value};
use std::{fs, path::Path};

pub const BUTTONS: [&str; 24] = [
    "up", "down", "left", "right", "cross", "circle", "square", "triangle", "l1", "r1", "l2", "r2", "l3", "r3", "start", "select",
    "ls_up", "ls_down", "ls_left", "ls_right", "rs_up", "rs_down", "rs_left", "rs_right",
];
pub const HOTKEYS: [&str; 13] = [
    "Fullscreen", "QuickSave", "QuickLoad", "SaveStateMenu", "Rewind", "Turbo", "TurboToggle", "VolumeUp", "VolumeDown", "Scanlines",
    "DisplayPerf", "AnalogMode", "SwapControllerPorts",
];
// what a value looks like in settings.toml
enum Kind { Text(&'static [&'static str]), Bool, Num(f64, f64) }
use Kind::*;
const SETTINGS: &[(&str, &str, Kind)] = &[
    ("video", "fullscreen", Num(0.0, 2.0)),
    ("video", "vsync", Text(&["immediate", "on", "adaptive", "vrr"])),
    ("video", "internal_resolution", Text(&["1x", "2x", "3x", "4x", "5x", "6x", "8x", "10x", "12x", "16x"])),
    ("video", "antialiasing_mode", Text(&["off", "fxaa", "fxaa_hq"])),
    ("video", "texture_filtering", Text(&["nearest", "bilinear", "stable", "xbr"])),
    ("video", "texture_lod", Text(&["off", "mipmap"])),
    ("video", "anisotropic_filtering", Num(1.0, 16.0)),
    ("video", "antialiasing", Bool),
    ("video", "fmv_filter", Text(&["nearest", "bilinear", "sharp", "bicubic"])),
    ("video", "dithering", Text(&["off", "on", "fine"])),
    ("video", "upscaler", Text(&["off", "fsr1"])),
    ("video", "fsr_sharpness", Num(0.0, 100.0)),
    ("video", "bloom", Num(0.0, 2.0)),
    ("video", "geometry_correction", Bool),
    ("video", "perspective_texturing", Bool),
    ("video", "crt_filter", Text(&["raw", "crt", "composite", "trinitron"])),
    ("video", "scanlines", Bool),
    ("video", "scanline_strength", Num(0.0, 1.0)),
    ("video", "rewind", Bool),
    ("video", "rewind_depth", Num(50.0, 200.0)),
    ("video", "rewind_interval", Num(1.0, 15.0)),
    ("video", "fast_boot", Bool),
    ("video", "low_latency_input", Bool),
    ("video", "dynamic_resolution", Bool),
    ("video", "supersample", Num(1.0, 4.0)),
    ("video", "accurate_blending", Bool),
    ("video", "fmv_chroma_smoothing", Bool),
    ("video", "texture_window_batching", Bool),
    ("video", "pgxp_cpu_mode", Bool),
    ("video", "pgxp_culling", Bool),
    ("video", "pgxp_seam", Text(&["off", "fine", "wide"])),
    ("video", "pgxp_depth_buffer", Bool),
    ("video", "pgxp_color_correction", Bool),
    ("video", "pgxp_position_fallback", Bool),
    ("video", "pgxp_preserve_projection", Bool),
    ("audio", "volume", Num(0.0, 100.0)),
    ("audio", "spu_hq", Bool),
    ("audio", "buffer_ms", Num(30.0, 500.0)),
    ("controller", "p1_deadzone", Num(0.0, 32767.0)),
    ("controller", "select_shortcuts", Bool),
];

pub fn read(p: &Path) -> String { fs::read_to_string(p).unwrap_or_default() }

fn section(line: &str) -> Option<&str> { line.trim().strip_prefix('[')?.split(']').next().map(str::trim) }
fn entry(line: &str) -> Option<(&str, &str)> {
    let t = line.trim();
    if t.starts_with(['#', ';', '[']) { return None; }
    t.split_once('=').map(|(k, v)| (k.trim(), v.trim()))
}
fn bare(v: &str) -> String {
    match v.strip_prefix('"') {
        Some(q) => q.split('"').next().unwrap_or("").into(),
        None => v.split('#').next().unwrap_or("").trim().into(),
    }
}

pub fn get(txt: &str, sec: &str, key: &str) -> Option<String> {
    let mut here = false;
    for l in txt.lines() {
        if let Some(s) = section(l) { here = s.eq_ignore_ascii_case(sec); continue; }
        if let (true, Some((k, v))) = (here, entry(l)) { if k.eq_ignore_ascii_case(key) { return Some(bare(v)); } }
    }
    None
}

/// Replaces the line of `key`, or adds one to the section. With `family`, sections
/// called "sec.<anything>" that already hold the key follow along (per-device maps).
pub fn set(txt: &str, sec: &str, key: &str, val: &str, family: bool) -> String {
    let (mut out, mut here, mut kin, mut done, mut last) = (Vec::<String>::new(), false, false, false, None);
    for l in txt.lines() {
        if let Some(s) = section(l) {
            here = s.eq_ignore_ascii_case(sec);
            kin = family && s.to_ascii_lowercase().starts_with(&format!("{}.", sec.to_ascii_lowercase()));
        } else if (here || kin) && entry(l).map_or(false, |(k, _)| k.eq_ignore_ascii_case(key)) {
            if here && done { continue; }
            done |= here;
            let pad = l.split('=').next().unwrap_or(key).trim_end().len();
            let eq = l.find('=').unwrap_or(pad);
            out.push(format!("{}= {val}", &l[..eq])); if here { last = Some(out.len()); }
            continue;
        }
        out.push(l.into());
        if here && !l.trim().is_empty() { last = Some(out.len()); }
    }
    if !done {
        let line = format!("{key} = {val}");
        match last { Some(i) => out.insert(i, line), None => { if !out.is_empty() { out.push(String::new()); } out.push(format!("[{sec}]")); out.push(line); } }
    }
    out.join("\n") + "\n"
}

// ---- frame interpolation lives in mods/state.toml as a [[feature]] block
fn fps_package(title: &str) -> Option<&'static str> {
    match title { "p1" => Some("persona.enhancement.frame-interpolation"), "p2" => Some("persona2.enhancement.frame-interpolation"), _ => None }
}
/// (first line, line after the last) of the feature block, its value table included
fn feature(lines: &[&str], pkg: &str) -> Option<(usize, usize)> {
    let mut i = 0;
    while i < lines.len() {
        if lines[i].trim() == "[[feature]]" {
            let mut e = i + 1;
            while e < lines.len() && !(lines[e].trim().starts_with('[') && !lines[e].trim().starts_with("[feature.")) { e += 1; }
            if lines[i..e].iter().any(|l| entry(l).map_or(false, |(k, v)| k == "package_id" && bare(v) == pkg)) { return Some((i, e)); }
            i = e;
        } else { i += 1; }
    }
    None
}
fn fps_get(txt: &str, pkg: &str) -> (bool, String) {
    let ls: Vec<&str> = txt.lines().collect();
    let (mut on, mut rate) = (true, "120".to_string());
    if let Some((a, b)) = feature(&ls, pkg) {
        for (k, v) in ls[a..b].iter().filter_map(|l| entry(l)) {
            if k == "enabled" { on = v.starts_with("true"); }
            if k == "frame-rate" { rate = bare(v); }
        }
    }
    (on, rate)
}
fn fps_set(txt: &str, pkg: &str, on: bool, rate: &str) -> String {
    let ls: Vec<&str> = txt.lines().collect();
    let mut keep: Vec<&str> = ls.clone();
    if let Some((a, b)) = feature(&ls, pkg) { keep.drain(a..b); }
    let mut s = keep.join("\n").trim_end().to_string();
    if s.is_empty() { s = "format_version = 2".into(); }
    if !txt.lines().any(|l| entry(l).map_or(false, |(k, v)| k == "id" && bare(v) == pkg)) { s += &format!("\n\n[[package]]\nid = \"{pkg}\""); }
    s + &format!("\n\n[[feature]]\npackage_id = \"{pkg}\"\nid = \"frame-interpolation\"\nenabled = {on}\n[feature.values]\nframe-rate = \"{rate}\"\n")
}

pub fn load(dir: &Path, title: &str) -> Value {
    let table = |file: &str, sec: &str, keys: &[&str]| {
        let t = read(&dir.join(file));
        keys.iter().filter_map(|k| get(&t, sec, k).map(|v| (k.to_string(), Value::from(v)))).collect::<Map<_, _>>()
    };
    let s = read(&dir.join("settings.toml"));
    let set: Map<_, _> = SETTINGS.iter().filter_map(|(a, k, _)| get(&s, a, k).map(|v| (format!("{a}.{k}"), Value::from(v)))).collect();
    let fps = fps_package(title).map(|p| { let (on, rate) = fps_get(&read(&dir.join("mods/state.toml")), p); json!({ "on": on, "rate": rate }) });
    json!({ "settings": set, "keys": table("keybinds.ini", "player1", &BUTTONS), "pad": table("input.ini", "mapping", &BUTTONS),
            "hot": table("config.ini", "KeyMap", &HOTKEYS), "fps": fps })
}

fn write(p: &Path, txt: String) -> Result<(), String> {
    if let Some(d) = p.parent() { fs::create_dir_all(d).map_err(|e| e.to_string())?; }
    let t = p.with_extension("philemon-new");
    fs::write(&t, txt).and_then(|_| fs::rename(&t, p)).map_err(|e| e.to_string())
}

pub fn store(dir: &Path, title: &str, group: &str, key: &str, value: &str) -> Result<(), String> {
    let bad = || Err("bad_value".to_string());
    if value.len() > 60 || value.chars().any(|c| c.is_control() || "\"[];#".contains(c) && group != "keys" && group != "hot") { return bad(); }
    let edit = |file: &str, sec: &str, val: &str, family: bool| { let p = dir.join(file); write(&p, set(&read(&p), sec, key, val, family)) };
    match group {
        "keys" if BUTTONS.contains(&key) => edit("keybinds.ini", "player1", value, false),
        "pad" if BUTTONS.contains(&key) => edit("input.ini", "mapping", value, true),
        "hot" if HOTKEYS.contains(&key) => edit("config.ini", "KeyMap", value, false),
        "settings" => {
            let (sec, k, kind) = match SETTINGS.iter().find(|(a, k, _)| format!("{a}.{k}") == key) { Some(x) => x, None => return bad() };
            let v = match kind {
                Text(c) if c.contains(&value) => format!("\"{value}\""),
                Bool if value == "true" || value == "false" => value.into(),
                Num(lo, hi) => match value.parse::<f64>() { Ok(n) if n >= *lo && n <= *hi => value.into(), _ => return bad() },
                _ => return bad(),
            };
            let p = dir.join("settings.toml");
            write(&p, set(&read(&p), sec, k, &v, false))
        }
        "fps" => {
            let pkg = fps_package(title).ok_or("bad_value")?;
            let p = dir.join("mods/state.toml");
            let t = read(&p);
            let (mut on, mut rate) = fps_get(&t, pkg);
            match key {
                "on" => on = value == "true",
                "rate" if ["display", "144", "120", "60"].contains(&value) => rate = value.into(),
                _ => return bad(),
            }
            write(&p, fps_set(&t, pkg, on, &rate))
        }
        _ => bad(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn edits_one_line_and_keeps_the_rest() {
        let t = "# note\n[player1]\nup        = Up\ncross     = X\n\n[player2]\ncross     = X\n";
        assert_eq!(set(t, "player1", "cross", "K, J", false), t.replacen("cross     = X", "cross     = K, J", 1));
        assert_eq!(get(t, "player2", "cross").as_deref(), Some("X"));
    }

    #[test]
    fn adds_missing_keys_and_sections() {
        assert_eq!(set("[video]\na = 1\n\n[audio]\nb = 2\n", "video", "c", "3", false), "[video]\na = 1\nc = 3\n\n[audio]\nb = 2\n");
        assert_eq!(set("", "audio", "volume", "50", false), "[audio]\nvolume = 50\n");
    }

    #[test]
    fn device_sections_follow_the_main_map() {
        let t = "[mapping]\ncross = a\n[mapping.0300]\ncross = a\nup = dpup\n";
        assert_eq!(set(t, "mapping", "cross", "b", true), "[mapping]\ncross = b\n[mapping.0300]\ncross = b\nup = dpup\n");
    }

    #[test]
    fn frame_rate_round_trip() {
        let p = "persona.enhancement.frame-interpolation";
        let t = "format_version = 2\n\n[[package]]\nid = \"other\"\n\n[[feature]]\npackage_id = \"other\"\nid = \"recording\"\nenabled = false\n";
        assert_eq!(fps_get(t, p), (true, "120".into()));
        let a = fps_set(t, p, false, "60");
        assert_eq!(fps_get(&a, p), (false, "60".into()));
        let b = fps_set(&a, p, true, "display");
        assert_eq!(fps_get(&b, p), (true, "display".into()));
        assert_eq!(b.matches("[[feature]]").count(), 2);
        assert_eq!(b.matches("[[package]]").count(), 2);
        assert!(b.contains("id = \"recording\"\nenabled = false"));
    }

    #[test]
    fn rejects_unknown_or_unsafe_values() {
        let d = std::env::temp_dir().join(format!("philemon-test-{}", std::process::id()));
        assert!(store(&d, "p1", "settings", "video.renderer", "x").is_err());
        assert!(store(&d, "p1", "settings", "video.bloom", "9").is_err());
        assert!(store(&d, "p1", "pad", "cross", "a\nb").is_err());
        assert!(store(&d, "p2b", "fps", "on", "true").is_err());
        assert!(store(&d, "p1", "settings", "video.bloom", "0.5").is_ok());
        assert_eq!(read(&d.join("settings.toml")), "[video]\nbloom = 0.5\n");
        let _ = fs::remove_dir_all(d);
    }
}
