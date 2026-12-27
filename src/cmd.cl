// The part of cmd.exe that programs use through system(), "cmd /c" and batch files: built-in commands, redirection, && || &, %NAME%, if, goto and call.

use std::io::{BufRead, BufReader, Write};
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
        let end = match len { None => n, Some(l) => if l < 0 { n + l } else { from + l.min(n - from) } };
        let end = end.clamp(from, n);
        return c[from as usize..end as usize].iter().collect::<String>();
    }
    let Some((old, new)) = how.split_once('=') else { return value.to_string(); };
    let prefix = old.starts_with('*');
    let needle = old.strip_prefix("*").unwrap_or(old).to_lowercase();
    if needle.is_empty() { return value.to_string(); }
    // Don't use byte offsets into a folded copy: Unicode case mapping can change length.
    let chars: Vec<char> = value.chars().collect();
    let folded: Vec<char> = needle.chars().collect();
    let mut out = String::new();
    let mut i: usize = 0;
    while i < chars.len() {
        let mut k: usize = 0;
        while k < folded.len() && i+k < chars.len() && chars[i+k].to_ascii_lowercase() == folded[k] { k += 1; }
        if k < folded.len() && i + folded.len() <= chars.len() && !chars[i+k].is_ascii() {
            if chars[i..i+folded.len()].iter().collect::<String>().to_lowercase() == needle { k = folded.len(); }
        }
        if k == folded.len() {
            i += k;
            if prefix { return format!("{}{}", new, chars[i..].iter().collect::<String>()); }
            out.push_str(new);
        } else { out.push(chars[i]); i += 1; }
    }
    out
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
        if target == 0 && ch == '>' && (word == "1" || word == "2") {
            digit = word.clone();
            if !now.raw.is_empty() { now.raw = now.raw[..now.raw.len() - 1].to_string(); }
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
            steps.push(now);
            now = step(if ch == '|' { if double { "||" } else { "|" } } else if double { "&&" } else { "&" });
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
    fn ps_shell_pipe(stages: String, bottle: String, me: String, delayed: i64) -> i64;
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
    locals: Vec<Local>, // what each `setlocal` of this batch file kept
    delayed: bool, // setlocal enabledelayedexpansion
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

/// What `setlocal` keeps, for `endlocal` and the end of the batch file.
struct Local {
    vars: Vec<(String, String)>,
    dir: String,
    delayed: bool,
}

/// Sets a variable, whatever the case of its name was before. Without a value it is gone.
fn assign(name: &str, value: &str) {
    let low = name.to_lowercase();
    let mut key = name.to_string();
    for (k, _) in std::env::vars() { if k.to_lowercase() == low { std::env::remove_var(k.as_str()); key = k; } }
    if !value.is_empty() { std::env::set_var(key.as_str(), value); }
}

fn restore(l: &Local) {
    let now: Vec<(String, String)> = std::env::vars().into_iter().collect::<Vec<(String, String)>>();
    for (k, _) in &now { if !l.vars.iter().any(|(n, _)| n == k) { std::env::remove_var(k.as_str()); } }
    for (k, v) in &l.vars { if !now.iter().any(|(n, o)| n == k && o == v) { std::env::set_var(k.as_str(), v.as_str()); } }
    if std::env::set_current_dir(l.dir.as_str()).is_err() { eprintln!("The system cannot find the path specified."); }
}

/// Whether a line ends with a ^ that joins the next line to it. A remark ends with its line, unless the ^ is in its first word.
fn continues(line: &str) -> bool {
    let (word, rest) = first_of(line.trim_start().trim_start_matches('@'));
    if word.to_lowercase() == "rem" && arguments(rest.as_str()).len() > 1 { return false; }
    let c: Vec<char> = line.chars().collect();
    let mut quoted = false;
    let mut i: usize = 0;
    while i < c.len() {
        if c[i] == '"' { quoted = !quoted; }
        if !quoted && c[i] == '^' { i += 1; if i == c.len() { return true; } }
        i += 1;
    }
    false
}

/// The numbers cmd gives for what is wrong with `set /a`.
const NO_OPERAND: i32 = 1073750988;
const NO_OPERATOR: i32 = 1073750989;
const NO_PARENTHESIS: i32 = 1073750990;
const NO_NUMBER: i32 = 1073750991;
const TOO_LARGE: i32 = 1073750992;
const BY_ZERO: i32 = 1073750993;

fn wrong_sum(code: i32) -> &'static str {
    match code {
        NO_OPERAND => "Missing operand.",
        NO_OPERATOR => "Missing operator.",
        NO_PARENTHESIS => "Unbalanced parenthesis.",
        NO_NUMBER => "Invalid number.  Numeric constants are either decimal (17),\r\nhexadecimal (0x11), or octal (021).",
        TOO_LARGE => "Invalid number.  Numbers are limited to 32-bits of precision.",
        _ => "Divide by zero error.",
    }
}

/// A decimal, 0x or octal number. A variable may have more after its number, or no number at all, which is 0.
fn number(text: &str, strict: bool) -> Result<i64, i32> {
    let low = text.to_lowercase();
    let (digits, base) = if low.starts_with("0x") { (low[2..].to_string(), 16) } else if low.starts_with("0") && low.len() > 1 { (low[1..].to_string(), 8) } else { (low.clone(), 10) };
    let mut n: i64 = 0;
    let mut some = false;
    for c in digits.chars() {
        let Some(d) = c.to_digit(base as u32) else { if strict { return Err(NO_NUMBER); } break; };
        some = true;
        n = n * base + d as i64;
        if n > 2147483647 { return Err(TOO_LARGE); }
    }
    if strict && !some { return Err(NO_NUMBER); }
    Ok(n)
}

fn wrap(n: i64) -> i64 {
    let low = n & 4294967295;
    if low > 2147483647 { low - 4294967296 } else { low }
}

fn compute(op: &str, a: i64, b: i64) -> Result<i64, i32> {
    if (op == "/" || op == "%") && b == 0 { return Err(BY_ZERO); }
    let far = b < 0 || b > 31;
    Ok(wrap(match op {
        "*" => a * b,
        "/" => a / b,
        "%" => a % b,
        "+" => a + b,
        "-" => a - b,
        "<<" => if far { 0 } else { a << b },
        ">>" => if far { if a < 0 { -1 } else { 0 } } else { a >> b },
        "&" => a & b,
        "^" => a ^ b,
        _ => a | b,
    }))
}

/// The arithmetic of `set /a`: 32-bit whole numbers.
struct Arithmetic {
    c: Vec<char>,
    at: usize,
    code: i32,
    drive: String,
}

impl Arithmetic {
    fn peek(&mut self) -> char {
        while self.at < self.c.len() && self.c[self.at].is_whitespace() { self.at += 1; }
        self.ahead(0)
    }

    fn ahead(&self, n: usize) -> char { if self.at + n < self.c.len() { self.c[self.at + n] } else { '\0' } }

    /// The operator that is next, without passing it.
    fn operator(&mut self) -> String {
        let ch = self.peek();
        if (ch == '<' || ch == '>') && self.ahead(1) == ch { return format!("{}{}", ch, ch); }
        if "*/%+-&^|".contains(ch) { return ch.to_string(); }
        String::new()
    }

    fn word(&mut self) -> String {
        let mut out = String::new();
        self.peek();
        while self.at < self.c.len() && !self.c[self.at].is_whitespace() && !"()!~*/%+-<>&^|=,".contains(self.c[self.at]) { out.push(self.c[self.at]); self.at += 1; }
        out
    }

    fn value(&self, name: &str) -> Result<i64, i32> {
        let text = variable(name, self.code, self.drive.as_str()).unwrap_or(String::new()).trim().to_string();
        match text.strip_prefix("-") { Some(t) => Ok(-number(t, false)?), None => number(text.trim_start_matches('+'), false) }
    }

    fn all(&mut self) -> Result<i64, i32> {
        let mut n = self.expression()?;
        while self.peek() == ',' { self.at += 1; n = self.expression()?; }
        let ch = self.peek();
        if ch == ')' { return Err(NO_PARENTHESIS); }
        if self.at < self.c.len() { return Err(NO_OPERATOR); }
        Ok(n)
    }

    /// An assignment, or a sum.
    fn expression(&mut self) -> Result<i64, i32> {
        self.peek();
        let from = self.at;
        let name = self.word();
        if !name.is_empty() && !name.starts_with(|c: char| c.is_ascii_digit()) {
            let op = self.operator();
            if self.ahead(op.len()) == '=' {
                self.at += op.len() + 1;
                let right = self.expression()?;
                let n = if op.is_empty() { right } else { compute(op.as_str(), self.value(name.as_str())?, right)? };
                assign(name.as_str(), format!("{}", n).as_str());
                return Ok(n);
            }
        }
        self.at = from;
        self.binary(0)
    }

    fn binary(&mut self, least: i32) -> Result<i64, i32> {
        let mut a = self.unary()?;
        loop {
            let op = self.operator();
            let rank = match op.as_str() { "" => -1, "|" => 0, "^" => 1, "&" => 2, "<<" | ">>" => 3, "+" | "-" => 4, _ => 5 };
            if rank < least { return Ok(a); }
            self.at += op.len();
            let b = self.binary(rank + 1)?;
            a = compute(op.as_str(), a, b)?;
        }
    }

    fn unary(&mut self) -> Result<i64, i32> {
        let ch = self.peek();
        if ch == '-' || ch == '+' || ch == '~' || ch == '!' {
            self.at += 1;
            let n = self.unary()?;
            return Ok(match ch { '-' => wrap(-n), '~' => -n - 1, '!' => if n == 0 { 1 } else { 0 }, _ => n });
        }
        if ch == '(' {
            self.at += 1;
            let n = self.expression()?;
            if self.peek() != ')' { return Err(NO_PARENTHESIS); }
            self.at += 1;
            return Ok(n);
        }
        let w = self.word();
        if w.is_empty() { return Err(NO_OPERAND); }
        if w.starts_with(|c: char| c.is_ascii_digit()) { number(w.as_str(), true) } else { self.value(w.as_str()) }
    }
}

fn block_end(text: &str) -> Option<usize> {
    let mut level = 0;
    let mut quote = false;
    let mut escape = false;
    for (i,c) in text.char_indices() {
        if escape { escape = false; continue; }
        if c == '"' { quote = !quote; }
        if quote { continue; }
        if c == '^' { escape = true; }
        if c == '(' { level += 1; }
        if c == ')' { level -= 1; if level == 0 { return Some(i); } }
    }
    None
}

fn wildcard(pattern: &str, value: &str) -> bool {
    // A trailing .* matches a missing extension as well as a present one.
    if let Some(stem) = pattern.strip_suffix(".*") {
        if wildcard_exact(stem, value) { return true; }
    }
    wildcard_exact(pattern, value)
}

fn wildcard_exact(pattern: &str, value: &str) -> bool {
    let p: Vec<char> = pattern.to_lowercase().chars().collect();
    let v: Vec<char> = value.to_lowercase().chars().collect();
    let (mut i,mut j,mut star,mut retry): (usize,usize,usize,usize) = (0,0,0,0);
    while j < v.len() {
        if i < p.len() && (p[i] == '?' || p[i] == v[j]) { i += 1; j += 1; }
        else if i < p.len() && p[i] == '*' { i += 1; star = i; retry = j; }
        else if star > 0 { retry += 1; j = retry; i = star; }
        else { return false; }
    }
    while i < p.len() && p[i] == '*' { i += 1; }
    i == p.len()
}

/// Split an equality test only at an unquoted ==, before the command body.
fn equality(line: &str) -> Option<usize> {
    let mut quoted = false;
    let mut space = false;
    for (i, c) in line.char_indices() {
        if !quoted {
            if c == '=' && line[i..].starts_with("==") { return Some(i); }
            if c == ' ' || c == '\t' { space = true; continue; }
            if space { break; }
        }
        if c == '"' { quoted = !quoted; }
    }
    None
}

/// IF's comparison operators use numbers when both operands are numbers.
/// Quotation marks are significant, unlike the arguments of most commands.
fn compare(a: &str, op: &str, b: &str, fold: bool) -> Option<bool> {
    let left = if fold { a.to_lowercase() } else { a.to_string() };
    let right = if fold { b.to_lowercase() } else { b.to_string() };
    let (equal, less) = match (a.parse::<i32>(), b.parse::<i32>()) {
        (Ok(x), Ok(y)) => (x == y, x < y),
        _ => (left == right, left < right),
    };
    match op.to_lowercase().as_str() {
        "equ" => Some(equal), "neq" => Some(!equal),
        "lss" => Some(less), "leq" => Some(less || equal),
        "gtr" => Some(!less && !equal), "geq" => Some(!less),
        _ => None,
    }
}

/// FOR /F token numbers are 1-based. A trailing * selects the unparsed
/// remainder, preserving separators inside it. CMD allocates up to 32 fields.
fn token_list(spec: &str) -> Option<Vec<usize>> {
    let mut selected = vec![false; 33];
    let tail = spec.ends_with('*');
    let plain = spec.trim_end_matches('*').trim_end_matches(',');
    if !plain.is_empty() {
        for part in plain.split(',') {
            let (lo, hi) = part.split_once('-').unwrap_or((part, part));
            let first = lo.parse::<usize>().ok()?;
            let last = hi.parse::<usize>().ok()?;
            if first == 0 || first > last || last > 32 { return None; }
            for i in first..last+1 { selected[i] = true; }
        }
    }
    let mut fields = Vec::new();
    for i in 1..33usize { if selected[i] { fields.push(i); } }
    if tail { fields.push(0); }
    if fields.is_empty() { None } else { Some(fields) }
}

fn token_values(row: &str, delim: &str, eol: &str, fields: &Vec<usize>) -> Vec<String> {
    let mut spans: Vec<(usize, usize)> = Vec::new();
    let mut start = None;
    for (i, ch) in row.char_indices() {
        if delim.contains(ch) {
            if let Some(at) = start { spans.push((at, i)); start = None; }
        } else if start.is_none() {
            if spans.is_empty() && eol.contains(ch) { return Vec::new(); }
            start = Some(i);
        }
    }
    if let Some(at) = start { spans.push((at, row.len())); }
    let mut out = Vec::new();
    let mut last: usize = 0;
    for field in fields {
        let n = if *field == 0 { last + 1 } else { *field };
        if n > spans.len() {
            if out.is_empty() { return out; }
            out.push(String::new());
        } else {
            let (a, b) = spans[n-1];
            out.push(if *field == 0 { row[a..].to_string() } else { row[a..b].to_string() });
        }
        last = n;
    }
    out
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
                if let Some(found) = crate::paths::program_file(at.as_str()) { return Some(found); }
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
        let mut own = State { code: st.code, last: st.last, next: ON, label: label.to_string(), echo: st.echo, depth: st.depth + 1, args: args, file: file.to_string(), locals: Vec::new(), delayed: st.delayed };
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
            let mut line = self.fill(line.as_str(), &own);
            while continues(line.as_str()) {
                line = line[..line.len() - 1].to_string();
                if at >= lines.len() { break; }
                let more = self.fill(lines[at].as_str(), &own);
                at += 1;
                // The ^ also takes the meaning from the first character of the next line.
                if more.starts_with(|c: char| "&|<>^".contains(c)) { line.push('^'); }
                line.push_str(more.as_str());
            }
            let kind = first_of(line.trim_start_matches('@')).0.to_lowercase();
            if kind == "if" || kind == "for" || kind.starts_with("(") {
                while at < lines.len() && line.contains('(') && block_end(format!("({})",line).as_str()).is_none() {
                    let next = self.fill(lines[at].trim(), &own);
                    at += 1;
                    line.push('\n'); line.push_str(next.as_str());
                }
            }
            if own.echo && !line.starts_with("@") { print!("\r\n{}>{}\r\n", here(self.drive.as_str()), line); }
            self.line(line.trim_start_matches('@'), &mut own);
            if own.next == END_BATCH || own.next == END_ALL { break; }
        }
        if !own.locals.is_empty() { restore(&own.locals[0]); }
        st.echo = own.echo;
        if own.next == END_ALL { st.next = END_ALL; }
        own.code
    }

    /// Delayed expansion happens on each execution, not when the block was read.
    fn late(&self, text: &str, st: &State) -> String {
        if !st.delayed || !text.contains("!") { return text.to_string(); }
        let parts: Vec<String> = text.split('!').map(|v| v.to_string()).collect();
        let mut out = parts[0].clone();
        let mut i: usize = 1;
        while i + 1 < parts.len() {
            let (name, how) = match parts[i].split_once(':') { Some((n, h)) => (n.to_string(), h.to_string()), None => (parts[i].clone(), String::new()) };
            let value = variable(name.as_str(), st.code, self.drive.as_str()).unwrap_or(String::new());
            out.push_str(portion(value.as_str(), how.as_str()).as_str());
            out.push_str(parts[i+1].as_str());
            i += 2;
        }
        if i < parts.len() { out.push_str(parts[i].as_str()); }
        out
    }

    fn line(&self, text: &str, st: &mut State) {
        let text = text.trim_start().trim_start_matches('@').to_string();
        let (word, _) = first_of(text.as_str());
        if word.to_lowercase() == "rem" { st.last = 0; return; }
        // Split only at the top level: the commands in an IF or FOR body
        // are parsed when that branch or iteration is reached.
        let mut start: usize = 0;
        let mut join = String::new();
        let mut stages: Vec<String> = Vec::new();
        let mut depth = 0;
        let mut quoted = false;
        let mut escaped = false;
        for (i,ch) in format!("{}\n",text).char_indices() {
            if i < start { continue; }
            if escaped { escaped = false; continue; }
            if ch == '"' { quoted = !quoted; continue; }
            if quoted { continue; }
            if ch == '^' { escaped = true; continue; }
            if ch == '(' { depth += 1; }
            if ch == ')' && depth > 0 { depth -= 1; }
            if depth != 0 || (ch != '&' && ch != '|' && ch != '\n') { continue; }
            if ch == '&' && i > 0 && text.as_bytes()[i-1] == b'>' { continue; }
            let double = i+1 < text.len() && text.as_bytes()[i+1] == ch as u8;
            let command = text[start..i].trim_start().to_string();
            start = i + if double { 2 } else { 1 };
            if ch == '|' && !double { stages.push(command); continue; }
            if !((join == "&&" && st.last != 0) || (join == "||" && st.last == 0)) {
                if !stages.is_empty() {
                    stages.push(command);
                    let _ = std::io::stdout().flush();
                    st.last = unsafe { ps_shell_pipe(stages.join("\n"), self.bottle.clone(), self.me.clone(), if st.delayed { 1 } else { 0 }) } as i32;
                    st.code = st.last;
                } else if !command.is_empty() { self.simple(command.as_str(), st); }
            }
            stages = Vec::new();
            if st.next != ON { return; }
            join = if double { if ch == '|' { "||" } else { "&&" } } else { "" }.to_string();
        }
        if quoted || depth != 0 { self.stop("unclosed quotation mark or block",st); }
    }

    fn simple(&self, text: &str, st: &mut State) {
        let text = text.trim_start_matches('@').to_string();
        let (word, rest) = first_of(text.as_str());
        if word.to_lowercase() == "if" { self.condition(text.as_str(), st); return; }
        if word.to_lowercase() == "for" { self.each(rest.as_str(), st); return; }
        if text.starts_with("(") {
            if let Some(i) = block_end(text.as_str()) { self.line(&text[1..i], st); }
            return;
        }
        let mut steps = match parse(text.as_str()) { Ok(s) => s, Err(e) => { self.stop(e.as_str(), st); return; } };
        for s in &mut steps {
            if st.delayed {
                s.raw = self.late(s.raw.as_str(), st);
                s.out = self.late(s.out.as_str(), st);
                s.input = self.late(s.input.as_str(), st);
                s.err = self.late(s.err.as_str(), st);
                s.words = s.words.iter().map(|w| self.late(w.as_str(), st)).collect::<Vec<String>>();
            }
            if !self.one(s, st) { return; }
        }
    }

    /// FOR /R visits the tree without following directory links back to ancestors.
    fn recursive_rows(&self, root: &str, values: &Vec<String>, dirs: bool) -> Vec<String> {
        let mut rows = Vec::new();
        let mut todo = vec![crate::paths::absolute(root).unwrap_or(root.to_string())];
        while let Some(dir) = todo.pop() {
            let Ok(entries) = std::fs::read_dir(dir.as_str()) else { continue; };
            let mut names = Vec::new();
            for entry in entries.filter_map(|e| e.ok()) {
                let path = entry.path().display().to_string();
                let Ok(meta) = std::fs::symlink_metadata(path.as_str()) else { continue; };
                if meta.is_dir() { todo.push(path); }
                if meta.is_dir() == dirs { names.push(entry.file_name().to_string_lossy().to_string()); }
            }
            for v in values {
                let mask = v.trim_matches('"');
                if mask.contains('*') || mask.contains('?') {
                    for name in &names {
                        if wildcard(mask, name.as_str()) {
                            rows.push(crate::paths::to_windows(format!("{}/{}", dir, name).as_str(), self.drive.as_str()));
                        }
                    }
                } else {
                    let full = format!("{}/{}", dir, mask);
                    rows.push(crate::paths::to_windows(full.as_str(), self.drive.as_str()));
                }
            }
        }
        rows
    }

    /// Expand FOR variables once: text supplied by one field is not a template
    /// for another field. A modifier may itself be the variable (e.g. %~nx).
    fn for_body(&self, body: &str, first: u8, values: &Vec<String>) -> String {
        let mut out = String::new();
        let bytes = body.as_bytes();
        let mut start: usize = 0;
        for (i, ch) in body.char_indices() {
            if i < start || ch != '%' || i+1 == bytes.len() { continue; }
            let modified = bytes[i+1] == b'~';
            let begin = i + if modified { 2 } else { 1 };
            let mut k = begin;
            let mut matched = None;
            while k < bytes.len() {
                let v = bytes[k];
                if v >= first && ((v-first) as usize) < values.len() { matched = Some(k); }
                if !modified || !"fdpnx".contains(v as char) { break; }
                k += 1;
            }
            let Some(at) = matched else { continue; };
            out.push_str(&body[start..i]);
            let value = values[(bytes[at]-first) as usize].as_str();
            let plain = value.trim_matches('"');
            if !modified { out.push_str(value); }
            else if at == begin || plain.is_empty() { out.push_str(plain); }
            else { out.push_str(self.pieces(self.host(plain).as_str(), &body[begin..at]).as_str()); }
            start = at+1;
        }
        out.push_str(&body[start..]);
        out
    }

    fn each(&self, text: &str, st: &mut State) {
        let Some(open) = text.find('(') else { self.stop("for: missing list",st); return; };
        let Some(close) = block_end(&text[open..]) else { self.stop("for: incomplete list",st); return; };
        let close = open+close;
        let (action,body) = first_of(&text[close+1..]);
        let head = arguments(&text[..open]);
        let n = head.len();
        if n < 2 || head[n-1].to_lowercase() != "in" || !head[n-2].starts_with("%") || action.to_lowercase() != "do" {
            self.stop("for: expected %variable in (...) do command",st); return;
        }
        let var = head[n-2].clone();
        if var.len() != 2 || !var.as_bytes()[1].is_ascii_alphabetic() { self.stop("for: expected a variable letter", st); return; }
        let first = var.as_bytes()[1];
        let kind = if n > 2 { head[0].to_lowercase() } else { String::new() };
        let list = self.late(text[open+1..close].trim(), st);
        let values = arguments(list.as_str());
        if kind == "/l" {
            if values.len() != 3 { self.stop("for /l: expected (start,step,end)",st); return; }
            let mut i = values[0].parse::<i32>().unwrap_or(0) as i64;
            let step = values[1].parse::<i32>().unwrap_or(0) as i64;
            let end = values[2].parse::<i32>().unwrap_or(0) as i64;
            if step == 0 { self.stop("for /l: zero step",st); return; }
            while (step > 0 && i <= end) || (step < 0 && i >= end) {
                self.line(self.for_body(body.as_str(), first, &vec![format!("{}", i)]).as_str(), st);
                if st.next != ON { return; }
                i += step;
            }
            return;
        }
        let mut rows: Vec<String> = Vec::new();
        let mut delim = " \t".to_string();
        let mut token = "1".to_string();
        let mut skip: usize = 0;
        let mut eol = ";".to_string();
        if kind == "/f" {
            let mut usebackq = false;
            if n > 3 {
                for opt in head[1].trim_matches('"').split_whitespace() {
                    let (key, value) = opt.split_once('=').unwrap_or((opt, ""));
                    match key.to_lowercase().as_str() {
                        "delims" => delim = value.to_string(),
                        "tokens" => token = value.to_string(),
                        "skip" => skip = value.parse::<usize>().unwrap_or(0),
                        "eol" => eol = value.chars().take(1).collect::<String>(),
                        "usebackq" => usebackq = true,
                        _ => { self.stop("for /f: unknown option", st); return; }
                    }
                }
            }
            let source = if list.len() >= 2 && ((usebackq && list.starts_with("`")) || (!usebackq && list.starts_with("'"))) {
                let cmd = format!("/c {}", &list[1..list.len()-1]);
                let mut sub = std::process::Command::new(self.me.as_str());
                sub.args(["cmd-c", "--bottle-path", self.bottle.as_str(), "--cwd", ".", cmd.as_str()]);
                match sub.output() { Ok(o) => String::from_utf8_lossy(&o.stdout).to_string(), Err(_) => String::new() }
            } else if list.len() >= 2 && ((!usebackq && list.starts_with("\"")) || (usebackq && list.starts_with("'"))) {
                list[1..list.len()-1].to_string()
            } else {
                let mut s = String::new();
                for v in &values {
                    if let Ok(data) = std::fs::read_to_string(self.device(v.trim_matches('"')).as_str()) { s.push_str(data.as_str()); s.push('\n'); }
                }
                s
            };
            rows = source.split('\n').skip(skip).map(|v| v.trim_end_matches('\r').to_string()).filter(|v| !v.is_empty()).collect::<Vec<String>>();
        } else if kind == "/r" || (kind == "/d" && n > 3 && head[1].to_lowercase() == "/r") {
            let mut dirs = false;
            let mut root = std::env::current_dir().to_string();
            for option in &head[..n-2] {
                if option.to_lowercase() == "/d" { dirs = true; }
                else if option.to_lowercase() != "/r" { root = self.host(option.trim_matches('"')); }
            }
            rows = self.recursive_rows(root.as_str(), &values, dirs);
        } else {
            for v in &values {
                let raw = v.trim_matches('"').to_string();
                if !raw.contains('*') && !raw.contains('?') { rows.push(v.clone()); continue; }
                let at = raw.rfind(|c: char| c == '\\' || c == '/').map(|i| i+1).unwrap_or(0);
                let dir = if at == 0 { ".".to_string() } else { self.host(&raw[..at]) };
                if let Ok(entries) = std::fs::read_dir(dir.as_str()) {
                    for entry in entries.filter_map(|e| e.ok()) {
                        let name = entry.file_name().to_string_lossy().to_string();
                        if entry.path().is_dir() == (kind == "/d") && wildcard(&raw[at..],name.as_str()) { rows.push(format!("{}{}",&raw[..at],name)); }
                    }
                }
            }
        }
        let Some(fields) = token_list(token.as_str()) else { self.stop("for /f: invalid tokens", st); return; };
        for row in &rows {
            let values = if kind == "/f" { token_values(row.as_str(), delim.as_str(), eol.as_str(), &fields) } else { vec![row.clone()] };
            if values.is_empty() { continue; }
            self.line(self.for_body(body.as_str(), first, &values).as_str(), st);
            if st.next != ON { return; }
        }
    }

    /// Ends everything, for what this shell cannot do: going on would do something else than what was written.
    fn stop(&self, why: &str, st: &mut State) {
        eprintln!("picosoft: {}", why);
        st.code = 1;
        st.next = END_ALL;
    }

    fn condition(&self, text: &str, st: &mut State) {
        let cut = text.find('(').unwrap_or(text.len());
        let expanded = format!("{}{}",self.late(&text[..cut],st),&text[cut..]);
        let text = expanded.as_str();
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
                if let Some(at) = equality(rest.as_str()) {
                    let a = rest[..at].trim().to_string();
                    let right = rest[at+2..].trim_start().to_string();
                    let b = first_word(right.as_str());
                    let body = right[b.len()..].trim_start().to_string();
                    (if fold { a.to_lowercase() == b.to_lowercase() } else { a == b }, body)
                } else {
                    let left = first_word(rest.as_str());
                    let (op, tail) = first_of(r.as_str());
                    let right = first_word(tail.as_str());
                    let Some(pass) = compare(left.as_str(), op.as_str(), right.as_str(), fold) else {
                        self.stop("if: unknown comparison", st); return;
                    };
                    (pass, tail[right.len()..].trim_start().to_string())
                }
            }
        };
        if body.starts_with("(") {
            if let Some(end) = block_end(body.as_str()) {
                let (word,other) = first_of(&body[end+1..]);
                if is != not { self.line(&body[1..end],st); }
                else if word.to_lowercase() == "else" { self.line(other.as_str(),st); }
            }
            return;
        }
        if is != not { self.line(body.trim_start_matches('@'), st); }
    }

    /// `set`: gives, takes away or shows variables, or computes with /a. None: this shell cannot do it.
    fn set(&self, s: &Step, st: &mut State) -> Option<i32> {
        let mut text = first_of(s.raw.as_str()).1;
        let kind = text.to_lowercase();
        if kind.starts_with("/p") {
            let spec = text[2..].trim_start().trim_matches('"').to_string();
            let Some((key, prompt)) = spec.split_once('=') else { return Some(1); };
            if key.is_empty() || say(s, prompt.to_string(), self.drive.as_str()) != 0 { return Some(1); }
            let _ = std::io::stdout().flush();
            let mut line = String::new();
            let n = if s.input.is_empty() { std::io::stdin().read_line(&mut line) } else {
                let Ok(f) = std::fs::File::open(self.device(s.input.as_str()).as_str()) else { return Some(1); };
                let mut reader = BufReader::new(f);
                reader.read_line(&mut line)
            };
            let value = line.trim_end_matches('\n').trim_end_matches('\r');
            if n.unwrap_or(0) == 0 || value.is_empty() { return Some(1); }
            assign(key, value);
            return Some(0);
        }
        if kind.starts_with("/a") {
            let mut sum = Arithmetic { c: text[2..].replace("\"", "").chars().collect(), at: 0, code: st.code, drive: self.drive.clone() };
            return match sum.all() {
                // Only a command that is not in a batch file shows the result.
                Ok(n) => Some(if st.depth == 0 { say(s, format!("{}", n), self.drive.as_str()) } else { 0 }),
                Err(code) => { eprintln!("{}\r", wrong_sum(code)); Some(code) }
            };
        }
        // Quotation marks around it all are not part of it, nor is what follows them.
        if text.starts_with("\"") {
            text = text[1..].to_string();
            if let Some(end) = text.rfind('"') { text = text[..end].to_string(); }
            text = text.trim_start().to_string();
        }
        if text.starts_with("=") || text.starts_with("/") { eprintln!("The syntax of the command is incorrect.\r"); return Some(1); }
        if let Some((k, v)) = text.split_once('=') { assign(k, v); return Some(0); }
        let start = text.trim_end().to_lowercase();
        let mut lines: Vec<String> = Vec::new();
        for (k, v) in std::env::vars() { if !k.starts_with("PICOSOFT_") && k.to_lowercase().starts_with(start.as_str()) { lines.push(format!("{}={}\r\n", k, v)); } }
        if lines.is_empty() && !start.is_empty() { eprintln!("Environment variable {} not defined\r", text.trim_end()); return Some(1); }
        lines.sort();
        Some(say(s, lines.join(""), self.drive.as_str()))
    }

    /// `setlocal`: the variables and the folder go back at `endlocal` or at the end of the batch file. Nothing outside one.
    fn local(&self, options: &Vec<String>, st: &mut State) -> Option<i32> {
        if st.depth == 0 { return Some(0); }
        let mut delayed = st.delayed;
        for o in options {
            match o.to_lowercase().as_str() {
                "enabledelayedexpansion" => { delayed = true; }
                "disabledelayedexpansion" => { delayed = false; }
                "enableextensions" => {}
                "disableextensions" => { self.stop("`setlocal disableextensions` is not supported by the built-in command shell", st); return None; }
                _ => { eprintln!("The syntax of the command is incorrect.\r"); return Some(1); }
            }
        }
        let dir = match std::env::current_dir() { Ok(d) => d.to_string_lossy().to_string(), Err(e) => { self.stop(format!("cannot read the current folder: {}", e).as_str(), st); return None; } };
        st.locals.push(Local { vars: std::env::vars().into_iter().collect::<Vec<(String, String)>>(), dir: dir, delayed: st.delayed });
        st.delayed = delayed;
        Some(0)
    }

    /// Runs one command. False: nothing after it on its line runs.
    fn one(&self, s: &Step, st: &mut State) -> bool {
        if s.words.is_empty() { return true; }
        let name = s.words[0].to_lowercase().trim_start_matches('@').to_string();
        let rest: Vec<String> = s.words[1..].to_vec();
        let is_switch = |w: &str| {
            let l = w.to_lowercase();
            matches!(l.as_str(), "/s" | "/q" | "/f" | "/d" | "/b" | "/y" | "/-y" | "/p" | "/a" | "/w" | "/l" | "/v" | "/n" | "/k")
                && !std::path::Path::new(w).exists()
        };
        let files: Vec<String> = rest.iter().filter(|w| !is_switch(w.as_str())).cloned().collect::<Vec<String>>();
        let trimmed = s.raw.trim_start();
        let after = trimmed.find(|c: char| c == ' ' || c == '\t').map(|i| trimmed[i + 1..].to_string()).unwrap_or(String::new());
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
            "rem" | "cls" | "chcp" | "title" | "color" => 0,
            "setlocal" => match self.local(&rest, st) { Some(code) => code, None => { return false; } },
            "endlocal" => { if let Some(l) = st.locals.pop() { restore(&l); st.delayed = l.delayed; } 0 }
            "set" => match self.set(s, st) { Some(code) => code, None => { return false; } },
            "cd" | "chdir" => {
                if has(1) { attempt(std::env::set_current_dir(self.host(files[0].as_str()).as_str()).is_ok()) }
                else { say(s, format!("{}\r\n", here(self.drive.as_str())), self.drive.as_str()) }
            }
            "find" | "findstr" | "more" => {
                let mut input = String::new();
                if s.input.is_empty() {
                    loop {
                        let mut line = String::new();
                        if std::io::stdin().read_line(&mut line).unwrap_or(0) == 0 { break; }
                        input.push_str(line.as_str());
                    }
                } else { input = std::fs::read_to_string(self.device(s.input.as_str()).as_str()).unwrap_or(String::new()); }
                let ignore = rest.iter().any(|w| w.to_lowercase() == "/i");
                let invert = rest.iter().any(|w| w.to_lowercase() == "/v");
                let needle = rest.iter().find(|w| !w.starts_with("/")).cloned().unwrap_or(String::new());
                let mut out = String::new();
                for line in input.lines() {
                    if name == "more" || (if ignore { line.to_lowercase().contains(needle.to_lowercase().as_str()) } else { line.contains(needle.as_str()) }) != invert {
                        out.push_str(line.trim_end_matches('\r')); out.push_str("\r\n");
                    }
                }
                let empty = out.is_empty();
                let result = say(s,out,self.drive.as_str());
                if empty && name != "more" { 1 } else { result }
            }
            "type" => {
                if !has(1) { attempt(false) } else {
                    match std::fs::read_to_string(self.device(files[0].as_str()).as_str()) { Ok(t) => say(s, t, self.drive.as_str()), Err(_) => attempt(false) }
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
            "rmdir" | "rd" => {
                let recursive = rest.iter().any(|w| w.to_lowercase() == "/s");
                attempt(has(1) && files.iter().all(|f| {
                    let p = self.host(f.as_str());
                    if recursive { std::fs::remove_dir_all(p.as_str()).is_ok() } else { std::fs::remove_dir(p.as_str()).is_ok() }
                }))
            }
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
    let text = if line.starts_with("/pipe ") { text } else { expand(text.as_str(), false, |n| variable(n, 0, shell.drive.as_str())) };
    let mut st = State { code: 0, last: 0, next: ON, label: String::new(), echo: true, depth: 0, args: vec![String::new()], file: String::new(), locals: Vec::new(), delayed: false };
    st.delayed = line.to_lowercase().starts_with("/v:on ") || line.to_lowercase().starts_with("/pipe /v:on ");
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
    assert_eq!(parse("a | b").unwrap()[1].join,"|".to_string());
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

#[test]
fn computes_like_set_a() {
    let sum = |t: &str| Arithmetic { c: t.chars().collect(), at: 0, code: 7, drive: "/".to_string() }.all();
    for (t, n) in [("1+2", 3), ("2+3*4", 14), ("(2+3)*4", 20), ("10-3-2", 5), ("-7/2", -3), ("-7%3", -1), ("1<<4|3", 19), ("-8>>1", -4), ("6&3^1", 3), ("~0", -1), ("!5+!0", 1), ("0x1F + 010", 39), ("2147483647+1", -2147483648), ("errorlevel*2", 14), ("PS_SUM_NONE+1", 1), ("1,2", 2)].iter() {
        assert_eq!(sum(*t), Ok(*n as i64));
    }
    assert_eq!(sum("PS_SUM_A=PS_SUM_B=5, PS_SUM_A+=2, PS_SUM_B<<=1, PS_SUM_A*PS_SUM_B"), Ok(70));
    assert_eq!(std::env::var("PS_SUM_A").unwrap(), "7".to_string());
    for (t, code) in [("1/0", BY_ZERO), ("1+", NO_OPERAND), ("", NO_OPERAND), ("1 2", NO_OPERATOR), ("(1", NO_PARENTHESIS), ("1)", NO_PARENTHESIS), ("08", NO_NUMBER), ("5x", NO_NUMBER), ("2147483648", TOO_LARGE), ("3=4", NO_OPERATOR)].iter() {
        assert_eq!(sum(*t), Err(*code));
    }
}

#[test]
fn joins_lines_at_a_caret() {
    assert!(continues("echo a ^") && continues("rem^") && continues("echo \"a\" ^^^"));
    assert!(!continues("echo a ^^") && !continues("echo \"a ^") && !continues("rem a b ^") && !continues("echo a ^ "));
}

/// Runs a batch file in a folder of its own: its code, what it wrote to out.txt, and whether it ended everything.
fn tried(name: &str, text: &str) -> (i32, String, bool) {
    let dir = format!("{}/picosoft-cmd-{}-{}", std::env::temp_dir().to_string_lossy().trim_end_matches('/'), std::process::id(), name);
    let _ = std::fs::remove_dir_all(dir.as_str());
    std::fs::create_dir_all(dir.as_str()).unwrap();
    let file = format!("{}/t.bat", dir);
    std::fs::write(file.as_str(), text.replace("OUT", format!("\"{}/out.txt\"", dir).as_str()).replace("DIR", dir.as_str()).replace("\n", "\r\n").as_str()).unwrap();
    let shell = Shell { drive: dir.clone(), bottle: dir.clone(), me: String::new() };
    let mut st = State { code: 0, last: 0, next: ON, label: String::new(), echo: false, depth: 0, args: vec![String::new()], file: String::new(), locals: Vec::new(), delayed: false };
    let code = shell.batch(file.as_str(), vec!["t.bat".to_string()], "", &mut st);
    let out = std::fs::read_to_string(format!("{}/out.txt", dir).as_str()).unwrap_or("none".to_string());
    let _ = std::fs::remove_dir_all(dir.as_str());
    (code, out.replace("\r\n", "|"), st.next == END_ALL)
}

#[test]
fn batch_files_set_variables() {
    let (code, out, _) = tried("set", "set \"PS_T_A=b c\" ignored\nset PS_T_Q=\"q r\"\necho [%PS_T_A%] %PS_T_Q%>OUT\nset ps_t_a=d\necho %PS_T_A%>>OUT\nset PS_T_A>>OUT\nset PS_T_A=\nif not defined PS_T_A echo gone>>OUT\nset \"PS_T_Q=\"\necho [%PS_T_Q%]>>OUT\nset /a PS_T_N=1+2\nset /a \"PS_T_N<<=2\"\necho %PS_T_N%>>OUT\nset PS_T_A || echo no>>OUT\nset /a 1/0 || echo zero>>OUT\n");
    assert_eq!(out, "[b c] \"q r\"|d|PS_T_A=d|gone|[]|12|no|zero|".to_string());
    assert_eq!(code, BY_ZERO);
}

#[test]
fn batch_files_keep_setlocal_to_themselves() {
    let (code, out, _) = tried("local", "set PS_L=1\ncall :sub\necho %PS_L% %PS_L_NEW%.>>OUT\nsetlocal\nset PS_L=3\nendlocal\nendlocal\necho %PS_L%.>>OUT\nmkdir DIR/in\nsetlocal enableextensions\ncd DIR/in\nendlocal\nif not exist DIR/in/x cd>>OUT\nexit /b 4\n:sub\nsetlocal\nset PS_L=2\nset PS_L_NEW=x\necho %PS_L%.>>OUT\nexit /b 0\n");
    assert_eq!(code, 4);
    assert!(out.starts_with("2.|1 .|1.|") && !out.contains("\\in|"));
    let (code, out, ended) = tried("delayed", "setlocal enabledelayedexpansion\necho a>OUT\necho !PS_L!>>OUT\necho next>>OUT\n");
    assert!(code == 0 && !ended && out == "a|1|next|");
    let (_, out, ended) = tried("ask", "echo a b>DIR/in\nset /p PS_L=<DIR/in\nset /p PS_L=<nul || echo [%PS_L%]>OUT\n");
    assert!(!ended && out == "[a b]|");
}

#[test]
fn batch_files_join_lines_and_read_nul() {
    let (code, out, _) = tried("join", "echo one ^\n  two ^\n& three>OUT\nrem a | b \" ^\necho four>>OUT\nif 1==1 ^\necho five>>OUT\n");
    assert!(code == 0 && out == "one   two & three|four|five|");
    let (code, out, _) = tried("nul", "echo x>OUT\ntype nul > OUT\n");
    assert!(code == 0 && out.is_empty());
    let (code, out, _) = tried("nul2", "type NUL >OUT && echo y>>OUT\n");
    assert!(code == 0 && out == "y|");
}

#[test]
fn rmdir_recursive_and_redir_edge() {
    let steps = parse("echo hi > 1>foo").unwrap();
    assert_eq!(steps.len(), 1);
    assert_eq!(steps[0].out, "foo".to_string());
    let (code, out, _) = tried("rmdirsq", "mkdir DIR/tree/sub\necho x>DIR/tree/sub/f.txt\nrmdir /s /q DIR/tree\nif not exist DIR/tree echo gone>OUT\n");
    assert_eq!(code, 0);
    assert_eq!(out, "gone|".to_string());
}

#[test]
fn cmd_substitutions_and_comparisons() {
    assert_eq!(portion("Ab-AB-Ab", "aB=x"), "x-x-x".to_string());
    assert_eq!(portion("prefix:ab:AB", "*aB=Z"), "Z:AB".to_string());
    assert_eq!(portion("foo", "*no=Z"), "foo".to_string());
    let (_, out, _) = tried("cmp", "if\t10 gtr 2 echo ten>OUT\nif /i \"a b\" EQU \"A B\" echo fold>>OUT\nif \"x==y\"==\"x==y\" echo quoted>>OUT\nif not 1 geq 2 echo less>>OUT\n");
    assert_eq!(out, "ten|fold|quoted|less|".to_string());
    assert!(wildcard("tool*.*", "Tool") && !wildcard("file*.txt", "file"));
}

#[test]
fn batch_token_ranges_and_remainder() {
    let (_, out, _) = tried("range", "for /f \"tokens=2-3,* delims=: eol=#\" %%a in (\"x:one:two::three:four\") do echo %%a+%%b+%%c>OUT\n");
    assert_eq!(out, "one+two+three:four|".to_string());
    assert!(token_values("  #no", " ", "#", &token_list("*").unwrap()).is_empty());
    assert!(token_list("1-33").is_none() && token_list("3-1").is_none());
}

#[test]
fn recursive_for_and_variable_modifiers() {
    let (_, out, _) = tried("tree", "mkdir DIR/tree/sub\necho text>DIR/tree/sub/Note.txt\nfor /r \"DIR/tree\" %%i in (*.TXT) do echo %%~ni:%%~xi>OUT\nfor %%x in (\"file one.ext\") do echo %%~nx>>OUT\n");
    assert_eq!(out, "Note:.txt|file one|".to_string());
}
