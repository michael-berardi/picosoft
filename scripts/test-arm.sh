#!/usr/bin/env bash
# Build without a Windows SDK, using LLVM's ARM64 COFF tools.
set -eu
out="$1"
root="$(cd "$(dirname "$0")/.." && pwd)"
mkdir -p "$out"
cd "$out"
cat >kernel32.def <<'DEF'
LIBRARY kernel32.dll
EXPORTS
ExitThread
ExitProcess
CreateThread
WaitForSingleObject
GetExitCodeThread
SetLastError
GetLastError
IsProcessorFeaturePresent
RtlLookupFunctionEntry
RtlVirtualUnwind
AddVectoredExceptionHandler
RaiseException
DEF
printf 'LIBRARY msvcrt.dll\nEXPORTS\n_setjmp\nlongjmp\nmemset\n' >msvcrt.def
for name in kernel32 msvcrt; do llvm-dlltool -m arm64 -d "$name.def" -l "$name.lib"; done
clang --target=aarch64-pc-windows-msvc -O2 -funwind-tables -c "$root/tests/windows/arm.c" -o arm.obj
lld-link /entry:entry /nodefaultlib /subsystem:console /out:arm.exe arm.obj kernel32.lib msvcrt.lib
