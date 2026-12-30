#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Build flickterm as an AppImage:
#
#   packaging/appimage/build-appimage.sh [OUTDIR]      # default: dist/
#
# Bundles GTK 4, libadwaita, libpeas and what they need, each library found
# through an $ORIGIN RUNPATH (no LD_LIBRARY_PATH, so the shells flickterm
# starts never see the bundle), plus the image loaders, the dconf settings
# module, the GTK schemas, the Adwaita icons, Python with PyGObject for the
# plugins, and curl. Not bundled: what must match
# the host (packaging/appimage/excludelist: glibc, GL, X11/Wayland, fonts).
# Built on Debian 13 (.github/workflows/packages.yml has the packages), it runs
# on systems as old as Ubuntu 24.04: GLIBC below.
#
# Needs meson, ninja, patchelf, glib-compile-schemas, gdk-pixbuf-query-loaders,
# objdump, readelf and appimagetool (APPIMAGETOOL=path, or on PATH).
set -euo pipefail

ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)
HERE=$ROOT/packaging/appimage
OUTDIR=$(realpath -m "${1:-$ROOT/dist}")
BUILD=$ROOT/build-appimage
APPDIR=$BUILD/AppDir
ARCH=$(uname -m)
APPIMAGETOOL=${APPIMAGETOOL:-appimagetool}
APP_ID=io.github.mfat.flickterm
GLIBC=2.39   # the README's; Ubuntu 24.04 has it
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

log "Python, for plugins"
# As in the macOS app: the Python libpeas was built with, its standard library
# without what no plugin needs, and PyGObject. Found through PYTHONHOME
# (src/flick-bundle.c), which the marker asks for; the loader in a folder by
# its name, as PEAS_PLUGIN_LOADERS_DIR wants it.
LOADER=$SYSLIB/libpeas-2/loaders/libpythonloader.so
PYVERSION=$(ldd "$LOADER" | sed -n 's/.*libpython\([0-9]*\.[0-9]*\)\.so.*=> .*/\1/p')
[[ -n $PYVERSION && -d /usr/lib/python$PYVERSION/lib-dynload ]] || { echo "no Python for $LOADER" >&2; exit 1; }
SITE=$APPDIR/usr/lib/python3/dist-packages   # where Debian's Python looks
mkdir -p "$APPDIR/usr/lib/libpeas-2/loaders/python" "$APPDIR/usr/lib/python$PYVERSION" "$SITE"
cp "$LOADER" "$APPDIR/usr/lib/libpeas-2/loaders/python/"
(cd "/usr/lib/python$PYVERSION" && tar -chf - --exclude=__pycache__ --exclude='*.a' --exclude=./sitecustomize.py \
   --exclude=./test --exclude=./idlelib --exclude=./tkinter --exclude=./turtledemo --exclude=./ensurepip \
   --exclude=./pydoc_data --exclude='./config-*' --exclude='_tkinter*' --exclude='_test*' .) \
  | tar -xf - -C "$APPDIR/usr/lib/python$PYVERSION"
cp -RL /usr/lib/python3/dist-packages/gi /usr/lib/python3/dist-packages/cairo "$SITE/"
find "$SITE" -name __pycache__ -prune -exec rm -rf {} +
# The modules of this Python alone.
find "$SITE" -name '*.so' ! -name "*.cpython-${PYVERSION/./}-*" -delete
echo "$PYVERSION" > "$APPDIR/usr/lib/flickterm/python-bundled"

log "curl"
# For the plugin catalog and news of versions: Ubuntu's desktop has none.
mkdir -p "$APPDIR/usr/libexec/flickterm"
cp "$(command -v curl)" "$APPDIR/usr/libexec/flickterm/curl"
cp /etc/ssl/certs/ca-certificates.crt "$APPDIR/usr/share/flickterm-ca-certificates.crt"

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
mapfile -t elves < <(find "$APPDIR/usr/bin" "$APPDIR/usr/lib" "$APPDIR/usr/libexec" -type f \( -name '*.so*' -o -perm -u+x \) \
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
for f in "$APPDIR"/usr/lib/libpeas-2/loaders/python/*.so; do set_rpath '$ORIGIN/../../..' "$f"; done
for f in "$APPDIR/usr/lib/python$PYVERSION"/lib-dynload/*.so; do set_rpath '$ORIGIN/../..' "$f"; done
while read -r f; do
  set_rpath "\$ORIGIN/$(realpath --relative-to="$(dirname "$f")" "$APPDIR/usr/lib")" "$f"
done < <(find "$SITE" -name '*.so')
patch_elf "$APPDIR/usr/libexec/flickterm/curl" --set-rpath '$ORIGIN/../../lib' || { echo "patchelf breaks curl" >&2; exit 1; }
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
# Python knows GTK from its typelibs: the bundled GTK's, not the host's.
mkdir -p "$APPDIR/usr/lib/girepository-1.0"
cp "$SYSLIB"/girepository-1.0/*.typelib "$APPDIR/usr/lib/girepository-1.0/"
cp /usr/share/glib-2.0/schemas/org.gtk.gtk4.*.xml "$APPDIR/usr/share/glib-2.0/schemas/"
glib-compile-schemas "$APPDIR/usr/share/glib-2.0/schemas"
mkdir -p "$APPDIR/usr/share/icons"
cp -r /usr/share/icons/Adwaita "$APPDIR/usr/share/icons/"
cp /usr/share/icons/hicolor/index.theme "$APPDIR/usr/share/icons/hicolor/"
gtk4-update-icon-cache -q -t -f "$APPDIR/usr/share/icons/hicolor" 2>/dev/null || true

log "the oldest glibc it runs with"
# (objdump fails for what is no program, such as a script.)
NEEDED=$({ find "$APPDIR/usr" -type f \( -name '*.so*' -o -perm -u+x \) -exec objdump -T {} + 2>/dev/null || true; } \
  | grep -oE 'GLIBC_2\.[0-9]+' | sort -Vu | tail -1)
echo "$NEEDED"
[[ $(printf '%s\n' "$NEEDED" "GLIBC_$GLIBC" | sort -V | tail -1) == "GLIBC_$GLIBC" ]] \
  || { echo "it needs $NEEDED; the README says $GLIBC" >&2; exit 1; }

log "AppImage"
install -m755 "$HERE/AppRun" "$APPDIR/AppRun"
sed 's|^Exec=/usr/bin/|Exec=|' "$APPDIR/usr/share/applications/$APP_ID.desktop" > "$APPDIR/$APP_ID.desktop"
cp "$APPDIR/usr/share/icons/hicolor/scalable/apps/$APP_ID.svg" "$APPDIR/"
ln -sf "$APP_ID.svg" "$APPDIR/.DirIcon"
mkdir -p "$OUTDIR"
OUT=$OUTDIR/flickterm-$VERSION-$ARCH.AppImage
ARCH=$ARCH "$APPIMAGETOOL" --no-appstream "$APPDIR" "$OUT"
echo "$OUT"
