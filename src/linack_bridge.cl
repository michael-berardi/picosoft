// Hands a program to Linack when the native engine cannot run it. Linack starts a Linux microVM; the image there supplies the compatibility layer.

use std::process::Command;

pub struct Job {
    pub exe: String,
    pub args: Vec<String>,
    pub env: Vec<String>,
    pub cwd: String,
}

fn setting(name: &str) -> String {
    std::env::var(name).unwrap_or(String::new())
}

/// The linack program on the search path, or an empty text.
pub fn find() -> String {
    let own = setting("PICOSOFT_LINACK");
    if !own.is_empty() {
        return own;
    }
    for d in setting("PATH").split(':') {
        let p = format!("{}/linack", d);
        if !d.is_empty() && std::path::Path::new(p.as_str()).is_file() {
            return p;
        }
    }
    String::new()
}

/// Why the bridge cannot be used here, or None when it can.
pub fn missing() -> Option<String> {
    if find().is_empty() {
        return Some("linack is not installed".to_string());
    }
    if setting("PICOSOFT_LINACK_IMAGE").is_empty() {
        return Some("PICOSOFT_LINACK_IMAGE does not name a container image that can run Windows programs".to_string());
    }
    None
}

pub fn command_line(image: &str, runner: &str, job: &Job) -> Result<Vec<String>, String> {
    let Some((folder, file)) = job.exe.rsplit_once('/') else { return Err(format!("{} is not a full path", job.exe)); };
    if folder.contains(":") || job.cwd.contains(":") {
        return Err("Linack cannot share a folder with a colon in its name".to_string());
    }
    let mut v: Vec<String> = vec!["run".to_string(), "--rm".to_string(), "--platform".to_string(), "linux/amd64".to_string()];
    for x in ["-v".to_string(), format!("{}:/picosoft/app:ro", if folder.is_empty() { "/" } else { folder }), "-v".to_string(), format!("{}:/picosoft/work", job.cwd), "-w".to_string(), "/picosoft/work".to_string()] {
        v.push(x);
    }
    for e in &job.env {
        v.push("-e".to_string());
        v.push(e.clone());
    }
    v.push(image.to_string());
    v.push(runner.to_string());
    v.push(format!("/picosoft/app/{}", file));
    for a in &job.args { v.push(a.clone()); }
    Ok(v)
}

pub fn run(job: &Job) -> Result<i32, String> {
    if let Some(why) = missing() {
        return Err(format!("the linack backend is not available: {}", why));
    }
    let own = setting("PICOSOFT_LINACK_RUNNER");
    let argv = command_line(setting("PICOSOFT_LINACK_IMAGE").as_str(), if own.is_empty() { "wine" } else { own.as_str() }, job)?;
    match Command::new(find().as_str()).args(&argv).status() {
        Ok(s) => Ok(s.code().unwrap_or(1)),
        Err(e) => Err(format!("cannot run linack: {}", e)),
    }
}

#[test]
fn builds_the_linack_command() {
    let job = Job { exe: "/a/b/app.exe".to_string(), args: vec!["x y".to_string()], env: vec!["K=V".to_string()], cwd: "/w".to_string() };
    let v = command_line("img", "wine", &job).unwrap();
    assert_eq!(v.join("|"), "run|--rm|--platform|linux/amd64|-v|/a/b:/picosoft/app:ro|-v|/w:/picosoft/work|-w|/picosoft/work|-e|K=V|img|wine|/picosoft/app/app.exe|x y".to_string());
    assert!(command_line("img", "wine", &Job { exe: "/a:b/x.exe".to_string(), args: Vec::new(), env: Vec::new(), cwd: "/".to_string() }).is_err());
}
