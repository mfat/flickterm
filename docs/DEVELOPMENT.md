# Building and development

## Build

Needs GTK 4.18, libadwaita 1.7, GLib 2.84, Pango 1.56 and Meson 1.1, or newer
(the versions in Debian 13). libpeas 2 is needed for plugins;
`-Dplugins=disabled` builds without them.

libghostty-vt is not packaged by distributions yet. This script fetches a
prebuilt copy for Linux, pinned by SHA-256:

```sh
scripts/fetch-libghostty-vt.sh                 # into _deps/libghostty-vt
PKG_CONFIG_PATH=$PWD/_deps/libghostty-vt/lib/pkgconfig meson setup build
ninja -C build
meson install -C build                         # with a private copy in <libdir>/flickterm
```

To run it without installing:

```sh
meson devenv -C build ./src/flickterm --gapplication-app-id=io.github.mfat.flickterm.Test
```

It uses the plugins of the source tree, not installed ones.

The separate application ID matters if Flickterm is already running: without
it, the running one opens the window.

On Windows (MSYS2 UCRT64) and macOS (Homebrew), libghostty-vt is built with
gtkghostty's Zig script; `.github/workflows/ci.yml` has the steps.

Flatpak, whose terminals run the shell on the host:

```sh
flatpak-builder --force-clean build-flatpak io.github.mfat.flickterm.yaml
```

## Test

See [Testing Flickterm](TESTING.md) for choosing a test, driving real input,
checking asynchronous results and registering new cases in CI.

```sh
tests/run-headless.sh                          # everything, on a hidden display (Xvfb)
meson test -C build --no-suite gui             # only the tests without windows
```

Tests skip when a tool they need is missing: xdotool, xclip, xprop,
ImageMagick, zsh and fish, among others. CI refuses to skip any on Linux
(`tests/ci_complete.py`), and runs them a second time with
`-Db_sanitize=address,undefined`.

`FLICKTERM_STARTUP_TIME=1` prints the time to the first frame, and
`G_MESSAGES_DEBUG=flickterm` prints debug messages.

## Packages

The Packages workflow builds these on each push to `main`, and installs and
starts each one. For a `v*` tag it also runs the tests, and publishes the
packages as a GitHub release if they pass.

| Package | Source |
|---|---|
| `.deb` | `debian/` |
| `.rpm` | `packaging/fedora/flickterm.spec` |
| Arch package, and files for the AUR | `packaging/arch/PKGBUILD` |
| AppImage | `packaging/appimage/` |
| Windows installer and portable `.exe` | `packaging/windows/` |
| macOS `.dmg` | `packaging/macos/` |

The CI workflow builds the Flatpak bundles, which a release includes. After a
release, the PKGBUILD goes to the AUR with the checksum of the release's source;
this needs the repository secret `AUR_SSH_PRIVATE_KEY`. The macOS app is signed ad hoc, not
notarized.

Release files have no version in their names, so the README's download links
always give the newest (`packaging/ci/release-names.sh`; a test compares the
two). The `.dmg` can come later than the rest, when no macOS runner is free;
until then its link does not work.

## Source

| Path | Contents |
|---|---|
| `src/` | The app: `FlickApplication`, `FlickWindow` (tabs), `FlickTab` (splits), `FlickPane` (one terminal) |
| `plugin-api/` | `libflickterm-plugin-1`, the plugin API (`Flickterm` 1 in GObject introspection) |
| `plugins/` | Bundled plugins: Folders, Path Bar, Snippets, Broadcast, File Browser and Vim Controls |
| `examples/plugins/` | Example plugins |
| `catalog/` | Plugins users can install from Preferences ([how](PLUGIN-CATALOG.md)) |
| `data/` | Desktop file, settings schema, icons, fonts, themes, shell integration scripts |
| `vendor/gtkghostty/` | [gtkghostty](https://github.com/mfat/gtkghostty), the terminal widget, linked statically; `VENDORED` names the commit |
| `scripts/` | Fetching libghostty-vt, updating themes and fonts |

Default shortcuts are in `src/flick-shortcuts-table.c`. Design decisions and the
reasons for them are in [DECISIONS.md](DECISIONS.md).
