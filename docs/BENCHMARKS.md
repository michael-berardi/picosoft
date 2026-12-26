# Benchmarks

Measured on an Apple M5 Max with macOS 27.0.1 on 2026-12-26. All baselines ran stock as installed on the same machine, with no custom tuning.

## PicoSoft 0.1.0 vs stock CrossOver and stock QEMU 11.1.2

| Measure (Apple M5 Max, macOS 27.0.1) | PicoSoft 0.1.0 | Stock CrossOver | Stock QEMU 11.1.2 |
| --- | ---: | ---: | ---: |
| Install size on disk | 1.1 MB | 989 MB | 399 MB |
| New bottle / prefix size | 591 bytes | ~500 MB+ | multi-GB image |
| Run Win64 `hello.exe` (median of 15) | 6 ms | Fails on macOS 27* | 143 ms (`-machine help` only) |
| Peak memory (`hello.exe`) | 8.5 MB | N/A | N/A |

\* Stock CrossOver's `wineloader` is an x86-64 macOS binary and fails to start on macOS 27 Apple silicon (`Bad CPU type in executable`, OS error 86). Stock QEMU 11.1.2 takes 143 ms just to print `-machine help` before booting any guest OS.

## Real Windows compatibility suite

- MinGW-w64 `hello.exe` (`x86_64-w64-mingw32-gcc -O2`): 6 ms median across 15 runs (5 to 8 ms).
- PicoSoft end-to-end suite (`scripts/e2e.sh`): 8 compiled Windows programs (C and C++ at `-O0` and `-O2`, shell, Clack, Go `amd64` and Go `arm64`), plus headless Win32 GUI rendering to PNG (307 unique colors), PE inspector, bottles, and registry — all pass directly on macOS 27 ARM64 without Wine or a VM.
- Clack Windows trust sample (20 compiled `x86_64-pc-windows-gnu` `.exe` programs from Clack's trust suite): 20/20 exact stdout matches in 9.4 seconds total including cross-compilation.

## Compute note

x86-64 code is interpreted on Apple silicon so PicoSoft needs no Rosetta and no JIT-writable code pages. A loop of 100 million xorshift steps took 1.3 seconds, so heavy CPU-bound x86-64 computation is slower than native hardware. ARM64 Windows PE32+ binaries run directly on Apple silicon.
