#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-or-later
# Run a command on a hidden X display (Xvfb), so the test windows never
# appear on your desktop. Default: the whole test suite.
#
#   tests/run-headless.sh                          # meson test -C build
#   tests/run-headless.sh meson test -C build layout
#   tests/run-headless.sh build/src/flickterm      # try it, invisibly
#
# The session D-Bus is still yours: the tests use their own application IDs.
set -eu
[ $# -gt 0 ] || set -- meson test -C build --print-errorlogs
exec env -u WAYLAND_DISPLAY GDK_BACKEND=x11 \
  xvfb-run -a -s "-screen 0 1280x800x24 -nolisten tcp" "$@"
