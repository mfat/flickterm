#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build flickterm as an AppImage:
#
#   packaging/appimage/build-appimage.sh [OUTDIR]      # default: dist/
#
# Bundles GTK 4, libadwaita, libpeas and what they need, each library found
# through an $ORIGIN RUNPATH (no LD_LIBRARY_PATH, so the shells flickterm
# starts never see the bundle), plus the image loaders, the dconf settings
# module, the GTK schemas and the Adwaita icons. Not bundled: what must match
# the host (packaging/appimage/excludelist: glibc, GL, X11/Wayland, fonts).
# Build on the oldest system to support: Ubuntu 24.04. Python plugins use
# the host's Python and PyGObject.
#
# Needs meson, ninja, patchelf, glib-compile-schemas, gdk-pixbuf-query-loaders
# and appimagetool (APPIMAGETOOL=path, or on PATH).
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
HERE=$ROOT/packaging/appimage
OUTDIR=$(realpath -m "${1:-$ROOT/dist}")
BUILD=$ROOT/build-appimage
APPDIR=$BUILD/AppDir
ARCH=$(uname -m)
APPIMAGETOOL=${APPIMAGETOOL:-appimagetool}
APP_ID=io.github.mfat.flickterm
MULTIARCH=$(gcc -print-multiarch)

log() { printf '\n==> %s\n' "$*"; }

log "flickterm"
rm -rf "$BUILD"
VT=$(sh "$ROOT/scripts/fetch-libghostty-vt.sh" "$BUILD/ghostty-vt" | tail -1)
PKG_CONFIG_PATH=$VT meson setup "$BUILD/meson" "$ROOT" --prefix=/usr --libdir=lib \
  --buildtype=release -Dplugins=enabled -Dplugin_sdk=false
meson compile -C "$BUILD/meson"
DESTDIR=$APPDIR meson install -C "$BUILD/meson" --no-rebuild
VERSION=$(meson introspect --projectinfo "$BUILD/meson" | python3 -c 'import json,sys; print(json.load(sys.stdin)["version"])')
rm -f "$APPDIR/usr/lib/flickterm/libflickterm-plugin-1.so"

log "modules"
SYSLIB=/usr/lib/$MULTIARCH
PIXBUF=$(pkg-config --variable=gdk_pixbuf_moduledir gdk-pixbuf-2.0)
mkdir -p "$APPDIR/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders" "$APPDIR/usr/lib/gio/modules"
cp "$PIXBUF"/*.so "$APPDIR/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/"
cp "$SYSLIB/gio/modules/libdconfsettings.so" "$APPDIR/usr/lib/gio/modules/"

log "libraries"
declare -A excluded=()
while read -r line; do
  [[ -z $line || $line == \#* ]] || excluded[$line]=1
done < "$HERE/excludelist"
bundle() { # ELF...: copy what they link to into usr/lib, recursively
  local elf lib name
  for elf in "$@"; do
    while read -r name lib; do
      [[ -n $lib && -f $lib ]] || continue
      [[ -n ${excluded[$name]:-} ]] && continue
      [[ -e $APPDIR/usr/lib/$name || -e $APPDIR/usr/lib/flickterm/$name ]] && continue
      cp -L "$lib" "$APPDIR/usr/lib/$name"
      bundle "$APPDIR/usr/lib/$name"
    done < <(ldd "$elf" 2>/dev/null | awk '/=> \//{print $1, $3}')
  done
}
mapfile -t elves < <(find "$APPDIR/usr/bin" "$APPDIR/usr/lib" -type f \( -name '*.so*' -o -perm -u+x \) \
                       -exec sh -c 'head -c4 "$1" | grep -q ELF' _ {} \; -print)
bundle "${elves[@]}"

log "RUNPATHs"
# To make room for the path, patchelf moves the first sections of a file to its
# end, and only knows how to do that to the dynamic linker's own. Where the
# first one is data (.gresource.adw in libadwaita on aarch64), the code goes on
# looking in the old place, and the library's resources are gone.
contents() { # ELF: where the code and data that it finds by address are
  readelf -SW "$1" | sed 's/^ *\[ *[0-9]*\] *//' \
    | awk '$2 == "PROGBITS" && $3 !~ /^0+$/ && $1 != ".interp" {print $1, $3}' | sort
}
PATCHED=$BUILD/patched
patch_elf() { # ELF PATCHELF-OPTION...: fails, and leaves the file, if that would break it
  local elf=$1
  shift
  cp "$elf" "$PATCHED"
  patchelf "$@" "$PATCHED"
  [[ $(contents "$elf") == "$(contents "$PATCHED")" ]] || return 1
  cat "$PATCHED" > "$elf"
}
as_is=()
set_rpath() { # PATH ELF
  patch_elf "$2" --set-rpath "$1" || as_is+=("$2")
}
for f in "$APPDIR"/usr/lib/*.so*; do set_rpath '$ORIGIN' "$f"; done
for f in "$APPDIR"/usr/lib/flickterm/*.so*; do set_rpath '$ORIGIN:$ORIGIN/..' "$f"; done
for f in "$APPDIR"/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders/*.so; do set_rpath '$ORIGIN/../../..' "$f"; done
for f in "$APPDIR"/usr/lib/gio/modules/*.so; do set_rpath '$ORIGIN/../..' "$f"; done
# A library left without a path gets the bundled ones it needs from flickterm:
# what the program itself links to is loaded before, and used for it too.
program=(--set-rpath '$ORIGIN/../lib/flickterm:$ORIGIN/../lib')
for f in ${as_is[@]+"${as_is[@]}"}; do
  echo "left as it is: ${f#"$APPDIR"/}"
  while read -r name; do
    [[ ! -e $APPDIR/usr/lib/$name ]] || program+=(--add-needed "$name")
  done < <(patchelf --print-needed "$f" | grep -vxFf <(patchelf --print-needed "$APPDIR/usr/bin/flickterm"))
done
patch_elf "$APPDIR/usr/bin/flickterm" "${program[@]}" || { echo "patchelf breaks flickterm" >&2; exit 1; }
rm -f "$PATCHED"

log "data"
# The loaders' cache, with the mount point filled in by AppRun.
# (Debian keeps the tool out of PATH; pkg-config knows where.)
QUERY_LOADERS=$(command -v gdk-pixbuf-query-loaders || pkg-config --variable=gdk_pixbuf_query_loaders gdk-pixbuf-2.0)
GDK_PIXBUF_MODULEDIR=$APPDIR/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders "$QUERY_LOADERS" \
  | sed "s|$APPDIR|@APPDIR@|g" > "$APPDIR/usr/lib/gdk-pixbuf-2.0/2.10.0/loaders.cache.in"
# Python plugins run on the host's Python and PyGObject, which read
# typelibs to know GTK: they must be the bundled GTK's, not the host's
# (a newer host GTK's describe types the bundled one lacks).
mkdir -p "$APPDIR/usr/lib/girepository-1.0"
cp "$SYSLIB"/girepository-1.0/*.typelib "$APPDIR/usr/lib/girepository-1.0/"
cp /usr/share/glib-2.0/schemas/org.gtk.gtk4.*.xml "$APPDIR/usr/share/glib-2.0/schemas/"
glib-compile-schemas "$APPDIR/usr/share/glib-2.0/schemas"
mkdir -p "$APPDIR/usr/share/icons"
cp -r /usr/share/icons/Adwaita "$APPDIR/usr/share/icons/"
cp /usr/share/icons/hicolor/index.theme "$APPDIR/usr/share/icons/hicolor/"
gtk4-update-icon-cache -q -t -f "$APPDIR/usr/share/icons/hicolor" 2>/dev/null || true

log "AppImage"
install -m755 "$HERE/AppRun" "$APPDIR/AppRun"
sed 's|^Exec=/usr/bin/|Exec=|' "$APPDIR/usr/share/applications/$APP_ID.desktop" > "$APPDIR/$APP_ID.desktop"
cp "$APPDIR/usr/share/icons/hicolor/scalable/apps/$APP_ID.svg" "$APPDIR/"
ln -sf "$APP_ID.svg" "$APPDIR/.DirIcon"
mkdir -p "$OUTDIR"
OUT=$OUTDIR/flickterm-$VERSION-$ARCH.AppImage
ARCH=$ARCH "$APPIMAGETOOL" --no-appstream "$APPDIR" "$OUT"
echo "$OUT"
