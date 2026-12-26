#!/usr/bin/env bash
# Compiles real Windows programs with MinGW-w64 and Clack, and runs them through the release build.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
PS="${PICOSOFT_BIN:-$ROOT/.clack-out/picosoft}"
CC="${MINGW_CC:-x86_64-w64-mingw32-gcc}"
CXX="${MINGW_CXX:-x86_64-w64-mingw32-g++}"
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
export PICOSOFT_HOME="$T/home" PICOSOFT_NO_UPDATE_CHECK=1
W="$ROOT/tests/windows"
mkdir "$T/w" "$T/gui"
"$CC" -O2 -Wall -static "$W/system.c" -o "$T/w/system.exe" -lws2_32 -lbcrypt -ladvapi32
"$CC" -O0 -static "$W/system.c" -o "$T/w/system_o0.exe" -lws2_32 -lbcrypt -ladvapi32
"$CC" -O2 -Wall -static "$W/http.c" -o "$T/w/http.exe" -lwinhttp -lws2_32
"$CC" -O2 -Wall -static "$W/filesystem.c" -o "$T/w/filesystem.exe"
"$CC" -O2 -Wall -static "$W/sockets.c" -o "$T/w/sockets.exe" -lws2_32
"$CC" -O2 -shared "$W/plugin.c" -o "$T/w/plugin.dll"
"$CC" -O2 -Wall "$W/shell.c" -o "$T/w/shell.exe"
"$CC" -O2 -Wall "$W/gui.c" -o "$T/w/gui.exe" -lole32 -lshell32 -lshlwapi -luuid
"$CC" -O2 -Wall -static "$W/process.c" -o "$T/w/process.exe"
"$CXX" -O2 -msse4.2 -static "$W/cpu.cpp" -o "$T/w/cpu.exe"
"$CXX" -O0 -msse4.2 -static "$W/cpu.cpp" -o "$T/w/cpu_o0.exe"
"$CC" -O2 -Wall -municode -mwindows "$W/window.c" -o "$T/gui/window.exe" -lgdi32
clack build --release --target x86_64-pc-windows-gnu "$W/language.cl" -o "$T/w/language.exe" >/dev/null
if command -v go >/dev/null; then
  for a in amd64 arm64; do
    [ "$a" = arm64 ] && [ "$(uname -m)" != arm64 ] && continue
    GO111MODULE=off GOOS=windows GOARCH=$a go build -o "$T/w/go_$a.exe" "$W/program.go"
  done
fi
cd "$T/w"
"$PS" test --timeout 20000 "$T/w"

code=0
"$PS" run --headless --screenshot "$T/shot.png" "$T/gui/window.exe" || code=$?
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
"$PS" run --timeout 300 "$T/w/language.exe" --version >/dev/null || code=$?
[ "$code" = 0 ]
"$CC" -O2 -Wall "$W/timeout.c" -o "$T/timeout.exe"
mkdir "$T/timeout"
code=0
(cd "$T/timeout" && exec "$PS" run --timeout 6000 "$T/timeout.exe") >"$T/timeout.out" 2>"$T/timeout.err" || code=$?
[ "$code" = 124 ] || { echo "timeout.exe ended with $code, not 124" >&2; exit 1; }
[ "$(cat "$T/timeout.err")" = "picosoft: stopped after 6000 ms (--timeout)" ] || { echo "unexpected errors:" >&2; cat "$T/timeout.err" >&2; exit 1; }
for i in child shell orphan batch; do [ -s "$T/timeout/$i" ] || { echo "timeout.exe did not get to start: $i" >&2; exit 1; }; done
for i in $(seq 30); do # one whose parent is gone ends by itself, at the same time
  left="$(ps -axo pid=,args= | grep -F "$T/" | grep -vF 'grep -F' || true)"
  [ -z "$left" ] && break
  sleep 0.1
done
[ -z "$left" ] || { echo "still running after --timeout:" >&2; echo "$left" >&2; echo "$left" | awk '{print $1}' | xargs kill -9 2>/dev/null; exit 1; }
for i in root child shell orphan; do grep -q "$i " "$T/timeout.out" || { echo "the output of $i is lost" >&2; exit 1; }; done
! grep -q "went on" "$T/timeout.out" || { echo "timeout.exe went on after its time" >&2; exit 1; }
echo "ok   timeout.exe (nothing runs on after --timeout)"
"$PS" reg set 'HKCU\Software\E2E' Name REG_SZ value
[ "$("$PS" reg query 'HKCU\Software\E2E' name)" = "REG_SZ  value" ]
"$PS" bottle create second >/dev/null && "$PS" bottle delete second >/dev/null
echo "ok   bottles and registry"
echo "all end-to-end checks passed"
