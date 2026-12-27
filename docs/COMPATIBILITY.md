# PicoSoft 0.2.0 candidate checks

Code: `84bc970`. Host: Apple M5 Max, macOS 27.0.1 ARM64, Clack 0.10.4 release build. All application tests were headless. A pass describes only the listed operation, not the whole application. No comparison against Wine or CrossOver was made.

| Windows program | Machine | Operation | Result |
|---|---|---|---|
| 7-Zip 26.06 `7za` | x64, ARM64, i686 | Create a two-file directory archive, test and extract it, compare trees | Pass |
| ripgrep 14.1.1 | x64 GNU and MSVC | Recursive sorted search with line numbers, two matches | Pass |
| ripgrep 16.0.0 | x64, ARM64, i686 MSVC | Same search | Pass |
| BusyBox | x64, ARM64, i686 | SHA-256, grep, shell pipelines with tr and sort | Pass |
| curl 8.24.0 | x64 | HTTPS GET of example.com, local file transfer and byte comparison | Pass |
| MinGit 2.56.1.windows.2, both distributions | x64 | Version, init, add, commit, status, log and fsck | Pass |
| MinGit BusyBox | x64 | Local clone with no sh.exe | **Fail** (128; `-c: applet not found`) |
| MinGit BusyBox | x64 | Local clone with BusyBox copied to sh.exe on the guest PATH, host fsck | Pass |
| Standard MinGit | x64 | Local clone; direct sh.exe invocation | **Fail** (128 and 5; MSYS2 fixed reservation refused) |
| CPython 3.13.9 embedded | x64 | JSON, hashes, SQLite, host roots, loopback TLS, ctypes, threads, subprocess and asyncio | Pass |
| Node 22.14.0 | x64 | Files, crypto, child process, worker threads, loopback HTTP and HTTPS | Pass |
| Go `program.go` | x64, ARM64 | Goroutines, fault recovery, loopback echo, deadline, child process | Pass |
| Go `timed`, `timer_check` | x64 | Timed stages and 10/50/100 ms sleep probes | Pass |
| Go `go_https` | x64 | Loopback TLS with disposable test root | Pass |
| Go `gofmt` | x64, ARM64 | Format `tests/windows/program.go`, compare to host gofmt | Pass |
| Go `addr2line` | x64 | Compare `main.main` resolution with host addr2line | Pass |
| Plink 0.85 | ARM64, i686 | Version output only (`-V`) | Pass |
| SQLite CLI | ARM64 | Create, insert, reopen, select and integrity check | Pass |
| Notepad++ portable | x64 | Type, save, compare bytes, reopen via dialog, capture offscreen images | Pass |
| Notepad4 | x64 | Type, save, compare bytes and capture offscreen images | Pass |
| 7-Zip File Manager and PuTTY | x64 | Offscreen PNG capture and exit | Pass |
| Notepad++ NSIS | i686 | Silent extraction into the test bottle | Pass |
| Notepad++ installed from NSIS | i686 | Launch and capture | **Fail** (255; access violation in WM_CREATE, no screenshot) |

See the [audit](PICOSOFT-STATUS.md) for the two distinct MinGit failures. No interactive window, audio, installer ecosystem or general Windows compatibility is implied.

## Test suites

`clack build --release .`, `clack test .`, `clack verify --strict .` and `scripts/e2e.sh` succeeded on macOS: 34 unit tests, 87 proved, 832 runtime checked, 0 unproved, 34 directory programs. The standalone ARM64 fixture, PE32 GUI, HTTPS, JIT-off, screenshot, timeout, CLI and Authenticode checks also passed.

`scripts/test-linux.sh` through Linack on Debian 13 ARM64, Clack 0.10.3, passed 34 unit checks, 33 directory programs and the separate ARM64 Go test. The standalone ARM64 fixture was skipped there (LLVM COFF tools unavailable). MinGW warned about the `%la` scanf test in `core.c`; that test passed. The downloaded application matrix above was not repeated on Linux.

## Measurements

Wall-clock medians on the shared Mac including startup and shutdown. Each executable had one warmup and 101 timed launches per version; order alternated AB/BA. Both used the same bottle, default JIT setting, update checks disabled and `run --headless --timeout 6000`. Required successful exit and checked stdout, normalizing CRLF. For the Go tools use `GOOS=windows GOARCH=amd64 go build -o gofmt_amd64.exe cmd/gofmt` and repeat for arm64. The [hello source](BENCHMARKS.md) and in-tree fixtures use MinGW-w64. The Go program includes a deliberate socket deadline.

| Workload | Installed 0.1.2 (ms) | Candidate (ms) |
|---|---:|---:|
| hello | 5.786 | 5.842 |
| cpu | 9.137 | 8.947 |
| loop | 113.918 | 35.644 |
| wow | Unsupported (126) | 6.797 |
| Go program x64 | 127.012 | 76.213 |
| Go program ARM64 | 153.010 | 93.469 |
| gofmt x64 | 15.603 | 15.885 |
| gofmt ARM64 | 15.142 | 14.986 |

The synthetic integer loop was 3.20× faster. The hello and x64 gofmt medians were higher by 0.056 ms and 0.282 ms respectively. Small differences may reflect host scheduling. The installed signed executable was 1,302,592 bytes; the local release build was 1,819,176 bytes. These results do **not** demonstrate a smaller binary or an across-the-board speedup.
