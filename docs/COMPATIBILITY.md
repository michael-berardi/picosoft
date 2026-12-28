# PicoSoft 0.2.0 candidate checks

Code: `8bd6ce9`. Host: Apple M5 Max, macOS 27.0.1 ARM64, Clack 0.10.4 release build. <!-- audit: older clack --> All application tests were headless. A pass describes only the listed operation, not the whole application. No comparison against Wine or CrossOver was made.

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
| Standard MinGit | x64 | Local clone, matching HEAD, host fsck; direct `sh.exe -c "echo ok"` | Pass, with MSYS2 warnings |
| Standard MinGit MSYS2 | x64 | `sh.exe -c "echo ok \| cat"` | **Fail** (254; fork unsupported) |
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
| Notepad++ installed from NSIS | i686 | Launch, type, save, compare 33 bytes, reopen and capture offscreen images | Pass |

See the [audit](PICOSOFT-STATUS.md) for the address-space diagnosis and remaining MinGit limitations. No interactive window, audio, installer ecosystem or general Windows compatibility is implied.

The i686 editor previously read a null object at `0x44671a` (`mov 0x44(%esi), %edx`) after `TCM_GETITEMW`: the control used the x64 offset and width for `TCITEM.lParam`. The i686 control now reads and writes four bytes at offset 24. The save/reopen path also exercises the PE32 shell COM bridge. Saved text: `Hello from Notepad++ on PicoSoft!` (no trailing newline).

## Test suites

`clack build --release .`, `clack test .`, `clack verify --strict .` and `scripts/e2e.sh` succeeded on macOS: 34 unit tests, 87 proved, 832 runtime checked, 0 unproved, 34 directory programs. The standalone ARM64 fixture, PE32 GUI and COM file dialogs, HTTPS, JIT-off, screenshot, timeout, CLI and Authenticode checks also passed.

`scripts/test-linux.sh` through Linack on Debian 13 ARM64, Clack 0.10.3, <!-- audit: older clack --> used the prebuilt local test image and passed 34 unit checks, 33 directory programs and the separate ARM64 Go test. The standalone ARM64 fixture was skipped there (LLVM COFF tools unavailable). MinGW warned about the `%la` scanf test in `core.c` and a thread-environment-block intrinsic; both programs passed. A separate Linack check of the standard MinGit distribution passed `sh.exe -c "echo ok"`, local clone and guest `git fsck` on Linux, with the same MSYS2 warnings. The rest of the downloaded application matrix was not repeated there.

## Measurements

Wall-clock medians on the shared Mac including startup and shutdown. Each executable ran in a detached session with standard input disconnected and output captured to files. Each had one warmup and 101 timed launches per version; order alternated AB/BA. Both used the same bottle, default JIT setting, update checks disabled and `run --headless --timeout 6000` (also `--mute-audio` on the candidate; 0.1.2 is silent and lacks that flag). Required successful exit and checked stdout, normalizing CRLF. For the Go tools use `GOOS=windows GOARCH=amd64 go build -o gofmt_amd64.exe cmd/gofmt` and repeat for arm64. The [hello source](BENCHMARKS.md) and in-tree fixtures use MinGW-w64. The Go program includes a deliberate socket deadline.

| Workload | Installed 0.1.2 (ms) | Candidate (ms) |
|---|---:|---:|
| hello | 8.560 | 8.588 |
| cpu | 11.279 | 10.864 |
| loop | 140.415 | 40.812 |
| wow | Unsupported (126) | 14.933 |
| Go program x64 | 201.120 | 89.194 |
| Go program ARM64 | 240.180 | 107.995 |
| gofmt x64 | 24.852 | 25.208 |
| gofmt ARM64 | 21.290 | 21.122 |

The synthetic integer loop was 3.44× faster. The hello and x64 gofmt medians were higher by 0.028 ms and 0.356 ms respectively. Small differences may reflect host scheduling. The previous harness and load yielded different absolute medians (hello 5.786/5.842 ms, x64 gofmt 15.603/15.885 ms); compare within a run. The installed signed executable was 1,302,592 bytes. The local release build was 1,721,496 bytes, down 97,680 from the earlier 1,819,176-byte candidate. These results do **not** demonstrate a smaller binary than 0.1.2 or an across-the-board speedup.
