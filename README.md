# PicoSoft

Run 64-bit Windows programs on Apple silicon Macs in milliseconds: one 1.1 MB binary, with no Wine, no virtual machine and no Windows installation.

Running Windows test builds or tools on a Mac usually means a 989 MB CrossOver bundle that no longer launches on macOS 27 without macOS Rosetta, or 399 MB of QEMU and multi-gigabyte VM disks. PicoSoft runs real C, C++, Go and Clack Windows executables natively in 6 ms using 591-byte bottles.

| Measure (Apple M5 Max, macOS 27) | PicoSoft 0.1.0 | Stock CrossOver | Stock QEMU 11.1.2 |
| --- | ---: | ---: | ---: |
| Install size on disk | 1.1 MB | 989 MB | 399 MB |
| New bottle or prefix | 591 bytes | ~500 MB+ | multi-GB disk |
| Run Win64 hello.exe (median) | 6 ms | Fails (no x86-64) | 143 ms (help only) |

Measured on one Mac with macOS 27; [details](docs/BENCHMARKS.md), [architecture](docs/ARCHITECTURE.md), [updates](docs/updates.md).

## Install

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

PicoSoft suits command-line tools, compatibility tests and simple windowed programs. It has no Direct3D, audio or services, and interprets x86-64 code so heavy computation is slow. 32-bit programs use the optional Linack backend. Linux C sources compile cleanly on Debian 13; full Linux runtime testing is in progress. [All limits](docs/ARCHITECTURE.md#limits).

A Windows program runs with your own user permissions; PicoSoft is not a sandbox.

## Privacy

PicoSoft has no telemetry and needs no account.
Bottles, virtual registries and settings stay on your computer under mode 0600 and 0700.
Once a day at most, it asks GitHub for the latest release without any identifier; disable this with `PICOSOFT_NO_UPDATE_CHECK=1`.
Full details are in [PRIVACY.md](PRIVACY.md).

## License

Apache-2.0. See [LICENSE](LICENSE).
