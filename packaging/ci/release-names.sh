#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Take the version out of the package names in DIR, so that
# releases/latest/download/NAME, which the README links to, is the newest.
#
#   release-names.sh DIR
set -eu
cd "$1"
for f in *; do
  case "$f" in
    *.deb)         new=flickterm-${f##*_} ;;
    *.rpm)         arch=${f%.rpm}; new=flickterm-${arch##*.}.rpm ;;
    *.pkg.tar.zst) arch=${f%.pkg.tar.zst}; new=flickterm-${arch##*-}.pkg.tar.zst ;;
    *.AppImage|*.flatpak) new=flickterm-${f##*-} ;;
    *-setup.exe)   new=flickterm-windows-x86_64-setup.exe ;;
    *-plugin-sdk.zip) new=flickterm-windows-x86_64-plugin-sdk.zip ;;
    *-plugin-sdk.tar.gz) arch=${f%-plugin-sdk.tar.gz}; new=flickterm-macos-${arch##*-}-plugin-sdk.tar.gz ;;
    *-portable.exe) new=flickterm-windows-x86_64-portable.exe ;;
    *.dmg)         new=flickterm-macos-${f##*-} ;;
    *)             echo "unexpected file: $f" >&2; exit 1 ;;
  esac
  [ "$f" != "$new" ] || continue
  [ ! -e "$new" ] || { echo "two packages would be $new" >&2; exit 1; }
  echo "$f -> $new"
  mv "$f" "$new"
done
