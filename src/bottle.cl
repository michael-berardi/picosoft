// Bottles: a folder with a C: drive and a registry. A new one holds a few empty folders and two small files.

use serde_json::{json, Value};
use std::os::unix::fs::PermissionsExt;

const FOLDERS: [&str; 10] = [
    "windows/system32", "windows/syswow64", "Program Files", "ProgramData", "users/user/Temp", "users/user/Desktop",
    "users/user/Documents", "users/user/Downloads", "users/user/AppData/Roaming", "users/user/AppData/Local",
];

pub fn home() -> String {
    let own = std::env::var("PICOSOFT_HOME").unwrap_or(String::new());
    if !own.is_empty() {
        return own;
    }
    let data = std::env::var("XDG_DATA_HOME").unwrap_or(String::new());
    if data.starts_with("/") {
        return format!("{}/picosoft", data);
    }
    format!("{}/.local/share/picosoft", std::env::var("HOME").unwrap_or(".".to_string()))
}

/// A name that is one plain folder name: letters, digits, dot, dash and underscore, not starting with a dot or dash.
pub fn valid_name(name: &str) -> bool {
    !name.is_empty() && name.len() <= 64 && !name.starts_with(".") && !name.starts_with("-")
        && name.chars().all(|c| c.is_ascii_alphanumeric() || c == '.' || c == '-' || c == '_')
}

pub fn dir(name: &str) -> Result<String, String> {
    if !valid_name(name) {
        return Err(format!("not a name for a bottle: {} (use letters, digits, dot, dash and underscore)", name));
    }
    Ok(format!("{}/bottles/{}", home(), name))
}

pub fn drive_c(dir: &str) -> String {
    format!("{}/drive_c", dir)
}

pub fn exists(dir: &str) -> bool {
    std::path::Path::new(format!("{}/bottle.json", dir).as_str()).exists()
}

fn make(path: &str) -> Result<(), String> {
    std::fs::create_dir_all(path).map_err(|e| format!("cannot create {}: {}", path, e))
}

// Create a directory entry for the built-in interpreter so every Windows file API
// sees the same command. CreateProcess dispatches it to the Clack shell.
fn interpreter(dir: &str) -> Result<(), String> {
    let folder = format!("{}/drive_c/windows/system32", dir);
    let file = format!("{}/cmd.exe", folder);
    if std::path::Path::new(file.as_str()).is_file() { return Ok(()); }
    make(folder.as_str())?;
    match std::fs::File::create_new(file.as_str()) {
        Ok(_) => Ok(()),
        Err(_) if std::path::Path::new(file.as_str()).is_file() => Ok(()),
        Err(e) => Err(format!("cannot create the command interpreter entry: {}", e)),
    }
}

fn fill(dir: &str) -> Result<(), String> {
    for f in FOLDERS.iter() {
        make(format!("{}/drive_c/{}", dir, f).as_str())?;
    }
    if let Err(e) = std::fs::set_permissions(dir, std::fs::Permissions::from_mode(0o700)) {
        return Err(format!("cannot protect {}: {}", dir, e));
    }
    let registry = format!("{}/registry.json", dir);
    if !std::path::Path::new(registry.as_str()).exists() {
        crate::registry::save(dir, &crate::registry::fresh())?;
    }
    interpreter(dir)?;
    // Written last: its presence marks a complete bottle.
    let about = json!({"version": 1, "windows": "10.0.19045"});
    let file = format!("{}/bottle.json", dir);
    std::fs::write(file.as_str(), format!("{}\n", about).as_str()).map_err(|e| format!("cannot write {}: {}", file, e))
}

pub fn create(name: &str) -> Result<String, String> {
    let d = dir(name)?;
    if exists(d.as_str()) {
        return Err(format!("the bottle {} exists already", name));
    }
    fill(d.as_str())?;
    Ok(d)
}

/// The folder of a bottle. The default bottle is created the first time it is needed.
pub fn open(name: &str) -> Result<String, String> {
    let d = dir(name)?;
    if exists(d.as_str()) {
        interpreter(d.as_str())?;
        return Ok(d);
    }
    if name != "default" {
        return Err(format!("there is no bottle {}; create it with: picosoft bottle create {}", name, name));
    }
    fill(d.as_str())?;
    Ok(d)
}

pub fn names() -> Vec<String> {
    let root = format!("{}/bottles", home());
    let mut out: Vec<String> = Vec::new();
    if let Ok(entries) = std::fs::read_dir(root.as_str()) {
        for e in entries {
            if let Ok(e) = e {
                let n = e.file_name().to_string_lossy().to_string();
                if valid_name(n.as_str()) && exists(format!("{}/{}", root, n).as_str()) {
                    out.push(n);
                }
            }
        }
    }
    out.sort();
    out
}

/// Bytes on disk and number of files below a folder. Links are counted, never followed.
pub fn usage(path: &str) -> (u64, u64) {
    let mut bytes: u64 = 0;
    let mut files: u64 = 0;
    let mut todo: Vec<String> = vec![path.to_string()];
    while let Some(d) = todo.pop() {
        let Ok(entries) = std::fs::read_dir(d.as_str()) else { continue; };
        for e in entries {
            let Ok(e) = e else { continue; };
            let p = e.path().display().to_string();
            let Ok(m) = std::fs::symlink_metadata(p.as_str()) else { continue; };
            if m.is_dir() {
                todo.push(p);
            } else {
                files += 1;
                bytes += m.len();
            }
        }
    }
    (bytes, files)
}

pub fn inspect(name: &str) -> Result<Value, String> {
    let d = dir(name)?;
    if !exists(d.as_str()) {
        return Err(format!("there is no bottle {}", name));
    }
    let (bytes, files) = usage(d.as_str());
    let keys = crate::registry::load(d.as_str())?["keys"].as_object().map(|k| k.len()).unwrap_or(0);
    Ok(json!({"name": name, "path": d, "drive_c": drive_c(d.as_str()), "bytes": bytes, "files": files, "registry_keys": keys}))
}

/// Removes a bottle. Only a real folder below the bottles folder that holds a bottle is ever removed.
pub fn delete(name: &str) -> Result<(), String> {
    let d = dir(name)?;
    let real = match std::fs::symlink_metadata(d.as_str()) { Ok(m) => m.is_dir(), Err(_) => false };
    if !real || !exists(d.as_str()) {
        return Err(format!("there is no bottle {}", name));
    }
    std::fs::remove_dir_all(std::path::Path::new(d.as_str())).map_err(|e| format!("cannot remove {}: {}", d, e))
}

pub fn reset(name: &str) -> Result<(), String> {
    delete(name)?;
    create(name)?;
    Ok(())
}

/// Removes what programs left in the Temp folders, and unfinished registry files, once they are `days` old.
pub fn gc(days: u64, dry: bool) -> (u64, u64) {
    let mut bytes: u64 = 0;
    let mut items: u64 = 0;
    for name in names() {
        let Ok(d) = dir(name.as_str()) else { continue; };
        for (folder, only) in [(format!("{}/drive_c/users/user/Temp", d), ""), (d.clone(), "registry.json.")] {
            let Ok(entries) = std::fs::read_dir(folder.as_str()) else { continue; };
            for e in entries {
                let Ok(e) = e else { continue; };
                let n = e.file_name().to_string_lossy().to_string();
                if !only.is_empty() && (!n.starts_with(only) || n == "registry.json.lock") { continue; }
                let p = format!("{}/{}", folder, n);
                let Ok(m) = std::fs::symlink_metadata(p.as_str()) else { continue; };
                let Ok(when) = m.modified() else { continue; };
                let age = match when.elapsed() { Ok(a) => a.as_secs(), Err(_) => 0 };
                if age < days * 86400 { continue; }
                let size = if m.is_dir() { usage(p.as_str()).0 } else { m.len() };
                let gone = dry || if m.is_dir() { std::fs::remove_dir_all(std::path::Path::new(p.as_str())).is_ok() } else { std::fs::remove_file(p.as_str()).is_ok() };
                if gone {
                    bytes += size;
                    items += 1;
                } else {
                    eprintln!("picosoft: cannot remove {}", p);
                }
            }
        }
    }
    (bytes, items)
}

#[test]
fn names_stay_inside_the_folder() {
    assert!(valid_name("default"));
    assert!(valid_name("app-1.2_x"));
    assert!(!valid_name(""));
    assert!(!valid_name(".."));
    assert!(!valid_name("a/b"));
    assert!(!valid_name("-x"));
    assert!(dir("../x").is_err());
}

#[test]
fn a_new_bottle_is_small_and_complete() {
    let d = format!("{}/picosoft-bottle-{}", std::env::temp_dir().display(), crate::update::random_id());
    fill(d.as_str()).unwrap();
    assert!(exists(d.as_str()));
    let (bytes, files) = usage(d.as_str());
    assert!(bytes < 4096 && files == 3);
    std::fs::remove_dir_all(std::path::Path::new(d.as_str())).unwrap();
}
