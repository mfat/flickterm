# SPDX-License-Identifier: GPL-3.0-or-later
# gtkghostty, compiled from the vendored copy in vendor/gtkghostty straight
# into flickterm: one binary, one less shared library to load at startup.
# (gtkghostty's own meson.build always builds a shared library, which would
# also need its own RUNPATH to find libghostty-vt.)
gtkghostty_src = 'gtkghostty' / 'src'
gtkghostty_version = '0.11.0'   # with one commit more: gtkghostty/VENDORED

# As its own meson.build makes it.
gtkghostty_numbers = gtkghostty_version.split('.')
gtkghostty_version_h = configure_file(
  input: gtkghostty_src / 'gtk-ghostty-version.h.in',
  output: 'gtk-ghostty-version.h',
  configuration: {'MAJOR': gtkghostty_numbers[0], 'MINOR': gtkghostty_numbers[1], 'MICRO': gtkghostty_numbers[2]},
)

gtkghostty_lib = static_library('gtkghostty',
  files(
    gtkghostty_src / 'gtk-ghostty-terminal.c',
    gtkghostty_src / 'gtk-ghostty-accessible.c',
    gtkghostty_src / 'gtk-ghostty-pty.c',
    gtkghostty_src / 'gtk-ghostty-tables.c',
    gtkghostty_src / 'gtk-ghostty-version.c',
  ),
  include_directories: include_directories('gtkghostty/src'),
  dependencies: [gtk, libghostty_vt],
  c_args: ['-DG_LOG_DOMAIN="GtkGhostty"', '-DGTK_GHOSTTY_COMPILATION',
           '-DGTK_GHOSTTY_VERSION="@0@"'.format(gtkghostty_version)],
  gnu_symbol_visibility: 'hidden',
  # Vendored code: its warnings are gtkghostty's to fix (upstream), not a
  # reason to fail flickterm's --werror build.
  override_options: ['werror=false'],
  install: false,
)

gtkghostty_dep = declare_dependency(
  link_with: gtkghostty_lib,
  # On Windows the headers mark the API dllimport unless they are compiling
  # gtkghostty itself; linked statically, flickterm must see it that way too.
  # TODO: a GTK_GHOSTTY_STATIC switch upstream in gtk-ghostty-visibility.h.
  compile_args: host_machine.system() == 'windows' ? ['-DGTK_GHOSTTY_COMPILATION'] : [],
  include_directories: include_directories('.', 'gtkghostty/src'),
  dependencies: [gtk, libghostty_vt],
)
