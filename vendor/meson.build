# SPDX-License-Identifier: GPL-3.0-or-later
# gtkghostty, compiled from the vendored copy in vendor/gtkghostty straight
# into flickterm: one binary, one less shared library to load at startup.
# (gtkghostty's own meson.build always builds a shared library, which would
# also need its own RUNPATH to find libghostty-vt.)
gtkghostty_src = 'gtkghostty' / 'src'

gtkghostty_lib = static_library('gtkghostty',
  files(
    gtkghostty_src / 'gtk-ghostty-terminal.c',
    gtkghostty_src / 'gtk-ghostty-pty.c',
    gtkghostty_src / 'gtk-ghostty-tables.c',
  ),
  dependencies: [gtk, libghostty_vt],
  c_args: ['-DG_LOG_DOMAIN="GtkGhostty"', '-DGTK_GHOSTTY_COMPILATION',
           '-DGTK_GHOSTTY_VERSION="v0.9.0+99be5ad"'],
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
  include_directories: include_directories('gtkghostty/src'),
  dependencies: [gtk, libghostty_vt],
)
