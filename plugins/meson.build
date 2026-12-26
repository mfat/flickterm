# SPDX-License-Identifier: GPL-3.0-or-later
foreach plugin : ['folders', 'pathbar', 'snippets', 'broadcast']
  install_data(plugin / (plugin + '.plugin'), plugin / (plugin + '.py'),
    install_dir: get_option('libdir') / 'flickterm' / 'plugins' / plugin)
endforeach
foreach plugin : ['folders', 'pathbar']
  install_data(plugin / (plugin + '_menu.py'), install_dir: get_option('libdir') / 'flickterm' / 'plugins' / plugin)
endforeach

if host_machine.system() in ['linux', 'darwin']
  # With mfatfm and mfatsftp (scripts/update-mfatfm.py).
  install_data('filemanager/filemanager.plugin', 'filemanager/filemanager.py', 'filemanager/sshcommand.py',
    'filemanager/VENDORED',
    install_dir: get_option('libdir') / 'flickterm' / 'plugins' / 'filemanager')
  install_subdir('filemanager/mfatfm', install_dir: get_option('libdir') / 'flickterm' / 'plugins' / 'filemanager',
    exclude_directories: ['__pycache__'])
  install_subdir('filemanager/mfatsftp', install_dir: get_option('libdir') / 'flickterm' / 'plugins' / 'filemanager',
    exclude_directories: ['__pycache__'])
endif

if host_machine.system() == 'linux'
  install_data('vimcontrols/vimcontrols.plugin', 'vimcontrols/vimcontrols.py', 'vimcontrols/flickterm.vim',
    install_dir: get_option('libdir') / 'flickterm' / 'plugins' / 'vimcontrols')
endif
