# Flickterm

Your terminal, in an instant.

A GTK 4 / libadwaita terminal in C on [gtkghostty](https://github.com/mfat/gtkghostty)
(Ghostty's libghostty-vt). The first launch starts the app; every launch after
that is handed to the running instance over D-Bus, so new windows open at once.

## Install

Download from the [latest release](https://github.com/mfat/flickterm/releases/latest):

| Platform | Package |
|---|---|
| Debian 13, Ubuntu 25.04 or newer | `.deb` (amd64, arm64) |
| Fedora 43 | `.rpm` (x86_64, aarch64) |
| Arch | `.pkg.tar.zst` (x86_64) |
| Other Linux (glibc 2.41+) | AppImage (x86_64, aarch64) |
| Windows | setup `.exe` (per user, no administrator rights) |
| macOS, Apple Silicon | `.dmg` |

### Packaging

Each push to `main` builds these packages (the Packages workflow's
artifacts), and a `v*` tag attaches them to its GitHub release:

| Platform | Package | Built from |
|---|---|---|
| Debian 13, Ubuntu 25.04+ | `.deb` (amd64, arm64) | `debian/` |
| Fedora | `.rpm` (x86_64, aarch64) | `packaging/fedora/flickterm.spec` |
| Arch | `.pkg.tar.zst`, and PKGBUILD + .SRCINFO for the AUR | `packaging/arch/PKGBUILD` |
| Any Linux (glibc 2.41+) | AppImage (x86_64, aarch64) | `packaging/appimage/build-appimage.sh` |
| Any Linux, Ubuntu 24.04 included | Flatpak | `io.github.mfat.flickterm.yaml` |
| Windows 10+ | installer, per user, no administrator rights | `packaging/windows/` |
| macOS (Apple Silicon) | `.dmg` | `packaging/macos/build-app.sh` |

Each package is installed and started in CI before it is kept. The macOS app
is signed ad hoc, not notarised: the first time, open it with right-click >
Open. Python plugins need the system's Python and PyGObject, so they work in
the Linux packages; the Windows and macOS builds take C plugins.

## Build

libghostty-vt 1.0 is not packaged by distributions yet, so Flickterm uses the
prebuilt one from gtkghostty's releases, pinned by SHA-256:

```sh
scripts/fetch-libghostty-vt.sh                 # into _deps/libghostty-vt
PKG_CONFIG_PATH=$PWD/_deps/libghostty-vt/lib/pkgconfig meson setup build
ninja -C build
meson install -C build                         # ships a private copy in <libdir>/flickterm
```

Needs GTK ≥ 4.18, libadwaita ≥ 1.7, GLib ≥ 2.84, Pango ≥ 1.56, Meson ≥ 1.1 (Debian 13's;
older systems, such as Ubuntu 24.04, can use the Flatpak).

Flatpak (terminals run your shell on the host):

```sh
flatpak-builder --force-clean build-flatpak io.github.mfat.flickterm.yaml
```

`tests/run-headless.sh` runs the test suite on a hidden display (Xvfb), so its
windows never appear on your desktop. `meson test -C build` works too, on
your own display; skip the window tests with `--no-suite gui`.

CI builds and tests on Linux (x86_64, aarch64), macOS and Windows (MSYS2
UCRT64). On macOS and Windows, libghostty-vt is built with gtkghostty's
pinned Zig script (`packaging/windows/build-libghostty-vt.py` in gtkghostty,
at the commit in `vendor/gtkghostty/VENDORED`).

## Use

Running from the build tree: `meson devenv -C build ./src/flickterm`.

```sh
flickterm                       # your shell
flickterm -w ~/src              # in a directory
flickterm -e htop               # a command (also: flickterm -- htop); waits, returns its status
flickterm --new-process         # its own process, not the running instance
flickterm --background          # run without a window: later windows open at once
flickterm --profile Work        # a terminal with the profile "Work"
flickterm --dropdown            # show or hide the dropdown terminal (bind it to a key)
FLICKTERM_STARTUP_TIME=1 flickterm   # print time to first frame
gsettings set io.github.mfat.flickterm separate-processes true   # every window its own process
gsettings set io.github.mfat.flickterm run-in-background true    # stay running, start at login
```

## Shortcuts

| | |
|---|---|
| New tab / window | Ctrl+Shift+T / Ctrl+Shift+N |
| Next / previous tab, tab 1–8, last tab | Ctrl+PgDn / Ctrl+PgUp, Alt+1…8, Alt+9 |
| Move tab | Ctrl+Shift+PgDn / Ctrl+Shift+PgUp |
| Split right / down | Ctrl+Shift+O / Ctrl+Shift+E |
| Focus terminal on that side | Ctrl+Alt+Arrow |
| Move divider | Ctrl+Alt+Shift+Arrow |
| Maximize terminal / equalize splits | Ctrl+Shift+Enter / Ctrl+Alt+Shift+= |
| Move terminal to a new tab / window | Ctrl+Alt+Shift+T / Ctrl+Alt+Shift+N |
| Close terminal (asks if a program runs) | Ctrl+Shift+W |
| Copy / paste | Ctrl+Shift+C / Ctrl+Shift+V |
| Find (then Enter: older, Shift+Enter: newer, Esc: close) | Ctrl+Shift+F |
| Previous / next shell prompt | Ctrl+Shift+Up / Ctrl+Shift+Down |
| Command palette: search every command, terminal and profile | Ctrl+Shift+P |
| Preferences | Ctrl+, |
| Fullscreen (bars come back at the top edge) | F11 |
| Zoom in / out / reset | Ctrl++ / Ctrl+- / Ctrl+0 |

All defaults live in `src/flick-shortcuts.c`; change any of them in
Preferences > Shortcuts. In a split, each terminal has a
header with its title, a maximize button (its menu moves the terminal to a new
tab or window) and a close button; a tab's context menu moves, detaches and
closes tabs.

Text selected with the mouse can be pasted with a middle click (Linux). Two
settings in Preferences > Behavior, both off by default, copy it to the
clipboard as well and paste with a right click (Shift+right click then opens
the menu). In a program that takes the mouse, such as htop, hold Shift to
select: the screen holds still until you let go. A selection goes away when
the program changes its text.

Pasting text that could run commands by itself asks first, as in Ghostty: text
with line breaks, unless the program marks pastes and so does not run them
(bash and zsh at their prompts, most editors). Preferences > Behavior turns
the question off.

## Shell integration

bash, zsh and fish started by Flickterm mark their prompts and report each
command, its exit status and the working directory (OSC 133, OSC 7), through
scripts in `data/shell-integration/` that still read your own startup files.
That gives notifications when a long command (10 s or more) finishes in a
terminal you are not looking at (clicking one brings you back to it), a mark
on that tab, jumping between prompts, and new tabs in the shell's directory.
Turn it off in Preferences > Behavior. Programs' own notification requests
(OSC 9, OSC 777) show too, labelled with their terminal. The bash that comes
with macOS (`/bin/bash`) starts without it.

On macOS your shell starts as a login shell, as in other terminals there; on
Linux it doesn't, unless a profile turns on Use Login Shell
(Preferences > Profiles). Commands (`-e`, or a profile's own) run as given.

## Themes

Flickterm reads Ghostty themes. 907 come with it (iTerm2-Color-Schemes, MIT,
`data/themes/`, refreshed by `scripts/update-themes.py`); your own go in
`~/.config/flickterm/themes` (or Ghostty's `~/.config/ghostty/themes`) and win
over a bundled one of the same name. Preferences picks one theme for the light
style and one for the dark, and the style follows the system unless you pick
one.

## Images

Programs can show images with the Kitty graphics protocol, as in Ghostty and
Kitty: `kitten icat`, `chafa -f kitty`, `timg`, and file managers and editors
with image previews (yazi, ranger). Images may come inline, through a
temporary file or shared memory; a program cannot make Flickterm read any
other file. Sixel is not supported (Ghostty does not support it either).

## Dropdown terminal

`flickterm --dropdown` shows or hides a terminal along the top of the screen;
bind it to a key in your desktop's settings, or turn on Preferences > Behavior
> Global Hotkey (F12 by default; on Wayland the desktop asks you to confirm
it). It sits at the top on X11, Windows, macOS and Wayland desktops with
layer-shell (KDE, Sway, Hyprland). GNOME on Wayland lets no app place its
windows, so there it is a see-through maximized window whose lower part lets
clicks through, or, if you pick it in Preferences, an XWayland window below
the top bar.

## Plugins

Plugins in Python or C (libpeas 2) add side panels, bottom panels and tabs;
switch them on in Preferences > Plugins. Flickterm comes with one, Files: the
active terminal's directory in a side panel. To write one, see
[docs/PLUGINS.md](docs/PLUGINS.md). Building without libpeas
(`-Dplugins=disabled`) leaves plugins out.

## Layout

- `src/` — the app: single-instance `FlickApplication`; `FlickWindow` (tabs),
  `FlickTab` (a tree of splits), `FlickPane` (one terminal); `flick-process.c`
  (is a program running, per platform)
- `plugin-api/` — `libflickterm-plugin-1`, the plugin API (GObject introspection: `Flickterm` 1); `plugins/` — plugins that ship with Flickterm
- `vendor/gtkghostty/` — vendored gtkghostty (see `VENDORED`), compiled statically into the binary
- `scripts/fetch-libghostty-vt.sh` — the pinned prebuilt libghostty-vt
- `data/` — desktop file, D-Bus service, metainfo, icons
