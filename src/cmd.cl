// The part of cmd.exe that programs use through system(), "cmd /c" and batch files: built-in commands, redirection, && || &, %NAME%, if, goto and call.

use std::io::Write;
use std::os::fd::AsRawFd;

/// One command, how it joins the one before it, and where its output and input go.
pub struct Step {
    pub join: String,
    pub words: Vec<String>,
    pub raw: String,
    pub out: String,
    pub append: bool,
    pub input: String,
    pub merge: bool,
    pub err: String,
    pub to_err: bool,
}

fn step(join: &str) -> Step {
    Step { join: join.to_string(), words: Vec::new(), raw: String::new(), out: String::new(), append: false, input: String::new(), merge: false, err: String::new(), to_err: false }
}

/// Replaces %NAME%, %NAME:~from,length% and %NAME:old=new%. An unknown name stays as written, or is nothing in a batch file, as cmd does.
pub fn expand(line: &str, batch: bool, get: impl Fn(&str) -> Option<String>) -> String {
    let parts: Vec<String> = line.split('%').map(|p| p.to_string()).collect();
    let mut out = parts[0].clone();
    let mut i: usize = 1;
    while i < parts.len() {
        if i + 1 < parts.len() && !parts[i].is_empty() {
            let (name, how) = match parts[i].split_once(':') { Some((n, h)) if !n.is_empty() => (n.to_string(), h.to_string()), _ => (parts[i].clone(), String::new()) };
            let known = get(name.as_str());
            if known.is_some() || batch {
                out.push_str(portion(known.unwrap_or(String::new()).as_str(), how.as_str()).as_str());
                out.push_str(parts[i + 1].as_str());
                i += 2;
                continue;
            }
        }
        if !batch || parts[i].is_empty() { out.push('%'); }
        // A batch file writes one percent sign as two.
        if batch && parts[i].is_empty() && i + 1 < parts.len() { out.push_str(parts[i + 1].as_str()); i += 2; continue; }
        out.push_str(parts[i].as_str());
        i += 1;
    }
    out
}

fn portion(value: &str, how: &str) -> String {
    if let Some(range) = how.strip_prefix("~") {
        let c: Vec<char> = value.chars().collect();
        let n = c.len() as i64;
        let (from, len) = match range.split_once(',') { Some((f, l)) => (f.trim().to_string(), Some(l.trim().parse::<i64>().unwrap_or(0))), None => (range.trim().to_string(), None) };
        let from = from.parse::<i64>().unwrap_or(0);
        let from = (if from < 0 { n + from } else { from }).clamp(0, n);
        let end = match len { None => n, Some(l) => if l < 0 { n + l } else { from + l } };
        let end = end.clamp(from, n);
        return c[from as usize..end as usize].iter().collect::<String>();
    }
    match how.split_once('=') { Some((old, new)) if !old.is_empty() => value.replace(old, new), _ => value.to_string() }
}

pub fn parse(line: &str) -> Result<Vec<Step>, String> {
    let c: Vec<char> = line.chars().collect();
    let mut steps: Vec<Step> = Vec::new();
    let mut now = step("");
    let mut word = String::new();
    let mut quoted = false;
    let mut target = 0; // 1: the next word names the output, 2: the input, 3: the errors
    let mut i: usize = 0;
    while i <= c.len() {
        let end = i == c.len();
        let ch = if end { ' ' } else { c[i] };
        let next = if i + 1 < c.len() { c[i + 1] } else { ' ' };
        if !end && ch == '"' {
            quoted = !quoted;
            word.push(ch);
            if target == 0 { now.raw.push(ch); }
            i += 1;
            continue;
        }
        if !end && !quoted && ch == '^' {
            if i + 1 < c.len() { word.push(next); if target == 0 { now.raw.push(next); } }
            i += 2;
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
            if target == 1 { now.out = plain; } else if target == 2 { now.input = plain; } else if target == 3 { now.err = plain; } else { now.words.push(plain); }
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
                if next == '>' { return Err("2>> is not supported by the built-in command shell".to_string()); }
                target = 3;
                i += 1;
                continue;
            }
            if next == '&' && i + 2 < c.len() && c[i + 2] == '2' { now.to_err = true; i += 3; continue; }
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

extern "C" {
    #[axiom]
    fn ps_shell_start(exe: String, line: String, bottle: String, me: String, input: i64, output: i64, errors: i64) -> i64;
}

struct Shell {
    drive: String,
    bottle: String,
    me: String,
}

/// What to do after a command.
const ON: i32 = 0;
const END_BATCH: i32 = 1; // exit /b
const END_ALL: i32 = 2; // exit
const JUMP: i32 = 3; // goto

struct State {
    code: i32, // errorlevel
    last: i32, // how the last command ended, for && and ||
    next: i32,
    label: String,
    echo: bool,
    depth: usize, // batch files and calls that this command is in
    args: Vec<String>, // %0 and so on, as written
    file: String, // the batch file, on the host
}

fn is_batch(p: &str) -> bool { let l = p.to_lowercase(); l.ends_with(".bat") || l.ends_with(".cmd") }

/// Words as a batch file gets them: quotation marks stay.
pub fn arguments(line: &str) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    let mut word = String::new();
    let mut quoted = false;
    for c in line.chars() {
        if c == '"' { quoted = !quoted; }
        if !quoted && (c == ' ' || c == '\t' || c == ',' || c == ';' || c == '=') {
            if !word.is_empty() { out.push(word.clone()); word = String::new(); }
        } else { word.push(c); }
    }
    if !word.is_empty() { out.push(word); }
    out
}

/// The first word of a line, without its quotation marks, and the rest.
fn first_of(line: &str) -> (String, String) {
    let t = line.trim_start();
    let mut quoted = false;
    for (i, c) in t.char_indices() {
        if c == '"' { quoted = !quoted; }
        if !quoted && (c == ' ' || c == '\t') { return (t[..i].replace("\"", ""), t[i..].trim_start().to_string()); }
    }
    (t.replace("\"", ""), String::new())
}

fn variable(name: &str, code: i32, drive: &str) -> Option<String> {
    let low = name.to_lowercase();
    if let Some((_, v)) = std::env::vars().into_iter().find(|(k, _)| k.to_lowercase() == low) { return Some(v); }
    match low.as_str() { "errorlevel" => Some(format!("{}", code)), "cd" => Some(here(drive)), _ => None }
}

fn here(drive: &str) -> String {
    crate::paths::to_windows(crate::paths::absolute(".").unwrap_or("/.".to_string()).trim_end_matches("/."), drive)
}

fn say(s: &Step, text: String, drive: &str) -> i32 {
    if s.to_err {
        eprint!("{}", text);
        return 0;
    }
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
        let rooted = (p.starts_with("\\") || p.starts_with("/")) && !p.starts_with("\\\\") && !p.starts_with("//");
        let p = if rooted { format!("{}{}", &here(self.drive.as_str())[..2], p) } else { p.to_string() };
        crate::paths::to_host(p.as_str(), self.drive.as_str()).unwrap_or(p)
    }

    /// The file of a program or batch file: a path, or a name in the current folder, the system's folder or PATH.
    fn find(&self, name: &str) -> Option<String> {
        let mut folders: Vec<String> = vec![String::new()];
        if !name.contains("/") && !name.contains("\\") && !name.contains(":") {
            folders.push(format!("{}/windows/system32/", self.drive));
            let path = variable("PATH", 0, self.drive.as_str()).unwrap_or(String::new());
            for d in path.split(';') { if !d.is_empty() { folders.push(format!("{}/", self.host(d.replace("\"", "").as_str()))); } }
        }
        let host = self.host(name);
        for f in &folders {
            for end in ["", ".com", ".exe", ".bat", ".cmd"].iter() {
                let at = format!("{}{}{}", f, host, end);
                if std::path::Path::new(at.as_str()).is_file() { return Some(at); }
            }
        }
        None
    }

    fn program(&self, s: &Step, st: &mut State, called: bool) -> i32 {
        let name = s.words[0].as_str();
        let base = name.replace("\\", "/").split('/').last().unwrap_or("").to_lowercase();
        let (_, after) = first_of(s.raw.as_str());
        let plain = s.out.is_empty() && s.input.is_empty() && s.err.is_empty() && !s.merge && !s.to_err;
        let shell = base == "cmd" || base == "cmd.exe";
        let found = if shell { None } else { self.find(name) };
        if !shell && found.is_none() {
            eprintln!("'{}' is not recognized as an internal or external command,\r\noperable program or batch file.\r", name);
            return if st.depth > 0 { 9009 } else { 1 };
        }
        let exe = found.unwrap_or(String::new());
        if is_batch(exe.as_str()) && plain {
            let mut args = vec![first_word(s.raw.as_str())];
            args.extend(arguments(after.as_str()));
            let code = self.batch(exe.as_str(), args, "", st);
            // Without `call` the batch file that names another one does not go on after it.
            if st.next == ON && st.depth > 0 && !called { st.next = END_BATCH; }
            return code;
        }
        let input = if s.input.is_empty() { None } else {
            match std::fs::File::open(self.device(s.input.as_str()).as_str()) { Ok(f) => Some(f), Err(_) => { return attempt(false); } }
        };
        let output = if s.out.is_empty() { None } else {
            match std::fs::OpenOptions::new().create(true).write(true).append(s.append).truncate(!s.append).open(self.device(s.out.as_str()).as_str()) { Ok(f) => Some(f), Err(_) => { return attempt(false); } }
        };
        let errors = if s.err.is_empty() { None } else {
            match std::fs::File::create(self.device(s.err.as_str()).as_str()) { Ok(f) => Some(f), Err(_) => { return attempt(false); } }
        };
        let i = input.as_ref().map(|f| f.as_raw_fd() as i64).unwrap_or(0);
        let o = if s.to_err { 2 } else { output.as_ref().map(|f| f.as_raw_fd() as i64).unwrap_or(1) };
        let e = if s.merge { o } else { errors.as_ref().map(|f| f.as_raw_fd() as i64).unwrap_or(2) };
        let line = if shell { after } else if is_batch(exe.as_str()) { format!("/s /c \"{}\"", s.raw.trim()) } else { s.raw.trim().to_string() };
        let _ = std::io::stdout().flush();
        let r = unsafe { ps_shell_start(if shell || is_batch(exe.as_str()) { String::new() } else { exe }, line, self.bottle.clone(), self.me.clone(), i, o, e) };
        if r >= 1i64 << 32 {
            eprintln!("picosoft: cannot start {}: {}", name, std::io::Error::from_raw_os_error((r - (1i64 << 32)) as i32));
            return 1;
        }
        r as i32
    }

    fn device(&self, p: &str) -> String { if p.to_lowercase() == "nul" { "/dev/null".to_string() } else { self.host(p) } }

    /// %0 to %9, %* and %~dpnx0, then variables.
    fn fill(&self, line: &str, st: &State) -> String {
        let c: Vec<char> = line.chars().collect();
        let mut out = String::new();
        let mut i: usize = 0;
        while i < c.len() {
            if c[i] != '%' || i + 1 >= c.len() { out.push(c[i]); i += 1; continue; }
            if c[i + 1] == '%' { out.push_str("%%"); i += 2; continue; }
            let mut k = i + 1;
            if c[k] == '*' { out.push_str(st.args[1..].join(" ").replace("%", "%%").as_str()); i += 2; continue; }
            let mut how = String::new();
            if c[k] == '~' { k += 1; while k < c.len() && "fdpnx".contains(c[k]) { how.push(c[k]); k += 1; } }
            if k < c.len() && c[k].is_ascii_digit() {
                let n = c[k].to_digit(10).unwrap_or(0) as usize;
                let mut v = if n < st.args.len() { st.args[n].clone() } else { String::new() };
                if c[i + 1] == '~' { v = v.trim_matches('"').to_string(); }
                if !how.is_empty() && !v.is_empty() { v = self.pieces(if n == 0 { st.file.clone() } else { self.host(v.as_str()) }.as_str(), how.as_str()); }
                out.push_str(v.replace("%", "%%").as_str());
                i = k + 1;
                continue;
            }
            // A variable: copied up to its closing sign, for expand().
            let mut to = i + 1;
            while to < c.len() && c[to] != '%' { to += 1; }
            if to == c.len() { i += 1; continue; }
            out.push_str(c[i..to + 1].iter().collect::<String>().as_str());
            i = to + 1;
        }
        expand(out.as_str(), true, |n| variable(n, st.code, self.drive.as_str()))
    }

    fn pieces(&self, host: &str, how: &str) -> String {
        let full = crate::paths::to_windows(crate::paths::absolute(host).unwrap_or(host.to_string()).as_str(), self.drive.as_str());
        if how.contains('f') { return full; }
        let at = full.rfind('\\').map(|x| x + 1).unwrap_or(2);
        let dot = full[at..].rfind('.').map(|x| x + at).unwrap_or(full.len());
        let mut out = String::new();
        if how.contains('d') { out.push_str(&full[..2]); }
        if how.contains('p') { out.push_str(&full[2..at]); }
        if how.contains('n') { out.push_str(&full[at..dot]); }
        if how.contains('x') { out.push_str(&full[dot..]); }
        out
    }

    /// Runs a batch file from its start or from a label, and returns its code.
    fn batch(&self, file: &str, args: Vec<String>, label: &str, st: &mut State) -> i32 {
        if st.depth >= 64 { eprintln!("picosoft: batch files call each other too deeply"); st.next = END_ALL; return 1; }
        let text = match std::fs::read_to_string(file) { Ok(t) => t, Err(e) => { eprintln!("picosoft: cannot read {}: {}", file, e); return 1; } };
        let lines: Vec<String> = text.trim_start_matches('\u{feff}').split('\n').map(|l| l.trim_end_matches('\r').to_string()).collect::<Vec<String>>();
        let mut own = State { code: st.code, last: st.last, next: ON, label: label.to_string(), echo: st.echo, depth: st.depth + 1, args: args, file: file.to_string() };
        if !label.is_empty() { own.next = JUMP; }
        let mut at: usize = 0;
        loop {
            if own.next == JUMP {
                own.next = ON;
                let want = own.label.to_lowercase();
                match lines.iter().position(|l| l.trim_start().starts_with(":") && l.trim_start()[1..].split_whitespace().next().unwrap_or("").to_lowercase() == want) {
                    Some(n) => { at = n + 1; }
                    None => { eprintln!("The system cannot find the batch label specified - {}\r", own.label); own.code = 1; break; }
                }
            }
            if at >= lines.len() { break; }
            let line = lines[at].trim_start().to_string();
            at += 1;
            if line.is_empty() || line.starts_with(":") { continue; }
            let line = self.fill(line.as_str(), &own);
            if own.echo && !line.starts_with("@") { print!("\r\n{}>{}\r\n", here(self.drive.as_str()), line); }
            self.line(line.trim_start_matches('@'), &mut own);
            if own.next == END_BATCH || own.next == END_ALL { break; }
        }
        st.echo = own.echo;
        if own.next == END_ALL { st.next = END_ALL; }
        own.code
    }

    /// Runs a line whose variables are filled in.
    fn line(&self, text: &str, st: &mut State) {
        let (word, _) = first_of(text);
        if word.to_lowercase() == "if" { self.condition(text, st); return; }
        let steps = match parse(text) { Ok(s) => s, Err(e) => { self.stop(e.as_str(), st); return; } };
        for s in &steps {
            if (s.join == "&&" && st.last != 0) || (s.join == "||" && st.last == 0) { continue; }
            if !self.one(s, st) { break; }
        }
    }

    /// Ends everything, for what this shell cannot do: going on would do something else than what was written.
    fn stop(&self, why: &str, st: &mut State) {
        eprintln!("picosoft: {}", why);
        st.code = 1;
        st.next = END_ALL;
    }

    fn condition(&self, text: &str, st: &mut State) {
        let (_, mut rest) = first_of(text);
        let (mut not, mut fold) = (false, false);
        loop {
            let (w, r) = first_of(rest.as_str());
            if w.to_lowercase() == "/i" { fold = true; } else if w.to_lowercase() == "not" { not = true; } else { break; }
            rest = r;
        }
        let (w, r) = first_of(rest.as_str());
        let (is, body) = match w.to_lowercase().as_str() {
            "exist" => { let (f, b) = first_of(r.as_str()); (std::path::Path::new(self.device(f.as_str()).as_str()).exists(), b) }
            "defined" => { let (n, b) = first_of(r.as_str()); (variable(n.as_str(), st.code, self.drive.as_str()).is_some(), b) }
            "errorlevel" => { let (n, b) = first_of(r.as_str()); (st.code >= n.parse::<i32>().unwrap_or(0), b) }
            _ => {
                let Some((a, r)) = rest.split_once("==") else { self.stop("this form of `if` is not supported by the built-in command shell", st); return; };
                let a = a.trim().to_string();
                let r = r.trim_start().to_string();
                let b = first_word(r.as_str());
                let body = r[b.len()..].trim_start().to_string();
                (if fold { a.to_lowercase() == b.to_lowercase() } else { a == b }, body)
            }
        };
        if body.starts_with("(") { self.stop("blocks in parentheses are not supported by the built-in command shell", st); return; }
        if is != not { self.line(body.trim_start_matches('@'), st); }
    }

    /// Runs one command. False: nothing after it on its line runs.
    fn one(&self, s: &Step, st: &mut State) -> bool {
        if s.words.is_empty() { return true; }
        let name = s.words[0].to_lowercase().trim_start_matches('@').to_string();
        if name.starts_with("(") || name == "for" {
            self.stop(if name == "for" { "`for` is not supported by the built-in command shell" } else { "blocks in parentheses are not supported by the built-in command shell" }, st);
            return false;
        }
        if name == "if" { self.condition(s.raw.trim_start(), st); return st.next == ON; }
        let rest: Vec<String> = s.words[1..].to_vec();
        let files: Vec<String> = rest.iter().filter(|w| !(w.starts_with("/") && w.len() <= 3)).cloned().collect::<Vec<String>>();
        let after = s.raw.trim_start().split_once(' ').map(|(_, r)| r.to_string()).unwrap_or(String::new());
        let has = |n: usize| files.len() >= n;
        let code = match name.as_str() {
            "exit" => {
                st.code = files.last().and_then(|w| w.parse::<i64>().ok()).map(|n| n as i32).unwrap_or(st.code);
                st.next = if st.depth > 0 && rest.iter().any(|w| w.to_lowercase() == "/b") { END_BATCH } else { END_ALL };
                return false;
            }
            "goto" => {
                if st.depth == 0 { return true; }
                let to = after.trim().trim_start_matches(':').split_whitespace().next().unwrap_or("").to_string();
                if to.to_lowercase() == "eof" && after.trim().starts_with(":") { st.next = END_BATCH; } else { st.label = to; st.next = JUMP; }
                return false;
            }
            "call" => {
                if after.trim().starts_with(":") && st.depth > 0 {
                    let args = arguments(after.trim());
                    let label = args[0].trim_start_matches(':').to_string();
                    let file = st.file.clone();
                    self.batch(file.as_str(), args, label.as_str(), st)
                } else if rest.is_empty() { 0 } else {
                    let inner = Step { join: String::new(), words: rest.clone(), raw: after.trim_start().to_string(), out: s.out.clone(), append: s.append, input: s.input.clone(), merge: s.merge, err: s.err.clone(), to_err: s.to_err };
                    self.program(&inner, st, true)
                }
            }
            "shift" => { if st.args.len() > 1 { st.args.remove(0); } 0 }
            "echo" if after.trim().to_lowercase() == "off" || after.trim().to_lowercase() == "on" => { st.echo = after.trim().to_lowercase() == "on"; 0 }
            "echo" if after.trim().is_empty() => say(s, format!("ECHO is {}.\r\n", if st.echo { "on" } else { "off" }), self.drive.as_str()),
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
                else { say(s, format!("{}\r\n", here(self.drive.as_str())), self.drive.as_str()) }
            }
            "type" => {
                if !has(1) { attempt(false) } else {
                    match std::fs::read_to_string(self.host(files[0].as_str()).as_str()) { Ok(t) => say(s, t, self.drive.as_str()), Err(_) => attempt(false) }
                }
            }
            "mklink" if rest.len() == 3 && rest[0].to_lowercase() == "/j" => {
                let link = self.host(rest[1].as_str());
                let target = self.host(rest[2].as_str());
                match crate::paths::absolute(target.as_str()) {
                    Ok(path) => attempt(std::os::unix::fs::symlink(path.as_str(), link.as_str()).is_ok()),
                    Err(_) => attempt(false),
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
            _ => self.program(s, st, false),
        };
        st.last = code;
        // These say nothing about errors unless they fail.
        let quiet = name.starts_with("echo") || ["rem", "set", "cls", "title", "color", "type", "cd", "chdir", "shift", "setlocal", "endlocal"].contains(&name.as_str());
        if code != 0 || !quiet { st.code = code; }
        st.next == ON
    }
}

/// The first word of a line as it is written.
fn first_word(line: &str) -> String {
    let mut quoted = false;
    let mut out = String::new();
    for c in line.trim_start().chars() {
        if c == '"' { quoted = !quoted; }
        if !quoted && (c == ' ' || c == '\t') { break; }
        out.push(c);
    }
    out
}

/// The command in what follows cmd.exe, and whether /s was there. None without /c.
pub fn command_of(line: &str) -> Option<(String, bool)> {
    let mut s = false;
    let mut rest = line.trim_start().to_string();
    while rest.starts_with("/") && rest.len() > 1 {
        let kind = rest[1..2].to_lowercase();
        if kind == "c" { return Some((rest[2..].trim_start().to_string(), s)); }
        if kind == "s" { s = true; }
        // Switches may stand without a space between them: /d/c
        let end = rest[1..].find(|c: char| c == ' ' || c == '\t' || c == '/').map(|x| x + 1).unwrap_or(rest.len());
        rest = rest[end..].trim_start().to_string();
    }
    None
}

/// cmd drops the first and the last quotation mark, unless there are just these two and they hold the name of a program.
pub fn unquote(line: &str, always: bool, program: impl Fn(&str) -> bool) -> String {
    let t = line.trim_end();
    if !t.starts_with("\"") { return line.to_string(); }
    let last = t.rfind('"').unwrap_or(0);
    if last == 0 { return line.to_string(); }
    // `"a b.exe" "c"` is kept too: cmd itself fails on it, and what was meant is plain.
    if !always && !t.starts_with("\"\"") && program(first_of(t).0.as_str()) { return line.to_string(); }
    format!("{}{}", &t[1..last], &t[last + 1..])
}

/// Runs what follows cmd.exe in a command line.
pub fn run(line: &str, bottle: &str, me: &str) -> i32 {
    let shell = Shell { drive: crate::bottle::drive_c(bottle), bottle: bottle.to_string(), me: me.to_string() };
    let Some((text, s)) = command_of(line) else {
        eprintln!("picosoft: the built-in command shell runs commands that follow /c; it has no prompt");
        return 1;
    };
    let text = unquote(text.as_str(), s, |p| shell.find(p).is_some());
    let text = expand(text.as_str(), false, |n| variable(n, 0, shell.drive.as_str()));
    let mut st = State { code: 0, last: 0, next: ON, label: String::new(), echo: true, depth: 0, args: vec![String::new()], file: String::new() };
    shell.line(text.as_str(), &mut st);
    let _ = std::io::stdout().flush();
    if st.next == ON { st.last } else { st.code }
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
    assert_eq!(expand("x%A%y %B% 5%", false, get), "x1y %B% 5%".to_string());
}

#[test]
fn expands_portions_and_batch_text() {
    let get = |n: &str| if n == "A" { Some("abcdef".to_string()) } else if n == "cd" { Some("C:\\x".to_string()) } else { None };
    assert_eq!(expand("%A:~1,2%|%A:~-2%|%A:~0,-1%|%A:cd=X%", false, get), "bc|ef|abcde|abXef".to_string());
    assert_eq!(expand("%%cd:~,%PATH%%cd:~,%", false, get), "%PATH%".to_string());
    assert_eq!(expand("100%% %A% [%none%]", true, get), "100% abcdef []".to_string());
}

#[test]
fn reads_the_line_of_cmd() {
    assert_eq!(command_of("/e:ON /v:OFF /d /c \"\"a b.bat\" x\"").unwrap().0, "\"\"a b.bat\" x\"".to_string());
    assert!(command_of("/d /S /C \"dir\"").unwrap().1);
    assert!(command_of("/d/c dir").is_some() && command_of("").is_none());
    assert_eq!(unquote("\"\"a b.bat\" x\"", false, |_| true), "\"a b.bat\" x".to_string());
    assert_eq!(unquote("\"echo a & echo b\"", false, |_| false), "echo a & echo b".to_string());
    assert_eq!(unquote("\"a b.exe\" \"c\"", false, |p| p == "a b.exe"), "\"a b.exe\" \"c\"".to_string());
    assert_eq!(arguments("one \"two & three\",x").join("|"), "one|\"two & three\"|x".to_string());
    let s = parse("echo a^&b 1>&2 & x.exe 2>nul").unwrap();
    assert!(s[0].to_err && s[0].raw.trim() == "echo a&b" && s[1].err == "nul");
}
