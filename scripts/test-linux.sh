#!/usr/bin/env bash
# Builds PicoSoft on Debian 13 and runs its unit tests and end-to-end checks there.
# On a Mac it does so in a new Linack microVM; on Linux, right here.
# Usage: CLACK_SOURCE=<Clack checkout> scripts/test-linux.sh [folder with more .exe files that must end with 0]
# Options for the microVM: LINACK, LINUX_PLATFORM (linux/arm64), LINUX_CPUS (4), LINUX_MEMORY (4G), LINUX_IMAGE_TAG.
# CLACK_REF (v0.12.0) names the version of Clack. The finished image is kept for the next run.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
MORE=""
if [ -n "${1:-}" ]; then MORE="$(cd "$1" && pwd)"; fi

if [ "$(uname -s)" != Linux ]; then
  LINACK="${LINACK:-linack}"
  PLATFORM="${LINUX_PLATFORM:-linux/arm64}"
  REF="${CLACK_REF:-v0.12.0}"
  TAG="${LINUX_IMAGE_TAG:-picosoft-test:$REF}"
  : "${CLACK_SOURCE:?name a Clack checkout in CLACK_SOURCE}"
  VM=(--platform "$PLATFORM" --cpus "${LINUX_CPUS:-4}" --memory "${LINUX_MEMORY:-4G}")
  CTX="$(mktemp -d)"
  trap 'rm -rf "$CTX"' EXIT
  git -C "$CLACK_SOURCE" archive --prefix=clack/ "$REF" > "$CTX/clack.tar"
  cat > "$CTX/Dockerfile" <<'D'
FROM debian:13
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends build-essential ca-certificates openssl libcurl4-openssl-dev python3 gcc-mingw-w64-i686-posix gcc-mingw-w64-x86-64-posix g++-mingw-w64-x86-64-posix golang-go && rm -rf /var/lib/apt/lists/*
COPY clack.tar /tmp/clack.tar
RUN tar -xf /tmp/clack.tar -C /opt && rm /tmp/clack.tar && cd /opt/clack && CFLAGS="-O2 -std=c11 -D_POSIX_C_SOURCE=200809L -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -pthread" ./build.sh && ln -s /opt/clack/build/clack /usr/local/bin/clack
D
  "$LINACK" build "${VM[@]}" -t "$TAG" "$CTX"
  SHARE=(-v "$ROOT:/src:ro")
  if [ -n "$MORE" ]; then SHARE+=(-v "$MORE:/more:ro"); fi
  "$LINACK" run --rm --cold "${VM[@]}" "${SHARE[@]}" "$TAG" bash /src/scripts/test-linux.sh ${MORE:+/more}
  exit
fi

# A copy, so that nothing is written into the checkout.
T="$(mktemp -d)"
trap 'rm -rf "$T"' EXIT
mkdir "$T/src"
(cd "$ROOT" && tar -cf - clack.toml src platform scripts tests) | tar -xf - -C "$T/src"
cd "$T/src"
export PICOSOFT_NO_UPDATE_CHECK=1
. /etc/os-release
echo "host: $PRETTY_NAME, Linux $(uname -r) $(uname -m), $(getconf PAGESIZE)-byte pages, $(clack --version)"
clack build --release .
file_kind="$(od -An -tx1 -N4 .clack-out/picosoft | tr -d ' \n')"
[ "$file_kind" = 7f454c46 ] || { echo "the build is not a Linux program" >&2; exit 1; }
clack test .
bash scripts/e2e.sh
if [ "$(uname -m)" = aarch64 ]; then # e2e.sh builds this one on macOS only
  GO111MODULE=off GOOS=windows GOARCH=arm64 go build -o "$T/go_arm64.exe" tests/windows/program.go
  PICOSOFT_HOME="$T/home" .clack-out/picosoft run --headless --mute-audio --timeout 20000 "$T/go_arm64.exe"
  echo "ok   go_arm64.exe"
fi
if [ -n "$MORE" ]; then
  export PICOSOFT_HOME="$T/home"
  for f in "$MORE"/*.exe; do
    [ -e "$f" ] || { echo "there is no .exe file in $MORE" >&2; exit 1; }
    code=0
    timeout 60 .clack-out/picosoft run --headless --mute-audio "$f" || code=$?
    [ "$code" = 0 ] || { echo "$(basename "$f") ended with $code" >&2; exit 1; }
    echo "ok   $(basename "$f")"
  done
fi
echo "all Linux checks passed"
