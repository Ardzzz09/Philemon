// Philemon: window + process control. The real work is payload/forge.py, run
// with the Python that travels inside this exe (a tar.zst glued to its tail).
#![windows_subsystem = "windows"]

mod options;

use serde::{Deserialize, Serialize};
use serde_json::{json, Value};
use std::collections::BTreeMap;
use std::fs::{self, File};
use std::io::{BufRead, BufReader, Read, Seek, SeekFrom, Write};
use std::os::windows::process::CommandExt;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::Mutex;
use tauri::{AppHandle, Emitter, Manager, State};

const NO_WINDOW: u32 = 0x0800_0000;
const MAGIC: &[u8; 8] = b"PHILEMON";
const TITLES: [(&str, &str, &str); 3] = [
    ("p1", "Persona", "Persona.exe"),
    ("p2", "Persona 2 Eternal Punishment", "Persona_2_-_Eternal_Punishment.exe"),
    ("p2b", "Persona 2 Bonus Disc", "Persona_2_-_Eternal_Punishment__USA___Bonus_Disc_.exe"),
];

#[derive(Serialize, Deserialize, Clone, Default)]
#[serde(default)]
struct Title { disc: String, dest: String }

#[derive(Serialize, Deserialize, Clone, Default)]
#[serde(default)]
struct Config { root: String, titles: BTreeMap<String, Title> }

#[derive(Default)]
struct App { cfg: Mutex<Config>, child: Mutex<Option<u32>>, busy: Mutex<bool>, cancelled: Mutex<bool> }

type R<T> = Result<T, String>;
fn err<E: std::fmt::Display>(e: E) -> String { e.to_string() }

fn data_dir() -> PathBuf {
    // the C++ build cannot live under a path with accents
    let ok = |k: &str| std::env::var(k).ok().filter(|p| p.is_ascii());
    PathBuf::from(ok("LOCALAPPDATA").or_else(|| ok("ProgramData")).unwrap_or_else(|| "C:\\ProgramData".into())).join("Philemon")
}
fn exe_name(t: &str) -> R<(&'static str, &'static str)> {
    TITLES.iter().find(|x| x.0 == t).map(|x| (x.1, x.2)).ok_or_else(|| "bad_title".into())
}
fn save(c: &Config) -> R<()> {
    fs::create_dir_all(data_dir()).map_err(err)?;
    let p = data_dir().join("config.json");
    let t = data_dir().join("config.json.new");
    fs::write(&t, serde_json::to_vec_pretty(c).map_err(err)?).map_err(err)?;
    fs::rename(t, p).map_err(err)
}
fn load() -> Config {
    let mut c: Config = fs::read(data_dir().join("config.json")).ok().and_then(|b| serde_json::from_slice(&b).ok()).unwrap_or_default();
    if c.root.is_empty() {
        c.root = std::env::var("USERPROFILE").map(|u| format!("{u}\\Games")).unwrap_or_else(|_| "C:\\Games".into());
    }
    for (id, folder, _) in TITLES {
        let root = c.root.clone();
        let t = c.titles.entry(id.into()).or_default();
        if t.dest.is_empty() { t.dest = Path::new(&root).join(folder).to_string_lossy().into(); }
    }
    c
}

fn view(app: &App) -> Value {
    let c = app.cfg.lock().unwrap().clone();
    let mut ts = serde_json::Map::new();
    for (id, _, exe) in TITLES {
        let t = &c.titles[id];
        let s = options::read(&Path::new(&t.dest).join("settings.toml"));
        ts.insert(id.into(), json!({
            "disc": t.disc, "discOk": !t.disc.is_empty() && Path::new(&t.disc).is_file(),
            "dest": t.dest, "ready": Path::new(&t.dest).join(exe).is_file(),
            "res": options::get(&s, "video", "internal_resolution").unwrap_or_else(|| "6x".into()),
            "full": options::get(&s, "video", "fullscreen").map_or(true, |v| v != "0" && v != "false"),
        }));
    }
    json!({ "titles": ts, "busy": *app.busy.lock().unwrap(), "version": env!("CARGO_PKG_VERSION") })
}

#[tauri::command]
fn state(app: State<App>) -> Value { view(&app) }

#[tauri::command]
fn set_title(app: State<App>, title: String, key: String, value: String) -> R<Value> {
    let (_, exe) = exe_name(&title)?;
    {
        let mut c = app.cfg.lock().unwrap();
        let t = c.titles.get_mut(&title).ok_or("bad_title")?;
        let dir = PathBuf::from(&t.dest);
        match key.as_str() {
            "disc" => t.disc = value,
            "dest" => {
                // a folder that already holds the game is taken as is; otherwise make our own inside
                let p = PathBuf::from(&value);
                let own = p.join(exe).is_file() || p.read_dir().map_or(true, |mut d| d.next().is_none());
                t.dest = if own { p } else { p.join(exe_name(&title)?.0) }.to_string_lossy().into();
            }
            "res" | "full" => {
                let p = dir.join("settings.toml");
                let s = options::read(&p);
                let n = if key == "res" {
                    if !["1x", "2x", "4x", "6x", "8x", "10x"].contains(&value.as_str()) { return Err("bad_value".into()); }
                    options::set(&s, "video", "internal_resolution", &format!("\"{value}\""), false)
                } else { options::set(&s, "video", "fullscreen", if value == "1" { "1" } else { "0" }, false) };
                fs::create_dir_all(&dir).map_err(err)?;
                fs::write(p, n).map_err(err)?;
            }
            _ => return Err("bad_key".into()),
        }
        save(&c)?;
    }
    Ok(view(&app))
}

// ---- payload glued to the exe: [exe][tar.zst][u64 length][u64 id][MAGIC]
fn payload_dir(app: &AppHandle) -> R<PathBuf> {
    if let Some(d) = std::env::var_os("PHILEMON_PAYLOAD") { return Ok(d.into()); }
    let mut f = File::open(std::env::current_exe().map_err(err)?).map_err(err)?;
    let end = f.seek(SeekFrom::End(0)).map_err(err)?;
    let mut tail = [0u8; 24];
    f.seek(SeekFrom::Start(end.saturating_sub(24))).map_err(err)?;
    f.read_exact(&mut tail).map_err(err)?;
    if &tail[16..] != MAGIC { return Err("no_payload".into()); }
    let len = u64::from_le_bytes(tail[..8].try_into().unwrap());
    let id = u64::from_le_bytes(tail[8..16].try_into().unwrap());
    let dir = data_dir().join(format!("engine-{id:016x}"));
    if dir.join("ready").is_file() { return Ok(dir); }
    let _ = app.emit("forge", json!({"ev": "step", "step": "unpack", "pct": 0}));
    // older engines, or one that was cut short
    if let Ok(rd) = data_dir().read_dir() {
        for e in rd.flatten() { if e.file_name().to_string_lossy().starts_with("engine-") { let _ = fs::remove_dir_all(e.path()); } }
    }
    fs::create_dir_all(&dir).map_err(err)?;
    f.seek(SeekFrom::Start(end - 24 - len)).map_err(err)?;
    let z = zstd::stream::read::Decoder::new(f.take(len)).map_err(err)?;
    let mut ar = tar::Archive::new(z);
    for (n, e) in ar.entries().map_err(err)?.enumerate() {
        let mut e = e.map_err(err)?;
        if !e.unpack_in(&dir).map_err(err)? { return Err("bad_payload".into()); }
        if n % 400 == 0 && *app.state::<App>().cancelled.lock().unwrap() { return Err("cancelled".into()); }
    }
    File::create(dir.join("ready")).map_err(err)?;
    Ok(dir)
}

fn forge(dir: &Path) -> Command {
    let mut c = Command::new(dir.join("toolchain\\python\\python.exe"));
    c.arg("-I").arg("-B").arg(dir.join("forge.py")).creation_flags(NO_WINDOW).stdin(Stdio::null());
    c
}

// Quick look at a disc without unpacking anything: same rules as forge.py identify.
#[tauri::command]
fn identify(path: String) -> R<Value> {
    let mut p = PathBuf::from(&path);
    let ext = p.extension().map(|e| e.to_string_lossy().to_lowercase()).unwrap_or_default();
    if ext == "chd" { return Ok(json!({"title": null, "path": path})); }
    if ext == "bin" {
        // the build wants the .cue when there is one next to it
        let cue = p.with_extension("cue");
        if cue.is_file() { p = cue; }
    }
    let shown = p.clone();
    if p.extension().map_or(false, |e| e.eq_ignore_ascii_case("cue")) {
        let t = String::from_utf8_lossy(&fs::read(&p).map_err(|_| "no_file")?).into_owned();
        let l = t.lines().find(|l| l.trim().to_uppercase().starts_with("FILE")).ok_or("cue_empty")?;
        let n = match l.split('"').nth(1) { Some(s) => s.to_string(), None => l.split_whitespace().nth(1).unwrap_or("").to_string() };
        p = p.parent().unwrap_or(Path::new(".")).join(&n);
        if !p.is_file() { return Err(format!("cue_missing_bin|{n}")); }
    }
    let mut f = File::open(&p).map_err(|_| "no_file")?;
    let mut h = [0u8; 12];
    f.read_exact(&mut h).map_err(|_| "not_ps1")?;
    let raw = h[0] == 0 && h[11] == 0 && h[1..11].iter().all(|b| *b == 0xFF);
    let (ss, off) = if raw { (2352u64, 24u64) } else { (2048, 0) };
    let mut sec = |n: u64| -> R<[u8; 2048]> {
        let mut b = [0u8; 2048];
        f.seek(SeekFrom::Start(n * ss + off)).map_err(err)?;
        f.read_exact(&mut b).map_err(|_| "not_ps1")?; Ok(b)
    };
    let pvd = sec(16)?;
    if &pvd[1..6] != b"CD001" { return Err("not_ps1".into()); }
    let lba = u32::from_le_bytes(pvd[158..162].try_into().unwrap()) as u64;
    let dir = sec(lba)?;
    let has = |s: &str| dir.windows(s.len()).any(|w| w == s.as_bytes());
    for (id, serial) in [("p1", "SLUS_003.39"), ("p2", "SLUS_011.58"), ("p2b", "SLUS_013.39")] {
        if has(serial) {
            if !raw { return Err("need_raw".into()); }
            return Ok(json!({"title": id, "path": shown.to_string_lossy()}));
        }
    }
    Err("other_game".into())
}

#[tauri::command]
fn build(app: AppHandle, st: State<App>, title: String) -> R<()> {
    exe_name(&title)?;
    {
        let mut b = st.busy.lock().unwrap();
        if *b { return Err("busy".into()); }
        *b = true;
    }
    *st.cancelled.lock().unwrap() = false;
    let t = st.cfg.lock().unwrap().titles[&title].clone();
    std::thread::spawn(move || {
        let r = run_build(&app, &title, &t);
        let s = app.state::<App>();
        *s.child.lock().unwrap() = None;
        *s.busy.lock().unwrap() = false;
        let cancelled = *s.cancelled.lock().unwrap();
        let ev = match r {
            _ if cancelled => json!({"ev": "error", "code": "cancelled"}),
            Ok(true) => { let _ = shortcut(&title, &t); json!({"ev": "finished", "title": title}) }
            Ok(false) => return,
            Err(e) => json!({"ev": "error", "code": "internal", "detail": e}),
        };
        let _ = app.emit("forge", ev);
    });
    Ok(())
}

fn run_build(app: &AppHandle, title: &str, t: &Title) -> R<bool> {
    let dir = payload_dir(app)?;
    let mut c = forge(&dir);
    c.args(["build", "--title", title, "--disc", &t.disc, "--dest", &t.dest, "--work"]).arg(data_dir().join("work"));
    c.stdout(Stdio::piped()).stderr(Stdio::piped());
    let mut ch = c.spawn().map_err(err)?;
    let s = app.state::<App>();
    *s.child.lock().unwrap() = Some(ch.id());
    if *s.cancelled.lock().unwrap() { kill_tree(ch.id()); }
    let mut e = ch.stderr.take().unwrap();
    let et = std::thread::spawn(move || { let mut b = Vec::new(); let _ = e.read_to_end(&mut b); String::from_utf8_lossy(&b).into_owned() });
    let (mut ok, mut told) = (false, false);
    for l in BufReader::new(ch.stdout.take().unwrap()).lines().map_while(Result::ok) {
        if let Ok(v) = serde_json::from_str::<Value>(&l) {
            match v["ev"].as_str() {
                Some("done") => ok = true,
                Some("error") => { told = true; if !*s.cancelled.lock().unwrap() { let _ = app.emit("forge", v); } }
                _ => { let _ = app.emit("forge", v); }
            }
        }
    }
    let _ = ch.wait();
    let tail = et.join().unwrap_or_default();
    if ok { Ok(true) } else if told { Ok(false) } else { Err(tail.chars().rev().take(600).collect::<String>().chars().rev().collect()) }
}

fn kill_tree(pid: u32) {
    let _ = Command::new("taskkill").args(["/T", "/F", "/PID", &pid.to_string()]).creation_flags(NO_WINDOW).status();
}

#[tauri::command]
fn cancel(st: State<App>) {
    *st.cancelled.lock().unwrap() = true;
    if let Some(p) = *st.child.lock().unwrap() { kill_tree(p); }
}

// ---- every setting of an installed game; the in-game menu edits the same files
#[tauri::command]
fn options(st: State<App>, title: String) -> R<Value> {
    exe_name(&title)?;
    let dir = PathBuf::from(&st.cfg.lock().unwrap().titles[&title].dest);
    Ok(options::load(&dir, &title))
}

#[tauri::command]
fn set_option(st: State<App>, title: String, group: String, key: String, value: String) -> R<Value> {
    let (_, exe) = exe_name(&title)?;
    let dir = PathBuf::from(&st.cfg.lock().unwrap().titles[&title].dest);
    // a running game keeps its own copy of the settings and would write over ours
    if fs::OpenOptions::new().write(true).open(dir.join(exe)).is_err() {
        return Err(if dir.join(exe).is_file() { "game_open" } else { "not_built" }.into());
    }
    options::store(&dir, &title, &group, &key, &value)?;
    Ok(options::load(&dir, &title))
}

#[tauri::command]
fn play(st: State<App>, title: String) -> R<()> {
    let (_, exe) = exe_name(&title)?;
    let t = st.cfg.lock().unwrap().titles[&title].clone();
    if !Path::new(&t.disc).is_file() { return Err("disc_moved".into()); }
    let mut c = Command::new(Path::new(&t.dest).join(exe));
    c.current_dir(&t.dest);
    c.arg("--no-launcher").arg("--disc").arg(&t.disc).spawn().map(|_| ()).map_err(err)
}

#[tauri::command]
fn reveal(st: State<App>, what: String) -> R<()> {
    let p = if what == "log" { data_dir().join("work") } else { PathBuf::from(&st.cfg.lock().unwrap().titles.get(&what).ok_or("bad_title")?.dest) };
    Command::new("explorer").arg(p).spawn().map(|_| ()).map_err(err)
}

// Desktop shortcut straight into the game. Values travel in the environment, never as script text.
fn shortcut(title: &str, t: &Title) -> R<()> {
    let (name, exe) = exe_name(title)?;
    let ico = Path::new(&t.dest).join(format!("{title}.ico"));
    fs::write(&ico, match title { "p1" => &include_bytes!("../icons/p1.ico")[..], "p2" => &include_bytes!("../icons/p2.ico")[..], _ => &include_bytes!("../icons/p2b.ico")[..] }).map_err(err)?;
    let ps = "$d=[Environment]::GetFolderPath('Desktop');$s=New-Object -ComObject WScript.Shell;foreach($f in Get-ChildItem -LiteralPath $d -Filter *.lnk){if($s.CreateShortcut($f.FullName).TargetPath -eq $env:PH_EXE){exit}};$l=$s.CreateShortcut((Join-Path $d ($env:PH_NAME+'.lnk')));$l.TargetPath=$env:PH_EXE;$l.Arguments='--no-launcher --disc \"'+$env:PH_DISC+'\"';$l.WorkingDirectory=$env:PH_DIR;$l.IconLocation=$env:PH_ICO;$l.Save()";
    Command::new("powershell").args(["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-Command", ps])
        .env("PH_EXE", Path::new(&t.dest).join(exe)).env("PH_NAME", name).env("PH_DISC", &t.disc).env("PH_DIR", &t.dest).env("PH_ICO", &ico)
        .creation_flags(NO_WINDOW).status().map(|_| ()).map_err(err)
}

fn main() {
    // Philemon.exe --pack <payload.tar.zst> <out.exe>: glue the payload (release script)
    let a: Vec<String> = std::env::args().collect();
    if a.len() == 4 && a[1] == "--pack" { pack(&a[2], &a[3]).expect("pack"); return; }
    if a.len() == 4 && a[1] == "--squeeze" { squeeze(&a[2], &a[3]).expect("squeeze"); return; }
    tauri::Builder::default()
        .plugin(tauri_plugin_single_instance::init(|app, _, _| { if let Some(w) = app.get_webview_window("main") { let _ = w.unminimize(); let _ = w.set_focus(); } }))
        .plugin(tauri_plugin_dialog::init())
        .manage(App { cfg: Mutex::new(load()), ..Default::default() })
        .invoke_handler(tauri::generate_handler![state, set_title, identify, build, cancel, play, reveal, options, set_option])
        .setup(|app| {
            if let Some(w) = app.get_webview_window("main") {
                // PHILEMON_OFFSCREEN: automated tests run without covering the desktop
                if std::env::var_os("PHILEMON_OFFSCREEN").is_some() { w.set_skip_taskbar(true)?; w.set_position(tauri::PhysicalPosition::new(-9000, 0))?; }
                w.show()?;
            }
            Ok(())
        })
        .on_window_event(|w, e| {
            if let tauri::WindowEvent::Destroyed = e { if let Some(p) = *w.state::<App>().child.lock().unwrap() { kill_tree(p); } }
        })
        .run(tauri::generate_context!())
        .expect("philemon");
}

fn squeeze(tar: &str, out: &str) -> std::io::Result<()> {
    let mut e = zstd::stream::write::Encoder::new(File::create(out)?, 19)?;
    e.multithread(std::thread::available_parallelism().map_or(4, |n| n.get() as u32))?;
    e.long_distance_matching(true)?; e.window_log(27)?;
    std::io::copy(&mut File::open(tar)?, &mut e)?; e.finish()?; Ok(())
}

fn pack(payload: &str, out: &str) -> std::io::Result<()> {
    let p = fs::read(payload)?;
    let mut h = 0xCBF2_9CE4_8422_2325u64;
    for b in &p { h ^= *b as u64; h = h.wrapping_mul(0x100_0000_01B3); }
    fs::copy(std::env::current_exe()?, out)?;
    let mut f = fs::OpenOptions::new().append(true).open(out)?;
    f.write_all(&p)?; f.write_all(&(p.len() as u64).to_le_bytes())?; f.write_all(&h.to_le_bytes())?; f.write_all(MAGIC)
}
