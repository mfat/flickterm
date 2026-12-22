# SPDX-License-Identifier: GPL-3.0-or-later
# Outside flickterm's source: needs its developer files (docs/PLUGINS.md).
#   meson setup build && meson install -C build
project('flickterm-hello-c', 'c', version: '1.0', meson_version: '>= 1.1')

# The plugins folder of the user (docs/PLUGINS.md); -Dplugins-dir for another.
plugins_dir = get_option('plugins-dir')
if plugins_dir == ''
  plugins_dir = import('fs').expanduser('~/.local/share/flickterm/plugins')
endif

dependencies = [dependency('flickterm-plugin-1'), dependency('libpeas-2')]
link_args = []
if host_machine.system() == 'darwin'
  # Flickterm.app has its own GTK and GLib, which are loaded already. Linked
  # to Homebrew's, the plugin would load those beside them and not work: so
  # only their headers, and the functions as they are found in the app.
  headers = []
  foreach each : dependencies
    headers += each.partial_dependency(compile_args: true, includes: true)
  endforeach
  dependencies = headers
  link_args = ['-Wl,-undefined,dynamic_lookup']
endif

shared_module('hello-c', 'hello-c.c',
  dependencies: dependencies,
  link_args: link_args,
  install: true,
  install_dir: plugins_dir / 'hello-c',
)
install_data('hello-c.plugin', install_dir: plugins_dir / 'hello-c')
