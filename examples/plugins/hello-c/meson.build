# SPDX-License-Identifier: GPL-3.0-or-later
# Outside flickterm's source: needs its developer files (docs/PLUGINS.md).
#   meson setup build && meson install -C build
project('flickterm-hello-c', 'c', version: '1.0', meson_version: '>= 1.1')

# The plugins folder of the user (docs/PLUGINS.md); -Dplugins-dir for another.
plugins_dir = get_option('plugins-dir')
if plugins_dir == ''
  plugins_dir = import('fs').expanduser('~/.local/share/flickterm/plugins')
endif

shared_module('hello-c', 'hello-c.c',
  dependencies: [dependency('flickterm-plugin-1'), dependency('libpeas-2')],
  install: true,
  install_dir: plugins_dir / 'hello-c',
)
install_data('hello-c.plugin', install_dir: plugins_dir / 'hello-c')
