#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Get esctest (https://github.com/ThomasDickey/esctest2), a conformance suite
# for terminals, for tests/esctest.py: the commit Ghostty's own runner uses,
# pinned by SHA-256. Only the tests run it; nothing of it is built or shipped.
#
#   scripts/fetch-esctest.sh        # into _deps/esctest
set -eu

COMMIT=2798f12149a19c3295e9b4853ab2da4b2eff1b2b
SHA256=04b01a8343045a6801ea9a2a849b339e1b41179197102363a43fab13b25a2e1e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
PREFIX=$ROOT/_deps/esctest
CACHE=${XDG_CACHE_HOME:-$HOME/.cache}/flickterm
ARCHIVE=$CACHE/esctest2-$COMMIT.tar.gz

check() { echo "$SHA256  $1" | sha256sum -c --status; }

if [ ! -f "$ARCHIVE" ] || ! check "$ARCHIVE"; then
  mkdir -p "$CACHE"
  curl -fsSL --retry 3 -o "$ARCHIVE.part" "https://github.com/ThomasDickey/esctest2/archive/$COMMIT.tar.gz"
  check "$ARCHIVE.part" || { echo "esctest: SHA-256 mismatch" >&2; rm -f "$ARCHIVE.part"; exit 1; }
  mv "$ARCHIVE.part" "$ARCHIVE"
fi
rm -rf "$PREFIX"
mkdir -p "$PREFIX"
tar -xzf "$ARCHIVE" -C "$PREFIX" --strip-components=1 --no-same-owner
echo "$PREFIX"
