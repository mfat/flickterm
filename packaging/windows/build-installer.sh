#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build the Windows installer and the portable .exe, in an MSYS2 UCRT64 shell:
#
#   packaging/windows/build-installer.sh VT_PREFIX [OUTDIR]
#
# The portable .exe holds the folder the installer installs (portable.c).
#
# VT_PREFIX is libghostty-vt for the MinGW ABI (gtkghostty's
# build-libghostty-vt.py, as CI builds it). The folder it installs is
# self-contained: flickterm.exe and the DLLs it needs in bin\ (Windows finds
# DLLs beside the .exe), GLib's schemas, the image loaders and the Adwaita
# icons where GTK looks for them relative to bin\. C plugins work; Python
# plugins would need a bundled Python, which is not there yet.
#
# Needs: meson, ninja, gcc, nsis, gdk-pixbuf2, librsvg, adwaita-icon-theme,
# libpeas2 and gobject-introspection from MSYS2 (pacboy names in CI).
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
  meson setup "$BUILD/meson" "$ROOT" --prefix="$(cygpath -m "$STAGE")" --buildtype=release -Dplugins=enabled
meson compile -C "$BUILD/meson"
meson install -C "$BUILD/meson" --no-rebuild
VERSION=$(meson introspect --projectinfo "$BUILD/meson" | python -c 'import json,sys; print(json.load(sys.stdin)["version"])')
cp "$VT"/bin/*.dll "$STAGE/bin/"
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
mkdir -p "$STAGE/lib/libpeas-2"
[ -d "$SYS/lib/libpeas-2/loaders" ] && cp -r "$SYS/lib/libpeas-2/loaders" "$STAGE/lib/libpeas-2/" || true
rm -f "$STAGE"/lib/libpeas-2/loaders/*python*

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
OUT="$(cygpath -w "$OUTDIR")\\flickterm-$VERSION-windows-x86_64-setup.exe"
makensis -V2 -DVERSION="$VERSION" -DSOURCE="$(cygpath -w "$STAGE")" -DOUTFILE="$OUT" \
  "$(cygpath -w "$ROOT/packaging/windows/installer.nsi")"
echo "$OUT"

log "portable .exe"
"$ROOT/packaging/windows/build-portable.sh" "$STAGE" "$VERSION" "$OUTDIR/flickterm-$VERSION-windows-x86_64-portable.exe"
