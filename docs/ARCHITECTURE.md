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

## Limits

- 32-bit programs are not run natively. With Linack installed and `PICOSOFT_LINACK_IMAGE` naming an image that holds a compatibility layer, they are handed over to it.
- ARM64 programs that keep code and writable data within one 16 KB page are refused on macOS. ARM64 C++ exceptions and `setjmp` are not supported.
- There is no AVX, Direct3D, OpenGL, audio, COM servers, services, drivers or Windows certificate store. Go programs therefore cannot verify HTTPS certificates.
- A call to a missing function ends the program with a message that names it. `picosoft inspect` lists missing imports beforehand.
- The Linux sources have not been built or tested yet.
- Drawing is tested offscreen. Windows on screen (`--gui`, the default for windowed programs) have not been tested by hand yet.
