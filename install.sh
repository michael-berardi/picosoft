#!/bin/sh
# Installs PicoSoft from a GitHub release after verifying its SHA-256 checksum.
# Optional: PICOSOFT_REPO, PICOSOFT_VERSION, PICOSOFT_BIN_DIR
set -eu
repo="${PICOSOFT_REPO:-michael-berardi/picosoft}"
bin_dir="${PICOSOFT_BIN_DIR:-$HOME/.local/bin}"
fetch() { curl --fail --silent --show-error --location --proto '=https' --proto-redir '=https' --tlsv1.2 "$@"; }
case "$(uname -s)" in Darwin) os=macos ;; Linux) os=linux ;; *) echo "install: unsupported system $(uname -s)" >&2; exit 1 ;; esac
arch="$(uname -m)"
[ "$arch" = x86_64 ] && arch=x64
[ "$arch" = aarch64 ] && arch=arm64
version="${PICOSOFT_VERSION:-}"
[ -n "$version" ] || version="$(fetch "https://api.github.com/repos/$repo/releases/latest" | sed -n 's/.*"tag_name": *"v\{0,1\}\([0-9][0-9.]*\)".*/\1/p' | head -n 1)"
[ -n "$version" ] || { echo "install: cannot read the latest release version" >&2; exit 1; }
base="https://github.com/$repo/releases/download/v$version"
name="picosoft-$version-$os-$arch.tar.gz"
tmp="$(mktemp -d)"
trap 'rm -rf "$tmp"; rm -f "$bin_dir/picosoft.new"' EXIT INT TERM
fetch --output "$tmp/SHA256SUMS" "$base/SHA256SUMS"
fetch --output "$tmp/$name" "$base/$name"
expected="$(awk -v n="$name" '$2 == n || $2 == "*" n { print $1 }' "$tmp/SHA256SUMS")"
if command -v sha256sum >/dev/null 2>&1; then actual="$(sha256sum "$tmp/$name" | awk '{ print $1 }')"; else actual="$(shasum -a 256 "$tmp/$name" | awk '{ print $1 }')"; fi
[ -n "$expected" ] && [ "$expected" = "$actual" ] || { echo "install: checksum mismatch for $name" >&2; exit 1; }
mkdir -p "$tmp/unpacked" "$bin_dir"
tar -xzf "$tmp/$name" -C "$tmp/unpacked"
cp "$tmp/unpacked/picosoft" "$bin_dir/picosoft.new"
chmod 755 "$bin_dir/picosoft.new"
[ ! -f "$bin_dir/picosoft" ] || cp "$bin_dir/picosoft" "$bin_dir/picosoft.previous"
mv -f "$bin_dir/picosoft.new" "$bin_dir/picosoft"
echo "installed picosoft $version to $bin_dir/picosoft"
