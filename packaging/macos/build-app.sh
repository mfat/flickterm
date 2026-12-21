#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build flickterm.app and a .dmg on macOS, from Homebrew's GTK:
#
#   packaging/macos/build-app.sh VT_PREFIX [OUTDIR]     # default: dist/
#
# VT_PREFIX is libghostty-vt (gtkghostty's build-libghostty-vt.py). Built for
# /Applications/flickterm.app/Contents/Resources: the program in
# Contents/MacOS, Homebrew's libraries copied into Contents/Frameworks by
# dylibbundler, and GTK's image loaders, schemas and Adwaita icons in
# Contents/Resources, where flickterm points GTK when it starts from a .app
# (src/flick-bundle.c). Signed ad hoc (Apple Silicon needs a signature);
# not notarised. The minimum macOS is the build machine's, as for
# Homebrew's own libraries.
#
# Needs (Homebrew): meson ninja pkgconf gtk4 libadwaita librsvg
# adwaita-icon-theme dylibbundler; libpeas and gobject-introspection for
# plugins.
set -euo pipefail

VT=$(cd "$1" && pwd)
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
mkdir -p "${2:-$ROOT/dist}"
OUTDIR=$(cd "${2:-$ROOT/dist}" && pwd)
BUILD=$ROOT/build-macos
PREFIX=/Applications/flickterm.app/Contents/Resources
APP=$BUILD/flickterm.app
RES=$APP/Contents/Resources
BREW=$(brew --prefix)
ARCH=$(uname -m)

log() { printf '\n==> %s\n' "$*"; }

log "flickterm"
rm -rf "$BUILD"
PKG_CONFIG_PATH=$VT/lib/pkgconfig meson setup "$BUILD/meson" "$ROOT" --prefix="$PREFIX" --buildtype=release
meson compile -C "$BUILD/meson"
DESTDIR=$BUILD/root meson install -C "$BUILD/meson" --no-rebuild
VERSION=$(meson introspect --projectinfo "$BUILD/meson" | python3 -c 'import json,sys; print(json.load(sys.stdin)["version"])')
mv "$BUILD/root/Applications/flickterm.app" "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks"
mv "$RES/bin/flickterm" "$APP/Contents/MacOS/flickterm"
rmdir "$RES/bin"
rm -f "$RES"/lib/flickterm/libflickterm-plugin-1.dylib

log "image loaders"
LOADERS=lib/gdk-pixbuf-2.0/2.10.0
mkdir -p "$RES/$LOADERS/loaders"
cp "$BREW/$LOADERS"/loaders/*.so "$RES/$LOADERS/loaders/"

log "libraries"
# flickterm's own libraries are linked by their install path
# (/Applications/flickterm.app/...): make those @rpath, for dylibbundler to
# find them here (-s) and copy them in like the rest.
for f in "$APP/Contents/MacOS/flickterm" "$RES"/lib/flickterm/*.dylib; do
  [ -f "$f" ] && [ ! -L "$f" ] || continue
  case "$f" in *.dylib) install_name_tool -id "@rpath/$(basename "$f")" "$f" ;; esac
  otool -L "$f" | awk -v p="$PREFIX/" 'NR > 1 && index($1, p) == 1 {print $1}' | while read -r dep; do
    install_name_tool -change "$dep" "@rpath/$(basename "$dep")" "$f"
  done
done
fix=(-x "$APP/Contents/MacOS/flickterm")
for f in "$RES/$LOADERS"/loaders/*.so "$RES"/lib/flickterm/*.dylib; do
  [ -e "$f" ] && fix+=(-x "$f")
done
dylibbundler -of -cd -b "${fix[@]}" -d "$APP/Contents/Frameworks" -p @executable_path/../Frameworks/ \
  -s "$RES/lib/flickterm" -s "$VT/lib" -s "$BREW/lib"
if otool -L "$APP/Contents/MacOS/flickterm" "$APP"/Contents/Frameworks/*.dylib | grep -E "^\s+($BREW|$VT|/usr/local)"; then
  echo "libraries still point outside the app" >&2; exit 1
fi

log "data"
# The loaders' cache, with the place filled in at start (flick-bundle.c).
GDK_PIXBUF_MODULEDIR=$RES/$LOADERS/loaders "$BREW/bin/gdk-pixbuf-query-loaders" \
  | sed "s|$RES|@RESOURCES@|g" > "$RES/$LOADERS/loaders.cache.in"
cp -L "$BREW"/share/glib-2.0/schemas/org.gtk.gtk4.*.xml "$RES/share/glib-2.0/schemas/"
glib-compile-schemas "$RES/share/glib-2.0/schemas"
cp -RL "$BREW/share/icons/Adwaita" "$RES/share/icons/"
cp -L "$BREW/share/icons/hicolor/index.theme" "$RES/share/icons/hicolor/"
gtk4-update-icon-cache -q -t -f "$RES/share/icons/hicolor" || true

log "icon and Info.plist"
ICONSET=$BUILD/flickterm.iconset
mkdir -p "$ICONSET"
SVG=$ROOT/data/icons/io.github.mfat.flickterm.svg
for size in 16 32 128 256 512; do
  rsvg-convert -w $size -h $size "$SVG" -o "$ICONSET/icon_${size}x${size}.png"
  rsvg-convert -w $((size * 2)) -h $((size * 2)) "$SVG" -o "$ICONSET/icon_${size}x${size}@2x.png"
done
iconutil -c icns "$ICONSET" -o "$RES/flickterm.icns"
MINIMUM=$(sw_vers -productVersion | cut -d. -f1).0
sed -e "s|@VERSION@|$VERSION|g" -e "s|@MINIMUM_SYSTEM@|$MINIMUM|g" \
  "$ROOT/packaging/macos/Info.plist.in" > "$APP/Contents/Info.plist"
plutil -lint "$APP/Contents/Info.plist"

log "signature"
find "$APP" -type f \( -name '*.dylib' -o -name '*.so' \) -exec codesign --force --sign - {} \;
codesign --force --sign - "$APP/Contents/MacOS/flickterm"
codesign --force --sign - "$APP"
# Homebrew's share/ is links into its Cellar (hence cp -L above): no link
# may point outside the app.
if find "$APP" -type l | while read -r link; do
     case "$(readlink "$link")" in /*) echo "$link -> $(readlink "$link")";; esac
   done | grep .; then
  echo "absolute links in the app" >&2; exit 1
fi
codesign --verify --deep --strict --verbose=2 "$APP"

log "dmg"
STAGE=$BUILD/dmg
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
OUT=$OUTDIR/flickterm-$VERSION-macos-$ARCH.dmg
rm -f "$OUT"
hdiutil create -volname flickterm -srcfolder "$STAGE" -ov -format UDZO "$OUT"
echo "$OUT"
