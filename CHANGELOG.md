# Changelog

## 0.2.7 (2027-01-02)

- Rebuild release binaries for macOS (Apple Silicon) and Debian 13 ARM64 with Clack 0.12.0 and verify Linux builds in Linack 0.2.11.
- Update source build and Linux test harness references to Clack 0.12.0.

## 0.2.6 (2027-01-02)

- Rebuild release binaries for macOS (Apple Silicon) and Debian 13 ARM64 with Clack 0.11.0 and verify Linux builds in Linack 0.2.10.
- Update source build and Linux test harness references to Clack 0.11.0.

## 0.2.5 (2027-01-01)

- Rebuild release binaries for macOS (Apple Silicon) and Debian 13 ARM64 with Clack 0.10.13 (fixing borrowed-view use-after-free in `splitn`/`rsplitn` and view-returning calls) and verify Linux builds in Linack 0.2.9.
- Update source build and Linux test harness references to Clack 0.10.13.

## 0.2.4 (2026-12-29)

- Rebuild release binaries for macOS (Apple Silicon) and Debian 13 ARM64 with Clack 0.10.12 and verify Linux builds in Linack 0.2.8.
- Update source build and Linux test harness references to Clack 0.10.12.

## 0.2.3 (2026-12-29)

- Rebuild release binaries for macOS (Apple Silicon) and Debian 13 ARM64 with Clack 0.10.11 and verify Linux builds in Linack 0.2.6.
- Update source build and Linux test harness references to Clack 0.10.11.

## 0.2.2 (2026-12-28)

- Rebuild release binaries for macOS (Apple Silicon) and Debian 13 ARM64 with Clack 0.10.10.
- Update source build and Linux test harness references to Clack 0.10.10.

## 0.2.1 (2026-12-28)

- Rebuild release binaries for macOS ARM64 and Debian 13 ARM64 with Clack 0.10.7.
- Update source build and Linux test harness references to Clack 0.10.7.

## 0.2.0 (2026-12-27)

- Allow standard x64 MinGit to clone a local repository on the tested Mac. Handle the MSYS2 fixed reservations, static DLL startup, pre-entry APCs, switched stack growth and redirected file handles. MSYS2 fork and the BusyBox distribution's shell selection are still blockers.
- Bridge i686 common controls and shell file dialogs. The editor installed by the i686 Notepad++ NSIS package now passes the offscreen type, save, byte comparison and reopen check.
- Keep headless console diagnostics out of the controlling terminal and redirected protocol streams. Accept `run --mute-audio` for automation; PicoSoft has no audio output backend.
- Optimize environment setup and compile UI helpers for size under Clang. See [measurements](docs/COMPATIBILITY.md) for remaining speed and size differences.
- Extend i686 import and structure handling, GUI callbacks and menus. Test PE32 window creation, subclassing, SEH and an unsigned-file trust check.
- Add native file, directory, volume and process queries, IDN conversion, inherited file and mapping handles, and alertable waits. Keep the application's command line separate from its executable name.
- Cover DLL attachment, guard faults, growable exception tables, scoped IPv6, certificate usage and signed-file verification in the Windows tests.
- Use compact decoded operations, hashed builtin lookup and offset-based PE32 signatures. Report refused fixed reservations on relevant unhandled faults. See [measured results](docs/COMPATIBILITY.md) for speed, size and known program failures.
- Add experimental PE32/i686 execution with translated addresses, FS, a subset of stdcall/cdecl imports, registry views and exception handling.
- Add BMI, host AES rounds, carryless multiplication, random words and selected VEX instructions. Keep unsupported feature sets out of CPU detection.
- Share decoded code across threads and translate hot register-only x86-64 loops on ARM64. Add ARM64 jump buffers, page layout selection, bounded x18 discovery and partial unwind support.
- Reap child processes through host notifications and support overlapped regular files and anonymous pipes. Separate legacy CRT locks from host stream data.
- Add host trust stores, client Schannel, BCrypt operations, classic and COM file dialogs, in-process COM activation, message pipes, shared sections, job controls and batch improvements.
- See [audit status](docs/PICOSOFT-STATUS.md) for remaining limitations.

## 0.1.2 (2026-12-26)

- Hand arguments between Windows processes over local named pipes. Share mutexes, events and semaphores in one bottle.
- Report the host user's identity and object owners. Refuse connections from another host user.
- Open an owned file dialog, restore the calling window after cancellation and let a second thread read or dismiss a headless message box.
- Exercise registry discovery, COM options, dialogs and two-process handoff in the Windows test suite.

## 0.1.1 (2026-12-26)

- Build and run Windows programs on Debian 13 ARM64. Test scripts cover the Linux host as well as macOS.
- Support WinHTTP callbacks and streaming, socket duplication, nonblocking reads and timed waits.
- Enumerate, remove and rename files by handle, preserving junction targets.
- Run batch files with scoped environment changes, argument expansion and 32-bit exit codes. Support command lookup and directory junctions.
- Extend C runtime math and heap support and propagate timeouts to child processes.
- Add window states, keyboard accelerators, drag-and-drop data and shell memory streams.

## 0.1.0 (2026-12-26)

- Run x86-64 and ARM64 Windows programs, with files, threads, sockets, registry, windows and exceptions.
- Bottles, program inspector, test runner, screenshots without a display, and verified updates.
