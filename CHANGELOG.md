# Changelog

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
