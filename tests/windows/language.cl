// A Clack program built for Windows: files, threads, JSON, hashes and processes.
use serde_json::{json, Value};

fn main() {
    let mut total: i64 = 0;
    for i in 0..100 { total += i * i; }
    assert_eq!(total, 328350);
    std::fs::write("ps_language.txt", "line one\nline two\n").unwrap();
    let text = std::fs::read_to_string("ps_language.txt").unwrap();
    assert_eq!(text.lines().count(), 2);
    std::fs::remove_file("ps_language.txt").unwrap();
    let workers: Vec<_> = (0..4i64).map(|n| std::thread::spawn(move || n * 10)).collect();
    let mut sum: i64 = 0;
    for w in workers { sum += w.join().unwrap(); }
    assert_eq!(sum, 60);
    let v: Value = serde_json::from_str("{\"a\":[1,2.5,\"x\"]}").unwrap();
    assert_eq!(v["a"][2].as_str().unwrap().to_string(), "x".to_string());
    assert_eq!(format!("{}", json!({"n": 1.5})), "{\"n\":1.5}".to_string());
    assert_eq!(std::crypto::sha256::str("abc"), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad".to_string());
    println!("all checks passed on {}", std::env::consts::OS);
}
