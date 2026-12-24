# SPDX-License-Identifier: GPL-3.0-or-later
foreach plugin : ['files', 'folders', 'pathbar', 'snippets', 'broadcast']
  install_data(plugin / (plugin + '.plugin'), plugin / (plugin + '.py'),
    install_dir: get_option('libdir') / 'flickterm' / 'plugins' / plugin)
endforeach

if host_machine.system() == 'linux'
  install_data('vimcontrols/vimcontrols.plugin', 'vimcontrols/vimcontrols.py', 'vimcontrols/flickterm.vim',
    install_dir: get_option('libdir') / 'flickterm' / 'plugins' / 'vimcontrols')
endif
