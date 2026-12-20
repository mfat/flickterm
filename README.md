# flickterm

Your terminal, in an instant.

A GTK 4 / libadwaita terminal in C on [gtkghostty](https://github.com/mfat/gtkghostty)
(Ghostty's libghostty-vt). The first launch starts the app; every launch after
that is handed to the running instance over D-Bus, so new windows open at once.

## Build

libghostty-vt 1.0 is not packaged by distributions yet, so flickterm uses the
prebuilt one from gtkghostty's releases, pinned by SHA-256:

```sh
scripts/fetch-libghostty-vt.sh                 # into _deps/libghostty-vt
PKG_CONFIG_PATH=$PWD/_deps/libghostty-vt/lib/pkgconfig meson setup build
ninja -C build
meson install -C build                         # ships a private copy in <libdir>/flickterm
```

Needs GTK ≥ 4.14, libadwaita ≥ 1.5, Meson ≥ 1.1.

`meson test -C build` validates the data files and runs a smoke test that
opens real windows (needs a display; skip it with `--no-suite gui`).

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
FLICKTERM_STARTUP_TIME=1 flickterm   # print time to first frame
gsettings set io.github.mfat.flickterm separate-processes true   # every window its own process
```

## Layout

- `src/` — the app: single-instance `FlickApplication`, `FlickWindow`
- `vendor/gtkghostty/` — vendored gtkghostty release (see `VENDORED`), compiled statically into the binary
- `scripts/fetch-libghostty-vt.sh` — the pinned prebuilt libghostty-vt
- `data/` — desktop file, D-Bus service, metainfo, icon (placeholder)
