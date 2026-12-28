#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Install the prebuilt libghostty-vt that gtkghostty's CI builds and tests
# (glibc 2.31+, baseline CPU, relocatable pkg-config file), pinned by SHA-256.
# Same archives and checksums as sshPilot's packaging.
#
#   scripts/fetch-libghostty-vt.sh [PREFIX]     # default: _deps/libghostty-vt
#   PKG_CONFIG_PATH=PREFIX/lib/pkgconfig meson setup build
set -eu

VERSION=1.1.0
RELEASE=https://github.com/mfat/gtkghostty/releases/download/v0.13.0

case "$(uname -m)" in
  x86_64|amd64)  ARCH=x86_64
                 SHA256=dc6c29fef85c8fa61af49891698bcd48e0090d8850b548e61d9b32778541d4a7 ;;
  aarch64|arm64) ARCH=aarch64
                 SHA256=4d7215ed8562c2a1b5bffc98ec54a720fd4fb50785a24bde68fa09fe93f284a4 ;;
  *) echo "no prebuilt libghostty-vt for $(uname -m)" >&2; exit 1 ;;
esac

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PREFIX=${1:-$ROOT/_deps/libghostty-vt}
NAME=libghostty-vt-$VERSION-linux-$ARCH
CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/flickterm
ARCHIVE=$CACHE/$NAME.tar.gz

# A copy in the source tree wins, for builds without network access.
[ -f "$ROOT/packaging/libghostty-vt/$NAME.tar.gz" ] && ARCHIVE=$ROOT/packaging/libghostty-vt/$NAME.tar.gz

check() { echo "$SHA256  $1" | sha256sum -c --status; }

if [ ! -f "$ARCHIVE" ] || ! check "$ARCHIVE"; then
  mkdir -p "$CACHE"
  echo "downloading $RELEASE/$NAME.tar.gz"
  curl -fL --retry 3 -o "$ARCHIVE.part" "$RELEASE/$NAME.tar.gz"
  check "$ARCHIVE.part" || { echo "$NAME.tar.gz: SHA-256 mismatch" >&2; rm -f "$ARCHIVE.part"; exit 1; }
  mv "$ARCHIVE.part" "$ARCHIVE"
fi

# Refuse anything outside the archive's one top directory.
if tar -tzf "$ARCHIVE" | grep -qv "^$NAME\(/\|$\)"; then
  echo "$ARCHIVE: unexpected paths" >&2; exit 1
fi
rm -rf "$PREFIX"
mkdir -p "$PREFIX"
tar -xzf "$ARCHIVE" -C "$PREFIX" --strip-components=1 --no-same-owner
echo "$PREFIX/lib/pkgconfig"
