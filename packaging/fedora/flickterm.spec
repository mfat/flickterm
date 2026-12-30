# SPDX-License-Identifier: GPL-3.0-or-later
# Built by the Packages workflow from `git archive` of the checkout:
#   rpmbuild -ba packaging/fedora/flickterm.spec --define "_sourcedir $PWD/dist"
# libghostty-vt is the pinned archive in packaging/libghostty-vt (no network
# needed), installed privately in <libdir>/flickterm.

Name:           flickterm
Version:        0.1.21
Release:        1%{?dist}
Summary:        Cross-platform terminal app powered by libghostty and GTK4

License:        GPL-3.0-or-later AND LGPL-2.1-or-later AND MIT AND OFL-1.1 AND CC0-1.0
URL:            https://github.com/mfat/flickterm
Source0:        %{name}-%{version}.tar.gz

ExclusiveArch:  x86_64 aarch64

BuildRequires:  gcc
BuildRequires:  meson >= 1.1
BuildRequires:  pkgconfig(glib-2.0) >= 2.84
BuildRequires:  pkgconfig(gtk4) >= 4.18
BuildRequires:  pkgconfig(libadwaita-1) >= 1.7
BuildRequires:  pkgconfig(pango) >= 1.56
BuildRequires:  pkgconfig(x11)
BuildRequires:  pkgconfig(xext)
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(wayland-scanner)
BuildRequires:  pkgconfig(libpeas-2)
BuildRequires:  pkgconfig(gtk4-layer-shell-0)
BuildRequires:  pkgconfig(gobject-introspection-1.0)
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib
BuildRequires:  appstream
BuildRequires:  python3
BuildRequires:  /usr/bin/sha256sum

# Plugins in Python (it brings PyGObject).
Recommends:     libpeas-loader-python
# Its description of cairo, without which Python cannot use GTK.
Recommends:     gobject-introspection%{?_isa}
Recommends:     curl
# GTK draws with it, and stops without it.
Requires:       libglvnd-gles%{?_isa}

# The private libraries are flickterm's own: neither provided nor required.
%global __provides_exclude_from ^%{_libdir}/%{name}/.*$
%global __requires_exclude ^lib(ghostty-vt|flickterm-plugin-1)\\.so.*$
# The prebuilt libghostty-vt (Zig) carries no build ID.
%global _missing_build_ids_terminate_build 0

%description
Flickterm is a cross-platform terminal app powered by libghostty and GTK4.

- Tabs and split views, all driven from the keyboard
- A dropdown terminal that slides in with a single key
- A notification when a long command finishes in the background
- Profiles with their own command, folder, font and colors
- Hundreds of color themes for light and dark styles
- Extensible with plugins

%prep
%autosetup

%build
sh scripts/fetch-libghostty-vt.sh %{_builddir}/ghostty-vt
export PKG_CONFIG_PATH=%{_builddir}/ghostty-vt/lib/pkgconfig
%meson -Dplugins=enabled
%meson_build

%install
%meson_install

%check
%meson_test --no-suite gui

%files
%license COPYING
%doc README.md docs/PLUGINS.md
%{_bindir}/%{name}
%{_libdir}/%{name}/
# What plugins in C are built with.
%{_includedir}/%{name}/
%{_libdir}/pkgconfig/flickterm-plugin-1.pc
%{_datadir}/gir-1.0/Flickterm-1.gir
%{_datadir}/applications/io.github.mfat.flickterm.desktop
%{_datadir}/dbus-1/services/io.github.mfat.flickterm.service
%{_datadir}/glib-2.0/schemas/io.github.mfat.flickterm.gschema.xml
%{_datadir}/icons/hicolor/scalable/apps/io.github.mfat.flickterm.svg
%{_datadir}/icons/hicolor/symbolic/apps/io.github.mfat.flickterm-symbolic.svg
%{_datadir}/licenses/%{name}/
%{_datadir}/metainfo/io.github.mfat.flickterm.metainfo.xml

%changelog
* Thu Dec 31 2026 Mehdi <mah.fat@gmail.com> - 0.1.21-1
- Flickterm says when there is a newer version; Preferences > Behavior turns
  that off
- Help > Check for Updates
- Snippets: Run opens a new tab while another program, such as an editor, runs
  in the current one
- Requires the graphics library that Flickterm cannot start without, and
  recommends what plugins in Python need

* Thu Dec 31 2026 Mehdi <mah.fat@gmail.com> - 0.1.20-1
- Shortcuts such as copy and paste work while a Persian, Russian or other
  non-Latin keyboard layout is on
- Shortcuts recorded with such a layout on work with every layout
- Plugins: a command sent to a busy terminal no longer arrives without its
  Enter

* Tue Dec 29 2026 Mehdi <mah.fat@gmail.com> - 0.1.19-1
- macOS: opened from Finder or the Dock, terminals start in your home
  folder
- macOS: the font that comes with Flickterm, JetBrains Mono, is used
- Windows: terminals start in your home folder also when Flickterm is opened
  with a double click
- Windows: the portable version is a .zip: Windows took the single file for
  a virus

* Tue Dec 29 2026 Mehdi <mah.fat@gmail.com> - 0.1.17-1
- The plugins that come with Flickterm work on every Mac
- Text on the screen follows a change of colours
- Held keys are released when another window gets the focus

* Mon Dec 28 2026 Mehdi <mah.fat@gmail.com> - 0.1.16-1
- A link that goes on over several lines opens whole, from any of them
- Shift+click extends the selection; a double click on a link selects all
  of it
- The question about a paste shows characters that hide or reorder others
- Programs get the size of their own window when Flickterm was started
  from another terminal, and hear of a dark or light theme
- A half-typed accent no longer waits while you use another window
- Ghostty's core 1.1.0, with its fixes for crashes and resizing
- The diagnostic info notes a freeze also on a busy computer

* Mon Dec 28 2026 Mehdi <mah.fat@gmail.com> - 0.1.14-1
- Links are safer: a file that can run is shown in its folder instead of
  opened, unknown kinds of links ask first, and a link behind other text
  shows where it leads
- Ctrl and a letter work on Persian, Russian, Greek and other keyboards
  without Latin letters
- Ctrl+click opens files and folders named in the output
- Ctrl+Alt and dragging selects a rectangle; Ctrl and three clicks select
  the output of a command
- A program can no longer flood you with notifications, nor style its title
  or notifications
- Programs are told of sideways scrolling, of modifier keys by themselves
  and of Num Lock; F13 to F18 work
- macOS: the app runs on macOS 15 too

* Mon Dec 28 2026 Mehdi <mah.fat@gmail.com> - 0.1.13-1
- The terminal's menu and the main menu close when you click elsewhere,
  also after one of their submenus was open

* Sun Dec 27 2026 Mehdi <mah.fat@gmail.com> - 0.1.12-1
- A plugin that crashes or freezes flickterm at the start no longer locks
  you out: the next start is without plugins, and says so
- A plugin that has an error is named in the window, with a button that
  turns it off
- Path Bar, Folders: a folder whose disk does not answer no longer freezes
  flickterm
- Broadcast: a terminal where a program was started meanwhile does not get
  the command
- Vim Controls: also work when Vim keeps its settings in the .config folder
- macOS: images and icons load again in all their formats
- AppImage for ARM: the tab bar and other parts of the window are there
  again

* Sat Dec 26 2026 Mehdi <mah.fat@gmail.com> - 0.1.11-1
- Help > Share Diagnostic Info: what helps to find a problem, to copy,
  save or report
- Programs' progress shows as a bar on the terminal and on its tab
- Programs can choose the mouse pointer
- Going to a folder from the Path Bar or Folders no longer shows a command
  in the terminal
- Path Bar: the star opens the list of favorite and recent folders

* Sat Dec 26 2026 Mehdi <mah.fat@gmail.com> - 0.1.10-1
- The window no longer freezes while a program prints without a pause
- Flickterm no longer hangs when a shell ends while something it started
  still prints

* Sat Dec 26 2026 Mehdi <mah.fat@gmail.com> - 0.1.9-1
- File Browser: also on Windows, macOS and in the Flatpak, there with the
  folders you share with it
- File Browser: all of it with the keyboard
- Splits can be moved: drag their title, or use the commands
- The parts of a split that do not have the keyboard dim, also plugins'
- macOS: shortcuts with Command, as in other apps
- Windows: new tabs and splits open in the folder of the command prompt

* Sat Dec 26 2026 Mehdi <mah.fat@gmail.com> - 0.1.8-1
- Splits to the left and up too, in a Split menu; also for File Browser
- Submenus open beside their menu
- bash 5.3: the cursor no longer ends up in the middle of the prompt after a
  split or a resize

* Sat Dec 26 2026 Mehdi <mah.fat@gmail.com> - 0.1.7-1
- Path Bar: the current folder below the tabs, with favorite and recent
  folders
- File Browser: the terminal's folder, or its ssh server's, in a tab or a
  split
- Snippets and Broadcast: saved commands, and one command to many terminals
- Theme button in the header. The tab bar shows with one tab, too
- Vim Controls and Folders, to turn on in Preferences
- Files dropped on a terminal type their paths
- The dropdown terminal slides, and has the keyboard on GNOME

* Tue Dec 22 2026 Mehdi <mah.fat@gmail.com> - 0.1.6-1
- Plugins can open and read terminals, add commands, shortcuts and menu
  items, and have their own settings; Preferences lists, installs and
  updates them
- Plugins in Python also on Windows, macOS and in the Flatpak, and on Fedora
  without installing anything else
- Scroll speed for the mouse wheel and for the touchpad
- gtkghostty 0.11.0: screen readers, quick large pastes, Ctrl+C fixes

* Tue Dec 22 2026 Mehdi <mah.fat@gmail.com> - 0.1.5-1
- bash: an empty line is no longer taken for a command
- New description

* Tue Dec 22 2026 Mehdi <mah.fat@gmail.com> - 0.1.4-1
- Command palette; Preferences in a resizable window with a sidebar
- Titles say where each terminal is; login shells; settings to copy selected
  text and paste with a right click; a question before risky pastes
- Fixes: bash history, selecting in programs that redraw, keyboard focus after
  menus

* Mon Dec 21 2026 Mehdi <mah.fat@gmail.com> - 0.1.3-1
- New app description; the name is shown as Flickterm

* Mon Dec 21 2026 Mehdi <mah.fat@gmail.com> - 0.1.2-1
- Scrolling, bell and Backspace/Delete settings; clearer Preferences text;
  image fixes (temporary files, macOS)

* Mon Dec 21 2026 Mehdi <mah.fat@gmail.com> - 0.1.1-1
- Context menu and links, images (Kitty graphics), padding, window size options,
  style switcher, theme previews, dropdown fixes; GTK 4.18 and libadwaita 1.7 or newer

* Mon Dec 21 2026 Mehdi <mah.fat@gmail.com> - 0.1.0-1
- First release
