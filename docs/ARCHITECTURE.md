# Architecture

| Part | File |
|---|---|
| Commands, inspector, bottles, registry, updates | `src/*.cl` |
| x86 and x86-64 interpreter, loader, exceptions, ARM64 bridge | `platform/picosoft_cpu.c` |
| Windows functions | `platform/picosoft_win32.c` |
| Text and windows on macOS | `platform/macos/picosoft_gui.m` |
| Built-in font for Linux | `platform/linux/picosoft_gui_linux.c` |

A run maps the program and its DLLs, applies relocations and points each import at another DLL or at a PicoSoft function. x86 code is decoded into shared blocks. On ARM64, eligible x86-64 register loops are compiled after 64 visits. The translator uses a bounded code cache with MAP_JIT on macOS and writable-then-executable pages on Linux. Unsupported blocks stay interpreted. Set `PICOSOFT_JIT=0` for interpreter-only x86 execution. ARM64 code runs directly on the processor, with API stubs and traps for selected TEB accesses. Each Windows thread is a host thread.

C: is the bottle's `drive_c` folder and Z: is the host's root. The registry is one JSON file, locked while it changes.

PE32 guests see 32-bit offsets into a sparse, aligned mapping. FS addresses the thread environment block. The import layer translates pointer arguments and distinguishes caller and callee stack cleanup. System DLL searches use SysWOW64; HKLM Software opens can select the 32-bit view. See `platform/picosoft_wow.inc` for supported signatures.

Child exits are collected through kqueue on macOS or epoll and pidfds on Linux, with blocking waitpid fallback. Regular file requests with FILE_FLAG_OVERLAPPED use an in-process worker; pipes and sockets use a separate readiness loop. Windows applications must keep buffers and OVERLAPPED records valid until completion. Neither worker outlives the guest process.

## Windows programs working together

A bottle has a private `ipc` folder. Local byte- and message-mode pipes use Unix sockets. Message pipes frame each write with a four-byte length. Named sections use locked files, retained by open views. Both ends check the host user before exchanging data. Named events, mutexes and semaphores share state and locks between processes in the same bottle. Windows SIDs describe the host user and group; the host, not a Windows access list, controls access. The bottle is not an isolation boundary. Don't run untrusted programs.

The classic open/save dialogs and the COM file pickers use native panels on macOS in GUI mode. Headless they open an owned dialog. In headless mode the program must supply a response or cancel it; use `--timeout` for unattended tests. It never selects a file by itself. Headless message boxes accept a reply from another thread before falling back to the unattended response.

In-process COM classes are registered under `HKCR\CLSID\{...}\InprocServer32`. The built-in command shell runs pipeline stages concurrently in separate shells and supports parenthesized branches, `for` loops and delayed expansion.

The Windows ROOT store reads macOS trust anchors or a Linux PEM bundle. Added roots live only in the guest process. The host verifies chains and server names via Security.framework or dynamically loaded OpenSSL. SSPI uses client-side stream TLS; the guest owns the socket. Tests generate a disposable loopback CA and server using the `openssl` command, without modifying system trust.

## Limits

- There are no remote pipes, impersonation or Windows ACL enforcement. File dialogs do not support application templates or hooks. For a headless multi-selection, enter quoted file names separated by spaces.

- PE32 is experimental. Complex structures, many CRT and Win32 calls, 16-bit addressing and general SEH unwinding are unsupported. `--backend linack` is still an explicit alternative with a suitable image. The inspector checks API names, not availability of every 32-bit thunk.
- ARM64 relocatable images can shift to avoid code/data overlap on 16 KB pages. Layouts that cannot be separated are refused. Guest jump buffers, vectored raises and some .pdata unwinding work; full C++ exceptions, arbitrary indirect x18 accesses and complete ABI support do not.
- BMI, AES (where available), PCLMUL and RDRAND are exposed. Only selected AVX, AVX2, F16C and FMA forms work; the respective CPUID flags remain clear. Dynamic x86 code should call FlushInstructionCache after modification. Some mixed-object and GUI waits still use timed rechecks.
- There is no Direct3D, OpenGL, audio, out-of-process COM servers, services or drivers. Personal certificates are not imported from host keychains. PFX private-key import and server-side Schannel are not implemented.
- A call to a missing function ends the program with a message that names it. `picosoft inspect` lists missing imports beforehand.
- Linux ARM64 is tested on Debian 13 with glibc and libcurl. Windows are offscreen only. Run `CLACK_SOURCE=/path/to/clack scripts/test-linux.sh` on a Mac to repeat the Linux build and Windows tests inside Linack.
- Drawing is tested offscreen. Windows on screen (`--gui`, the default for windowed programs) have not been tested by hand yet.
