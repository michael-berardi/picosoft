# PicoSoft

PicoSoft runs selected Windows programs on Apple silicon Macs and ARM64 Linux without a Windows installation. It interprets x86 and x86-64, translates some hot integer loops and runs ARM64 code directly. The i686 backend is experimental.

The 0.2.0 candidate passed 34 unit tests on each of macOS and Debian 13 ARM64. The end-to-end suites passed with 34 directory programs on macOS and 33 on Linux, plus separate checks. On macOS, headless checks included 7-Zip, ripgrep, Python 3.13, Node 22 and the portable x64 Notepad++ editor. The NSIS-installed i686 Notepad++ editor also saved and reopened a file, and standard MinGit cloned a local repository. **MinGit BusyBox local clone and an MSYS2 shell pipeline still failed.** See [program checks](docs/COMPATIBILITY.md) for the exact scope.

[Measurements and limits](docs/BENCHMARKS.md) · [Architecture](docs/ARCHITECTURE.md) · [Updates](docs/updates.md)

## Install

On an Apple silicon Mac (macOS 14+) or an ARM64 Linux system with glibc (tested on Debian 13):

```sh
curl -fsSL https://raw.githubusercontent.com/michael-berardi/picosoft/main/install.sh | sh
```

Or build from source with Clack 0.10.3:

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

PicoSoft suits command-line tools, compatibility tests and simple windowed programs. It has no Direct3D, audio or services. Most x86-64 instructions still run through an interpreter. Built-in i686 support is experimental; only a subset of Win32 and CRT calls is marshalled. This is not a general substitute for Wine or CrossOver. On Linux, drawing is offscreen only. [Limits](docs/ARCHITECTURE.md#limits) · [Audit status](docs/PICOSOFT-STATUS.md).

A Windows program runs with your own user permissions; PicoSoft is not a sandbox.

## Privacy

PicoSoft has no telemetry and needs no account.
Bottles, virtual registries and settings stay on your computer in local folders.
Once a day at most, it asks GitHub for the latest release without any identifier; disable this with `PICOSOFT_NO_UPDATE_CHECK=1`.
Full details are in [PRIVACY.md](PRIVACY.md).

## License

Apache-2.0. See [LICENSE](LICENSE).
