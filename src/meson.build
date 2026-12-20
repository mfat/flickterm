# SPDX-License-Identifier: GPL-3.0-or-later
config_h = configuration_data()
config_h.set_quoted('APP_ID', app_id)
config_h.set_quoted('PACKAGE_VERSION', meson.project_version())
config_h.set_quoted('BINDIR', bindir)
configure_file(output: 'config.h', configuration: config_h)

# Unix sockets for the single instance without D-Bus (flick-instance.c).
platform_deps = host_machine.system() == 'windows' ? [] : [dependency('gio-unix-2.0')]

flickterm_exe = executable('flickterm',
  'main.c',
  'flick-application.c',
  'flick-autostart.c',
  'flick-host.c',
  'flick-instance.c',
  'flick-pane.c',
  'flick-process.c',
  'flick-shortcuts.c',
  'flick-tab.c',
  'flick-window.c',
  dependencies: [gtk, adw, gtkghostty_dep, platform_deps],
  # Windows: a GUI program, so starting it opens no console window.
  win_subsystem: 'windows',
  c_args: ['-DG_LOG_DOMAIN="flickterm"'],
  # The private libghostty-vt copy (see the top-level meson.build).
  install_rpath: bundle_libghostty_vt ? '$ORIGIN' / '..' / private_libdir : '',
  install: true,
)
