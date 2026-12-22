# Writing plugins

A plugin can add its own panels and tabs to Flickterm's windows, read the
active terminal's folder, type into the terminal, and follow what happens in
it. Plugins are written in Python or C and use GTK 4.

- [First plugin](#first-plugin)
- [Where plugins go](#where-plugins-go)
- [The .plugin file](#the-plugin-file)
- [How a plugin runs](#how-a-plugin-runs)
- [API reference](#api-reference)
- [Common tasks](#common-tasks)
- [Plugins in C](#plugins-in-c)
- [Finding problems](#finding-problems)
- [Platforms](#platforms)

## First plugin

This one adds a panel with buttons that type a command into the terminal. It
needs Python 3 and PyGObject (`python3-gi` on Debian and Ubuntu,
`python3-gobject` on Fedora, `python-gobject` on Arch).

Create the folder `~/.local/share/flickterm/plugins/commands` with two files.

`commands.plugin`:

```ini
[Plugin]
Module=commands
Loader=python
Name=Commands
Description=Buttons for commands you use often.
```

`commands.py`:

```python
import gi

gi.require_version("Gtk", "4.0")
gi.require_version("Flickterm", "1")
from gi.repository import Flickterm, GObject, Gtk

COMMANDS = ["git status", "df -h", "uptime"]


class CommandsAddin(GObject.Object, Flickterm.WindowAddin):
    def do_load(self, window):
        self.window = window
        self.panel = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6,
                             margin_top=12, margin_start=12, margin_end=12)
        for command in COMMANDS:
            button = Gtk.Button(label=command)
            button.connect("clicked", self.on_clicked, command)
            self.panel.append(button)
        Flickterm.window_add_panel(window, self.panel, "Commands",
                                   "utilities-terminal-symbolic",
                                   Flickterm.PanelPosition.RIGHT)

    def do_unload(self, window):
        Flickterm.window_remove_panel(window, self.panel)

    def on_clicked(self, button, command):
        Flickterm.window_send_text(self.window, command)
        terminal = Flickterm.window_get_active_terminal(self.window)
        if terminal is not None:
            terminal.grab_focus()
```

Restart Flickterm and turn the plugin on in Preferences > Plugins.

## Where plugins go

Each plugin has a folder of its own in the plugins folder:

| System | Plugins folder |
|---|---|
| Linux, macOS | `~/.local/share/flickterm/plugins` (`$XDG_DATA_HOME/flickterm/plugins` if that is set) |
| Windows | `%LOCALAPPDATA%\flickterm\plugins` |

Flickterm looks for plugins once, when it first needs them. After adding or
changing one, quit Flickterm and start it again. Turning a Python plugin off
and on does not read its code again.

## The .plugin file

| Key | Meaning |
|---|---|
| `Module` | Required. The Python module (`commands.py`, or a folder `commands` with `__init__.py`), or the C library without `lib` and its extension |
| `Loader` | `python` for Python. Leave it out for C |
| `Name` | Required. Shown in Preferences |
| `Description` | Shown under the name in Preferences |
| `Depends` | Modules of other plugins this one needs, separated by `;` |
| `Hidden` | `true` leaves it out of Preferences |

`Name` and `Description` can be translated, as in desktop files:
`Name[de]=Befehle`. Other keys that libpeas knows, such as `Authors`,
`Version` and `Website`, are accepted but not shown.

## How a plugin runs

A plugin provides a class that implements `Flickterm.WindowAddin`:

- `load(window)` is called once for each window: those already open when the
  plugin is turned on, and each new one.
- `unload(window)` is called when the plugin is turned off or the window
  closes. Take back everything that load added: panels, tabs, timers, and
  signal handlers on objects that outlive the plugin. It is called once for
  each load.
- `active_terminal_changed(window, terminal)` (optional) is called when
  another terminal becomes the active one, or none: `terminal` is `None` while
  a plugin's tab is selected.
- `active_directory_changed(window, directory)` (optional) is called when the
  active terminal's folder is another one, or `None` when there is none.

In Python these methods are named `do_load`, `do_unload`,
`do_active_terminal_changed` and `do_active_directory_changed`.

The two `changed` methods come a moment after the change, once for changes
that happen together. They report changes only: a plugin turned on in an open
window asks for the current state in `load`.

Each window gets its own instance of the class, so `self` can hold what
belongs to that window. The window is a `Gtk.Window`.

**In `load`, a new window has no terminal yet.** The functions for the active
terminal return `None` then. `active_terminal_changed` is called when the
window has its first terminal.

A window can be loaded before the user sees it: in background mode Flickterm
keeps one ready. Leave expensive work until the window is shown (its `map`
signal).

Plugins run inside Flickterm, on GTK's main thread:

- Slow work in a plugin freezes every window. Use asynchronous GIO calls,
  `Gio.Subprocess` or a thread, and touch widgets only from the main thread
  (`GLib.idle_add`).
- A crash in a C plugin ends Flickterm. An exception in Python is printed,
  and Flickterm goes on.
- There is no sandbox. A plugin can do anything you can, so install only
  plugins you trust.

## API reference

Python: `gi.require_version("Flickterm", "1")`, then
`from gi.repository import Flickterm`. C: `#include "flickterm-plugin.h"`.
C names are the Python ones with the prefix `flickterm_`, for example
`flickterm_window_add_panel()`.

### `Flickterm.window_add_panel(window, widget, title, icon_name, position)`

Adds `widget` as a panel and shows it.

- `title`: its name, shown when several panels share a place
- `icon_name`: an icon from the icon theme, or `None`
- `position`: `Flickterm.PanelPosition.LEFT`, `RIGHT` or `BOTTOM`

Panels in the same place share it, with a switcher. The window's header bar
has a button to show or hide each place that has panels. To give a panel a
minimum size, set the widget's `width_request` or `height_request`.

### `Flickterm.window_remove_panel(window, widget)`

Removes a panel. `widget` is the one given to `window_add_panel`.

### `Flickterm.window_add_tab(window, widget, title)`

Opens `widget` in a new tab and selects it. The user can close it like any
other tab, or move it to another window. Flickterm does not close it when the
plugin is turned off: do that in `unload`.

### `Flickterm.window_remove_tab(window, widget)`

Closes the tab with `widget`, the one given to `window_add_tab`, in whichever
window it is now. Returns `False` if there is none, because the user closed it
already. A window closes with its last tab.

### `Flickterm.window_get_active_directory(window)`

Returns the active terminal's folder as a string, or `None`. The active
terminal is the one with the focus, or the last that had it in the selected
tab. There is none while a plugin's tab is selected.

### `Flickterm.window_get_active_terminal(window)`

Returns the active terminal's widget, or `None`. See
[Following a terminal](#following-a-terminal) for what it offers. The widget
stands for that terminal as long as it is open, also in another tab or window.

### `Flickterm.window_list_terminals(window)`

Returns the widgets of all terminals in the window, tab by tab.

### `Flickterm.window_send_text(window, text)`

Types `text` into the active terminal, as a paste. It does not press Enter.
A line break in the text may run it at once or not, depending on the program:
bash and zsh wait for Enter. The user is not asked first, so do not send text
from a source you do not trust.

Returns `False` if there is no active terminal, or its program has ended.

### `Flickterm.terminal_send_text(terminal, text)`

The same for a terminal you name, whichever is active. Use it when the text
comes later than the click, or goes to several terminals. Returns `False` if
the terminal is closed.

### `Flickterm.terminal_run_command(terminal, command)`

Like `terminal_send_text`, and presses Enter. It goes to whatever runs in the
terminal, which may be an editor and not the shell.

### `Flickterm.terminal_get_directory(terminal)`

Returns that terminal's folder, or `None` if it is closed.

## Common tasks

These are methods for a class like the one in [First plugin](#first-plugin).

### Following the current folder

```python
def do_load(self, window):
    self.show(Flickterm.window_get_active_directory(window))

def do_active_directory_changed(self, window, directory):
    self.show(directory)

def show(self, directory):
    ...   # update your widgets here; directory can be None
```

This works without shell integration too, on systems where Flickterm can see
the shell's folder. In a remote shell (ssh) it is the local folder.

### A tab that goes with the plugin

```python
def open_tab(self):
    self.notes = Gtk.TextView()
    Flickterm.window_add_tab(self.window, self.notes, "Notes")

def do_unload(self, window):
    if self.notes is not None:   # set to None in do_load
        Flickterm.window_remove_tab(window, self.notes)
```

### Running a command in every terminal

```python
def run_everywhere(self, command):
    for terminal in Flickterm.window_list_terminals(self.window):
        Flickterm.terminal_run_command(terminal, command)
```

### Following a terminal

The terminal is a `GtkGhosttyTerminal` from
[gtkghostty](https://github.com/mfat/gtkghostty). Python plugins can use its
properties and signals, but not its other methods. The useful ones:

| Property | Value |
|---|---|
| `title` | The title the running program set, or `None` |
| `current-directory-uri` | The folder the shell reported, as a `file://` URI, or `None` |
| `columns`, `rows` | Its size |

| Signal | Arguments | When |
|---|---|---|
| `command-started` | command line, or `None` | A command starts in the shell |
| `command-finished` | whether the exit status is known, exit status | It ends |
| `shell-prompt` | | The shell shows its prompt |
| `contents-changed` | | The program printed something. This is frequent: do little |
| `selection-changed` | | The selected text changed |
| `bell` | | The program rang the bell |

The command and prompt signals need shell integration (bash, zsh or fish).
For changes of a property, connect to `notify::title` and the like.

```python
def do_active_terminal_changed(self, window, terminal):
    self.unwatch()
    if terminal is not None:
        self.terminal = terminal
        self.handler = terminal.connect("command-finished", self.on_finished)

def unwatch(self):   # also from do_unload; do_load sets self.terminal = None
    if self.terminal is not None:
        self.terminal.disconnect(self.handler)
        self.terminal = None

def on_finished(self, terminal, known, status):
    if known and status != 0:
        print("a command failed with status", status)
```

### Running Flickterm's own commands

The window has the actions behind Flickterm's menus and shortcuts:

```python
window.activate_action("win.split-right", None)
window.activate_action("win.select-tab", GLib.Variant("i", 2))
window.activate_action("app.preferences", None)
```

Their names are in `src/flick-shortcuts.c`. They are not part of the plugin
API and may change between versions.

### Keyboard

Flickterm's shortcuts come before a plugin's widgets. Copy, Paste and Select
All (Ctrl+Shift+C, V and A) work in a plugin's text field when it has the
focus. The others do what they always do. Keys that Flickterm does not use
reach your widgets as usual.

## Plugins in C

The header and library are not in the packages, so you need Flickterm's
source, [built](DEVELOPMENT.md#build), and the development files of GTK 4 and
libpeas 2.

`hello.plugin`, without a `Loader`:

```ini
[Plugin]
Module=hello
Name=Hello
Description=A panel under the terminals.
```

`hello.c`:

```c
#include <libpeas.h>

#include "flickterm-plugin.h"

#define HELLO_TYPE_ADDIN (hello_addin_get_type ())
G_DECLARE_FINAL_TYPE (HelloAddin, hello_addin, HELLO, ADDIN, GObject)

struct _HelloAddin
{
  GObject parent_instance;
  GtkWidget *panel;
};

static void hello_addin_iface_init (FlicktermWindowAddinInterface *iface);

G_DEFINE_DYNAMIC_TYPE_EXTENDED (HelloAddin, hello_addin, G_TYPE_OBJECT, G_TYPE_FLAG_FINAL,
                                G_IMPLEMENT_INTERFACE_DYNAMIC (FLICKTERM_TYPE_WINDOW_ADDIN,
                                                               hello_addin_iface_init))

static void
hello_addin_load (FlicktermWindowAddin *addin, GtkWindow *window)
{
  HelloAddin *self = HELLO_ADDIN (addin);

  self->panel = gtk_label_new ("Hello from C");
  flickterm_window_add_panel (window, self->panel, "Hello",
                              "dialog-information-symbolic", FLICKTERM_PANEL_BOTTOM);
}

static void
hello_addin_unload (FlicktermWindowAddin *addin, GtkWindow *window)
{
  HelloAddin *self = HELLO_ADDIN (addin);

  flickterm_window_remove_panel (window, self->panel);
  self->panel = NULL;
}

static void
hello_addin_iface_init (FlicktermWindowAddinInterface *iface)
{
  iface->load = hello_addin_load;
  iface->unload = hello_addin_unload;
}

static void hello_addin_class_init (HelloAddinClass *klass) {}
static void hello_addin_class_finalize (HelloAddinClass *klass) {}
static void hello_addin_init (HelloAddin *self) {}

G_MODULE_EXPORT void
peas_register_types (PeasObjectModule *module)
{
  hello_addin_register_type (G_TYPE_MODULE (module));
  peas_object_module_register_extension_type (module, FLICKTERM_TYPE_WINDOW_ADDIN,
                                              HELLO_TYPE_ADDIN);
}
```

Build it on Linux, with `FLICKTERM` set to the source folder:

```sh
cc -shared -fPIC -o libhello.so hello.c -I"$FLICKTERM/plugin-api" \
  $(pkg-config --cflags --libs gtk4 libpeas-2) \
  -L"$FLICKTERM/build/plugin-api" -lflickterm-plugin-1
```

Put `hello.plugin` and `libhello.so` in `~/.local/share/flickterm/plugins/hello`.

`flickterm_window_get_active_directory()` returns a string to free with
`g_free()`. `flickterm_window_get_active_terminal()` returns a widget that is
not yours to unref. `flickterm_window_list_terminals()` returns a list to free
with `g_list_free()`; the widgets in it are not yours. To keep a terminal for
later, take a reference: the functions then return `FALSE` or `NULL` once it is
closed.

## Finding problems

Start Flickterm from another terminal, as a separate process, to see what the
plugin prints. Python errors appear there too:

```sh
G_MESSAGES_DEBUG=flickterm flickterm --new-process
```

| Problem | Likely cause |
|---|---|
| The plugin is not in Preferences | Flickterm was not restarted, the `.plugin` file is not in a folder of its own, or `Module` or `Name` is missing |
| It is listed, but could not be turned on | An error in the code, a missing plugin it depends on, or PyGObject is not installed: see the output. Restart Flickterm before trying again |
| `Namespace Flickterm not available` | The code runs outside Flickterm. The API exists only inside it |
| The active terminal or folder is `None` | Called from `load`, or a plugin's tab is selected |

To turn a plugin on without opening Preferences:

```sh
gsettings set io.github.mfat.flickterm enabled-plugins "['commands']"
```

This replaces the list of plugins that are on.

## Platforms

| | Python | C |
|---|---|---|
| Linux | Yes, with the system's Python and PyGObject | Yes |
| Windows, macOS | No: the builds do not include Python | Yes, built with the same tools as Flickterm |

The Flatpak has no support for plugins.

A C plugin has to be built for the system and processor it runs on.

The Flickterm source has a complete Python example in `plugins/files`.
