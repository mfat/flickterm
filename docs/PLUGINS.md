# Writing plugins

flickterm loads plugins with [libpeas 2](https://gitlab.gnome.org/GNOME/libpeas),
in **Python** or **C**. A plugin can add GTK widgets to every window as a
**left or right side panel**, a **bottom panel** or a **tab**, and can read the
active terminal's directory and type into it.

Plugins live in `~/.local/share/flickterm/plugins/<name>/`; flickterm's own
are in `<libdir>/flickterm/plugins`. Switch them on in Preferences > Plugins.
Nothing plugin-related loads until one is on.

## The API (`Flickterm` 1)

A plugin implements `Flickterm.WindowAddin`. flickterm calls `load(window)`
for each window, and `unload(window)` when the plugin is switched off or the
window closes; unload takes back what load added.

| Function | What it does |
|---|---|
| `window_add_panel(window, widget, title, icon_name, position)` | `PanelPosition.LEFT`, `RIGHT` or `BOTTOM`; several panels in one place get a switcher |
| `window_remove_panel(window, widget)` | takes a panel back |
| `window_add_tab(window, widget, title)` | a tab beside the terminals |
| `window_get_active_directory(window)` | the active terminal's directory, or None |
| `window_get_active_terminal(window)` | its terminal widget |
| `window_send_text(window, text)` | types text into it, as a paste |

C plugins include `flickterm-plugin.h` and link `libflickterm-plugin-1`.
The full declarations are in `plugin-api/flickterm-plugin.h`.

## Python

`hello/hello.plugin`:

```ini
[Plugin]
Module=hello
Loader=python
Name=Hello
Description=Says hello in a side panel.
```

`hello/hello.py`:

```python
import gi
gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject, Gtk


class HelloAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.panel = Gtk.Label(label="Hello")
        Flickterm.window_add_panel(window, self.panel, "Hello", "face-smile-symbolic",
                                   Flickterm.PanelPosition.RIGHT)

    def do_unload(self, window):
        Flickterm.window_remove_panel(window, self.panel)
```

A fuller example is flickterm's Files plugin, `plugins/files/`.

## C

Leave out `Loader=` in the `.plugin` file and build a shared module
(`libhello.so`) exporting `peas_register_types`. `tests/plugin-c/hello.c` is
a complete one.

## Platforms

Python plugins need PyGObject, which Linux distributions and the GNOME Flatpak
runtime have. The Windows and macOS builds don't bundle Python yet, so only C
plugins work there.
