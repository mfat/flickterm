# Flickterm

[![Builds Powered by GetMac](https://getmac.io/badge.svg)](https://getmac.io)

Cross-platform terminal app powered by libghostty and GTK4, for Linux,
Windows and macOS.

![Three terminals and the file browser in one tab](docs/screenshots/workspace.webp)

- Tabs and splits
- Command palette
- Dropdown terminal on a hotkey
- Profiles, each with its own command, folder, font and colors
- Ghostty themes, with about 900 included
- Notifications when a long command finishes (bash, zsh, fish)
- Search, clickable links, and images in the terminal
- Plugins in Python or C

## Screenshots

| | |
|---|---|
| ![Favorite and recent folders, opened from the path bar](docs/screenshots/folders.webp) Favorite and recent folders | ![Saved commands in the Snippets list](docs/screenshots/snippets.webp) Snippets |
| ![One command for three terminals](docs/screenshots/broadcast.webp) One command, several terminals | ![The theme chooser with previews](docs/screenshots/theme.webp) Themes |

## Download

These links always give the latest version. All versions are available on the
[releases page](https://github.com/mfat/flickterm/releases).

| System | Download |
|---|---|
| Debian 13, Ubuntu 25.04 or newer | [amd64 .deb](https://github.com/mfat/flickterm/releases/latest/download/flickterm-amd64.deb), [arm64 .deb](https://github.com/mfat/flickterm/releases/latest/download/flickterm-arm64.deb) |
| Fedora 43 or newer | [x86_64 .rpm](https://github.com/mfat/flickterm/releases/latest/download/flickterm-x86_64.rpm), [aarch64 .rpm](https://github.com/mfat/flickterm/releases/latest/download/flickterm-aarch64.rpm) |
| Arch Linux | [AUR](https://aur.archlinux.org/packages/flickterm), [x86_64 .pkg.tar.zst](https://github.com/mfat/flickterm/releases/latest/download/flickterm-x86_64.pkg.tar.zst) |
| Any Linux with Flatpak | [x86_64 .flatpak](https://github.com/mfat/flickterm/releases/latest/download/flickterm-x86_64.flatpak), [aarch64 .flatpak](https://github.com/mfat/flickterm/releases/latest/download/flickterm-aarch64.flatpak) |
| Ubuntu 24.04 and other Linux with glibc 2.39 or newer | [x86_64 AppImage](https://github.com/mfat/flickterm/releases/latest/download/flickterm-x86_64.AppImage), [aarch64 AppImage](https://github.com/mfat/flickterm/releases/latest/download/flickterm-aarch64.AppImage) |
| Windows 10 or newer | [x86_64 installer](https://github.com/mfat/flickterm/releases/latest/download/flickterm-windows-x86_64-setup.exe), [x86_64 portable .zip](https://github.com/mfat/flickterm/releases/latest/download/flickterm-windows-x86_64-portable.zip) |
| macOS 15 or newer, Apple Silicon | [.dmg](https://github.com/mfat/flickterm/releases/latest/download/flickterm-macos-arm64.dmg) |

On Arch Linux, install it from the AUR with an AUR helper such as yay:

```sh
yay -S flickterm
```

The Windows and macOS builds are not signed by a registered developer, so the
system may block the first start. On Windows, choose More info > Run anyway.
On macOS, choose Open Anyway in System Settings > Privacy & Security.

## Shortcuts

| Action | Keys |
|---|---|
| Command palette | Ctrl+Shift+P |
| New tab, new window | Ctrl+Shift+T, Ctrl+Shift+N |
| Split right, split down | Ctrl+Shift+O, Ctrl+Shift+E |
| Split left, split up | none: set them in Preferences > Shortcuts |
| Move between splits | Ctrl+Alt+Arrow |
| Close terminal | Ctrl+Shift+W |
| Copy, paste | Ctrl+Shift+C, Ctrl+Shift+V |
| Find | Ctrl+Shift+F |
| Preferences | Ctrl+, |

On a Mac they use Command, as other apps there do: Cmd+C and Cmd+V, Cmd+T,
Cmd+D and Shift+Cmd+D to split, Cmd+W, Shift+Cmd+P for the command palette.
All are in Preferences > Shortcuts.

All of them are listed, and can be changed, in Preferences > Shortcuts.

## Documentation

- [User guide](docs/GUIDE.md): command line, themes, dropdown terminal and more
- [Writing plugins](docs/PLUGINS.md)
- [Building and development](docs/DEVELOPMENT.md)

## License

[GPL-3.0-or-later](COPYING)
