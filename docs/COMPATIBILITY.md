# Windows program checks (unreleased)

Host: macOS arm64, Clack 0.10.3 release build, headless. From `1b4f10f` was rebuilt with the same compiler. Programs were built locally; no Windows system DLLs were installed. “Pass” covers only the workload shown, not every option of the program.

| Windows program | Machine | Check | Baseline | Candidate |
|---|---|---|---|---|
| Go 1.27.3 `cmd/gofmt` | x64 | Format `tests/windows/program.go` from stdin, compare against host gofmt | Pass | Pass |
| Go 1.27.3 `cmd/gofmt` | ARM64 | Same byte comparison | Pass | Pass |
| Go 1.27.3 `cmd/addr2line` | x64 | Resolve `main.main` in the x64 Go test program, compare against host addr2line | Not run | Pass |
| Go `program.go` | x64 | Goroutines, exception recovery, loopback sockets, deadlines, child process | Pass | Pass |
| Go `program.go` | ARM64 | Same workload | Pass | Pass |
| MinGW-w64 `cpu.cpp` | x64 | Static C++ CPU and exception checks | Pass | Pass |
| MinGW-w64 `wow.c` | i686 | TEB, filesystem, registry, VEH | Pass | Pass |
| MinGW-w64 `wow.c` GUI | i686 | Headless message box | Not run | Pass |
| MinGW-w64 `window.c` | x64 | Offscreen PNG and exit code | Not run | Pass |
| LLVM `arm.c` | ARM64 | Native signal fault, resume with modified vector and condition flags | Fail (unhandled access violation) | Pass |
| MinGW-w64 `core.c` | x64 | API fault, epilogue, decode, floating point, heaps, waits and CRT regressions | Fail (environment lock timeout) | Pass |

Build Go tools with `GOOS=windows GOARCH=amd64 go build -o build/gofmt.exe cmd/gofmt` and similarly for `arm64` or `cmd/addr2line`. Use `go tool nm` on the x64 test binary to obtain the address. The in-tree checks use `scripts/e2e.sh`. This is not evidence for installers, GPU workloads, interactive desktop operation or general compatibility with Windows software.

## Measurements

Wall-clock medians in ms, including startup and shutdown, one warmup then seven measured runs per binary, alternating order on a shared host. Default JIT setting, `run --headless --timeout 6000`, same executables and bottle. The Go test includes a deliberate socket deadline. The loop is a synthetic microbenchmark, not an application. No comparison against Wine or CrossOver was made.

| Workload | Baseline (ms) | Candidate (ms) | Change |
|---|---:|---:|---:|
| hello | 5.782 | 5.943 | +2.8% |
| loop | 37.135 | 37.034 | -0.3% |
| cpu | 8.797 | 8.777 | -0.2% |
| wow | 6.049 | 5.990 | -1.0% |
| go-amd64 | 220.568 | 220.677 | +0.0% |
| go-arm64 | 234.430 | 228.997 | -2.3% |
| gofmt | 15.229 | 15.195 | -0.2% |
| gofmt-arm | 14.587 | 14.684 | +0.7% |

Release executable: 1,531,384 → 1,598,664 bytes (+4.4%). Results are mixed; this build is not a demonstrated across-the-board speedup or a size reduction.

Candidate: `98c795f`. macOS: 28 unit checks, strict verification (0 unproved), 29 directory programs plus standalone ARM64, TLS, JIT-off, screenshot and CLI checks passed. Debian 13 ARM64 through Linack: 28 unit checks and all Linux script checks passed, including 28 directory programs and separate Go ARM64. Standalone LLVM ARM64 fixture skipped on Linux (COFF tools unavailable).
