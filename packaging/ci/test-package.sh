#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Install a built package on this system and start it, as a user would:
#
#   1. only with what it requires, from the distribution's own repositories
#      (an AppImage is just run, with what desktops have);
#   2. as a plain user, a terminal runs a command and its status comes back;
#   3. with what it recommends, plugins in Python run;
#   4. the AppImage, which has all it needs, does that without the system's
#      Python modules and curl, and can ask for the latest version.
#
# packages.yml runs it on the systems the README names and newer ones. It
# installs packages and adds a user: only for a container that is thrown away.
#
#   podman run --rm --init -v "$PWD:/src:ro" debian:13 \
#     bash /src/packaging/ci/test-package.sh /src/dist/flickterm-amd64.deb
set -euo pipefail

[ -e /run/.containerenv ] || [ -e /.dockerenv ] || { echo "only in a container: see the top of this file" >&2; exit 2; }
PACKAGE=$(readlink -f "${1:?usage: test-package.sh PACKAGE}")
HERE=$(dirname "$(readlink -f "$0")")
. /etc/os-release
echo "### $(basename "$PACKAGE") on $PRETTY_NAME"

if command -v apt-get >/dev/null; then
  export DEBIAN_FRONTEND=noninteractive
  INSTALL=(apt-get install -y -qq --no-install-recommends)
  TOOLS=(xvfb xauth util-linux passwd python3)
  # What every desktop has, and the AppImage takes from it (excludelist).
  DESKTOP=(libegl1 libgl1 libgles2 libgl1-mesa-dri libx11-6 libx11-xcb1 libwayland-client0 libfontconfig1
           libfreetype6 libharfbuzz0b libfribidi0 libcom-err2 libexpat1 libgmp10 libgpg-error0 fonts-dejavu-core shared-mime-info)
  apt-get update -qq
elif command -v dnf >/dev/null; then
  # The one repository of Cisco's is often out of reach.
  INSTALL=(dnf install -y -q --setopt=install_weak_deps=False --disablerepo=fedora-cisco-openh264)
  TOOLS=(xorg-x11-server-Xvfb xorg-x11-xauth util-linux shadow-utils python3)
  DESKTOP=(mesa-libEGL mesa-libGL libglvnd-gles mesa-dri-drivers libX11 libX11-xcb libwayland-client fontconfig
           freetype harfbuzz fribidi libcom_err expat gmp libgpg-error dejavu-sans-fonts shared-mime-info)
else
  pacman -Syu --noconfirm >/dev/null
  INSTALL=(pacman -S --noconfirm --needed)
  TOOLS=(xorg-server-xvfb xorg-xauth util-linux python)
  DESKTOP=(mesa libglvnd libx11 wayland fontconfig freetype2 harfbuzz fribidi ttf-dejavu shared-mime-info)
fi

FLICKTERM=(flickterm)
case "$PACKAGE" in
  *.deb|*.rpm) "${INSTALL[@]}" "$PACKAGE" ;;
  *.pkg.tar.zst) pacman -U --noconfirm "$PACKAGE" ;;
  *.AppImage)
    "${INSTALL[@]}" "${DESKTOP[@]}"
    install -m755 "$PACKAGE" /tmp/flickterm.AppImage
    # Containers have no FUSE to mount it with.
    FLICKTERM=(env APPIMAGE_EXTRACT_AND_RUN=1 /tmp/flickterm.AppImage) ;;
  *) echo "not a package: $PACKAGE" >&2; exit 2 ;;
esac
if [ "${FLICKTERM[0]}" = flickterm ]; then
  # Before the tools, which could bring what the package forgot to ask for.
  ldd "$(command -v flickterm)" > /tmp/ldd.txt
  "$HERE/check-text.sh" forbid "not found" /tmp/ldd.txt
fi
"${INSTALL[@]}" "${TOOLS[@]}"

useradd -m -s /bin/bash smoke
install -d -m 700 -o smoke /tmp/smoke-runtime
# Without a session bus: nothing here must depend on one.
as_user() {
  runuser -u smoke -- env -u WAYLAND_DISPLAY GDK_BACKEND=x11 HOME=/home/smoke XDG_RUNTIME_DIR=/tmp/smoke-runtime \
    DBUS_SESSION_BUS_ADDRESS=disabled: FLICKTERM_UPDATE_URL= xvfb-run -a -s "-screen 0 1280x800x24" "$@"
}

# It stays for a moment: a crash once the window is there counts too.
status=0
as_user timeout 90 "${FLICKTERM[@]}" --new-process -e sh -c 'echo ran > ~/ran; sleep 3; exit 7' > /tmp/log 2>&1 || status=$?
if [ "$status" != 7 ] || [ ! -s /home/smoke/ran ]; then
  cat /tmp/log
  echo "exit status $status, not 7; the command $([ -s /home/smoke/ran ] && echo ran || echo did not run)"
  exit 1
fi
echo "--- output:" >> /tmp/log
"$HERE/check-text.sh" forbid "CRITICAL|symbol lookup" /tmp/log
echo "a terminal ran a command"

# From the package, so that one it forgets is missed here.
case "$PACKAGE" in
  *.deb) mapfile -t EXTRAS < <(dpkg-deb -f "$PACKAGE" Recommends | tr ',' '\n' | sed 's/^ *//; s/[ (|].*//') ;;
  *.rpm) mapfile -t EXTRAS < <(rpm -qp --recommends "$PACKAGE" | sed 's/ .*//') ;;
  *.AppImage)
    # Python is here for check-plugins.py alone.
    ! python3 -c "import gi" 2>/dev/null || { echo "the system has PyGObject: this would check nothing"; exit 1; }
    EXTRAS=() ;;
  *) EXTRAS=(python-gobject) ;;   # optdepends
esac
echo "recommended: ${EXTRAS[*]}"
[ ${#EXTRAS[@]} = 0 ] || "${INSTALL[@]}" "${EXTRAS[@]}"
as_user python3 "$HERE/check-plugins.py" "${FLICKTERM[@]}"
if [[ $PACKAGE == *.AppImage ]]; then
  ! command -v curl >/dev/null || mv "$(command -v curl)" /root/   # some images have it
  as_user env -u FLICKTERM_UPDATE_URL G_MESSAGES_DEBUG=flickterm GSETTINGS_BACKEND=memory \
    timeout 90 "${FLICKTERM[@]}" --new-process -e sleep 25 > /tmp/log 2>&1 || true
  "$HERE/check-text.sh" require "update: the latest is [0-9]" /tmp/log
  echo "it asked for the latest version"
fi
echo "### works on $PRETTY_NAME"
