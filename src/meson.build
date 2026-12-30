# SPDX-License-Identifier: GPL-3.0-or-later
config_h = configuration_data()
config_h.set_quoted('APP_ID', app_id)
config_h.set_quoted('PACKAGE_VERSION', meson.project_version())
config_h.set_quoted('BINDIR', bindir)
config_h.set_quoted('PREFIX', prefix)
# Pango 1.56 adds font files itself (pango_font_map_add_font_file()).
pango = dependency('pango', version: '>= 1.56')
# Dropdown placement: layer-shell on Wayland (optional), Xlib on X11.
layer_shell = dependency('gtk4-layer-shell-0', required: false)
config_h.set('HAVE_GTK4_LAYER_SHELL', layer_shell.found())
# Plugins: libpeas 2 (optional).
peas = dependency('libpeas-2', required: get_option('plugins'))
config_h.set('HAVE_PLUGINS', peas.found())
config_h.set_quoted('PLUGINS_DIR', prefix / get_option('libdir') / 'flickterm' / 'plugins')
config_h.set_quoted('PRIVATE_TYPELIB_DIR', prefix / private_libdir / 'girepository-1.0')
config_h.set_quoted('PRIVATE_PYTHON_DIR', prefix / private_libdir / 'python')
x11 = dependency('gtk4-x11', required: false).found() ? dependency('x11', required: false) : dependency('', required: false)
# The dropdown's slide: window shapes on X11, KWin's own on KDE (optional).
xext = x11.found() ? dependency('xext', required: false) : dependency('', required: false)
config_h.set('HAVE_XSHAPE', xext.found())
wayland_client = dependency('wayland-client', required: false)
wayland_scanner = find_program('wayland-scanner', required: false, native: true)
kde_slide = []
if layer_shell.found() and wayland_client.found() and wayland_scanner.found()
  config_h.set('HAVE_KDE_SLIDE', true)
  slide_xml = meson.project_source_root() / 'data' / 'protocols' / 'kde-slide.xml'
  kde_slide = [
    custom_target('kde-slide-header', input: slide_xml, output: 'kde-slide-client-protocol.h',
      command: [wayland_scanner, 'client-header', '@INPUT@', '@OUTPUT@']),
    custom_target('kde-slide-code', input: slide_xml, output: 'kde-slide-protocol.c',
      command: [wayland_scanner, 'private-code', '@INPUT@', '@OUTPUT@']),
  ]
endif
configure_file(output: 'config.h', configuration: config_h)

# Unix sockets for the single instance without D-Bus (flick-instance.c).
# On Windows, WinHTTP asks for the latest version (flick-update.c).
platform_deps = host_machine.system() == 'windows' ? [meson.get_compiler('c').find_library('winhttp')] : [dependency('gio-unix-2.0')]

resources = gnome.compile_resources('flickterm-resources',
  meson.project_source_root() / 'data' / 'flickterm.gresource.xml',
  source_dir: meson.project_source_root() / 'data',
  c_name: 'flickterm',
  # Registered on first use (flick-theme.c): no work at program load, and
  # it survives a static link, which drops unreferenced constructors.
  extra_args: ['--manual-register'],
)

# The private libraries (libflickterm-plugin-1, and libghostty-vt when
# bundled) are found through the RUNPATH; on Windows they sit beside the .exe.
private_rpath = ''
if host_machine.system() == 'darwin'
  private_rpath = '@loader_path' / '..' / private_libdir
elif host_machine.system() != 'windows'
  private_rpath = '$ORIGIN' / '..' / private_libdir
endif

win_icon = []
if host_machine.system() == 'windows'
  win_icon = import('windows').compile_resources(meson.project_source_root() / 'packaging' / 'windows' / 'flickterm.rc',
    include_directories: include_directories('../packaging/windows'))
endif

# macOS: the dropdown's hotkey and placement, in Objective-C (Cocoa, Carbon).
macos_sources = []
macos_deps = []
if host_machine.system() == 'darwin'
  add_languages('objc', native: false)
  macos_sources = files('flick-macos.m')
  macos_deps = [dependency('appleframeworks', modules: ['Cocoa', 'Carbon', 'CoreText']), dependency('gtk4-macos')]
endif

flickterm_exe = executable('flickterm',
  macos_sources,
  resources,
  win_icon,
  kde_slide,
  'main.c',
  'flick-appearance.c',
  'flick-application.c',
  'flick-autostart.c',
  'flick-bundle.c',
  'flick-diagnostics.c',
  'flick-diagnostics-report.c',
  'flick-dropdown.c',
  'flick-hotkey.c',
  'flick-fonts.c',
  'flick-guest.c',
  'flick-host.c',
  'flick-instance.c',
  'flick-pane.c',
  'flick-pane-menu.c',
  'flick-link.c',
  'flick-path.c',
  'flick-plugins.c',
  'flick-plugins-guard.c',
  'flick-program.c',
  'flick-plugin-host.c',
  'flick-plugin-catalog.c',
  'flick-palette.c',
  'flick-preferences.c',
  'flick-preferences-plugins.c',
  'flick-preferences-profiles.c',
  'flick-preferences-shortcuts.c',
  'flick-preferences-sidebar.c',
  'flick-resources.c',
  'flick-process.c',
  'flick-profile.c',
  'flick-shell-integration.c',
  'flick-shortcuts.c',
  'flick-shortcuts-table.c',
  'flick-slide.c',
  'flick-split-drag.c',
  'flick-tab.c',
  'flick-theme.c',
  'flick-theme-preview.c',
  'flick-update.c',
  'flick-version.c',
  'flick-window.c',
  dependencies: [layer_shell, gtk, adw, macos_deps, gtkghostty_dep, platform_deps, pango, x11, xext, wayland_client, plugin_api_dep, peas],
  # Windows: a GUI program, so starting it opens no console window.
  win_subsystem: 'windows',
  c_args: ['-DG_LOG_DOMAIN="flickterm"'],
  objc_args: ['-DG_LOG_DOMAIN="flickterm"', '-Wno-unused-parameter', '-Wno-missing-field-initializers'],
  # The private libghostty-vt copy (see the top-level meson.build).
  install_rpath: private_rpath,
  install: true,
)

if host_machine.system() == 'windows'
  # For the File Browser: what ssh asks for a password with.
  flickterm_askpass = executable('flickterm-askpass', 'flickterm-askpass.c',
    win_subsystem: 'windows',
    c_args: ['-DUNICODE', '-D_UNICODE'],
    link_args: ['-municode', '-static'],
    dependencies: [meson.get_compiler('c').find_library('ws2_32'), meson.get_compiler('c').find_library('shell32')],
    install: true,
  )
endif

# The theme code alone, for tests/test-theme.c.
flick_theme_lib = static_library('flick-theme', 'flick-theme.c', resources,
  dependencies: [gtk],
)

# Without the windows, for tests/test-units.c.
flick_units_lib = static_library('flick-units',
  'flick-diagnostics.c', 'flick-link.c', 'flick-path.c', 'flick-profile.c', 'flick-resources.c', 'flick-shell-integration.c', 'flick-shortcuts-table.c', 'flick-version.c',
  resources,
  dependencies: [gtk],
)
