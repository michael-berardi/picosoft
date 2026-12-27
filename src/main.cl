// SPDX-License-Identifier: Apache-2.0
// PicoSoft: runs Windows programs on macOS and Linux.

mod bottle;
mod cmd;
mod linack_bridge;
mod paths;
mod pe;
mod registry;
mod update;

use serde_json::{json, Value};
use std::process::{Command, Stdio};

extern "C" {
    #[axiom]
    fn ps_run_json(settings: String) -> i64;
    #[axiom]
    fn ps_api_status(dll: String, name: String) -> i64;
    #[axiom]
    fn ps_api_total() -> i64;
    #[axiom]
    fn ps_tell_exit(code: i64) -> i64;
    #[axiom]
    fn ps_can_run_arm64() -> i64;
    #[axiom]
    fn ps_gui_present() -> i64;
}

const HELP: &str = "PicoSoft runs Windows programs on macOS and Linux.

  picosoft run [options] <app.exe> [arguments]
      --bottle <name>        use this bottle (default: default)
      --backend <which>      auto, native or linack (default: auto)
      --gui | --headless     show windows, or draw them in memory only
      --mute-audio           request silent execution (currently always silent)
      --screenshot <file>    save the program's window as a PNG file
      --timeout <ms>         stop the program after this time, with exit code 124
      --cwd <folder>         start in this folder
      --lf                   write line ends as LF instead of CR LF
      -e <NAME=VALUE>        set an environment variable
  picosoft inspect [--json] <file>          describe a program or library, and what it needs
  picosoft test [--json] [--timeout <ms>] <file or folder>...
                                            run programs and report which succeed
  picosoft bottle create|inspect|delete|reset <name>
  picosoft bottle list
  picosoft reg [--bottle <name>] list [key]
  picosoft reg [--bottle <name>] query <key> [value]
  picosoft reg [--bottle <name>] set <key> <value> <type> <data>
  picosoft reg [--bottle <name>] delete <key> [value]
  picosoft path [--bottle <name>] <path>    translate between Windows and host paths
  picosoft doctor [--json]                  check this installation
  picosoft gc [--days <n>] [--dry-run]      remove old temporary files from all bottles
  picosoft update [--check | --skip | --auto on|off|status | --rollback]
  picosoft --version | --help";

struct Run {
    bottle: String,
    bottle_path: String,
    backend: String,
    cmdline: String,
    has_cmdline: bool,
    search: bool,
    gui: bool,
    headless: bool,
    lf: bool,
    screenshot: String,
    timeout: i64,
    cwd: String,
    env: Vec<String>,
    exe: String,
    args: Vec<String>,
}

fn parse_run(args: &[String]) -> Result<Run, String> {
    let mut r = Run {
        bottle: "default".to_string(), bottle_path: String::new(), backend: "auto".to_string(), cmdline: String::new(), has_cmdline: false, search: false, gui: false, headless: false, lf: false,
        screenshot: String::new(), timeout: 0, cwd: String::new(), env: Vec::new(), exe: String::new(), args: Vec::new(),
    };
    let mut i: usize = 0;
    while i < args.len() {
        let a = args[i].clone();
        if !a.starts_with("-") || a == "-" {
            r.exe = a;
            r.args = args[i + 1..].to_vec();
            break;
        }
        i += 1;
        match a.as_str() {
            "--gui" => { r.gui = true; continue; }
            "--headless" => { r.headless = true; continue; }
            "--mute-audio" => { continue; } // No audio backend.
            "--lf" => { r.lf = true; continue; }
            "--search" => { r.search = true; continue; }
            "--bottle" | "--bottle-path" | "--backend" | "--cmdline" | "--screenshot" | "--timeout" | "--cwd" | "-e" | "--env" => {}
            _ => { return Err(format!("unknown option for run: {}", a)); }
        }
        if i >= args.len() { return Err(format!("{} needs a value", a)); }
        let v = args[i].clone();
        i += 1;
        match a.as_str() {
            "--bottle" => { r.bottle = v; }
            "--bottle-path" => { r.bottle_path = v; }
            "--backend" => { r.backend = v; }
            "--cmdline" => { r.cmdline = v; r.has_cmdline = true; }
            "--screenshot" => { r.screenshot = paths::absolute(v.as_str())?; }
            "--timeout" => {
                r.timeout = match v.parse::<i64>() { Ok(n) if n > 0 && n <= 2000000000 => n, _ => { return Err(format!("--timeout needs a number of milliseconds, not {}", v)); } };
            }
            "--cwd" => { r.cwd = v; }
            _ => {
                if !v.contains("=") || v.starts_with("=") { return Err(format!("-e needs NAME=VALUE, not {}", v)); }
                r.env.push(v);
            }
        }
    }
    if r.exe.is_empty() { return Err("run needs a program, for example: picosoft run app.exe".to_string()); }
    if r.gui && r.headless { return Err("--gui and --headless do not go together".to_string()); }
    if r.backend != "auto" && r.backend != "native" && r.backend != "linack" { return Err(format!("unknown backend: {} (use auto, native or linack)", r.backend)); }
    Ok(r)
}

fn is_file(p: &str) -> bool { std::path::Path::new(p).is_file() }

/// The program's file on this computer, with links resolved so that its libraries are found beside it.
fn locate(name: &str, drive: &str, search: bool) -> Result<String, String> {
    if is_file(name) { return paths::absolute(update::resolve_exe(name).as_str()); }
    let host = paths::to_host(name, drive)?;
    let mut tries: Vec<String> = vec![host.clone(), format!("{}.exe", host)];
    if search || !name.contains("/") && !name.contains("\\") {
        tries.push(format!("{}/windows/system32/{}", drive, host));
        tries.push(format!("{}/windows/system32/{}.exe", drive, host));
    }
    if search {
        for d in std::env::var("PATH").unwrap_or(String::new()).split(';') {
            if let Ok(h) = paths::to_host(d, drive) {
                tries.push(format!("{}/{}", h, host));
                tries.push(format!("{}/{}.exe", h, host));
            }
        }
    }
    for t in &tries {
        if let Some(file) = paths::program_file(t.as_str()) { return paths::absolute(update::resolve_exe(file.as_str()).as_str()); }
    }
    if std::path::Path::new(host.as_str()).is_dir() { return Err(format!("{} is a folder, not a program", name)); }
    if search { return Err(format!("'{}' is not recognized as an internal or external command, operable program or batch file.", name)); }
    Err(format!("there is no program {}", name))
}

fn myself() -> Result<String, String> {
    match std::env::current_exe() { Ok(p) => Ok(p.display().to_string()), Err(e) => Err(format!("cannot locate the running program: {}", e)) }
}

fn native_runs(machine: u64) -> bool {
    machine == pe::X86 || machine == pe::X64 || (machine == pe::ARM64 && unsafe { ps_can_run_arm64() } == 1)
}

fn run(args: &[String]) -> Result<i32, String> {
    let r = parse_run(args)?;
    let child = !r.bottle_path.is_empty();
    let dir = if child { r.bottle_path.clone() } else { bottle::open(r.bottle.as_str())? };
    // Without links, as the system reports the current folder: otherwise a folder on C: looks like one on Z:.
    let dir = std::fs::canonicalize(dir.as_str()).map(|p| p.display().to_string()).unwrap_or(dir);
    let exe = locate(r.exe.as_str(), bottle::drive_c(dir.as_str()).as_str(), r.search)?;
    if !r.cwd.is_empty() {
        let to = paths::to_host(r.cwd.as_str(), bottle::drive_c(dir.as_str()).as_str())?;
        if let Err(e) = std::env::set_current_dir(to.as_str()) { return Err(format!("cannot start in {}: {}", r.cwd, e)); }
    }
    let machine = pe::machine_of(exe.as_str()).map_err(|e| format!("{}: {}", exe, e))?;
    if r.backend == "linack" || (r.backend == "auto" && !native_runs(machine)) {
        if r.backend == "auto" {
            if let Some(why) = linack_bridge::missing() {
                return Err(format!("{} is for {} processors, which the native engine does not run, and the linack backend is not available: {}", exe, pe::machine_name(machine), why));
            }
        }
        return linack_bridge::run(&linack_bridge::Job { exe: exe, args: r.args.clone(), env: r.env.clone(), cwd: update::resolve_exe(".") });
    }
    if !native_runs(machine) {
        return Err(format!("{} is for {} processors, which the native engine does not run", exe, pe::machine_name(machine)));
    }
    if !child { update::notice_before_run(); }
    let mut settings = json!({
        "exe": exe, "bottle": dir, "bottle_name": r.bottle, "self": myself()?, "backend": r.backend, "gui": r.gui, "headless": r.headless, "lf": r.lf,
        "guest_env": std::env::var("PICOSOFT_GUEST_ENV").is_ok(), "timeout_ms": r.timeout, "args": r.args, "env": r.env,
    });
    if !r.screenshot.is_empty() { settings["screenshot"] = json!(r.screenshot); }
    if r.has_cmdline { settings["cmdline"] = json!(r.cmdline); }
    // The program takes over this process and ends it with its own exit code.
    Ok(unsafe { ps_run_json(format!("{}", settings)) } as i32)
}

fn missing_functions(image: &pe::Image) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    for i in &image.imports {
        for f in &i.functions {
            if !f.starts_with("#") && unsafe { ps_api_status(i.dll.clone(), f.clone()) } == 2 { out.push(format!("{} from {}", f, i.dll)); }
        }
    }
    out
}

fn inspect(args: &[String]) -> Result<i32, String> {
    let as_json = args.iter().any(|a| a == "--json");
    let files: Vec<String> = args.iter().filter(|a| *a != "--json").cloned().collect::<Vec<String>>();
    if files.len() != 1 || files[0].starts_with("-") { return Err("usage: picosoft inspect [--json] <file>".to_string()); }
    let image = pe::load(files[0].as_str())?;
    let missing = missing_functions(&image);
    let runs = if image.machine == "x86" || image.machine == "x86_64" || (image.machine == "arm64" && unsafe { ps_can_run_arm64() } == 1) { "native" } else { "linack" };
    if as_json {
        let mut v = pe::to_json(&image);
        v["file"] = json!(files[0]);
        v["backend"] = json!(runs);
        v["missing_functions"] = json!(missing);
        println!("{}", serde_json::to_string_pretty(&v).unwrap_or(String::new()));
        return Ok(0);
    }
    println!("{}", files[0]);
    println!("  {} {} {}, {} subsystem, linker {}", image.format, image.machine, image.kind, image.subsystem, image.linker);
    println!("  base {}, entry {}, {} bytes in memory, {} relocations", image.image_base, image.entry_point, image.image_size, image.relocations);
    for s in &image.sections { println!("  section {:<8} {:>9} bytes  {}", s.name, s.size, s.flags); }
    for i in &image.imports { println!("  uses {} functions from {}", i.functions.len(), i.dll); }
    if !image.exports.is_empty() { println!("  offers {} functions: {}{}", image.exports.len(), image.exports[..image.exports.len().min(8)].join(", "), if image.exports.len() > 8 { ", ..." } else { "" }); }
    for (k, v) in &image.version { println!("  {}: {}", k, v); }
    println!("  backend: {}", runs);
    for m in &missing { println!("  not provided by PicoSoft: {}", m); }
    Ok(0)
}

fn collect(path: &str, out: &mut Vec<String>) -> Result<(), String> {
    if is_file(path) { out.push(path.to_string()); return Ok(()); }
    let entries = std::fs::read_dir(path).map_err(|e| format!("cannot read {}: {}", path, e))?;
    let mut names: Vec<String> = entries.filter_map(|e| e.ok()).map(|e| e.file_name().to_string_lossy().to_string()).filter(|n| n.to_lowercase().ends_with(".exe")).collect::<Vec<String>>();
    names.sort();
    for n in names { out.push(format!("{}/{}", path.trim_end_matches('/'), n)); }
    Ok(())
}

/// Runs each program without windows. It passes with exit code 0 and, when <name>.expected lies beside it, with that output.
fn test(args: &[String]) -> Result<i32, String> {
    let mut as_json = false;
    let mut timeout = "60000".to_string();
    let mut files: Vec<String> = Vec::new();
    let mut i: usize = 0;
    while i < args.len() {
        if args[i] == "--json" { as_json = true; }
        else if args[i] == "--timeout" && i + 1 < args.len() { i += 1; timeout = args[i].clone(); }
        else if args[i].starts_with("-") { return Err(format!("unknown option for test: {}", args[i])); }
        else { collect(args[i].as_str(), &mut files)?; }
        i += 1;
    }
    if files.is_empty() { return Err("test found no programs; usage: picosoft test <file or folder>...".to_string()); }
    let me = myself()?;
    let mut results: Vec<Value> = Vec::new();
    let mut failed: usize = 0;
    for f in &files {
        let started = std::time::Instant::now();
        let o = match Command::new(me.as_str()).args(["run", "--headless", "--mute-audio", "--lf", "--timeout", timeout.as_str(), f.as_str()]).stdin(Stdio::null()).output() { Ok(o) => o, Err(e) => { return Err(format!("cannot start {}: {}", me, e)); } };
        let ms = started.elapsed().as_millis() as u64;
        let code = o.status.code().unwrap_or(-1);
        let out = String::from_utf8_lossy(&o.stdout).to_string();
        let want = std::fs::read_to_string(format!("{}.expected", &f[..f.len().saturating_sub(4)]).as_str());
        let why = if code != 0 { format!("exit code {}", code) } else if want.is_ok_and(|w| w != out) { "the output differs from the expected file".to_string() } else { String::new() };
        if !why.is_empty() { failed += 1; }
        if as_json { results.push(json!({"file": f, "ok": why.is_empty(), "exit_code": code, "ms": ms, "reason": why})); continue; }
        println!("{} {} ({} ms){}", if why.is_empty() { "ok  " } else { "FAIL" }, f, ms, if why.is_empty() { String::new() } else { format!(": {}", why) });
        if !why.is_empty() { for l in format!("{}{}", out, String::from_utf8_lossy(&o.stderr)).lines().take(20) { println!("     {}", l); } }
    }
    if as_json { println!("{}", serde_json::to_string_pretty(&json!({"passed": files.len() - failed, "failed": failed, "results": results})).unwrap_or(String::new())); }
    else { println!("{} passed, {} failed", files.len() - failed, failed); }
    Ok(if failed == 0 { 0 } else { 1 })
}

fn size(bytes: u64) -> String {
    if bytes < 10240 { format!("{} bytes", bytes) } else if bytes < 10485760 { format!("{} KB", bytes / 1024) } else { format!("{} MB", bytes / 1048576) }
}

fn bottles(args: &[String]) -> Result<i32, String> {
    let what = if args.is_empty() { "" } else { args[0].as_str() };
    if what == "list" && args.len() == 1 {
        for n in bottle::names() { println!("{}", n); }
        return Ok(0);
    }
    if args.len() != 2 { return Err("usage: picosoft bottle list | create <name> | inspect <name> | delete <name> | reset <name>".to_string()); }
    let name = args[1].as_str();
    match what {
        "create" => println!("created {}", bottle::create(name)?),
        "inspect" => println!("{}", serde_json::to_string_pretty(&bottle::inspect(name)?).unwrap_or(String::new())),
        "delete" => { bottle::delete(name)?; println!("deleted {}", name); }
        "reset" => { bottle::reset(name)?; println!("reset {}", name); }
        _ => { return Err(format!("unknown bottle command: {}", what)); }
    }
    Ok(0)
}

/// Splits off `--bottle <name>` and opens that bottle.
fn with_bottle(args: &[String]) -> Result<(String, Vec<String>), String> {
    let mut name = "default".to_string();
    let mut rest: Vec<String> = Vec::new();
    let mut i: usize = 0;
    while i < args.len() {
        if args[i] == "--bottle" && rest.len() < 2 {
            if i + 1 >= args.len() { return Err("--bottle needs a name".to_string()); }
            name = args[i + 1].clone();
            i += 2;
            continue;
        }
        rest.push(args[i].clone());
        i += 1;
    }
    Ok((bottle::open(name.as_str())?, rest))
}

fn reg(args: &[String]) -> Result<i32, String> {
    let (dir, a) = with_bottle(args)?;
    let what = if a.is_empty() { "" } else { a[0].as_str() };
    let n = a.len();
    if what == "list" && n <= 2 {
        for k in registry::keys(&registry::load(dir.as_str())?, if n == 2 { a[1].as_str() } else { "" })? { println!("{}", k); }
        return Ok(0);
    }
    if what == "query" && (n == 2 || n == 3) {
        let values = registry::get(&registry::load(dir.as_str())?, a[1].as_str())?;
        if n == 3 {
            let Some(v) = registry::value(&values, a[2].as_str()) else { return Err(format!("there is no value {} in {}", a[2], a[1])); };
            println!("{}", registry::show(&v));
            return Ok(0);
        }
        if let Some(m) = values.as_object() { for (k, v) in m { println!("{}  {}", if k.is_empty() { "(Default)" } else { k.as_str() }, registry::show(v)); } }
        return Ok(0);
    }
    if what == "set" && n == 5 {
        let v = registry::encode(a[3].as_str(), a[4].as_str())?;
        registry::change(dir.as_str(), |r| registry::set(r, a[1].as_str(), a[2].as_str(), v.clone()))?;
        return Ok(0);
    }
    if what == "delete" && (n == 2 || n == 3) {
        registry::change(dir.as_str(), |r| registry::remove(r, a[1].as_str(), if n == 3 { a[2].as_str() } else { "" }))?;
        return Ok(0);
    }
    Err("usage: picosoft reg [--bottle <name>] list [key] | query <key> [value] | set <key> <value> <type> <data> | delete <key> [value]".to_string())
}

fn path(args: &[String]) -> Result<i32, String> {
    let (dir, a) = with_bottle(args)?;
    if a.len() != 1 { return Err("usage: picosoft path [--bottle <name>] <path>".to_string()); }
    let drive = bottle::drive_c(dir.as_str());
    println!("{}", if paths::has_drive(a[0].as_str()) { paths::to_host(a[0].as_str(), drive.as_str())? } else { paths::to_windows(paths::absolute(a[0].as_str())?.as_str(), drive.as_str()) });
    Ok(0)
}

fn doctor(args: &[String]) -> Result<i32, String> {
    let as_json = args.iter().any(|a| a == "--json");
    let opened = bottle::open("default").and_then(|d| registry::load(d.as_str()).map(|_| d.clone()));
    let linack = linack_bridge::missing();
    let arm = unsafe { ps_can_run_arm64() } == 1;
    let windows = unsafe { ps_gui_present() } == 1;
    let functions = unsafe { ps_api_total() };
    let ok = opened.is_ok();
    if as_json {
        println!("{}", serde_json::to_string_pretty(&json!({
            "version": update::VERSION, "os": std::env::consts::OS, "arch": std::env::consts::ARCH, "runs_x86": true, "runs_x86_64": true, "runs_arm64": arm, "host_windows": windows,
            "functions": functions, "default_bottle": match &opened { Ok(d) => d.clone(), Err(e) => e.clone() }, "linack": match &linack { None => "ready".to_string(), Some(w) => w.clone() }, "ok": ok,
        })).unwrap_or(String::new()));
        return Ok(if ok { 0 } else { 1 });
    }
    println!("picosoft {} on {} {}", update::VERSION, std::env::consts::OS, std::env::consts::ARCH);
    println!("  programs for x86:     experimental");
    println!("  programs for x86_64:  yes");
    println!("  programs for arm64:   {}", if arm { "yes" } else { "no" });
    println!("  windows on screen:    {}", if windows { "yes" } else { "no, drawing in memory only" });
    println!("  Windows functions:    {}", functions);
    match opened { Ok(d) => println!("  default bottle:       {}", d), Err(e) => println!("  default bottle:       {}", e) }
    match linack { None => println!("  linack backend:       ready"), Some(w) => println!("  linack backend:       not in use ({})", w) }
    Ok(if ok { 0 } else { 1 })
}

fn gc(args: &[String]) -> Result<i32, String> {
    let mut days: u64 = 7;
    let mut dry = false;
    let mut i: usize = 0;
    while i < args.len() {
        if args[i] == "--dry-run" { dry = true; }
        else if args[i] == "--days" && i + 1 < args.len() {
            i += 1;
            days = match args[i].parse::<u64>() { Ok(n) if n <= 36500 => n, _ => { return Err(format!("--days needs a number, not {}", args[i])); } };
        } else { return Err("usage: picosoft gc [--days <n>] [--dry-run]".to_string()); }
        i += 1;
    }
    let (bytes, items) = bottle::gc(days, dry);
    println!("{} {} items, {}", if dry { "would remove" } else { "removed" }, items, size(bytes));
    Ok(0)
}

/// system(), cmd.exe and batch files of a running program: cmd-c --bottle-path <folder> --cwd <folder> <what follows cmd.exe>
fn shell(args: &[String]) -> Result<i32, String> {
    if args.len() != 5 || args[0] != "--bottle-path" || args[2] != "--cwd" { return Err("cmd-c is for programs that PicoSoft runs".to_string()); }
    if let Err(e) = std::env::set_current_dir(args[3].as_str()) { return Err(format!("cannot start in {}: {}", args[3], e)); }
    let code = cmd::run(args[4].as_str(), args[1].as_str(), myself()?.as_str());
    unsafe { ps_tell_exit(code as i64); }
    Ok(code)
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect::<Vec<String>>();
    let first = if args.is_empty() { "--help".to_string() } else { args[0].clone() };
    let rest: Vec<String> = if args.is_empty() { Vec::new() } else { args[1..].to_vec() };
    let done = match first.as_str() {
        "run" => run(&rest),
        "inspect" => inspect(&rest),
        "test" => test(&rest),
        "bottle" => bottles(&rest),
        "reg" => reg(&rest),
        "path" => path(&rest),
        "doctor" => doctor(&rest),
        "gc" => gc(&rest),
        "cmd-c" => shell(&rest),
        "update" => Ok(update::run_update_cli(&rest)),
        "--version" | "-V" | "version" => { println!("picosoft {}", update::VERSION); Ok(0) }
        "--help" | "-h" | "help" => { println!("{}", HELP); Ok(0) }
        f => if f.to_lowercase().ends_with(".exe") { run(&args) } else { Err(format!("unknown command: {}; see picosoft --help", f)) },
    };
    let code = match done { Ok(c) => c, Err(e) => { eprintln!("picosoft: {}", e); if first == "run" { 126 } else { 2 } } };
    if first != "run" && first != "update" && first != "cmd-c" { update::maybe_print_notice(); }
    std::process::exit(code);
}

#[test]
fn run_options() {
    let v = |s: &str| s.split(' ').map(|x| x.to_string()).collect::<Vec<String>>();
    let r = parse_run(&v("--mute-audio --bottle b -e A=1 --timeout 50 app.exe --gui x")).unwrap();
    assert_eq!(r.exe, "app.exe".to_string());
    assert_eq!(r.args.join(" "), "--gui x".to_string());
    assert!(!r.gui && r.timeout == 50 && r.bottle == "b");
    assert!(parse_run(&v("--gui --headless a.exe")).is_err());
    assert!(parse_run(&v("--timeout x a.exe")).is_err());
    assert!(parse_run(&v("--what a.exe")).is_err());
    assert!(parse_run(&v("-e A a.exe")).is_err());
    assert!(parse_run(&v("--gui")).is_err());
}

#[test]
fn locates_mixed_case_program_with_large_dos_stub() {
    let dir = format!("{}/ps-lookup-{}", std::env::temp_dir().to_string_lossy(), std::process::id());
    std::fs::create_dir_all(format!("{}/Tools", dir).as_str()).unwrap();
    let file = format!("{}/Tools/Thing.EXE", dir);
    let mut b = pe::sample();
    b[60] = 0;
    b[61] = 32;
    let mut data = vec![0u8; 8198];
    for i in 0..64 { data[i] = b[i]; }
    for i in 0..6 { data[8192+i] = b[128+i]; }
    std::fs::write(file.as_str(), &data).unwrap();
    let found = locate("C:\\tools\\thing", dir.as_str(), false).unwrap();
    assert_eq!(pe::machine_of(found.as_str()).unwrap(), pe::X64);
    data.truncate(8197);
    std::fs::write(file.as_str(), &data).unwrap();
    assert!(pe::machine_of(file.as_str()).is_err());
    std::fs::remove_dir_all(dir.as_str()).unwrap();
}
