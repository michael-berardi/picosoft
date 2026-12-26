// The bottle's registry: one JSON file, shared with running programs, which take the same lock.

use serde_json::{json, Value};

extern "C" {
    #[axiom]
    fn ps_lock_file(path: String) -> i64;
    #[axiom]
    fn ps_unlock_file(fd: i64) -> i64;
}

const TYPES: [&str; 7] = ["REG_SZ", "REG_EXPAND_SZ", "REG_DWORD", "REG_QWORD", "REG_BINARY", "REG_MULTI_SZ", "REG_NONE"];

pub fn fresh() -> Value {
    let nt = "HKLM\\Software\\Microsoft\\Windows NT\\CurrentVersion";
    let mut keys = json!({});
    keys[nt] = json!({
        "ProductName": {"type": "REG_SZ", "data": "Windows 10 Pro"},
        "CurrentBuild": {"type": "REG_SZ", "data": "19045"},
        "CurrentBuildNumber": {"type": "REG_SZ", "data": "19045"},
        "CurrentMajorVersionNumber": {"type": "REG_DWORD", "data": 10},
        "CurrentMinorVersionNumber": {"type": "REG_DWORD", "data": 0},
    });
    json!({"version": 1, "keys": keys})
}

fn file(dir: &str) -> String {
    format!("{}/registry.json", dir)
}

pub fn load(dir: &str) -> Result<Value, String> {
    let path = file(dir);
    let body = match std::fs::read_to_string(path.as_str()) { Ok(t) => t, Err(e) => { return Err(format!("cannot read {}: {}", path, e)); } };
    let parsed: Result<Value, serde_json::Error> = serde_json::from_str(body.as_str());
    match parsed {
        Ok(v) if v["keys"].is_object() => Ok(v),
        _ => Err(format!("{} is not a valid registry file; fix it or reset the bottle", path)),
    }
}

pub fn save(dir: &str, v: &Value) -> Result<(), String> {
    let path = file(dir);
    let tmp = format!("{}.{}", path, std::process::id());
    let body = format!("{}\n", serde_json::to_string_pretty(v).unwrap_or(String::new()));
    if std::fs::write(tmp.as_str(), body.as_str()).is_ok() && std::fs::rename(tmp.as_str(), path.as_str()).is_ok() {
        return Ok(());
    }
    let _ = std::fs::remove_file(tmp.as_str());
    Err(format!("cannot write {}", path))
}

/// Changes the registry while holding its lock, so a running program's writes are not lost.
pub fn change(dir: &str, edit: impl Fn(&mut Value) -> Result<(), String>) -> Result<(), String> {
    let fd = unsafe { ps_lock_file(format!("{}.lock", file(dir))) };
    if fd < 0 {
        return Err(format!("cannot lock {}", file(dir)));
    }
    let done = load(dir).and_then(|v| {
        let mut v = v;
        edit(&mut v)?;
        save(dir, &v)
    });
    unsafe { ps_unlock_file(fd); }
    done
}

/// Full key name with the short form of its root.
pub fn key_name(key: &str) -> Result<String, String> {
    let k = key.trim_matches('\\').to_string();
    let (root, rest) = match k.split_once('\\') { Some((a, b)) => (a.to_uppercase(), format!("\\{}", b)), None => (k.to_uppercase(), String::new()) };
    let short = match root.as_str() {
        "HKCU" | "HKEY_CURRENT_USER" => "HKCU",
        "HKLM" | "HKEY_LOCAL_MACHINE" => "HKLM",
        "HKU" | "HKEY_USERS" => "HKU",
        "HKCR" | "HKEY_CLASSES_ROOT" => "HKLM\\Software\\Classes",
        _ => { return Err(format!("not a registry root: {} (use HKCU, HKLM, HKCR or HKU)", root)); }
    };
    Ok(format!("{}{}", short, rest))
}

fn same(a: &str, b: &str) -> bool {
    a.to_lowercase() == b.to_lowercase()
}

fn members(v: &Value) -> Vec<String> {
    match v.as_object() { Some(m) => m.iter().map(|(k, _)| k.clone()).collect::<Vec<String>>(), None => Vec::new() }
}

/// The stored spelling of a name; Windows ignores case.
fn find(v: &Value, name: &str) -> Option<String> {
    members(v).into_iter().find(|k| same(k.as_str(), name))
}

fn without(v: &Value, drop: impl Fn(&str) -> bool) -> Value {
    let mut out = json!({});
    for k in members(v) {
        if !drop(k.as_str()) { out[k.as_str()] = v[k.as_str()].clone(); }
    }
    out
}

pub fn encode(kind: &str, data: &str) -> Result<Value, String> {
    let t = kind.to_uppercase();
    if !TYPES.contains(&t.as_str()) {
        return Err(format!("not a value type: {} (use {})", kind, TYPES.join(", ")));
    }
    let number = || -> Result<u64, String> {
        let r = match data.strip_prefix("0x") { Some(h) => u64::from_str_radix(h, 16), None => data.parse::<u64>() };
        r.map_err(|_| format!("not a number: {}", data))
    };
    match t.as_str() {
        "REG_DWORD" => {
            let n = number()?;
            if n > 0xffffffff { return Err(format!("{} does not fit in 32 bits", data)); }
            Ok(json!({"type": t, "data": n}))
        }
        "REG_QWORD" => Ok(json!({"type": t, "data": format!("{}", number()?)})),
        "REG_BINARY" | "REG_NONE" => {
            let h = data.replace(" ", "").to_lowercase();
            if h.len() % 2 != 0 || !h.chars().all(|c| c.is_ascii_hexdigit()) { return Err(format!("not hexadecimal bytes: {}", data)); }
            Ok(json!({"type": t, "hex": h}))
        }
        "REG_MULTI_SZ" => Ok(json!({"type": t, "data": data.split("\\0").map(|s| s.to_string()).filter(|s| !s.is_empty()).collect::<Vec<String>>()})),
        _ => Ok(json!({"type": t, "data": data})),
    }
}

pub fn set(reg: &mut Value, key: &str, name: &str, value: Value) -> Result<(), String> {
    let full = key_name(key)?;
    let mut path = String::new();
    for part in full.split('\\') {
        path = if path.is_empty() { part.to_string() } else { format!("{}\\{}", path, part) };
        if find(&reg["keys"], path.as_str()).is_none() { reg["keys"][path.as_str()] = json!({}); }
    }
    let k = find(&reg["keys"], full.as_str()).unwrap_or(full);
    let n = find(&reg["keys"][k.as_str()], name).unwrap_or(name.to_string());
    reg["keys"][k.as_str()][n.as_str()] = value;
    Ok(())
}

/// Removes one value, or a key with everything below it.
pub fn remove(reg: &mut Value, key: &str, name: &str) -> Result<(), String> {
    let full = key_name(key)?;
    let Some(k) = find(&reg["keys"], full.as_str()) else { return Err(format!("there is no key {}", full)); };
    if name.is_empty() {
        let below = format!("{}\\", full.to_lowercase());
        reg["keys"] = without(&reg["keys"], |x| same(x, full.as_str()) || x.to_lowercase().starts_with(below.as_str()));
        return Ok(());
    }
    if find(&reg["keys"][k.as_str()], name).is_none() {
        return Err(format!("there is no value {} in {}", name, full));
    }
    reg["keys"][k.as_str()] = without(&reg["keys"][k.as_str()], |x| same(x, name));
    Ok(())
}

pub fn get(reg: &Value, key: &str) -> Result<Value, String> {
    let full = key_name(key)?;
    match find(&reg["keys"], full.as_str()) {
        Some(k) => Ok(reg["keys"][k.as_str()].clone()),
        None => Err(format!("there is no key {}", full)),
    }
}

pub fn value(values: &Value, name: &str) -> Option<Value> {
    find(values, name).map(|n| values[n.as_str()].clone())
}

/// Names of all keys at or below `key`; all keys when it is empty.
pub fn keys(reg: &Value, key: &str) -> Result<Vec<String>, String> {
    let all = members(&reg["keys"]);
    if key.is_empty() { return Ok(all); }
    let full = key_name(key)?.to_lowercase();
    let below = format!("{}\\", full);
    Ok(all.into_iter().filter(|k| k.to_lowercase() == full || k.to_lowercase().starts_with(below.as_str())).collect::<Vec<String>>())
}

pub fn show(v: &Value) -> String {
    let data = if let Some(h) = v["hex"].as_str() { h.to_string() }
        else if let Some(s) = v["data"].as_str() { s.to_string() }
        else if let Some(l) = v["data"].as_array() { l.iter().map(|x| x.as_str().unwrap_or("").to_string()).collect::<Vec<String>>().join("\\0") }
        else { format!("{}", v["data"]) };
    format!("{}  {}", v["type"].as_str().unwrap_or("REG_NONE"), data)
}

#[test]
fn values_ignore_case_and_keep_their_spelling() {
    let mut r = fresh();
    set(&mut r, "HKEY_CURRENT_USER\\Software\\App", "Name", encode("reg_sz", "x").unwrap()).unwrap();
    set(&mut r, "hkcu\\software\\APP", "NAME", encode("REG_SZ", "y").unwrap()).unwrap();
    let v = get(&r, "HKCU\\Software\\App").unwrap();
    assert_eq!(v["Name"]["data"].as_str().unwrap().to_string(), "y".to_string());
    assert_eq!(keys(&r, "HKCU").unwrap().len(), 3);
    remove(&mut r, "HKCU\\Software\\App", "name").unwrap();
    assert!(remove(&mut r, "HKCU\\Software\\App", "name").is_err());
    remove(&mut r, "HKCU\\Software", "").unwrap();
    assert!(get(&r, "HKCU\\Software\\App").is_err());
}

#[test]
fn typed_values() {
    assert_eq!(encode("REG_DWORD", "0x10").unwrap()["data"].as_u64(), Some(16));
    assert!(encode("REG_DWORD", "4294967296").is_err());
    assert!(encode("REG_BINARY", "abc").is_err());
    assert_eq!(show(&encode("REG_MULTI_SZ", "a\\0b").unwrap()), "REG_MULTI_SZ  a\\0b".to_string());
    assert!(encode("REG_WHAT", "").is_err());
    assert!(key_name("HKXX\\a").is_err());
}
