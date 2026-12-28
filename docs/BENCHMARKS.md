# PicoSoft measurements

[0.2.0 candidate: headless workloads, alternating medians and size](COMPATIBILITY.md). The results below are historical and were not used as the candidate baseline.

## 0.1.2 measurements

Apple M5 Max, macOS 27.0.1, 2026-12-26. A signed macOS arm64 binary ran a Win64 console program with `picosoft run hello.exe` 15 times. Each run includes process startup and exit, and must print `hello-from-win64` and exit successfully. The median was **5.046 ms**. The binary is about 1.3 MB, and a new bottle had 591 bytes of file contents, not including filesystem overhead.

Microseconds in order:

```text
242898 4726 5131 4913 4902 5026 5133 5014 5046 5255 4991 4800 5407 5097 5056
```

Compile this example with `x86_64-w64-mingw32-gcc -O2 hello.c -o hello.exe`:

```c
#include <stdio.h>
int main(void) { puts("hello-from-win64"); return 0; }
```

## Compatibility, not Windows certification

- Clack 0.10.0: 784 of 784 compiled Windows programs matched expected output on macOS (`tests/windows/run.sh`, PicoSoft runner, no PicoSoft-specific exclusions). <!-- audit: older clack -->
- Bezel 0.7.2: 120 of 120 native checks, 19 of 19 window checks and all three single-instance modes passed headless on macOS and Debian 13 ARM64. The macOS run also tested restart, the standalone manifest and WebView2 discovery with a mock DLL. It did not render a real WebView2 page. The 32-bit installers run separately under Wine, not PicoSoft.
- `scripts/e2e.sh` exercises C, C++, Go and Clack programs, sockets, WinHTTP, child processes, files, registry and offscreen drawing. `scripts/test-linux.sh` repeats the tests on Debian 13 ARM64. The Linux renderer is offscreen only.

## Historical ARM64 translator benchmark

On a loaded Apple silicon Mac, `tests/windows/loop.c` (30 million dependent integer iterations, including process startup and a FlushInstructionCache check) took median 123.521 ms with `PICOSOFT_JIT=0` versus 37.243 ms enabled, **3.32×**. Eight observations per mode alternated in 0/1/1/0 order, with identical checked results. This deliberately exercises the translator's supported loop shape, not application throughput. Do not extrapolate the absolute timings to an idle machine. `scripts/e2e.sh` checks the C++ CPU tests at both optimization levels, vector answers and the loop in both modes. PE32 tests require i686 MinGW; the standalone native ARM64 test requires clang, llvm-dlltool and lld-link on PATH.
