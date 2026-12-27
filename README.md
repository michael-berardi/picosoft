# PicoSoft

PicoSoft runs 64-bit Windows test programs on Apple silicon without Windows, Wine or a virtual machine. It matched the expected output of all 784 programs in Clack’s Windows compatibility suite.

One executable under 2 MB interprets x86-64 code and runs ARM64 instructions directly on Apple silicon. A new bottle starts with 591 bytes of file contents. No Windows disk image or background service is required.

| Check | Result |
| --- | ---: |
| Clack Windows compatibility programs on macOS | 784 of 784 |
| Bezel native Win32 checks | 120 of 120 |
| Bezel window, dialog and shortcut checks | 19 of 19 |
| Win64 hello.exe on an Apple M5 Max, median of 15 runs | 5.0 ms |

[Measurements and limits](docs/BENCHMARKS.md) · [Architecture](docs/ARCHITECTURE.md) · [Updates](docs/updates.md)

## Install

On an Apple silicon Mac (macOS 14+) or an ARM64 Linux system with glibc (tested on Debian 13):

```sh
curl -fsSL https://raw.githubusercontent.com/michael-berardi/picosoft/main/install.sh | sh
```

Or build from source with Clack 0.10.0:

```sh
git clone https://github.com/michael-berardi/picosoft.git
cd picosoft
clack build --release .
```

## First use

Run a Windows console executable, capture a headless GUI screenshot, inspect PE imports, or run a test folder:

```sh
picosoft run app.exe --its-own-option
picosoft run --headless --screenshot window.png app.exe
picosoft inspect app.exe
picosoft test build/windows
```

PicoSoft suits command-line tools, compatibility tests and simple windowed programs. It has no Direct3D, audio or services, and interprets x86-64 code so heavy computation is slow. There is no built-in 32-bit support. On Linux, drawing is offscreen only. [All limits](docs/ARCHITECTURE.md#limits).

A Windows program runs with your own user permissions; PicoSoft is not a sandbox.

## Privacy

PicoSoft has no telemetry and needs no account.
Bottles, virtual registries and settings stay on your computer in local folders.
Once a day at most, it asks GitHub for the latest release without any identifier; disable this with `PICOSOFT_NO_UPDATE_CHECK=1`.
Full details are in [PRIVACY.md](PRIVACY.md).

## License

Apache-2.0. See [LICENSE](LICENSE).
