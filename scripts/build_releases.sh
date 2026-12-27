#!/usr/bin/env bash
# Builds dist/release-<version>/picosoft-<version>-<os>-<arch>.tar.gz and SHA256SUMS for this system.
set -euo pipefail
export MACOSX_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-14.0}"
cd "$(dirname "$0")/.."
VERSION="$(sed -n 's/^version = "\([^"]*\)"/\1/p' clack.toml | head -n 1)"
case "$(uname -s)" in Darwin) OS=macos ;; *) OS=linux ;; esac
ARCH="$(uname -m)"
[ "$ARCH" = x86_64 ] && ARCH=x64
[ "$ARCH" = aarch64 ] && ARCH=arm64
DIST="dist/release-$VERSION"
rm -rf "$DIST"
mkdir -p "$DIST/stage"
clack build --release .
cp .clack-out/picosoft LICENSE PRIVACY.md README.md "$DIST/stage/"
if [ "$OS" = macos ] && [ -n "${CODESIGN_IDENTITY:-}" ]; then
  codesign --force --options runtime --timestamp --entitlements scripts/entitlements.plist --sign "$CODESIGN_IDENTITY" "$DIST/stage/picosoft"
  codesign --verify --strict "$DIST/stage/picosoft"
  if [ -n "${NOTARY_PROFILE:-}" ]; then
    ditto -c -k "$DIST/stage/picosoft" "$DIST/notary.zip"
    xcrun notarytool submit "$DIST/notary.zip" --keychain-profile "$NOTARY_PROFILE" --wait
    rm -f "$DIST/notary.zip"
  fi
fi
if [ "$OS" = linux ]; then owner=(--owner=0 --group=0 --numeric-owner); else owner=(--uid 0 --gid 0 --uname root --gname wheel); fi
COPYFILE_DISABLE=1 tar "${owner[@]}" -czf "$DIST/picosoft-$VERSION-$OS-$ARCH.tar.gz" -C "$DIST/stage" .
rm -rf "$DIST/stage"
(cd "$DIST" && shasum -a 256 picosoft-*.tar.gz > SHA256SUMS && cat SHA256SUMS)
