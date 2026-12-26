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

if get_option('plugin_sdk')
  install_headers('flickterm-plugin.h', subdir: 'flickterm')
  import('pkgconfig').generate(
    name: 'flickterm-plugin-1',
    filebase: 'flickterm-plugin-1',
    description: 'The plugin interface of the Flickterm terminal',
    # The library is flickterm's own, private to it: a plugin finds it loaded.
    libraries: ['-L${libdir}/flickterm', '-lflickterm-plugin-1'],
    subdirs: 'flickterm',
    requires: ['gtk4'],
    variables: ['pluginsdir=${libdir}/flickterm/plugins', 'apiversion=7'],
  )
endif

gir = find_program('g-ir-scanner', required: false)
# For Python plugins, which need PyGObject.
if gir.found() and get_option('plugins').allowed()
  gnome.generate_gir(plugin_api_lib,
    sources: files('flickterm-plugin.h', 'flickterm-plugin.c'),
    namespace: 'Flickterm',
    nsversion: '1',
    identifier_prefix: 'Flickterm',
    symbol_prefix: 'flickterm',
    includes: ['Gtk-4.0'],
    header: 'flickterm-plugin.h',
    # Of its own: newer scanners refuse __GI_SCANNER__ in an #if.
    extra_args: ['-DFLICKTERM_PLUGIN_COMPILATION', '-DFLICKTERM_GIR'],
    install: true,
    install_gir: get_option('plugin_sdk'),
    install_dir_typelib: private_libdir / 'girepository-1.0',
  )
  # Loaded with that module: tells Flickterm of errors in a plugin's code.
  install_data('python/gi/overrides/Flickterm.py',
    install_dir: private_libdir / 'python' / 'gi' / 'overrides')
endif
