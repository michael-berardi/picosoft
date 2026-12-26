# PicoSoft 0.1.1 measurements

Apple M5 Max, macOS 27.0.1, 2026-12-26. A signed macOS arm64 binary ran a Win64 console program with `picosoft run hello.exe` 15 times. Each run includes process startup and exit, and must print `hello-from-win64` and exit successfully. The median was **7.083 ms**. The binary is about 1.2 MB, and a new bottle had 591 bytes of file contents, not including filesystem overhead.

Microseconds in order:

```text
9599 8526 6619 8014 6960 6959 7177 7083 7298 6757 7431 7043 7031 7048 7387
```

Compile this example with `x86_64-w64-mingw32-gcc -O2 hello.c -o hello.exe`:

```c
#include <stdio.h>
int main(void) { puts("hello-from-win64"); return 0; }
```

## Compatibility, not Windows certification

- Clack 0.10.0: 784 of 784 compiled Windows programs matched expected output on macOS (`tests/windows/run.sh`, PicoSoft runner, no PicoSoft-specific exclusions).
- Bezel 0.7.2: 120 of 120 checks in the default `test_win_native.exe` run passed headless on macOS. That test does not cover every mode, named pipes, installers, or the WebView2 runtime.
- `scripts/e2e.sh` exercises C, C++, Go and Clack programs, sockets, WinHTTP, child processes, files, registry and offscreen drawing. `scripts/test-linux.sh` repeats the tests on Debian 13 ARM64. The Linux renderer is offscreen only.

## Stock baselines on the same Mac

The stock CrossOver bundle used 989 MB. Its x86-64 Mac loader could not start on this machine (`Bad CPU type in executable`), so there is no CrossOver execution time. QEMU 11.1.2 used 399 MB before any guest disk; printing its help is not a Windows workload. Neither is a speed baseline. Both support substantially different workloads. PicoSoft interprets x86-64 instructions and is not a substitute for testing a release on Windows.
