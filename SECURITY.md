# Security

PicoSoft is not a sandbox. A Windows program runs with your user rights, and drive Z: is your whole file system. Run only programs you trust.

- Program files are untrusted input: the loader and inspector check every offset against the file's size.
- HTTPS through WinHTTP uses TLS 1.2 or newer, and programs cannot turn certificate checks off.
- Updates are installed only when their SHA-256 checksum matches the release.

Report a vulnerability through a private security advisory on the GitHub repository.
