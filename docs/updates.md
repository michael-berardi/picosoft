<!-- update-contract: v1 -->
# Updates

PicoSoft checks for newer stable releases once a day and makes updating one step.

In a terminal, PicoSoft may print a short notice when a newer release exists: after a command, or before `picosoft run` starts a program. For `run`, a check that is due happens in the background.

| Command | Effect |
| --- | --- |
| `picosoft update` | Show the new version and notes, then install it |
| `picosoft update --check` | Report only: exit 0 current, 10 update available, 1 check failed |
| `picosoft update --skip` | Hide the notice until a newer version |
| `picosoft update --auto on\|off\|status` | Automatic updates (off by default) |
| `picosoft update --rollback` | Restore the previous binary |

- One anonymous GET to the public latest-release record, at most once every 24 hours, with no identifiers or telemetry.
- CLI checks are automatically off without a terminal, in `CI`, or with `PICOSOFT_NO_UPDATE_CHECK=1`.
- Downloads are verified against `SHA256SUMS` and swapped atomically, keeping one previous copy for rollback (cleaned up after the new version runs, at most 7 days).
- Homebrew installs update via `brew upgrade picosoft`.
- The release repository comes from the `repository` field in `clack.toml`. A build without it never checks.

