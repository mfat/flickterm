# SPDX-License-Identifier: GPL-3.0-or-later
conf = configuration_data()
conf.set('APP_ID', app_id)
conf.set('BINDIR', bindir)

desktop = configure_file(input: app_id + '.desktop.in', output: app_id + '.desktop', configuration: conf)
install_data(desktop, install_dir: get_option('datadir') / 'applications')

# D-Bus activation: the desktop file launches flickterm through this, so a
# running instance opens the window instead of a new process starting up.
service = configure_file(input: app_id + '.service.in', output: app_id + '.service', configuration: conf)
install_data(service, install_dir: get_option('datadir') / 'dbus-1' / 'services')

metainfo = configure_file(input: app_id + '.metainfo.xml.in', output: app_id + '.metainfo.xml', configuration: conf)
install_data(metainfo, install_dir: get_option('datadir') / 'metainfo')

install_data(app_id + '.gschema.xml', install_dir: get_option('datadir') / 'glib-2.0' / 'schemas')
# Compiled in the build tree too, for "meson devenv -C build flickterm".
gnome.compile_schemas(depend_files: files(app_id + '.gschema.xml'))
meson.add_devenv({'GSETTINGS_SCHEMA_DIR': meson.current_build_dir(),
                  'GI_TYPELIB_PATH': meson.project_build_root() / 'plugin-api',
                  'FLICKTERM_PLUGINS_DIR': meson.project_source_root() / 'plugins',
                  'FLICKTERM_PYTHON_DIR': meson.project_source_root() / 'plugin-api' / 'python'})

install_data('icons' / app_id + '.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps')
install_data('icons' / app_id + '-symbolic.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'symbolic' / 'apps')

desktop_file_validate = find_program('desktop-file-validate', required: false)
if desktop_file_validate.found()
  test('validate-desktop', desktop_file_validate, args: [desktop])
endif
appstreamcli = find_program('appstreamcli', required: false)
if appstreamcli.found()
  test('validate-metainfo', appstreamcli, args: ['validate', '--no-net', '--explain', metainfo])
endif

glib_compile_schemas = find_program('glib-compile-schemas', required: false)
if glib_compile_schemas.found()
  test('validate-schema', glib_compile_schemas, args: ['--strict', '--dry-run', meson.current_source_dir()])
endif

# The bundled themes' licence (iTerm2-Color-Schemes, MIT).
install_data('themes' / 'LICENSE', rename: 'themes-LICENSE',
  install_dir: get_option('datadir') / 'licenses' / 'flickterm')

# The bundled font's licence (JetBrains Mono, SIL OFL 1.1).
install_data('fonts' / 'OFL.txt', rename: 'JetBrainsMono-OFL.txt',
  install_dir: get_option('datadir') / 'licenses' / 'flickterm')
