#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the Windows installer and the portable .zip, in an MSYS2 UCRT64 shell:
#
#   packaging/windows/build-installer.sh VT_PREFIX [OUTDIR]
#
# The portable .zip is the folder the installer installs. It was one .exe that
# unpacked itself: Windows Defender took that for malware (Wacatac.B!ml),
# though neither the program nor what it carried by itself.
#
# VT_PREFIX is libghostty-vt for the MinGW ABI (gtkghostty's
# build-libghostty-vt.py, as CI builds it). The folder it installs is
# self-contained: flickterm.exe and the DLLs it needs in bin\ (Windows finds
# DLLs beside the .exe), GLib's schemas, the image loaders and the Adwaita
# icons where GTK looks for them relative to bin\; and, for plugins in
# Python, MSYS2's Python with PyGObject and the typelibs.
#
# What C plugins are built with (the header, the import library, the
# pkg-config file) goes in a .zip of its own.
#
# Needs: meson, ninja, gcc, nsis, gdk-pixbuf2, librsvg, adwaita-icon-theme,
# libpeas2, gobject-introspection, python and python-gobject from MSYS2
# (pacboy names in CI).
set -euo pipefail

VT=$(cd "$(cygpath -u "$1")" && pwd)
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
OUTDIR=$(realpath -m "${2:-$ROOT/dist}")
BUILD=$ROOT/build-windows
STAGE=$BUILD/flickterm
SYS=$MINGW_PREFIX

log() { printf '\n==> %s\n' "$*"; }

log "flickterm"
rm -rf "$BUILD"
PKG_CONFIG_PATH="$(cygpath -m "$VT/lib/pkgconfig")" \
  meson setup "$BUILD/meson" "$ROOT" --prefix="$(cygpath -m "$STAGE")" --buildtype=release -Dplugins=enabled \
  -Dpkgconfig.relocatable=true
meson compile -C "$BUILD/meson"
meson install -C "$BUILD/meson" --no-rebuild
VERSION=$(meson introspect --projectinfo "$BUILD/meson" | python -c 'import json,sys; print(json.load(sys.stdin)["version"])')
cp "$VT"/bin/*.dll "$STAGE/bin/"

log "developer files"
SDK=$BUILD/flickterm-plugin-sdk
mkdir -p "$SDK/lib/flickterm" "$SDK/share"
mv "$STAGE/include" "$STAGE/lib/pkgconfig" "$SDK/"
mkdir -p "$SDK/lib/pkgconfig" && mv "$SDK"/pkgconfig/* "$SDK/lib/pkgconfig/" && rmdir "$SDK/pkgconfig"
find "$STAGE/lib" -name 'libflickterm-plugin-1.dll.a' -exec mv {} "$SDK/lib/flickterm/" \;
mv "$STAGE/share/gir-1.0" "$SDK/share/"
cp -r "$ROOT/examples" "$ROOT/docs/PLUGINS.md" "$SDK/"
test -f "$SDK/lib/flickterm/libflickterm-plugin-1.dll.a"
rm -f "$STAGE"/lib/*.dll.a "$STAGE"/lib/flickterm/*.dll.a

log "GTK's helpers and modules"
# gdbus.exe starts the session bus the single instance uses; the spawn
# helpers are GLib's for starting programs.
for exe in gdbus.exe gspawn-win64-helper.exe gspawn-win64-helper-console.exe; do
  cp "$SYS/bin/$exe" "$STAGE/bin/"
done
LOADERS=lib/gdk-pixbuf-2.0/2.10.0
mkdir -p "$STAGE/$LOADERS/loaders"
cp "$SYS/$LOADERS"/loaders/*.dll "$STAGE/$LOADERS/loaders/"
mkdir -p "$STAGE/lib/libpeas-2/loaders"
cp "$SYS"/lib/libpeas-2/loaders/*python*.dll "$STAGE/lib/libpeas-2/loaders/"

log "Python, for plugins"
# The standard library without what no plugin needs, and PyGObject. Found
# through PYTHONHOME (src/flick-bundle.c), which the marker asks for.
PY=python$(python -c 'import sys; print("%d.%d" % sys.version_info[:2])')
mkdir -p "$STAGE/lib/$PY/site-packages" "$STAGE/lib/girepository-1.0"
(cd "$SYS/lib/$PY" && tar -cf - --exclude=__pycache__ --exclude='*.a' --exclude=./site-packages --exclude=./test \
   --exclude=./idlelib --exclude=./tkinter --exclude=./turtledemo --exclude=./ensurepip --exclude=./pydoc_data \
   --exclude=./config-* --exclude='_tkinter*' --exclude='_test*' --exclude=./curses \
   --exclude='_curses*' --exclude='xx*' --exclude='_ctypes_test*' .) | tar -xf - -C "$STAGE/lib/$PY"
cp -r "$SYS/lib/$PY/site-packages/gi" "$STAGE/lib/$PY/site-packages/"
find "$STAGE/lib/$PY" -name __pycache__ -prune -exec rm -rf {} +
cp "$SYS"/lib/girepository-1.0/*.typelib "$STAGE/lib/girepository-1.0/"
echo "$PY" > "$STAGE/lib/flickterm/python-bundled"

log "DLLs"
bundle() { # PE files: copy the MSYS2 DLLs they need, recursively
  local file dll
  for file in "$@"; do
    while read -r dll; do
      [ -e "$STAGE/bin/$(basename "$dll")" ] && continue
      cp "$dll" "$STAGE/bin/"
      bundle "$STAGE/bin/$(basename "$dll")"
    done < <(ldd "$file" | awk -v sys="$SYS/" 'index($3, sys) == 1 {print $3}')
  done
}
# The Vulkan loader GTK links to. A build machine with a graphics driver has
# one in Windows' folder, which ldd finds first; not every PC does.
cp "$SYS/bin/vulkan-1.dll" "$STAGE/bin/"
mapfile -t pe < <(find "$STAGE" -name '*.exe' -o -name '*.dll')
bundle "${pe[@]}"
# ldd does not read Python's modules (.pyd): what they import by name.
while read -r dll; do
  if [ -e "$SYS/bin/$dll" ] && [ ! -e "$STAGE/bin/$dll" ]; then
    cp "$SYS/bin/$dll" "$STAGE/bin/"
    bundle "$STAGE/bin/$dll"
  fi
done < <(find "$STAGE" -name '*.pyd' -exec objdump -p {} + | awk '/DLL Name:/ {print $3}' | sort -u)
python "$(cygpath -m "$ROOT/packaging/windows/check-dlls.py")" "$(cygpath -m "$STAGE")"

log "data"
# Loader paths relative to the install folder, which gdk-pixbuf resolves.
STAGE_M=$(cygpath -m "$STAGE")
GDK_PIXBUF_MODULEDIR="$STAGE_M/$LOADERS/loaders" "$SYS/bin/gdk-pixbuf-query-loaders.exe" \
  | sed "s|$STAGE_M/||g" > "$STAGE/$LOADERS/loaders.cache"
grep -m3 '^"' "$STAGE/$LOADERS/loaders.cache"
if grep -q "$STAGE_M" "$STAGE/$LOADERS/loaders.cache"; then echo "absolute paths left in loaders.cache" >&2; exit 1; fi
cp "$SYS"/share/glib-2.0/schemas/org.gtk.gtk4.*.xml "$STAGE/share/glib-2.0/schemas/"
glib-compile-schemas "$STAGE/share/glib-2.0/schemas"
mkdir -p "$STAGE/share/icons"
cp -r "$SYS/share/icons/Adwaita" "$STAGE/share/icons/"
cp "$SYS/share/icons/hicolor/index.theme" "$STAGE/share/icons/hicolor/"
gtk4-update-icon-cache -q -t -f "$STAGE/share/icons/hicolor" || true
cp "$ROOT/COPYING" "$STAGE/COPYING.txt"

log "installer"
mkdir -p "$OUTDIR"
(cd "$BUILD" && python -m zipfile -c "$(cygpath -m "$OUTDIR/flickterm-$VERSION-windows-x86_64-plugin-sdk.zip")" flickterm-plugin-sdk/)
OUT="$(cygpath -w "$OUTDIR")\\flickterm-$VERSION-windows-x86_64-setup.exe"
makensis -V2 -DVERSION="$VERSION" -DSOURCE="$(cygpath -w "$STAGE")" -DOUTFILE="$OUT" \
  "$(cygpath -w "$ROOT/packaging/windows/installer.nsi")"
echo "$OUT"

log "portable .zip"
ZIP=$OUTDIR/flickterm-$VERSION-windows-x86_64-portable.zip
rm -f "$ZIP"
(cd "$BUILD" && python -m zipfile -c "$(cygpath -m "$ZIP")" flickterm/)
echo "$ZIP"
