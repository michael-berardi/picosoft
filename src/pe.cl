// Reads Windows programs and libraries (PE32 and PE32+) without running them.
// Every offset in the file is untrusted, so each read is checked against the file's size.

use serde_json::{json, Value};
use std::io::{Read, Seek, SeekFrom};

pub const X86: u64 = 0x14c;
pub const X64: u64 = 0x8664;
pub const ARM64: u64 = 0xaa64;

const MAX_NAMES: usize = 65536;

#[derive(Clone, Debug, Serialize)]
pub struct Section {
    pub name: String,
    pub address: u64,
    pub size: u64,
    pub file_offset: u64,
    pub file_size: u64,
    pub flags: String,
}

#[derive(Clone, Debug, Serialize)]
pub struct Import {
    pub dll: String,
    pub functions: Vec<String>,
}

#[derive(Clone, Debug, Serialize)]
pub struct Image {
    pub format: String,
    pub machine: String,
    pub kind: String,
    pub subsystem: String,
    pub image_base: String,
    pub entry_point: String,
    pub image_size: u64,
    pub timestamp: u64,
    pub linker: String,
    pub sections: Vec<Section>,
    pub imports: Vec<Import>,
    pub exports: Vec<String>,
    pub relocations: u64,
    pub thread_local_storage: bool,
    pub exception_entries: u64,
    pub version: Map<String, String>,
    pub manifest: String,
}

/// Bytes that remain at offset `at` of `size` bytes; none when it lies outside.
#[total]
pub fn left(at: i64, size: i64) -> i64
    requires { size >= 0 }
    ensures { result >= 0 && result <= size }
{
    if at < 0 || at > size { 0 } else { size - at }
}

/// File offset of the byte `inside` bytes into a section that is stored at `raw`.
#[total]
pub fn to_file(raw: i64, inside: i64) -> i64
    requires { raw >= 0 && raw <= 4294967295 && inside >= 0 && inside <= 4294967295 }
    ensures { result >= raw && result >= inside }
{
    raw + inside
}

/// Bytes that fill `x` up to a multiple of four, as version records are laid out.
#[total]
pub fn padding(x: i64) -> i64
    requires { x >= 0 && x <= 4294967295 }
    ensures { result >= 0 && result <= 3 }
{
    let r = x % 4;
    if r <= 0 || r >= 4 { 0 } else { 4 - r }
}

fn fits(at: u64, n: u64, size: usize) -> bool {
    let whole = size as i64;
    if whole < 0 || at > 0x7fffffffffff || n > 0xffffffff { return false; }
    n as i64 <= left(at as i64, whole)
}

fn padded(x: u64) -> u64 {
    let v = x as i64;
    if v >= 0 && v <= 4294967295 { x + padding(v) as u64 } else { x }
}

fn number(b: &Vec<u8>, at: u64, n: u64) -> Result<u64, String> {
    if !fits(at, n, b.len()) {
        return Err(format!("the file is cut short or damaged (it points to byte {})", at));
    }
    let mut v: u64 = 0;
    for i in 0..n {
        v = v | ((b[(at + i) as usize] as u64) << (8 * i));
    }
    Ok(v)
}

fn text(b: &Vec<u8>, at: u64, limit: u64) -> Result<String, String> {
    let mut out: Vec<u8> = Vec::new();
    let mut i = at;
    while (out.len() as u64) < limit {
        let c = number(b, i, 1)? as u8;
        if c == 0 { break; }
        out.push(c);
        i += 1;
    }
    Ok(String::from_utf8_lossy(&out).to_string())
}

fn wide(b: &Vec<u8>, at: u64, limit: u64) -> Result<(String, u64), String> {
    let mut units: Vec<u16> = Vec::new();
    let mut i = at;
    while (units.len() as u64) < limit {
        let c = number(b, i, 2)? as u16;
        i += 2;
        if c == 0 { break; }
        units.push(c);
    }
    Ok((String::from_utf16_lossy(&units), i))
}

struct Reader {
    data: Vec<u8>,
    sections: Vec<Section>,
    wide: bool,
    headers: u64,
}

impl Reader {
    // (file offset, file bytes remaining, mapped bytes remaining). A virtual
    // tail reads as zero, never as bytes from the next section or overlay.
    fn span(&self, rva: u64) -> Result<(u64, u64, u64), String> {
        if rva < self.headers { return Ok((rva, self.headers - rva, self.headers - rva)); }
        for s in &self.sections {
            let extent = s.size.max(s.file_size);
            if rva <= 0xffffffff && rva >= s.address && rva - s.address < extent {
                let raw = s.file_offset as i64;
                let inside = (rva - s.address) as i64;
                if raw >= 0 && raw <= 4294967295 && inside >= 0 && inside <= 4294967295 {
                    let used = inside as u64;
                    let left = if used < s.file_size { s.file_size - used } else { 0 };
                    return Ok((to_file(raw, inside) as u64, left, extent - used));
                }
            }
        }
        Err(format!("the file is damaged: address 0x{:x} is in no section", rva))
    }

    fn field(&self, rva: u64, width: u64) -> Result<u64, String> {
        let (at, stored, mapped) = self.span(rva)?;
        if width > mapped { return Err("a PE field crosses a section boundary".to_string()); }
        number(&self.data, at, width.min(stored))
    }
    fn u32(&self, rva: u64) -> Result<u64, String> { self.field(rva, 4) }
    fn text(&self, rva: u64) -> Result<String, String> {
        let (at, stored, _) = self.span(rva)?;
        text(&self.data, at, stored.min(4096))
    }

    fn imports(&self, dir: u64) -> Result<Vec<Import>, String> {
        let mut out: Vec<Import> = Vec::new();
        let step: u64 = if self.wide { 8 } else { 4 };
        let mut d = dir;
        while out.len() < 4096 {
            let name = self.u32(d + 12)?;
            let first = self.u32(d + 16)?;
            if name == 0 || first == 0 { break; }
            let named = self.u32(d)?;
            let mut t = if named != 0 { named } else { first };
            let mut functions: Vec<String> = Vec::new();
            while functions.len() < MAX_NAMES {
                let v = self.field(t, step)?;
                if v == 0 { break; }
                let ordinal = if self.wide { v >> 63 == 1 } else { v >> 31 == 1 };
                functions.push(if ordinal { format!("#{}", v & 0xffff) } else { self.text((v & 0x7fffffff) + 2)? });
                t += step;
            }
            out.push(Import { dll: self.text(name)?, functions: functions });
            d += 20;
        }
        Ok(out)
    }

    fn exports(&self, dir: u64) -> Result<Vec<String>, String> {
        let count = self.u32(dir + 24)?;
        let names = self.u32(dir + 32)?;
        let mut out: Vec<String> = Vec::new();
        let mut i: u64 = 0;
        while i < count && out.len() < MAX_NAMES {
            out.push(self.text(self.u32(names + 4 * i)?)?);
            i += 1;
        }
        Ok(out)
    }

    fn relocations(&self, dir: u64, size: u64) -> Result<u64, String> {
        let mut at: u64 = 0;
        let mut n: u64 = 0;
        while at + 8 <= size {
            let block = self.u32(dir + at + 4)?;
            if block < 8 { break; }
            n += (block - 8) / 2;
            at += block;
        }
        Ok(n)
    }

    /// The first resource of a type, as a file offset and stored size.
    fn resource(&self, root: u64, size: u64, kind: u64) -> Result<Option<(u64, u64)>, String> {
        let (base, stored, _) = self.span(root)?;
        let end = base + size.min(stored);
        let mut dir = base;
        for level in 0..3 {
            if dir + 16 > end { return Err("short resource directory".to_string()); }
            let count = number(&self.data, dir + 12, 2)? + number(&self.data, dir + 14, 2)?;
            if dir + 16 + count * 8 > end { return Err("short resource table".to_string()); }
            let mut next: Option<u64> = None;
            for i in 0..count {
                let e = dir + 16 + 8 * i;
                if level == 0 && number(&self.data, e, 4)? != kind { continue; }
                next = Some(number(&self.data, e + 4, 4)?);
                break;
            }
            let Some(v) = next else { return Ok(None); };
            if v >> 31 == 1 {
                dir = base + (v & 0x7fffffff);
                continue;
            }
            let leaf = base + v;
            if leaf + 16 > end { return Err("short resource entry".to_string()); }
            let (at, raw, extent) = self.span(number(&self.data, leaf, 4)?)?;
            let bytes = number(&self.data, leaf + 4, 4)?;
            if bytes > extent { return Err("resource extends beyond its section".to_string()); }
            return Ok(Some((at, bytes.min(raw))));
        }
        Ok(None)
    }

    /// Texts such as FileVersion from a version resource: nested records of length, value length, type and name.
    fn version(&self, at: u64, end: u64, depth: u64, out: &mut Map<String, String>) -> Result<(), String> {
        let mut p = at;
        while p + 6 <= end && depth < 5 {
            let len = number(&self.data, p, 2)?;
            if len < 6 || p + len > end { return Err("invalid version record length".to_string()); }
            let value_len = number(&self.data, p + 2, 2)?;
            let is_text = number(&self.data, p + 4, 2)? == 1;
            let (name, after) = wide(&self.data, p + 6, (len - 6) / 2)?;
            if after == p + 6 || number(&self.data, after - 2, 2)? != 0 {
                return Err("unterminated version record name".to_string());
            }
            let value = p + padded(after - p);
            let bytes = if is_text { value_len * 2 } else { value_len };
            if bytes > 0 && value + bytes > p + len { return Err("short version record value".to_string()); }
            if depth == 3 && is_text {
                if value_len > 0 {
                    let (v, _) = wide(&self.data, value, value_len)?;
                    out.insert(name, v);
                }
            } else {
                self.version(p + padded(value - p + bytes), p + len, depth + 1, out)?;
            }
            p += padded(len);
        }
        Ok(())
    }
}

pub fn machine_name(m: u64) -> String {
    match m {
        0x14c => "x86".to_string(),
        0x8664 => "x86_64".to_string(),
        0xaa64 => "arm64".to_string(),
        _ => format!("0x{:04x}", m),
    }
}

fn subsystem_name(s: u64) -> String {
    match s {
        1 => "native".to_string(),
        2 => "gui".to_string(),
        3 => "console".to_string(),
        10 | 11 | 12 => "efi".to_string(),
        _ => format!("{}", s),
    }
}

fn pe_offset(b: &Vec<u8>) -> Result<u64, String> {
    if b.len() < 64 || b[0] != 77 || b[1] != 90 {
        return Err("not a Windows program (it does not start with MZ)".to_string());
    }
    number(b, 60, 4)
}

fn coff(b: &Vec<u8>) -> Result<u64, String> {
    let pe = pe_offset(b)?;
    if number(b, pe, 4)? != 0x4550 {
        return Err("not a Windows program (it has no PE header)".to_string());
    }
    Ok(pe + 4)
}

/// Read just the DOS header and the signature/machine, even for large DOS stubs.
pub fn machine_of(path: &str) -> Result<u64, String> {
    let mut f = std::fs::File::open(path).map_err(|e| format!("cannot open file: {}", e))?;
    let mut head: Vec<u8> = vec![0u8; 64];
    f.read_exact(&mut head).map_err(|e| format!("cannot read DOS header: {}", e))?;
    let offset = pe_offset(&head)?;
    f.seek(SeekFrom::Start(offset)).map_err(|e| format!("cannot seek to PE header: {}", e))?;
    let mut pe: Vec<u8> = vec![0u8; 6];
    f.read_exact(&mut pe).map_err(|e| format!("cannot read PE header: {}", e))?;
    if number(&pe, 0, 4)? != 0x4550 { return Err("not a Windows program (it has no PE header)".to_string()); }
    number(&pe, 4, 2)
}

pub fn parse(data: Vec<u8>) -> Result<Image, String> {
    let c = coff(&data)?;
    let machine = number(&data, c, 2)?;
    let count = number(&data, c + 2, 2)?;
    let optional = number(&data, c + 16, 2)?;
    let traits = number(&data, c + 18, 2)?;
    let o = c + 20;
    let magic = number(&data, o, 2)?;
    if magic != 0x10b && magic != 0x20b {
        return Err(format!("unknown header type 0x{:x}", magic));
    }
    let wide64 = magic == 0x20b;
    let mut sections: Vec<Section> = Vec::new();
    for i in 0..count {
        let s = o + optional + 40 * i;
        let size = number(&data, s + 16, 4)?;
        let offset = number(&data, s + 20, 4)?;
        if size > 0 && !fits(offset, size, data.len()) {
            return Err(format!("the file is cut short: section {} ends after the file", i + 1));
        }
        let f = number(&data, s + 36, 4)?;
        let mut flags = String::new();
        if f & 0x40000000 != 0 { flags.push('r'); }
        if f & 0x80000000 != 0 { flags.push('w'); }
        if f & 0x20000000 != 0 { flags.push('x'); }
        sections.push(Section { name: text(&data, s, 8)?, address: number(&data, s + 12, 4)?, size: number(&data, s + 8, 4)?, file_offset: offset, file_size: size, flags: flags });
    }
    let dirs = o + if wide64 { 112 } else { 96 };
    if dirs > o + optional { return Err("short PE optional header".to_string()); }
    let dir_count = number(&data, dirs - 4, 4)?;
    if dirs + 8 * dir_count > o + optional { return Err("short PE directory table".to_string()); }
    let headers = number(&data, o + 60, 4)?;
    if headers > data.len() as u64 { return Err("short PE headers".to_string()); }
    let mut dir: Vec<(u64, u64)> = Vec::new();
    for i in 0..16u64 {
        dir.push(if i < dir_count { (number(&data, dirs + 8 * i, 4)?, number(&data, dirs + 8 * i + 4, 4)?) } else { (0, 0) });
    }
    let base = if wide64 { number(&data, o + 24, 8)? } else { number(&data, o + 28, 4)? };
    let mut image = Image {
        format: if wide64 { "PE32+".to_string() } else { "PE32".to_string() },
        machine: machine_name(machine),
        kind: if traits & 0x2000 != 0 { "dll".to_string() } else { "exe".to_string() },
        subsystem: subsystem_name(number(&data, o + 68, 2)?),
        image_base: format!("0x{:x}", base),
        entry_point: format!("0x{:x}", number(&data, o + 16, 4)?),
        image_size: number(&data, o + 56, 4)?,
        timestamp: number(&data, c + 4, 4)?,
        linker: format!("{}.{}", number(&data, o + 2, 1)?, number(&data, o + 3, 1)?),
        sections: sections.clone(),
        imports: Vec::new(),
        exports: Vec::new(),
        relocations: 0,
        thread_local_storage: dir[9].0 != 0,
        exception_entries: if machine == X64 { dir[3].1 / 12 } else if machine == ARM64 { dir[3].1 / 8 } else { 0 },
        version: Map::new(),
        manifest: String::new(),
    };
    let r = Reader { data: data, sections: sections, wide: wide64, headers: headers };
    if dir[1].0 != 0 { image.imports = r.imports(dir[1].0)?; }
    if dir[0].0 != 0 { image.exports = r.exports(dir[0].0)?; }
    if dir[5].0 != 0 { image.relocations = r.relocations(dir[5].0, dir[5].1)?; }
    if dir[2].0 != 0 {
        if let Some((at, size)) = r.resource(dir[2].0, dir[2].1, 16)? {
            let mut found: Map<String, String> = Map::new();
            r.version(at, at + size, 0, &mut found)?;
            image.version = found;
        }
        if let Some((at, size)) = r.resource(dir[2].0, dir[2].1, 24)? {
            image.manifest = text(&r.data, at, size)?;
        }
    }
    Ok(image)
}

pub fn load(path: &str) -> Result<Image, String> {
    let data = match std::fs::read(path) { Ok(d) => d, Err(e) => { return Err(format!("cannot read {}: {}", path, e)); } };
    parse(data).map_err(|e| format!("{}: {}", path, e))
}

pub fn to_json(image: &Image) -> Value {
    serde_json::to_value(image).unwrap_or(json!({}))
}

/// A PE32+ console program with one empty code section, for tests.
pub fn sample() -> Vec<u8> {
    let mut b: Vec<u8> = vec![0u8; 1024];
    let put = |b: &mut Vec<u8>, at: usize, n: usize, v: u64| { for i in 0..n { b[at + i] = ((v >> (8 * i as u64)) & 255) as u8; } };
    put(&mut b, 0, 2, 0x5a4d);
    put(&mut b, 60, 4, 128);
    put(&mut b, 128, 4, 0x4550);
    put(&mut b, 132, 2, X64);
    put(&mut b, 134, 2, 1);
    put(&mut b, 148, 2, 240);
    put(&mut b, 150, 2, 0x22);
    put(&mut b, 152, 2, 0x20b);
    put(&mut b, 168, 4, 0x1000);
    put(&mut b, 176, 8, 0x140000000);
    put(&mut b, 208, 4, 0x2000);
    put(&mut b, 212, 4, 512);
    put(&mut b, 220, 2, 3);
    put(&mut b, 260, 4, 16);
    put(&mut b, 392, 5, 0x747865742e);
    put(&mut b, 400, 4, 16);
    put(&mut b, 404, 4, 0x1000);
    put(&mut b, 408, 4, 512);
    put(&mut b, 412, 4, 512);
    put(&mut b, 428, 4, 0x60000020);
    b
}

#[test]
fn bounds() {
    assert_eq!(left(4, 10), 6);
    assert_eq!(left(11, 10), 0);
    assert_eq!(left(-1, 10), 0);
    assert_eq!(padding(5), 3);
    assert_eq!(padding(8), 0);
    assert!(fits(6, 4, 10) && !fits(7, 4, 10) && !fits(0xffffffffffffffff, 1, 10));
}

#[test]
fn reads_a_minimal_program() {
    let i = parse(sample()).unwrap();
    assert_eq!(i.format, "PE32+".to_string());
    assert_eq!(i.machine, "x86_64".to_string());
    assert_eq!(i.subsystem, "console".to_string());
    assert_eq!(i.kind, "exe".to_string());
    assert_eq!(i.sections[0].name, ".text".to_string());
    assert_eq!(i.sections[0].flags, "rx".to_string());
    assert_eq!(i.image_base, "0x140000000".to_string());
}

#[test]
fn refuses_damaged_files() {
    assert!(parse(Vec::new()).is_err());
    assert!(parse(vec![77u8, 90]).is_err());
    let whole = sample();
    // Every shorter file must end in an error or a result, never in a crash.
    for n in 0..whole.len() {
        let cut: Vec<u8> = whole[..n].to_vec();
        assert!(parse(cut).is_err());
    }
    for at in 0..512usize {
        let mut b = whole.clone();
        b[at] = 255;
        let _ = parse(b);
    }
}

#[test]
fn reads_header_and_zero_filled_rvas() {
    let mut b = sample();
    // Export directory in unused DOS stub space, with a name in .text.
    b[264] = 64;
    b[88] = 1;
    b[96] = 112;
    b[113] = 16;
    b[512] = 65;
    assert_eq!(parse(b.clone()).unwrap().exports[0], "A".to_string());
    // A field straddling the raw end must not consume overlay bytes.
    b[401] = 4;
    b.push(255);
    let sections = parse(b.clone()).unwrap().sections;
    let reader = Reader { data: b, sections: sections, wide: true, headers: 512 };
    assert_eq!(reader.u32(0x11ff).unwrap(), 0);
    assert_eq!(reader.u32(0x1200).unwrap(), 0);
    assert!(reader.u32(0x1410).is_err());
}

#[test]
fn version_records_stay_in_their_parent() {
    let mut r = Reader { data: vec![10u8,0,1,0,1,0,0,0,65,0,66,0,0,0], sections: Vec::new(), wide: true, headers: 0 };
    let mut values: Map<String, String> = Map::new();
    r.version(0, 10, 3, &mut values).unwrap();
    assert_eq!(values[""], "A".to_string());
    assert!(r.version(0, 9, 3, &mut values).is_err());
    r.data[2] = 2;
    assert!(r.version(0, 14, 3, &mut values).is_err());
    r.data[2] = 0;
    r.data[6] = 65;
    assert!(r.version(0, 14, 3, &mut values).is_err());
}
