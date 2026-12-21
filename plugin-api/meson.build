# SPDX-License-Identifier: GPL-3.0-or-later
# The plugin API, a small library of its own so that it can be described
# for GObject introspection (Python plugins) and linked by C plugins.
# Installed privately with flickterm (<libdir>/flickterm).
plugin_api_lib = shared_library('flickterm-plugin-1',
  'flickterm-plugin.c',
  dependencies: [gtk],
  gnu_symbol_visibility: 'hidden',
  install: true,
  # Windows finds DLLs beside the .exe; elsewhere it is private (RUNPATH).
  install_dir: host_machine.system() == 'windows' ? get_option('bindir') : private_libdir,
  kwargs: host_machine.system() == 'windows' ? {} : {'soversion': '0'},
)
plugin_api_dep = declare_dependency(
  link_with: plugin_api_lib,
  include_directories: include_directories('.'),
  dependencies: [gtk],
)

gir = find_program('g-ir-scanner', required: false)
# For Python plugins, which need PyGObject: not on Windows, where the
# scanner cannot read the export markers either.
if gir.found() and get_option('plugins').allowed() and host_machine.system() != 'windows'
  gnome.generate_gir(plugin_api_lib,
    sources: files('flickterm-plugin.h', 'flickterm-plugin.c'),
    namespace: 'Flickterm',
    nsversion: '1',
    identifier_prefix: 'Flickterm',
    symbol_prefix: 'flickterm',
    includes: ['Gtk-4.0'],
    header: 'flickterm-plugin.h',
    extra_args: ['-DFLICKTERM_PLUGIN_COMPILATION'],
    install: true,
    install_gir: false,
    install_dir_typelib: private_libdir / 'girepository-1.0',
  )
endif
