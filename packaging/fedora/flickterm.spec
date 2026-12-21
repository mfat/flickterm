# SPDX-License-Identifier: GPL-3.0-or-later
# Built by the Packages workflow from `git archive` of the checkout:
#   rpmbuild -ba packaging/fedora/flickterm.spec --define "_sourcedir $PWD/dist"
# libghostty-vt is the pinned archive in packaging/libghostty-vt (no network
# needed), installed privately in <libdir>/flickterm.

Name:           flickterm
Version:        0.1.2
Release:        1%{?dist}
Summary:        Fast, modern terminal

License:        GPL-3.0-or-later AND LGPL-2.1-or-later AND MIT AND OFL-1.1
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
BuildRequires:  pkgconfig(libpeas-2)
BuildRequires:  pkgconfig(gtk4-layer-shell-0)
BuildRequires:  pkgconfig(gobject-introspection-1.0)
BuildRequires:  desktop-file-utils
BuildRequires:  libappstream-glib
BuildRequires:  appstream
BuildRequires:  python3
BuildRequires:  /usr/bin/sha256sum

Recommends:     python3-gobject

# The private libraries are flickterm's own: neither provided nor required.
%global __provides_exclude_from ^%{_libdir}/%{name}/.*$
%global __requires_exclude ^lib(ghostty-vt|flickterm-plugin-1)\\.so.*$
# The prebuilt libghostty-vt (Zig) carries no build ID.
%global _missing_build_ids_terminate_build 0

%description
flickterm is a fast, modern terminal. New windows open instantly, so a shell
is always a keystroke away.

- Tabs and split views, all driven from the keyboard
- A dropdown terminal that slides in with a single key
- A notification when a long command finishes in the background
- Profiles with their own command, folder, font and colors
- Hundreds of color themes for light and dark styles
- Pictures right in the terminal, for tools that show them
- Plugins that add panels, such as a list of files

%prep
%autosetup

%build
sh scripts/fetch-libghostty-vt.sh %{_builddir}/ghostty-vt
export PKG_CONFIG_PATH=%{_builddir}/ghostty-vt/lib/pkgconfig
%meson -Dplugins=enabled
%meson_build

%install
%meson_install
rm -f %{buildroot}%{_libdir}/%{name}/libflickterm-plugin-1.so

%check
%meson_test --no-suite gui

%files
%license COPYING
%doc README.md docs/PLUGINS.md
%{_bindir}/%{name}
%{_libdir}/%{name}/
%{_datadir}/applications/io.github.mfat.flickterm.desktop
%{_datadir}/dbus-1/services/io.github.mfat.flickterm.service
%{_datadir}/glib-2.0/schemas/io.github.mfat.flickterm.gschema.xml
%{_datadir}/icons/hicolor/scalable/apps/io.github.mfat.flickterm.svg
%{_datadir}/icons/hicolor/symbolic/apps/io.github.mfat.flickterm-symbolic.svg
%{_datadir}/licenses/%{name}/
%{_datadir}/metainfo/io.github.mfat.flickterm.metainfo.xml

%changelog
* Mon Dec 21 2026 Mehdi <mah.fat@gmail.com> - 0.1.2-1
- Scrolling, bell and Backspace/Delete settings; clearer Preferences text;
  image fixes (temporary files, macOS)

* Mon Dec 21 2026 Mehdi <mah.fat@gmail.com> - 0.1.1-1
- Context menu and links, images (Kitty graphics), padding, window size options,
  style switcher, theme previews, dropdown fixes; GTK 4.18 and libadwaita 1.7 or newer

* Mon Dec 21 2026 Mehdi <mah.fat@gmail.com> - 0.1.0-1
- First release
