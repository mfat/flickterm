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
# adwaita-icon-theme dylibbundler; libpeas, pygobject3 and
# gobject-introspection for plugins (libpeas brings Python).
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
PKG_CONFIG_PATH=$VT/lib/pkgconfig meson setup "$BUILD/meson" "$ROOT" --prefix="$PREFIX" --buildtype=release \
  -Dplugins=enabled -Dpkgconfig.relocatable=true
meson compile -C "$BUILD/meson"
DESTDIR=$BUILD/root meson install -C "$BUILD/meson" --no-rebuild
VERSION=$(meson introspect --projectinfo "$BUILD/meson" | python3 -c 'import json,sys; print(json.load(sys.stdin)["version"])')
mv "$BUILD/root/Applications/flickterm.app" "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Frameworks"
mv "$RES/bin/flickterm" "$APP/Contents/MacOS/flickterm"
rmdir "$RES/bin"

log "developer files"
SDK=$BUILD/flickterm-plugin-sdk
mkdir -p "$SDK/lib/flickterm" "$SDK/share"
mv "$RES/include" "$SDK/"
mv "$RES/lib/pkgconfig" "$SDK/lib/"
mv "$RES/share/gir-1.0" "$SDK/share/"
cp -L "$RES/lib/flickterm/libflickterm-plugin-1.dylib" "$SDK/lib/flickterm/"
rm -f "$RES"/lib/flickterm/libflickterm-plugin-1.dylib
# Plugins find the app's own copy, which is loaded already.
install_name_tool -id "@executable_path/../Frameworks/libflickterm-plugin-1.0.dylib" "$SDK/lib/flickterm/libflickterm-plugin-1.dylib"
codesign --force --sign - "$SDK/lib/flickterm/libflickterm-plugin-1.dylib"
cp -R "$ROOT/examples" "$ROOT/docs/PLUGINS.md" "$SDK/"

log "Python, for plugins"
# The Python libpeas was built with: its standard library without what no
# plugin needs (sitecustomize.py is Homebrew's, and adds its folders), and
# PyGObject. Found through PYTHONHOME (src/flick-bundle.c),
# which the marker asks for; the loader in a folder by its name, as
# PEAS_PLUGIN_LOADERS_DIR wants it.
LOADER=$(ls "$BREW"/opt/libpeas/lib/libpeas-2/loaders/libpythonloader.*)
PYLIB=$(otool -L "$LOADER" | awk '/Python\.framework/ {print $1; exit}')
PYVERSION=$(basename "$(dirname "$PYLIB")")
PYHOME=$(dirname "$PYLIB")
mkdir -p "$RES/lib/libpeas-2/loaders/python" "$RES/lib/python$PYVERSION/site-packages" "$RES/lib/girepository-1.0"
cp -L "$LOADER" "$RES/lib/libpeas-2/loaders/python/"
# Python itself is in a framework, which dylibbundler skips.
PYTHON=libpython$PYVERSION.dylib
cp -L "$PYLIB" "$APP/Contents/Frameworks/$PYTHON"
chmod u+w "$APP/Contents/Frameworks/$PYTHON"
(cd "$PYHOME/lib/python$PYVERSION" && tar -cf - --exclude=__pycache__ --exclude='*.a' --exclude=./site-packages --exclude=./sitecustomize.py \
   --exclude=./test --exclude=./idlelib --exclude=./tkinter --exclude=./turtledemo --exclude=./ensurepip \
   --exclude=./pydoc_data --exclude='./config-*' --exclude='_tkinter*' --exclude='_test*' .) \
  | tar -xf - -C "$RES/lib/python$PYVERSION"
cp -RL "$BREW/lib/python$PYVERSION/site-packages/gi" "$RES/lib/python$PYVERSION/site-packages/"
find "$RES/lib/python$PYVERSION" -name __pycache__ -prune -exec rm -rf {} +
cp -L "$BREW"/lib/girepository-1.0/*.typelib "$RES/lib/girepository-1.0/"
echo "$PYVERSION" > "$RES/lib/flickterm/python-bundled"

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
fix=(-x "$APP/Contents/MacOS/flickterm" -x "$APP/Contents/Frameworks/$PYTHON")
for f in "$RES/$LOADERS"/loaders/*.so "$RES"/lib/flickterm/*.dylib "$RES"/lib/libpeas-2/loaders/python/*; do
  [ -e "$f" ] && fix+=(-x "$f")
done
while read -r f; do fix+=(-x "$f"); done < <(find "$RES"/lib/python* -name '*.so')
# Typelibs name their libraries by file, as they are in Homebrew.
while read -r f; do chmod u+w "$f"; done < <(find "$RES/lib" -name '*.so' -o -name '*.dylib')
dylibbundler -of -cd -b "${fix[@]}" -d "$APP/Contents/Frameworks" -p @executable_path/../Frameworks/ \
  -s "$RES/lib/flickterm" -s "$VT/lib" -s "$BREW/lib"
install_name_tool -id "@executable_path/../Frameworks/$PYTHON" "$APP/Contents/Frameworks/$PYTHON"
install_name_tool -change "$PYLIB" "@executable_path/../Frameworks/$PYTHON" \
  "$RES/lib/libpeas-2/loaders/python/$(basename "$LOADER")"
# A library with several rpaths (librsvg's image loader) has each of them
# changed to the same one, and dyld does not load a library with duplicates.
rpaths() { otool -l "$1" | awk '/LC_RPATH/ {found = 1} found && $1 == "path" {print $2; found = 0}'; }
while read -r f; do
  while read -r duplicate; do
    install_name_tool -delete_rpath "$duplicate" "$f"
  done < <(rpaths "$f" | sort | awk 'seen[$0]++')
done < <(find "$APP" -type f \( -name '*.dylib' -o -name '*.so' -o -path '*/MacOS/*' \))
python3 "$ROOT/packaging/macos/check-libraries.py" "$APP"

log "data"
# The loaders' cache, with the place filled in at start (flick-bundle.c).
# Made from Homebrew's loaders: those in the app find their libraries only
# from the app's own program, not from gdk-pixbuf-query-loaders.
GDK_PIXBUF_MODULEDIR=$BREW/$LOADERS/loaders "$BREW/bin/gdk-pixbuf-query-loaders" \
  | sed -E "s|^\"/.*/loaders/([^/\"]+\.so)\"|\"@RESOURCES@/$LOADERS/loaders/\1\"|" > "$RES/$LOADERS/loaders.cache.in"
for f in "$RES/$LOADERS"/loaders/*.so; do
  grep -qF "\"@RESOURCES@/$LOADERS/loaders/$(basename "$f")\"" "$RES/$LOADERS/loaders.cache.in" \
    || { echo "$(basename "$f") is not in the image loaders' cache" >&2; exit 1; }
done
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
tar -C "$BUILD" -czf "$OUTDIR/flickterm-$VERSION-macos-$ARCH-plugin-sdk.tar.gz" flickterm-plugin-sdk
OUT=$OUTDIR/flickterm-$VERSION-macos-$ARCH.dmg
rm -f "$OUT"
hdiutil create -volname flickterm -srcfolder "$STAGE" -ov -format UDZO "$OUT"
echo "$OUT"
