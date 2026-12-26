// The small part of cmd.exe that programs use through system() and "cmd /c": built-in commands, redirection, && || & and %NAME%.

use std::process::{Command, Stdio};

/// One command, how it joins the one before it, and where its output and input go.
pub struct Step {
    pub join: String,
    pub words: Vec<String>,
    pub raw: String,
    pub out: String,
    pub append: bool,
    pub input: String,
    pub merge: bool,
}

fn step(join: &str) -> Step {
    Step { join: join.to_string(), words: Vec::new(), raw: String::new(), out: String::new(), append: false, input: String::new(), merge: false }
}

/// Replaces %NAME% with a variable; an unknown name stays as written, as cmd does.
pub fn expand(line: &str, get: impl Fn(&str) -> Option<String>) -> String {
    let parts: Vec<String> = line.split('%').map(|p| p.to_string()).collect();
    let mut out = parts[0].clone();
    let mut i: usize = 1;
    while i < parts.len() {
        if i + 1 < parts.len() {
            if let Some(v) = get(parts[i].as_str()) {
                out.push_str(v.as_str());
                out.push_str(parts[i + 1].as_str());
                i += 2;
                continue;
            }
        }
        out.push('%');
        out.push_str(parts[i].as_str());
        i += 1;
    }
    out
}

pub fn parse(line: &str) -> Result<Vec<Step>, String> {
    let c: Vec<char> = line.chars().collect();
    let mut steps: Vec<Step> = Vec::new();
    let mut now = step("");
    let mut word = String::new();
    let mut quoted = false;
    let mut target = 0; // 1: the next word names the output, 2: the input
    let mut i: usize = 0;
    while i <= c.len() {
        let end = i == c.len();
        let ch = if end { ' ' } else { c[i] };
        let next = if i + 1 < c.len() { c[i + 1] } else { ' ' };
        if !end && ch == '"' {
            quoted = !quoted;
            word.push(ch);
            now.raw.push(ch);
            i += 1;
            continue;
        }
        if !end && (quoted || !(ch == ' ' || ch == '\t' || ch == '&' || ch == '|' || ch == '>' || ch == '<')) {
            word.push(ch);
            if target == 0 { now.raw.push(ch); }
            i += 1;
            continue;
        }
        let mut digit = String::new();
        if ch == '>' && (word == "1" || word == "2") {
            digit = word.clone();
            now.raw = now.raw[..now.raw.len() - 1].to_string();
            word = String::new();
        }
        if !word.is_empty() {
            let plain = word.replace("\"", "");
            if target == 1 { now.out = plain; } else if target == 2 { now.input = plain; } else { now.words.push(plain); }
            target = 0;
            word = String::new();
        }
        if end { break; }
        if ch == '&' || ch == '|' {
            let double = next == ch;
            if ch == '|' && !double { return Err("pipes between commands are not supported by the built-in command shell".to_string()); }
            steps.push(now);
            now = step(if ch == '|' { "||" } else if double { "&&" } else { "&" });
            i += if double { 2 } else { 1 };
            continue;
        }
        if ch == '>' {
            if digit == "2" {
                if next == '&' && i + 2 < c.len() && c[i + 2] == '1' { now.merge = true; i += 3; continue; }
                return Err("2> to a file is not supported by the built-in command shell; use 2>&1".to_string());
            }
            now.append = next == '>';
            target = 1;
            i += if now.append { 2 } else { 1 };
            continue;
        }
        if ch == '<' { target = 2; i += 1; continue; }
        if target == 0 { now.raw.push(ch); }
        i += 1;
    }
    if quoted { return Err("a quotation mark is not closed".to_string()); }
    steps.push(now);
    Ok(steps)
}

struct Shell {
    drive: String,
    bottle: String,
    me: String,
}

fn say(s: &Step, text: String, drive: &str) -> i32 {
    if s.out.is_empty() {
        print!("{}", text);
        return 0;
    }
    if s.out.to_lowercase() == "nul" { return 0; }
    let host = match crate::paths::to_host(s.out.as_str(), drive) { Ok(p) => p, Err(e) => { eprintln!("{}", e); return 1; } };
    let done = if s.append { std::fs::append_str(host.as_str(), text.as_str()).is_ok() } else { std::fs::write(host.as_str(), text.as_str()).is_ok() };
    if done { return 0; }
    eprintln!("The system cannot find the path specified.");
    1
}

fn attempt(ok: bool) -> i32 {
    if ok { return 0; }
    eprintln!("The system cannot find the file specified.");
    1
}

impl Shell {
    fn host(&self, p: &str) -> String {
        crate::paths::to_host(p, self.drive.as_str()).unwrap_or(p.to_string())
    }

    fn program(&self, s: &Step) -> i32 {
        let mut cmd = Command::new(self.me.as_str());
        cmd.args(["run", "--bottle-path", self.bottle.as_str(), "--search", "--cmdline"]).arg(s.raw.trim()).arg(s.words[0].as_str());
        cmd.env("PICOSOFT_GUEST_ENV", "1");
        if !s.input.is_empty() {
            match std::fs::File::open(self.host(s.input.as_str()).as_str()) { Ok(f) => { cmd.stdin(Stdio::from(f)); } Err(_) => { return attempt(false); } }
        }
        if !s.out.is_empty() {
            let target = if s.out.to_lowercase() == "nul" { "/dev/null".to_string() } else { self.host(s.out.as_str()) };
            let file = std::fs::OpenOptions::new().create(true).write(true).append(s.append).truncate(!s.append).open(target.as_str());
            let Ok(file) = file else { return attempt(false); };
            if s.merge { if let Ok(two) = file.try_clone() { cmd.stderr(Stdio::from(two)); } }
            cmd.stdout(Stdio::from(file));
        }
        match cmd.status() { Ok(r) => r.code().unwrap_or(1), Err(e) => { eprintln!("picosoft: cannot start {}: {}", s.words[0], e); 1 } }
    }

    /// Runs one command. None means `exit`, with its code in `code`.
    fn one(&self, s: &Step, code: &mut i32) -> bool {
        if s.words.is_empty() { return true; }
        let name = s.words[0].to_lowercase().trim_start_matches('@').to_string();
        let rest: Vec<String> = s.words[1..].to_vec();
        let files: Vec<String> = rest.iter().filter(|w| !(w.starts_with("/") && w.len() <= 3)).cloned().collect::<Vec<String>>();
        let after = s.raw.trim_start().split_once(' ').map(|(_, r)| r.to_string()).unwrap_or(String::new());
        let has = |n: usize| files.len() >= n;
        *code = match name.as_str() {
            "exit" => {
                *code = files.last().and_then(|w| w.parse::<i32>().ok()).unwrap_or(*code);
                return false;
            }
            "echo" => say(s, format!("{}\r\n", after), self.drive.as_str()),
            "echo." => say(s, "\r\n".to_string(), self.drive.as_str()),
            "ver" => say(s, "\r\nMicrosoft Windows [Version 10.0.19045]\r\n".to_string(), self.drive.as_str()),
            "rem" | "cls" | "chcp" | "title" | "color" | "setlocal" | "endlocal" => 0,
            "set" => {
                if let Some((k, v)) = after.split_once('=') {
                    std::env::set_var(k.trim(), v);
                    0
                } else {
                    let mut out = String::new();
                    for (k, v) in std::env::vars() { if !k.starts_with("PICOSOFT_") { out.push_str(format!("{}={}\r\n", k, v).as_str()); } }
                    say(s, out, self.drive.as_str())
                }
            }
            "cd" | "chdir" => {
                if has(1) { attempt(std::env::set_current_dir(self.host(files[0].as_str()).as_str()).is_ok()) }
                else { say(s, format!("{}\r\n", crate::paths::to_windows(crate::paths::absolute(".").unwrap_or("/.".to_string()).trim_end_matches("/."), self.drive.as_str())), self.drive.as_str()) }
            }
            "type" => {
                if !has(1) { attempt(false) } else {
                    match std::fs::read_to_string(self.host(files[0].as_str()).as_str()) { Ok(t) => say(s, t, self.drive.as_str()), Err(_) => attempt(false) }
                }
            }
            "mkdir" | "md" => attempt(has(1) && std::fs::create_dir_all(self.host(files[0].as_str()).as_str()).is_ok()),
            "rmdir" | "rd" => attempt(has(1) && std::fs::remove_dir(self.host(files[0].as_str()).as_str()).is_ok()),
            "del" | "erase" => attempt(has(1) && files.iter().all(|f| std::fs::remove_file(self.host(f.as_str()).as_str()).is_ok())),
            "copy" => attempt(has(2) && std::fs::copy(self.host(files[0].as_str()).as_str(), self.host(files[1].as_str()).as_str()).is_ok()),
            "move" | "ren" | "rename" => attempt(has(2) && std::fs::rename(self.host(files[0].as_str()).as_str(), self.host(files[1].as_str()).as_str()).is_ok()),
            "dir" => {
                let folder = if has(1) { self.host(files[0].as_str()) } else { ".".to_string() };
                match std::fs::read_dir(folder.as_str()) {
                    Ok(entries) => {
                        let mut names: Vec<String> = entries.filter_map(|e| e.ok()).map(|e| e.file_name().to_string_lossy().to_string()).collect::<Vec<String>>();
                        names.sort();
                        say(s, names.iter().map(|n| format!("{}\r\n", n)).collect::<Vec<String>>().join(""), self.drive.as_str())
                    }
                    Err(_) => attempt(false),
                }
            }
            _ => self.program(s),
        };
        true
    }
}

pub fn run(line: &str, bottle: &str, me: &str) -> i32 {
    let mut text = line.trim().to_string();
    // cmd drops an outer pair of quotes around a whole command line.
    if text.starts_with("\"\"") && text.ends_with("\"") { text = text[1..text.len() - 1].to_string(); }
    let text = expand(text.as_str(), |n| std::env::vars().find(|(k, _)| k.to_lowercase() == n.to_lowercase()).map(|(_, v)| v));
    let steps = match parse(text.as_str()) { Ok(s) => s, Err(e) => { eprintln!("picosoft: {}", e); return 1; } };
    let shell = Shell { drive: crate::bottle::drive_c(bottle), bottle: bottle.to_string(), me: me.to_string() };
    let mut code = 0;
    for s in &steps {
        if (s.join == "&&" && code != 0) || (s.join == "||" && code == 0) { continue; }
        if !shell.one(s, &mut code) { break; }
    }
    code
}

#[test]
fn splits_commands_and_redirections() {
    let s = parse("echo a b > \"x y.txt\" && app.exe \"q & r\" 2>&1 >>log || exit 3").unwrap();
    assert_eq!(s.len(), 3);
    assert_eq!(s[0].out, "x y.txt".to_string());
    assert_eq!(s[0].words.join("|"), "echo|a|b".to_string());
    assert_eq!(s[1].words[1], "q & r".to_string());
    assert!(s[1].merge && s[1].append && s[1].out == "log");
    assert_eq!(s[2].join, "||".to_string());
    assert!(parse("a | b").is_err());
    assert!(parse("\"a").is_err());
}

#[test]
fn expands_variables() {
    let get = |n: &str| if n == "A" { Some("1".to_string()) } else { None };
    assert_eq!(expand("x%A%y %B% 5%", get), "x1y %B% 5%".to_string());
}
