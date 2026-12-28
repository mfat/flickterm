# SPDX-License-Identifier: GPL-3.0-or-later
project('flickterm', 'c',
  version: '0.1.15',
  license: 'GPL-3.0-or-later',
  license_files: ['COPYING'],
  meson_version: '>= 1.1',
  default_options: ['c_std=c11', 'warning_level=2', 'buildtype=debugoptimized', 'b_ndebug=if-release'],
)

app_id = 'io.github.mfat.flickterm'
prefix = get_option('prefix')
bindir = prefix / get_option('bindir')
# libghostty-vt is not packaged by distributions yet: flickterm ships its own
# copy here, private to the app, and finds it through its RUNPATH.
private_libdir = get_option('libdir') / 'flickterm'
# The private copy and its RUNPATH are the Linux layout; the Windows and
# macOS bundles (next to the .exe, inside the .app) are their packaging's job.
bundle_libghostty_vt = get_option('bundle_libghostty_vt') and host_machine.system() == 'linux'

gnome = import('gnome')
i18n = import('i18n')
cc = meson.get_compiler('c')

# Debian 13's: GLib 2.84, GTK 4.18, libadwaita 1.7 (Ubuntu 24.04 is left to
# the Flatpak, which brings its own).
glib = dependency('glib-2.0', version: '>= 2.84')
gtk = dependency('gtk4', version: '>= 4.18')
adw = dependency('libadwaita-1', version: '>= 1.7')
libghostty_vt = dependency('libghostty-vt', version: '>= 1.0.0')

add_project_arguments(
  cc.get_supported_arguments('-Wno-unused-parameter', '-Wno-missing-field-initializers'),
  language: 'c',
)

subdir('vendor')
subdir('plugin-api')
subdir('src')
subdir('data')
if get_option('plugins').allowed() and dependency('libpeas-2', required: false).found()
  subdir('plugins')
endif
subdir('tests')

if bundle_libghostty_vt
  # Under its soname, the name the binary's DT_NEEDED asks for.
  install_data(libghostty_vt.get_variable(pkgconfig: 'libdir') / 'libghostty-vt.so.' + libghostty_vt.version(),
    rename: 'libghostty-vt.so.1',
    install_dir: private_libdir,
  )
  licences = libghostty_vt.get_variable(pkgconfig: 'prefix') / 'share' / 'licenses' / 'libghostty-vt'
  foreach licence : ['LICENSE', 'third-party.json']
    if import('fs').is_file(licences / licence)
      install_data(licences / licence, install_dir: private_libdir / 'licenses' / 'libghostty-vt')
    endif
  endforeach
endif

summary({'prefix': prefix,
         'libghostty-vt': libghostty_vt.version(),
         'bundled libghostty-vt': bundle_libghostty_vt ? private_libdir : 'no',
         'gtkghostty': gtkghostty_version + ' (vendored, linked statically)'},
  section: 'flickterm')

# (No desktop file database on Windows or macOS.)
gnome.post_install(glib_compile_schemas: true, gtk_update_icon_cache: true,
                   update_desktop_database: host_machine.system() not in ['windows', 'darwin'])
