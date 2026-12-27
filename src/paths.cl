// Translates between Windows and host paths. C: is the bottle's drive_c folder and Z: is the host's root.

fn slashes(p: &str, from: char, to: char) -> String {
    p.chars().map(|c| if c == from { to } else { c }).collect::<String>()
}

/// Whether a path starts with a drive letter and a colon.
pub fn has_drive(p: &str) -> bool {
    let b = p.as_bytes();
    b.len() >= 2 && b[1] == b':' && b[0].is_ascii_alphabetic()
}

pub fn to_host(path: &str, drive_c: &str) -> Result<String, String> {
    let unix = slashes(path, '\\', '/');
    if !has_drive(path) {
        return Ok(unix);
    }
    let rest = unix[2..].to_string();
    if !rest.is_empty() && !rest.starts_with("/") {
        return Err(format!("{} depends on a current folder per drive, which PicoSoft does not keep; write the full path", path));
    }
    match path[..1].to_uppercase().as_str() {
        "C" => Ok(format!("{}{}", drive_c, rest)),
        "Z" => Ok(if rest.is_empty() { "/".to_string() } else { rest }),
        d => Err(format!("there is no drive {}:; C: is the bottle and Z: is this computer", d)),
    }
}

pub fn to_windows(path: &str, drive_c: &str) -> String {
    let inside = path == drive_c || path.starts_with(format!("{}/", drive_c).as_str());
    let (drive, rest) = if inside { ("C:", path[drive_c.len()..].to_string()) } else { ("Z:", path.to_string()) };
    format!("{}{}", drive, if rest.is_empty() { "\\".to_string() } else { slashes(rest.as_str(), '/', '\\') })
}

/// The absolute host path, from the current folder when `path` is relative.
pub fn absolute(path: &str) -> Result<String, String> {
    if path.starts_with("/") {
        return Ok(path.to_string());
    }
    let here = std::env::current_dir().to_string();
    if here.is_empty() { Err("cannot read the current folder".to_string()) } else { Ok(format!("{}/{}", here, path)) }
}

#[test]
fn translates_both_ways() {
    let c = "/b/drive_c";
    assert_eq!(to_host("C:\\users\\user", c).unwrap(), "/b/drive_c/users/user".to_string());
    assert_eq!(to_host("z:/tmp/x", c).unwrap(), "/tmp/x".to_string());
    assert_eq!(to_host("a\\b.exe", c).unwrap(), "a/b.exe".to_string());
    assert!(to_host("D:\\x", c).is_err());
    assert!(to_host("C:x", c).is_err());
    assert_eq!(to_windows("/b/drive_c/a b", c), "C:\\a b".to_string());
    assert_eq!(to_windows("/b/drive_cx", c), "Z:\\b\\drive_cx".to_string());
    assert_eq!(to_windows("/b/drive_c", c), "C:\\".to_string());
}

/// Resolve a program name component by component on case-sensitive volumes.
/// Prefer exact names, then use a stable choice if two names fold alike.
pub fn program_file(path: &str) -> Option<String> {
    if std::path::Path::new(path).is_file() { return Some(path.to_string()); }
    if path.is_empty() || path.ends_with('/') { return None; }
    let mut dir = if path.starts_with('/') { "/".to_string() } else { ".".to_string() };
    for part in path.split('/') {
        if part.is_empty() { continue; }
        let prefix = format!("{}/", dir.trim_end_matches('/'));
        let exact = format!("{}{}", prefix, part);
        if std::path::Path::new(exact.as_str()).exists() { dir = exact; continue; }
        let wanted = part.to_lowercase();
        let entries = std::fs::read_dir(dir.as_str()).ok()?;
        let mut found: Vec<String> = entries.filter_map(|e| e.ok()).map(|e| e.file_name().to_string_lossy().to_string()).filter(|n| n.to_lowercase() == wanted).collect::<Vec<String>>();
        if found.is_empty() { return None; }
        found.sort();
        dir = format!("{}{}", prefix, found[0]);
    }
    if std::path::Path::new(dir.as_str()).is_file() { Some(dir) } else { None }
}
