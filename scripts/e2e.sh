#!/usr/bin/env bash
# Compiles real Windows programs with MinGW-w64 and Clack, and runs them through the release build.
[ -n "${BASH_VERSION:-}" ] || exec bash "$0" "$@"
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PS="${PICOSOFT_BIN:-$ROOT/.clack-out/picosoft}"
CC="${MINGW_CC:-x86_64-w64-mingw32-gcc}"
CXX="${MINGW_CXX:-x86_64-w64-mingw32-g++}"
T="$(mktemp -d)"
trap 'if [ -n "${TLS_PID:-}" ]; then kill "$TLS_PID" 2>/dev/null || :; fi; rm -rf "$T"' EXIT
export PICOSOFT_HOME="$T/home" PICOSOFT_NO_UPDATE_CHECK=1
W="$ROOT/tests/windows"
mkdir "$T/w" "$T/gui" "$T/batch"
if [ "$(uname -m)" = arm64 ] || [ "$(uname -m)" = aarch64 ]; then
  if command -v clang >/dev/null && command -v llvm-dlltool >/dev/null && command -v lld-link >/dev/null; then
    bash "$ROOT/scripts/test-arm.sh" "$T/arm"
    "$PS" run --headless --mute-audio --timeout 5000 "$T/arm/arm.exe"
    echo "ok   native ARM64"
  else echo "skip standalone ARM64: needs LLVM COFF tools"; fi
fi
CC32="${MINGW_CC32:-i686-w64-mingw32-gcc}"
if command -v "$CC32" >/dev/null; then
  "$CC32" -O2 -Wall "$W/wow.c" -o "$T/w/wow.exe" -ladvapi32
  "$CC32" -O2 -Wall "$W/wow_abi.c" -o "$T/w/wow_abi.exe" -lm -lwintrust
  "$CC32" -O0 -Wall "$W/wow_seh.c" -o "$T/w/wow_seh.exe"
  "$CC32" -O0 -Wall -DGUI -mwindows "$W/wow.c" -o "$T/gui/wow.exe" -luser32 -lcomctl32
  "$PS" run --headless --mute-audio --timeout 5000 "$T/gui/wow.exe"
  echo "ok   wow.exe (headless GUI)"
  "$CC32" -O2 -Wall "$W/dialogs.c" -o "$T/gui/dialogs32.exe" -lole32 -luuid -lshell32
  (cd "$T/gui" && "$PS" run --headless --mute-audio --timeout 8000 dialogs32.exe)
  echo "ok   dialogs32.exe (headless shell COM)"
else echo "skip PE32: no $CC32"; fi
"$CC" -O2 -Wall -Wextra "$W/crypto.c" -o "$T/w/crypto.exe" -lcrypt32 -lbcrypt
"$CC" -O2 -Wall -Wextra "$W/schannel.c" -o "$T/schannel.exe" -lsecur32 -lcrypt32 -lws2_32
"$CC" -O2 -Wall -Wextra "$W/dialogs.c" -o "$T/w/dialogs.exe" -lcomdlg32 -lole32 -luuid -lshell32
"$CC" -O2 -Wall -Wextra "$W/ipc.c" -o "$T/w/ipc.exe"
"$CC" -O2 -Wall -Wextra -shared -DSERVER "$W/activation.c" -o "$T/w/activation.dll" -lole32 -luuid
"$CC" -O2 -Wall -Wextra "$W/activation.c" -o "$T/w/activation.exe" -lole32 -luuid -ladvapi32
"$CC" -O2 -Wall -Wextra "$W/helpers.c" -o "$T/w/helpers.exe" -liphlpapi -ldbghelp -lwinmm -lcomctl32
"$CC" -O2 -Wall -static "$W/system.c" -o "$T/w/system.exe" -lws2_32 -lbcrypt -ladvapi32
"$CC" -O0 -static "$W/system.c" -o "$T/w/system_o0.exe" -lws2_32 -lbcrypt -ladvapi32
"$CC" -O2 -Wall -static "$W/http.c" -o "$T/w/http.exe" -lwinhttp -lws2_32
"$CC" -O2 -Wall -static "$W/filesystem.c" -o "$T/w/filesystem.exe"
"$CC" -O2 -Wall -static "$W/sockets.c" -o "$T/w/sockets.exe" -lws2_32
walk=-mcrtdll=ucrt; [ "$(uname -s)" = Darwin ] && walk=-DHEAPWALK # glibc cannot list its blocks
"$CC" -O2 -Wall -fno-builtin $walk "$W/crt.c" -o "$T/w/crt.exe"
"$CC" -O2 -shared "$W/plugin.c" -o "$T/w/plugin.dll"
"$CC" -O2 -Wall -Wextra -shared -DSERVER "$W/com.c" -o "$T/w/com.dll" -lole32
"$CC" -O2 -Wall -Wextra "$W/com.c" -o "$T/w/com.exe" -lole32 -ladvapi32
"$CC" -O2 -Wall -Wextra "$W/dialog.c" -o "$T/w/dialog.exe" -lcomdlg32
"$CC" -O2 -Wall -Wextra "$W/message.c" -o "$T/w/message.exe"
"$CC" -O2 -Wall -Wextra "$W/pipe.c" -o "$T/w/pipe.exe"
"$CC" -O2 -Wall -Wextra "$W/identity.c" -o "$T/w/identity.exe" -ladvapi32 -lshell32
"$CC" -O2 -Wall "$W/shell.c" -o "$T/w/shell.exe"
"$CC" -O2 -Wall "$W/gui.c" -o "$T/w/gui.exe" -lole32 -lshell32 -lshlwapi -luuid
"$CC" -O2 -Wall -Wextra "$W/gui_ext.c" -o "$T/w/gui_ext.exe" -lgdi32 -lcomctl32 -lole32 -lshell32 -lshlwapi -lwininet -luuid
"$CC" -O2 -Wall -static "$W/process.c" -o "$T/w/process.exe"
"$CC" -O2 -Wall "$W/loop.c" -o "$T/w/loop.exe"
"$CC" -O2 -Wall "$W/overlapped.c" -o "$T/w/overlapped.exe"
"$CC" -O2 -Wall "$W/vectors.c" -o "$T/w/vectors.exe"
"$CC" -O2 -Wall -fno-builtin "$W/core.c" -o "$T/w/core.exe"
"$CC" -O2 -Wall -Wextra "$W/console.c" -o "$T/w/console.exe" -lws2_32 -loleaut32 -ladvapi32 -lsecur32 -lcrypt32
"$CC" -O2 -Wall -shared "$W/runtimes_dll.c" -o "$T/w/runtimes_dll.dll"
"$CC" -O2 -Wall "$W/runtimes.c" -o "$T/w/runtimes.exe" -lws2_32 -lcrypt32
"$CXX" -O2 -msse4.2 -static "$W/cpu.cpp" -o "$T/w/cpu.exe"
"$CXX" -O0 -msse4.2 -static "$W/cpu.cpp" -o "$T/w/cpu_o0.exe"
"$CC" -O2 -Wall -municode -mwindows "$W/window.c" -o "$T/gui/window.exe" -lgdi32
clack build --release --target x86_64-pc-windows-gnu "$W/language.cl" -o "$T/w/language.exe" >/dev/null
if command -v go >/dev/null; then
  GO111MODULE=off GOOS=windows GOARCH=amd64 go build -o "$T/go_https.exe" "$W/go_https.go"
  for a in amd64 arm64; do
    [ "$a" = arm64 ] && [ "$(uname -m)" != arm64 ] && continue
    GO111MODULE=off GOOS=windows GOARCH=$a go build -o "$T/w/go_$a.exe" "$W/program.go"
  done
fi
cd "$T/w"
# A disposable HTTPS chain, generated locally. The guest's ROOT store is process-local.
openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj /CN=TestRoot -keyout ca.key -out ca.pem -addext basicConstraints=critical,CA:TRUE 2>/dev/null
openssl req -newkey rsa:2048 -nodes -subj /CN=localhost -keyout server.key -out server.csr 2>/dev/null
printf '%s\n' 'subjectAltName=DNS:localhost' 'extendedKeyUsage=serverAuth' 'basicConstraints=CA:FALSE' > server.ext
openssl x509 -req -in server.csr -CA ca.pem -CAkey ca.key -set_serial 2 -days 1 -extfile server.ext -out server.pem 2>/dev/null
openssl x509 -in ca.pem -outform der -out ca.der
openssl x509 -in server.pem -outform der -out server.der
rm -f ca.key server.csr server.ext
serve_tls() {
python3 - "$1" <<'PY' &
import socket,ssl,sys
ctx=ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
ctx.load_cert_chain('server.pem','server.key')
with socket.socket() as server:
    server.bind(('127.0.0.1',0))
    server.listen(1)
    server.settimeout(45)
    with open(sys.argv[1],'w') as port: print(server.getsockname()[1],file=port)
    with ctx.wrap_socket(server.accept()[0],server_side=True) as conn:
        assert conn.recv(4096).startswith(b'GET / ')
        conn.sendall(b'HTTP/1.0 200 OK\r\nContent-Length: 2\r\n\r\nok')
PY
TLS_PID=$!
for i in {1..200}; do [ ! -s "$1" ] || break; sleep 0.02; done
[ -s "$1" ]
}
serve_tls tls.port
"$PS" test --timeout 15000 "$T/schannel.exe"
wait "$TLS_PID"
TLS_PID=
if [ -f "$T/go_https.exe" ]; then
  serve_tls go.port
  "$PS" test --timeout 20000 "$T/go_https.exe"
  wait "$TLS_PID"
  TLS_PID=
fi
rm -f server.key server.pem tls.port go.port ca.pem
cp "$W/batch.cmd" "$T/batch/"
"$PS" cmd-c --bottle-path "$T/home" --cwd "$T/batch" '/c batch.cmd' | tr -d '\r' > "$T/output"
printf '%s\n' sum=6 fields=3+6 'nested=hello world' item=a item=b dir=folder1 shifted=last > "$T/expected"
diff -u "$T/expected" "$T/output"
echo "ok   batch.cmd"
for cpu in cpu cpu_o0 vectors loop; do
  PICOSOFT_JIT=0 "$PS" test --timeout 20000 "$T/w/$cpu.exe"
done
PICOSOFT_JIT=1 "$PS" test --timeout 20000 "$T/w"

code=0
"$PS" run --headless --mute-audio --screenshot "$T/shot.png" "$T/gui/window.exe" || code=$?
[ "$code" = 5 ] || { echo "window.exe ended with $code, not 5" >&2; exit 1; }
colors="$(python3 - "$T/shot.png" <<'P'
import struct, sys, zlib
b = open(sys.argv[1], "rb").read()
assert b[:8] == b"\x89PNG\r\n\x1a\n"
p, data = 8, b""
while p < len(b):
    n, k = struct.unpack(">I4s", b[p:p + 8])
    body = b[p + 8:p + 8 + n]
    assert zlib.crc32(k + body) == struct.unpack(">I", b[p + 8 + n:p + 12 + n])[0]
    if k == b"IHDR": w, h = struct.unpack(">II", body[:8])
    if k == b"IDAT": data += body
    p += 12 + n
raw = zlib.decompress(data)
assert len(raw) == h * (1 + w * 3)
print(len({raw[y * (1 + w * 3) + 1 + 3 * x:y * (1 + w * 3) + 4 + 3 * x] for y in range(h) for x in range(w)}))
P
)"
[ "$colors" -gt 5 ] || { echo "the screenshot has only $colors colors" >&2; exit 1; }
echo "ok   window.exe (screenshot with $colors colors)"
"$PS" inspect --json "$T/w/system.exe" | grep -q '"machine": "x86_64"'
"$PS" inspect --json "$T/w/plugin.dll" | grep -q 'plugin_add'
echo "ok   inspect"
code=0
"$PS" run --headless --mute-audio --timeout 300 "$T/w/language.exe" --version >/dev/null || code=$?
[ "$code" = 0 ]
"$CC" -O2 -Wall "$W/timeout.c" -o "$T/timeout.exe"
mkdir "$T/timeout"
code=0
(cd "$T/timeout" && exec "$PS" run --headless --mute-audio --timeout 6000 "$T/timeout.exe") >"$T/timeout.out" 2>"$T/timeout.err" || code=$?
[ "$code" = 124 ] || { echo "timeout.exe ended with $code, not 124" >&2; exit 1; }
[ "$(cat "$T/timeout.err")" = "picosoft: stopped after 6000 ms (--timeout)" ] || { echo "unexpected errors:" >&2; cat "$T/timeout.err" >&2; exit 1; }
for i in child shell orphan batch; do [ -s "$T/timeout/$i" ] || { echo "timeout.exe did not get to start: $i" >&2; exit 1; }; done
# Check every heartbeat, including an orphan. Minimal Linux containers need not contain ps.
beats() { wc -c "$T/timeout/child" "$T/timeout/shell" "$T/timeout/orphan" "$T/timeout/batch"; }
sleep 0.3
before=$(beats)
sleep 0.5
[ "$before" = "$(beats)" ] || { echo "child still running after timeout" >&2; exit 1; }
if command -v ps >/dev/null 2>&1; then
  ps -axo pid=,args= > "$T/processes"
  if grep -F "$T/timeout.exe" "$T/processes"; then echo 'process left after timeout' >&2; exit 1; fi
fi
for i in root child shell orphan; do grep -q "$i " "$T/timeout.out" || { echo "the output of $i is lost" >&2; exit 1; }; done
! grep -q "went on" "$T/timeout.out" || { echo "timeout.exe went on after its time" >&2; exit 1; }
echo "ok   timeout.exe (nothing runs on after --timeout)"
"$PS" reg set 'HKCU\Software\E2E' Name REG_SZ value
[ "$("$PS" reg query 'HKCU\Software\E2E' name)" = "REG_SZ  value" ]
"$PS" bottle create second >/dev/null && "$PS" bottle delete second >/dev/null
echo "ok   bottles and registry"
mkdir "$T/wt"
"$CC" -O2 -Wall -Wextra "$W/wintrust.c" -o "$T/wintrust.exe" -lwintrust -lcrypt32 -ladvapi32
cp "$T/w/loop.exe" "$T/wt/wt_unsigned.exe"
(
  cd "$T/wt"
  openssl req -x509 -newkey rsa:2048 -nodes -days 2 -subj /CN=TestCodeRoot -keyout ca.key -out ca.pem -addext basicConstraints=critical,CA:TRUE 2>/dev/null
  openssl x509 -in ca.pem -outform der -out wt_ca.der
  openssl req -newkey rsa:2048 -nodes -subj /CN=TestCodeSigner -keyout s.key -out s.csr 2>/dev/null
  printf '%s\n' 'extendedKeyUsage=codeSigning' 'basicConstraints=CA:FALSE' > s.ext
  openssl x509 -req -in s.csr -CA ca.pem -CAkey ca.key -set_serial 5 -days 1 -extfile s.ext -out s.pem 2>/dev/null
  clack -e '
let mut img = std::fs::read("wt_unsigned.exe").unwrap();
while img.len() % 8 != 0 { img.push(0); }
std::fs::write("wt_padded.exe", &img).unwrap();
let pe = u32::from_le_bytes([img[0x3c], img[0x3d], img[0x3e], img[0x3f]]) as usize;
let nsec = u16::from_le_bytes([img[pe+6], img[pe+7]]) as usize;
let optsz = u16::from_le_bytes([img[pe+20], img[pe+21]]) as usize;
let opt = pe + 24;
let csum = opt + 64;
let hdr_sz = u32::from_le_bytes([img[opt+60], img[opt+61], img[opt+62], img[opt+63]]) as usize;
let secdir = opt + 112 + 32;
let mut data: Vec<u8> = Vec::new();
data.extend_from_slice(&img[..csum]);
data.extend_from_slice(&img[csum+4..secdir]);
data.extend_from_slice(&img[secdir+8..hdr_sz]);
let mut secs: Vec<(usize, usize)> = Vec::new();
for i in 0..nsec {
    let sh = opt + optsz + i * 40;
    let rsz = u32::from_le_bytes([img[sh+16], img[sh+17], img[sh+18], img[sh+19]]) as usize;
    let roff = u32::from_le_bytes([img[sh+20], img[sh+21], img[sh+22], img[sh+23]]) as usize;
    if rsz > 0 { secs.push((roff, rsz)); }
}
secs.sort_by_key(|x| x.0);
let mut sum = hdr_sz;
for (roff, rsz) in &secs { data.extend_from_slice(&img[*roff..*roff+*rsz]); sum += *rsz; }
if img.len() > sum { data.extend_from_slice(&img[sum..]); }
std::fs::write("pe_to_hash.bin", &data).unwrap();
'
  openssl dgst -sha256 -binary pe_to_hash.bin > pe.sha256
  clack -e '
let d = std::fs::read("pe.sha256").unwrap();
let mut spc: Vec<u8> = vec![
    0x30, 0x41,
      0x30, 0x0c, 0x06, 0x0a, 0x2b, 0x06, 0x01, 0x04, 0x01, 0x82, 0x37, 0x02, 0x01, 0x0f,
      0x30, 0x31,
        0x30, 0x0d, 0x06, 0x09, 0x60, 0x86, 0x48, 0x01, 0x65, 0x03, 0x04, 0x02, 0x01, 0x05, 0x00,
        0x04, 0x20
];
spc.extend_from_slice(&d);
spc[1] = (spc.len() - 2) as u8;
std::fs::write("spc.der", &spc).unwrap();
'
  openssl cms -sign -in spc.der -signer s.pem -inkey s.key -nodetach -binary -outform DER -econtent_type 1.3.6.1.4.1.311.2.1.4 -md sha256 -out sig.p7
  clack -e '
let mut img = std::fs::read("wt_padded.exe").unwrap();
let p7 = std::fs::read("sig.p7").unwrap();
let cert_off = img.len() as u32;
let wlen = (8 + p7.len()) as u32;
let cert_sz = ((wlen + 7) & !7) as u32;
img.extend_from_slice(&wlen.to_le_bytes());
img.extend_from_slice(&0x0200u16.to_le_bytes());
img.extend_from_slice(&2u16.to_le_bytes());
img.extend_from_slice(&p7);
while img.len() < (cert_off + cert_sz) as usize { img.push(0); }
let pe = u32::from_le_bytes([img[0x3c], img[0x3d], img[0x3e], img[0x3f]]) as usize;
let secdir = pe + 24 + 112 + 32;
img[secdir..secdir+4].copy_from_slice(&cert_off.to_le_bytes());
img[secdir+4..secdir+8].copy_from_slice(&cert_sz.to_le_bytes());
std::fs::write("wt_signed.exe", &img).unwrap();
let mut t1 = img.clone(); t1[0x420] ^= 0x55; std::fs::write("wt_tampered.exe", &t1).unwrap();
let mut t2 = img.clone(); let idx = (cert_off as usize) + 8 + p7.len() - 16; t2[idx] ^= 0xAA; std::fs::write("wt_badsig.exe", &t2).unwrap();
'
  "$PS" test --timeout 15000 "$T/wintrust.exe"
)
echo "ok   wintrust.exe (Authenticode verification)"
echo "all end-to-end checks passed"
