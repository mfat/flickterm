# SPDX-License-Identifier: GPL-3.0-or-later
# Starts real windows: needs a display (CI: xvfb on Linux) and, for the
# single-instance cases, a D-Bus session bus. Skip with --no-suite gui.
# Unit tests: no display needed.
test('theme', executable('test-theme', 'test-theme.c',
  include_directories: include_directories('../src'),
  link_with: flick_theme_lib,
  dependencies: [gtk],
))

python = find_program('python3', 'python', required: false)
if not python.found()
  subdir_done()
endif

env = environment()
env.set('FLICKTERM_STARTUP_TIME', '1')
env.set('G_DEBUG', 'fatal-criticals')   # one that is only printed is easily missed
env.set('GSETTINGS_BACKEND', 'memory')   # never the user's settings
# Nor the record of crashes the user may share.
env.set('XDG_STATE_HOME', meson.current_build_dir() / 'state')
# Nor an installed flickterm's schema, which may lack this one's keys.
env.set('GSETTINGS_SCHEMA_DIR', meson.project_build_root() / 'data')
# Nor plugins installed from this tree before: the tests bring their own.
env.set('FLICKTERM_PLUGINS_DIR', meson.current_build_dir() / 'no-plugins')
# Nor GitHub: whether there is a newer version is asked in update.py alone.
env.set('FLICKTERM_UPDATE_URL', '')
vt_prefix = libghostty_vt.get_variable(pkgconfig: 'prefix')
if host_machine.system() == 'windows'
  env.prepend('PATH', vt_prefix / 'bin')
elif host_machine.system() == 'darwin'
  env.prepend('DYLD_LIBRARY_PATH', libghostty_vt.get_variable(pkgconfig: 'libdir'))
endif

test('smoke', python,
  args: [files('smoke.py'), flickterm_exe],
  env: env,
  suite: 'gui',
  timeout: 240,
  is_parallel: false,
)

test_units = executable('test-units', 'test-units.c',
  include_directories: include_directories('../src'),
  link_with: flick_units_lib,
  dependencies: [gtk],
)
# Some of them wait for seconds: more time than meson's 30, for a slow computer.
test('units', test_units, env: env, timeout: 90)
if host_machine.system() != 'windows'
  test('freeze-busy', python, args: [files('freeze_busy.py'), test_units], env: env, timeout: 120)
endif

# The scripts of the Packages workflow (POSIX shell).
if host_machine.system() != 'windows'
  test('package-checks', python,
    args: [files('package_checks.py'), meson.project_source_root()],
  )
endif

# The catalog of plugins is as its files are.
test('catalog', python,
  args: [meson.project_source_root() / 'scripts' / 'plugin-catalog.py', '--check'],
)

# Where bash has the cursor after its terminal was narrow for a while.
if host_machine.system() != 'windows'
  test('bash-resize', python,
    args: [files('bash_resize.py'), meson.project_source_root() / 'data' / 'shell-integration' / 'bash' / 'flickterm.bash'],
  )
endif

# Two plugins with one menu, which cannot share its file.
test('folders-menu-copies', python,
  args: ['-c', 'import filecmp, sys; sys.exit(not filecmp.cmp(*sys.argv[1:], shallow=False))',
         meson.project_source_root() / 'plugins' / 'folders' / 'folders_menu.py',
         meson.project_source_root() / 'plugins' / 'pathbar' / 'pathbar_menu.py'],
)

# How the File Browser plugin reads ssh's command line.
test('ssh-command', python,
  args: [files('ssh_command.py'), meson.project_source_root() / 'plugins' / 'filemanager',
         host_machine.system() == 'windows' ? [flickterm_askpass] : []],
)

# ci_complete.py, which keeps CI from passing with tests skipped.
test('ci-complete', python, args: [files('test_ci_complete.py')])

# waiting.py, which the GUI tests wait with. No display.
test('waiting', python, args: [files('test_waiting.py')])

# How bash is left once the integration script has started it. No display.
test('shell-startup', python,
  args: [files('shell_startup.py'), meson.project_source_root() / 'data' / 'shell-integration'],
  timeout: 60,
)

# The single instance over a Unix socket (macOS' way, no D-Bus), on Linux
# too. (Windows uses D-Bus and has no Unix sockets in GIO.)
if host_machine.system() != 'windows'
  socket_env = env
  socket_env.set('FLICKTERM_SINGLE_INSTANCE', 'socket')
  test('smoke-socket', python,
    args: [files('smoke.py'), flickterm_exe],
    env: socket_env,
    suite: 'gui',
    timeout: 240,
    is_parallel: false,
  )
endif

# Linux: drives tabs and splits through the window's D-Bus actions.
test('layout', python,
  args: [files('layout.py'), flickterm_exe],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux: background mode and the login item, with throwaway settings.
test('background', python,
  args: [files('background.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux, on its own display (types with xdotool): shell integration for
# each installed shell.
test('shell-integration', python,
  args: [files('shell_integration.py'), flickterm_exe],
  env: env,
  suite: 'gui',
  timeout: 180,
  is_parallel: false,
)

# Linux: session restore, with throwaway settings and state.
test('session', python,
  args: [files('session.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux: profiles, with throwaway settings.
test('profiles', python,
  args: [files('profiles.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux, on its own display: rebinding shortcuts.
test('shortcuts', python,
  args: [files('shortcuts.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# A newer version is told of, once, and never with the setting off.
test('update', python,
  args: [files('update.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# macOS: the shortcuts with a keyboard layout without Latin letters. (Linux's
# are in shortcuts.py.)
if host_machine.system() == 'darwin'
  test('latin-shortcuts', executable('test-latin-shortcuts',
      'test-latin-shortcuts.m', '../src/flick-shortcuts.c', '../src/flick-shortcuts-table.c', '../src/flick-macos.m',
      include_directories: include_directories('../src'),
      objc_args: ['-Wno-unused-parameter', '-Wno-missing-field-initializers'],
      dependencies: [gtk, adw, macos_deps]),
    env: env,
    suite: 'gui',
    timeout: 90,
    is_parallel: false,
  )
endif

# Linux, on its own X display: the dropdown terminal.
test('dropdown', python,
  args: [files('dropdown.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# The File Browser and this system's shortcuts, without a tool for keys.
if peas.found() and gir.found()
  browse_env = env
  browse_env.set('GI_TYPELIB_PATH', meson.project_build_root() / 'plugin-api')
  if host_machine.system() == 'darwin'
    browse_env.prepend('DYLD_LIBRARY_PATH', meson.project_build_root() / 'plugin-api')
  elif host_machine.system() == 'windows'
    browse_env.prepend('PATH', meson.project_build_root() / 'plugin-api')
  endif
  test('file-browser', python,
    args: [files('file_browser.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: browse_env,
    suite: 'gui',
    timeout: 240,
    is_parallel: false,
  )
endif

# Linux, with libpeas: plugins in Python and C, with throwaway settings.
if peas.found() and host_machine.system() == 'linux'
  hello_plugin = shared_module('hello', 'plugin-c/hello.c',
    dependencies: [peas, plugin_api_dep],
    install: false,
  )
  configure_file(input: 'plugin-c/hello.plugin', output: 'hello.plugin', copy: true)
  plugins_env = env
  plugins_env.set('GI_TYPELIB_PATH', meson.project_build_root() / 'plugin-api')
  plugins_env.set('FLICKTERM_PYTHON_DIR', meson.project_source_root() / 'plugin-api' / 'python')
  test('plugins', python,
    args: [files('plugins.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root() / 'examples' / 'plugins' / 'everywhere', meson.current_build_dir()],
    env: plugins_env,
    depends: hello_plugin,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  # Each of these is on its own X display. The API, from Python and C:
  contract_plugin = shared_module('contract', 'plugin-c/contract.c',
    dependencies: [peas, plugin_api_dep],
    install: false,
  )
  contract_file = configure_file(input: 'plugin-c/contract.plugin', output: 'contract.plugin', copy: true)
  foreach name, folder : {'plugin-api': 'probe', 'plugin-features': 'features'}
    test(name, python,
      args: [files('plugin_api.py'), flickterm_exe, meson.project_build_root() / 'data',
             meson.current_source_dir() / 'plugin-py' / folder, folder],
      env: plugins_env,
      suite: 'gui',
      timeout: 120,
      is_parallel: false,
    )
  endforeach
  test('plugin-contract', python,
    args: [files('plugin_api.py'), flickterm_exe, meson.project_build_root() / 'data',
           contract_plugin, 'contract'],
    env: plugins_env,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  # Those that are on at the first start.
  test('plugin-defaults', python,
    args: [files('plugin_defaults.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 60,
    is_parallel: false,
  )
  test('plugin-examples', python,
    args: [files('plugin_examples.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  test('program-controls', python,
    args: [files('program_controls.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  # The File Browser plugin, and plugins' widgets among the terminals.
  test('file-manager', python,
    args: [files('file_manager.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  # The same in a terminal that runs ssh, with a server of the test's own.
  test('file-manager-ssh', python,
    args: [files('file_manager_ssh.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  # The theme button, Snippets and Broadcast.
  test('plugin-controls', python,
    args: [files('plugin_controls.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 150,
    is_parallel: false,
  )
  # An error in a Python plugin's code is said, and the plugin can be turned off there.
  test('plugin-errors', python,
    args: [files('plugin_errors.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  # One that crashes or freezes flickterm as it is loaded.
  test('plugin-crash', python,
    args: [files('plugin_crash.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 180,
    is_parallel: false,
  )
  # The path bar, with the Folders plugin and without.
  foreach part : ['alone', 'folders']
    test('path-bar-' + part, python,
      args: [files('path_bar.py'), flickterm_exe, meson.project_build_root() / 'data',
             meson.project_source_root(), part],
      env: plugins_env,
      suite: 'gui',
      timeout: 150,
      is_parallel: false,
    )
  endforeach
  # What programs report of their progress, and the pointer they choose.
  test('progress', python,
    args: [files('progress.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 120,
    is_parallel: false,
  )
  # Going to a folder without a command on the screen: bash, zsh and fish.
  test('quiet-cd', python,
    args: [files('quiet_cd.py'), flickterm_exe, meson.project_build_root() / 'data',
           meson.project_source_root()],
    env: plugins_env,
    suite: 'gui',
    timeout: 150,
    is_parallel: false,
  )
  # Preferences > Plugins, and the catalog.
  foreach name, part : {'plugin-manager': 'problems', 'plugin-catalog': 'catalog'}
    test(name, python,
      args: [files('plugin_manager.py'), flickterm_exe, meson.project_build_root() / 'data',
             meson.current_source_dir() / 'plugin-py', part],
      env: plugins_env,
      suite: 'gui',
      timeout: 120,
      is_parallel: false,
    )
  endforeach
endif

# Linux, on its own X display: the context menu and links.
test('context-menu', python,
  args: [files('context_menu.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux, on its own X display: the style switcher in the window menu.
test('style-switcher', python,
  args: [files('style_switcher.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux: what image tools need from the terminal (the drawing is gtkghostty's).
test('images', python,
  args: [files('images.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux, each on its own X display: what a hostile program can print.
if host_machine.system() == 'linux'
  foreach part : ['links', 'output']
    test('security-' + part, python,
      args: [files('security.py'), part, flickterm_exe, meson.project_build_root() / 'data'],
      env: env,
      suite: 'gui',
      timeout: 150,
      is_parallel: false,
    )
  endforeach
endif

# Linux: what Ghostty's fuzzing found worth keeping, shown in the widget. Most
# use in the build with the sanitizers.
if host_machine.system() == 'linux'
  test('replay-output', python,
    args: [files('replay_output.py'), executable('replay-output', 'replay-output.c', dependencies: [gtkghostty_dep])],
    env: env,
    suite: 'gui',
    timeout: 300,
    is_parallel: false,
  )
endif

# Linux: esctest, a conformance suite, finds nothing in a window that it does
# not find in the library alone. Skipped until scripts/fetch-esctest.sh ran.
if host_machine.system() == 'linux'
  # Preloaded into programs without the sanitizers too.
  esctest_options = ['b_sanitize=none']
  test('esctest', python,
    args: [files('esctest.py'), flickterm_exe, meson.project_build_root() / 'data',
      executable('esctest-windowless', 'esctest-windowless.c',
        dependencies: [libghostty_vt, meson.get_compiler('c').find_library('util', required: false)],
        override_options: esctest_options),
      shared_module('esctest-checksums', 'esctest-checksums.c', name_prefix: '',
        dependencies: [libghostty_vt, dependency('dl')],
        override_options: esctest_options)],
    env: env,
    suite: 'gui',
    timeout: 300,
    is_parallel: false,
  )
endif

# Linux, on its own X display: Backspace and Delete settings, the bell.
test('keys-and-bell', python,
  args: [files('keys_and_bell.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux, on its own X display: how far the wheel scrolls, as set.
test('scrolling', python,
  args: [files('scrolling.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 90,
  is_parallel: false,
)

# Linux, on its own X display: selecting while the program redraws.
test('selection', python,
  args: [files('selection.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 60,
  is_parallel: false,
)

# Linux, on its own X display: the preferences' sidebar and search.
test('preferences', python,
  args: [files('preferences.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 90,
  is_parallel: false,
)

# Linux, on its own X display: the keyboard back in the terminal after menus.
test('focus', python,
  args: [files('focus.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 90,
  is_parallel: false,
)

# Linux, on its own X display: the command palette.
test('palette', python,
  args: [files('palette.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 90,
  is_parallel: false,
)

# Linux, on its own X display: the question before a risky paste.
test('paste', python,
  args: [files('paste.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 90,
  is_parallel: false,
)

# Linux, on its own X display: what the user can share after a crash.
test('diagnostics', python,
  args: [files('diagnostics.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)

# Linux, on its own X display: terminals that end with something pending.
test('teardown', python,
  args: [files('teardown.py'), flickterm_exe, meson.project_build_root() / 'data'],
  env: env,
  suite: 'gui',
  timeout: 120,
  is_parallel: false,
)
