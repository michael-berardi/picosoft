# Architecture

| Part | File |
|---|---|
| Commands, inspector, bottles, registry, updates | `src/*.cl` |
| x86-64 interpreter, loader, exceptions, ARM64 bridge | `platform/picosoft_cpu.c` |
| Windows functions | `platform/picosoft_win32.c` |
| Text and windows on macOS | `platform/macos/picosoft_gui.m` |
| Built-in font for Linux | `platform/linux/picosoft_gui_linux.c` |

A run maps the program and its DLLs, applies relocations and points each import at another DLL or at a PicoSoft function. x86-64 code is decoded into blocks and interpreted. ARM64 code runs directly on the processor, and only its calls to Windows are caught. Each Windows thread is a host thread.

C: is the bottle's `drive_c` folder and Z: is the host's root. The registry is one JSON file, locked while it changes.

## Windows programs working together

A bottle has a private `ipc` folder. Local byte- and message-mode pipes use Unix sockets. Message pipes frame each write with a four-byte length. Named sections use locked files, retained by open views. Both ends check the host user before exchanging data. Named events, mutexes and semaphores share state and locks between processes in the same bottle. Windows SIDs describe the host user and group; the host, not a Windows access list, controls access. The bottle is not an isolation boundary. Don't run untrusted programs.

The classic open/save dialogs and the COM file pickers use native panels on macOS in GUI mode. Headless they open an owned dialog. In headless mode the program must supply a response or cancel it; use `--timeout` for unattended tests. It never selects a file by itself. Headless message boxes accept a reply from another thread before falling back to the unattended response.

In-process COM classes are registered under `HKCR\CLSID\{...}\InprocServer32`. The built-in command shell runs pipeline stages concurrently in separate shells and supports parenthesized branches, `for` loops and delayed expansion.

The Windows ROOT store reads macOS trust anchors or a Linux PEM bundle. Added roots live only in the guest process. The host verifies chains and server names via Security.framework or dynamically loaded OpenSSL. SSPI uses client-side stream TLS; the guest owns the socket. Tests generate a disposable loopback CA and server using the `openssl` command, without modifying system trust.

## Limits

- There are no remote pipes, impersonation or Windows ACL enforcement. File dialogs do not support application templates or hooks. For a headless multi-selection, enter quoted file names separated by spaces.

- 32-bit programs are not run natively. With Linack installed and `PICOSOFT_LINACK_IMAGE` naming an image that holds a compatibility layer, they can be handed over to it. That image must itself support i386 execution. Rosetta alone cannot run a 32-bit Linux loader.
- ARM64 programs that keep code and writable data within one 16 KB page are refused on macOS. ARM64 C++ exceptions and `setjmp` are not supported.
- There is no AVX, Direct3D, OpenGL, audio, out-of-process COM servers, services or drivers. Personal certificates are not imported from host keychains. PFX private-key import and server-side Schannel are not implemented.
- A call to a missing function ends the program with a message that names it. `picosoft inspect` lists missing imports beforehand.
- Linux ARM64 is tested on Debian 13 with glibc and libcurl. Windows are offscreen only. Run `CLACK_SOURCE=/path/to/clack scripts/test-linux.sh` on a Mac to repeat the Linux build and Windows tests inside Linack.
- Drawing is tested offscreen. Windows on screen (`--gui`, the default for windowed programs) have not been tested by hand yet.
