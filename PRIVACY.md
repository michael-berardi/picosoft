# Privacy

PicoSoft has no telemetry and no account.

- Bottles, registries and settings stay on your computer, under `~/.local/share/picosoft` and `~/.config/picosoft`.
- At most once a day, in a terminal, it asks GitHub for the latest release number. The request carries no identifier. `PICOSOFT_NO_UPDATE_CHECK=1` turns it off.
- Windows programs that you run can use the network and read your files with your own rights. PicoSoft adds no connections of its own to theirs.
- In GUI mode, Windows programs can read and write the macOS text clipboard. Headless mode uses a private, in-memory clipboard. Certificate trust changes made by a program do not change host trust settings.

- CPU translation and asynchronous I/O run locally in the current process. The translation cache is in memory only. The optional Linack backend runs in the image configured by the user. Windows code is not sandboxed by the built-in engine.
