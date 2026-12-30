# flickterm: product decisions

From the design interview of 2026-12-20. Changes to these are decisions too:
update this file when one is made.

## Platform and stack

- C, GTK 4, libadwaita, on gtkghostty (vendored, compiled in) and the prebuilt
  libghostty-vt from gtkghostty's releases, pinned by SHA-256.
- **Linux, Windows and macOS from v0.1.** Every release ships on all three.
- Packages: Flatpak (Flathub), deb and rpm (CI), Arch (AUR), AppImage, Windows,
  macOS. All built and checked by the Packages workflow; libghostty-vt's
  pinned archives are committed (packaging/libghostty-vt) so distribution
  builds need no network. Publishing to Flathub, the AUR and signing for
  Windows and macOS need accounts, so they are steps for a release.
- What gtkghostty lacks is added **upstream in gtkghostty** (own tests and
  release), then re-vendored here, as sshPilot does.

## Startup

- Single instance by default: every launch after the first opens its window in
  the running process. Linux and Windows hand launches over D-Bus
  (GApplication; on Windows GLib starts a session bus itself); macOS has no
  session bus, so there a per-user Unix socket carries them
  (`src/flick-instance.c`; `FLICKTERM_SINGLE_INSTANCE=socket` uses it
  anywhere, and CI tests it on Linux too). Survey of the terminals we have sources for: GNOME
  Console and Ptyxis default to one process, Konsole, kitty and tilix2 to one
  per launch, Ghostty decides per launch; all but Console offer the other.
- Separate processes are supported too:
  - `--new-process` runs one launch in its own process (as Ptyxis
    `--standalone`, Konsole `--separate`).
  - The `separate-processes` setting (off by default; the preferences window
    will show it) makes every window its own process, desktop launches and
    New Window included.
  - No automatic switch to a separate process when launched from a terminal
    (Konsole, Ghostty do that): the environment and directory are already
    forwarded, and it would make `flickterm` typed in a shell slow.
- A launch with a command (`-e`, `--`) waits for it and exits with its status
  (128 + signal if killed; 129 when its window is closed first; 127 when it
  cannot start), even when its window opened in the running instance, as
  `x-terminal-emulator -e` callers expect.
- A **resident background instance** started at login makes even the first
  window instant. It is **opt-in**: the `run-in-background` setting (the
  preferences window will show it) keeps the instance after its last window
  and adds a login item (XDG autostart, the Windows Run key, a macOS
  LaunchAgent) that runs `flickterm --background`. That instance keeps a
  spare window ready (built, realized, shell started, renderer warmed), so a
  desktop launch shows in ~25 ms. Quit still quits. Without it the first
  launch after login pays the full startup cost (docs/notes/startup.md).
- Load only enabled plugins at startup. Snippets, Broadcast, Path Bar and File Browser enable
  Python by default on installations that include them. Folders is off: Path Bar
  has the same list. The defaults are saved at the first start, so later changes
  to them are for new users only. Load the theme list and
  preferences UI on first use.

## Window

- libadwaita header bar (as now).
- The theme button and plugins' buttons are at the right of the header, shown
  until hidden in the main menu (Header Buttons), as sshPilot's View menu does.
- The tab bar shows with one tab too, unless turned off (always-show-tab-bar).
  While it shows, the header has no title: the tabs have it.
- Icons that icon themes lack are compiled in, under names of our own.
- **Tabs and splits** (a split to any side, inside a tab). As in Ghostty the
  four are in a Split submenu, which opens beside its menu as all submenus do,
  and left and up have no keys by default. Split
  shortcuts follow Ghostty's defaults, tab shortcuts GNOME Terminal's; the
  table is `src/flick-shortcuts-table.c`, with a Mac's own beside them: Command,
  as in Ghostty and Terminal there. Design notes from Kwi: docs/notes/kwi.md.
  A split is moved by dragging its header's title, not by a handle over the
  terminal as in Ghostty (its users found that in the way), and by commands.
  Only within its tab: menus move one to a new tab or window.
- Full screen as in Ptyxis (F11): the header and tab bar hide, the
  terminal reaches the top edge, the bars slide in while the pointer is at
  the top, for 1.5 s after entering full screen or switching tabs (typing
  hides them), and a "Leave Fullscreen" button replaces the window buttons.
- Closing a tab or window with a program running in it (other than the idle
  shell) **asks first**, naming the program.
- **Session restore**, optional (restore-session, off by default): windows,
  tabs, splits with their ratios and each terminal's folder, saved on Quit
  and when the last window closes (~/.local/state/flickterm/session.gvariant),
  restored on the first launch. Running programs are not restarted; no
  scrollback yet.

## Settings

- A **preferences window** (GSettings), its pages in a sidebar as in sshPilot, not
  in AdwPreferencesDialog's bar; so the search over the settings is our own
  (src/flick-preferences-sidebar.c).
- **Ghostty themes**: flickterm reads Ghostty's theme file format. The 907
  of Ghostty's own collection are bundled (compiled in, one file); user
  themes in ~/.config/flickterm/themes or ~/.config/ghostty/themes come
  first. A light and a dark theme; the style follows the system unless set.
  Selection colours wait for gtkghostty to take them.
- **Profiles**: named sets of settings (command, directory, font, light and
  dark themes) for new tabs; one can be the default. New Tab with Profile,
  --profile NAME; a split keeps its pane's profile (not its command);
  session restore keeps each pane's. Preferences > Profiles.
- **Login shells**: a switch per profile (as Ptyxis), on by default on macOS
  only (as Ghostty). By `-l`, not through macOS' login(1) as Ghostty does:
  the shell stays our own child, which the busy check relies on.
- **Rebindable shortcuts**, in preferences: Preferences > Shortcuts records a
  new combination per action (Backspace: none), a combination moves from
  the action that had it, reset per action or all; the "shortcuts" setting
  holds the changes over the table in src/flick-shortcuts.c, live in every
  window.

## Features

- Minimum versions: Debian 13's (GLib 2.84, GTK 4.18, libadwaita 1.7, Pango
  1.56), raised from Ubuntu 24.04's on 2026-12-21: older GTK cost
  workarounds (no CSS variables before 4.16, a different menu layout, Pango
  without font files) for releases nobody here uses. The deb and AppImage
  are built on Debian 13; Ubuntu 24.04 has the Flatpak and the AppImage, which
  brings its own GTK, Python and curl and runs with glibc 2.39
  (`GLIBC` in `packaging/appimage/build-appimage.sh`, which checks it).
- Search in scrollback.
- **Risky pastes** ask first, by Ghostty's rule (line breaks without bracketed
  paste, or an attempt to end the bracket); gtkghostty judges
  (`unsafe-paste`), so middle and right clicks are covered. On by default.
- **Command palette** (Ctrl+Shift+P, as Ghostty's): the actions of the
  shortcut table that apply now, the open terminals, profiles and styles.
  Not Ghostty's save-to-file entries, nor entries of the user's own.
- **Files dropped on a terminal** type their paths, quoted for a shell where
  needed; other text is pasted as it is. Both ask first where a paste would.
- Images: the Kitty graphics protocol, drawn by gtkghostty from
  libghostty-vt's image list (PNG decoded by GTK). Inline, temporary file and
  shared memory transfers; not files by name (a program over SSH must not get
  local files shown). No sixel, as in Ghostty.
- Dropdown (Quake) mode on a global hotkey: `flickterm --dropdown` toggles it
  everywhere (bind it in the desktop's settings); the opt-in hotkey
  (dropdown-hotkey, F12) uses the GlobalShortcuts portal on Wayland (after
  registering the app ID; a copy that was not installed adds its desktop
  file), an X key grab on X11, RegisterHotKey on Windows and
  RegisterEventHotKey on macOS. Placed along the top on X11, Windows, macOS
  and Wayland compositors with layer-shell (gtk4-layer-shell, in every
  build). GNOME on Wayland lets no app place a window: there it is a
  see-through maximized overlay (not full screen: GNOME draws nothing
  under a full-screen window, so it would be black) or, as a setting, an
  XWayland window below the top bar.
- The dropdown slides down and up in 200 ms (src/flick-slide.c), without a
  setting: it follows the desktop's "no animations". The terminals keep their
  size, and the hotkey turns it around midway. KWin does it itself on Wayland;
  elsewhere with layer-shell, the panel's margin; in the GNOME overlay and on
  macOS (GTK keeps windows from leaving the top of the screen there) the
  content moves inside a see-through window; on X11 and Windows the window's
  shape uncovers it.
- The dropdown keeps its header bar, without what has no use there: no
  minimize and maximize buttons and no full screen (F11 goes to the program).
- Desktop notification when a long command finishes in an unseen tab (shell
  integration). Shell integration for bash, zsh and fish (scripts in
  data/shell-integration, injected as Ghostty does: bash --posix with ENV,
  zsh's ZDOTDIR, fish's XDG_DATA_DIRS; the user's startup files still
  run); on by default, a setting turns it off. Not yet for PowerShell or
  cmd on Windows.
- What a program reports of its progress (OSC 9;4) is a bar along the top
  of its terminal, as in Ghostty, and the tab's "loading" mark while it is
  no failure. A report is the program's word and can outlive it: it is
  dropped when the command ends (shell integration) and after 15 seconds
  without news, as Ghostty does. Programs choose the pointer (OSC 22);
  over a link it is still the hand. Both come from gtkghostty
  (`progress-state`, `progress`, `pointer-shape`).
- Going to a folder (Path Bar, Folders, `terminal_change_directory`) puts no
  command on the screen or in the history where the shell has the
  integration: Flickterm writes the folder to a file of that terminal's (in
  the runtime directory; the cache in the Flatpak, which the host sees) and
  sends a key no keyboard has (`CSI 63742 u`), which the script has bound
  to going there and drawing the prompt again. The script makes the file once
  the key is bound, and empties it when read. bash works its prompt out for a
  new line only: the key enters an empty one and puts back what was typed.
  A shell that has not emptied the file after half a second gets the command
  typed, as all other shells do, then and from then on.
- **Plugins** through libpeas, in **C and Python**. Plugins can add GTK widgets
  (a file manager, a text editor, ...) as **header buttons, command bars, side panels, bottom panels or
  tabs**. Done as a small library, `libflickterm-plugin-1` (introspected as
  `Flickterm` 1), whose `WindowAddin` is loaded per window; the engine starts
  only when a plugin is switched on. Python and PyGObject are the system's on
  Linux, the runtime's in the Flatpak, and bundled on Windows and macOS.
  **No sandbox, no permission prompts**: plugins are trusted, and the catalog's
  are reviewed. What an addin adds is taken back when it is unloaded; its code,
  timers and threads are its own business. The interface only grows
  (`X-Flickterm-Api`). **An error in a Python plugin** is said in a banner
  above the terminals, once for a plugin, with a button that turns it off: a
  small module of Flickterm's own, loaded with the plugins' `Flickterm`
  module, hears of exceptions that nothing catches and finds the plugin by
  the folder of the failing code. A crash in a C plugin still ends Flickterm.
  **After a crash or a freeze while plugins load**, or in the 5 seconds after,
  the next start leaves them all off, with a banner that turns them on again:
  else a bad plugin would keep the user from Preferences, where it is turned
  off. All, as the one at fault cannot always be told. The setting stays as it
  is until the user changes it.
- **Program controls** (plugin API 4) follow the foreground job in the
  active pane. The header menu and a scrollable bottom bar share actions
  with the palette. Users can hide either or both. Only the header menu shows
  by default: the bar uses terminal rows, so every split would change its
  height as the focus moves between programs. The bundled Vim integration is opt-in on native Linux,
  and turning it on is all the setup: its companion is installed, updated and
  removed with the plugin, never over a file that is not Flickterm's. Its
  options must have Vim's own names (Write, Quit, Yank, Put), not those of
  other editors.
- **New versions** (src/flick-update.c): a bar in one window, once for each
  version, on by default with a switch in Preferences. A bar and not a desktop
  notification, which GTK apps have none of on Windows. The question is one
  request a day to GitHub's `releases/latest`, which sends on to the release's
  address; off, there is none but by Help > Check for Updates. It never downloads or installs: packages come
  from too many places for that.
- **Path Bar** is a plugin of its own (plugin API 5: `add_bar`), on by
  default; Folders, which has its own header button, is not. It does all that
  Folders does and does not need it: a copy of its menu (`folders_menu.py`,
  `pathbar_menu.py`; a test keeps them the same), as plugins cannot
  share any, over the same file. It types nothing into a running program: a
  folder opens in a new tab then, as in Folders. Favorites are in the user's
  order, a new one last.
- **File Browser** is a plugin, on by default, everywhere: mfatfm in a
  tab, beside the terminal or under it, with one pane unless the user turns on
  two. mfatfm and mfatsftp are copied in from their commits
  (`scripts/update-mfatfm.py`), as no distribution has them. They are loaded
  at the first use, not at the start.
- In a terminal that runs ssh, **File Browser** opens the server by default,
  over a second ssh started from the first one's command line (`/proc`), less
  what is for a session: forwardings, a command, a terminal. It never looks at
  what is typed: a password is asked for again. An option it does not know
  brings up the connection dialog, not a guess.
- There is no plain **Files** panel any more: File Browser took its place on
  2026-12-26.
- **File Browser in the Flatpak** goes through portals, with no `--filesystem`:
  the folder chooser gives a folder, kept in `shared-folders.json` with its
  real path, which is what the pane shows. A folder that was not given offers
  to be chosen. It does not follow ssh: the host's processes, keys and
  settings are not the sandbox's.
- **File Browser on Windows** follows ssh as on Linux: the command line and the
  folder are read from the process. Passwords are asked for through
  `flickterm-askpass.exe`, a real program: OpenSSH there runs a script through
  cmd.exe, where a server's prompt could run commands. It reaches Flickterm
  over the loopback address with a token, as Python has no Unix sockets there.
  What runs in a terminal is looked for from the first use on, not from the
  start: it takes going through all processes.
- A Windows terminal's folder, when its shell does not report it, is read from
  the shell's process: right for cmd.exe, the starting folder for PowerShell.
- **Plugins' widgets in splits** (plugin API 7: `add_split`, `set_busy`): the
  terminal stays the active one while the keyboard is in such a widget. When
  its last terminal ends the widget becomes a tab, so that `exit` does not
  stop a copy. The session does not restore it.
- **Plugin catalog**: `catalog/` in this repository (docs/PLUGIN-CATALOG.md),
  Python only so that what is reviewed is what runs; an index with SHA-256
  sums, read over HTTPS only when the user presses Browse Plugins. Through
  `curl`: GIO has HTTPS only where gvfs is installed, and libsoup would be
  loaded at every start.
- **Diagnostic info** (`src/flick-diagnostics*.c`): a record of starts, ends,
  crashes (with a backtrace), warnings and freezes, written as they happen, as
  an app that has to be killed can tell nothing afterwards. A thread watches
  that the main loop runs and that drawing gets its turn. The user sees all of
  it and shares it by hand; nothing is ever sent. Commands, titles, folders and
  profiles stay out. The system's own crash reports still come.

## v0.1 scope

**Everything above**, on all three platforms, in v0.1.

## Open questions to settle while building

- Start at login on Windows and macOS (single instance is solved: D-Bus on
  Windows, the socket on macOS).
- Global hotkey for the dropdown on Wayland (GlobalShortcuts portal), Windows,
  macOS.
- Flatpak: the shell runs on the host through Flatpak's HostCommand, called
  directly (no flatpak-spawn process), with the PTY opened in the sandbox
  (`gtk_ghostty_pty_open()`, `src/flick-host.c`); the login item comes from
  the Background portal. The busy check and new tabs' directory ask the host
  (its processes are not visible from the sandbox): a short script run
  through HostCommand reads /proc there, only when closing or opening a
  terminal, giving up after a second (as Kwi does).
- Which Ghostty themes to bundle, and their licences.
- gtkghostty additions needed: foreground process of the PTY (close
  confirmation), shell-integration marks (notifications), and whatever else
  turns up.
