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

install_data('icons' / app_id + '.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps')

desktop_file_validate = find_program('desktop-file-validate', required: false)
if desktop_file_validate.found()
  test('validate-desktop', desktop_file_validate, args: [desktop])
endif
appstreamcli = find_program('appstreamcli', required: false)
if appstreamcli.found()
  test('validate-metainfo', appstreamcli, args: ['validate', '--no-net', '--explain', metainfo])
endif
