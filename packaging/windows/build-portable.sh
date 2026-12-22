#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# The portable .exe (portable.c) from the installer's folder, in an MSYS2
# UCRT64 shell. build-installer.sh runs this.
#
#   packaging/windows/build-portable.sh STAGE VERSION OUT.exe
#
# STAGE is the folder "flickterm" with bin\, lib\ and share\.
set -euo pipefail

STAGE=$(cd "$1" && pwd)
VERSION=$2
OUT=$(realpath -m "$3")
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
[ "$(basename "$STAGE")" = flickterm ] || { echo "the folder must be named flickterm" >&2; exit 1; }

(cd "$STAGE/.." && python -m zipfile -c "$(cygpath -m "$WORK/payload.zip")" flickterm/)
ID=$VERSION-$(sha256sum "$WORK/payload.zip" | cut -c1-12)
cp "$HERE/portable.rc" "$HERE/flickterm.ico" "$WORK/"
cat > "$WORK/portable-config.h" <<EOF
#define PAYLOAD_FILE "payload.zip"
#define VERSION_STRING "$VERSION"
#define VERSION_COMMAS ${VERSION//./,},0
EOF
(cd "$WORK" && sed -i '1i #include "portable-config.h"' portable.rc && windres -O coff portable.rc portable.res)
mkdir -p "$(dirname "$OUT")"
# Static: it runs before any of the DLLs it carries are there.
gcc -Os -s -Wall -Wextra -Wno-unused-parameter -Werror -municode -mwindows -static \
  -DPAYLOAD_ID="\"$ID\"" -o "$OUT" "$HERE/portable.c" "$WORK/portable.res" -lole32 -lshell32 -luuid
echo "$OUT ($ID)"
