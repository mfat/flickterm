# Writing plugins

A plugin can add panels, tabs, commands, shortcuts and menu items to
Flickterm's windows; open, read, type into and close terminals; and follow
what happens in them. Plugins are written in Python or C and use GTK 4.

`examples/plugins` in Flickterm's source has complete ones: a tab for notes,
a panel that runs a command in several terminals, a log of every terminal's
output with settings of its own, and a command in C.

- [First plugin](#first-plugin)
- [Where plugins go](#where-plugins-go)
- [The .plugin file](#the-plugin-file)
- [How a plugin runs](#how-a-plugin-runs)
- [API reference](#api-reference)
- [Common tasks](#common-tasks)
- [Plugins in C](#plugins-in-c)
- [Versions](#versions)
- [Sharing a plugin](#sharing-a-plugin)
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
        panel = Gtk.Box(orientation=Gtk.Orientation.VERTICAL, spacing=6,
                        margin_top=12, margin_start=12, margin_end=12)
        for command in COMMANDS:
            button = Gtk.Button(label=command)
            button.connect("clicked", self.on_clicked, command)
            panel.append(button)
        self.add_panel(panel, "Commands", "utilities-terminal-symbolic",
                       Flickterm.PanelPosition.RIGHT)

    def on_clicked(self, button, command):
        terminal = Flickterm.window_get_active_terminal(self.window)
        if terminal is not None:
            Flickterm.terminal_send_text(terminal, command)
            Flickterm.terminal_focus(terminal)
```

There is no `do_unload`: what is added with `self.add_panel` goes with the
plugin.

Open Preferences > Plugins and turn the plugin on.

## Where plugins go

Each plugin has a folder of its own in the plugins folder:

| System | Plugins folder |
|---|---|
| Linux, macOS | `~/.local/share/flickterm/plugins` (`$XDG_DATA_HOME/flickterm/plugins` if that is set) |
| Windows | `%LOCALAPPDATA%\flickterm\plugins` |

Flickterm looks for new plugins each time Preferences opens. After changing
one that has run, quit Flickterm and start it again: turning a plugin off and
on does not read its code again. In the Flatpak the folder is
`~/.var/app/io.github.mfat.flickterm/data/flickterm/plugins`.

## The .plugin file

| Key | Meaning |
|---|---|
| `Module` | Required. The Python module (`commands.py`, or a folder `commands` with `__init__.py`), or the C library without `lib` and its extension |
| `Loader` | `python` for Python. Leave it out for C |
| `Name` | Required. Shown in Preferences |
| `Description` | Shown under the name in Preferences |
| `Depends` | Modules of other plugins this one needs, separated by `;` |
| `Hidden` | `true` leaves it out of Preferences |
| `Version`, `Authors`, `Website` | Shown in Preferences, under Details. Separate several authors with `;` |
| `X-Flickterm-Api` | The [version of the plugin interface](#versions) it needs. Use the highest number marked on the methods you call |

`Name` and `Description` can be translated, as in desktop files:
`Name[de]=Befehle`.

## How a plugin runs

A plugin provides a class that implements `Flickterm.WindowAddin`. Its methods
are all optional; in Python their names start with `do_`:

| Method | Called |
|---|---|
| `load(window)` | Once for each window: those open when the plugin is turned on, and each new one |
| `unload(window)` | Once, when the plugin is turned off or the window closes |
| `terminal_added(window, terminal)` | A terminal opened in the window, or was moved to it |
| `terminal_removed(window, terminal)` | A terminal closed, or was moved to another window (`terminal_get_window` tells which) |
| `active_terminal_changed(window, terminal)` | Another terminal is the active one; `None` while a plugin's tab is selected |
| `active_directory_changed(window, directory)` | The active terminal's folder is another one; `None` if there is none |
| `tab_closed(window, widget)` | The user closed a tab or split the plugin had added |

A moment after `load`, the addin hears of the terminals that are there
already, the active one and its folder, as if they were new. So a plugin turned
on in an open window needs no code of its own for that. Changes that happen
together are reported once, after they are done. Every terminal is reported as
added and as removed, however short its life; when its window closes, `unload`
comes instead.

### What goes by itself, and what does not

Panels, tabs, actions, menu items and watched output added with the addin's
own methods (`self.add_panel` and so on) are taken back after `unload`, also a
tab the user has moved to another window. The same goes for panels and tabs
added with `window_add_panel` and `window_add_tab` from within one of the
methods above or an action.

Take back everything else in `unload`: timers, threads, and signal handlers on
objects that outlive the plugin, such as terminals. Flickterm cannot stop those
for you, and does not unload a plugin's code.

### One for the whole application

A plugin can also have a class that implements `Flickterm.AppAddin`, for what
all windows share or what runs without one:

| Method | Called |
|---|---|
| `load(app)` | Once, before any window's addin |
| `unload(app)` | After every window's addin, or when Flickterm quits |
| `create_preferences()` | When the user presses the plugin's settings button in Preferences. Returns a new widget. Without this method there is no button |

Both classes are in the same module, so a variable of the module can hold what
they share. See `examples/plugins/sessionlog`.

Each window gets its own instance of the class, so `self` can hold what
belongs to that window. The window is a `Gtk.Window`.

**In `load`, a new window has no terminal yet.** The functions for the active
terminal return `None` then. Use `terminal_added` or `active_terminal_changed`.

A window can be loaded before the user sees it: in background mode Flickterm
keeps one ready. Leave expensive work until the window is shown (its `map`
signal).

Plugins run inside Flickterm, on GTK's main thread:

- Slow work in a plugin freezes every window. Use asynchronous GIO calls,
  `Gio.Subprocess` or a thread, and touch widgets only from the main thread
  (`GLib.idle_add`).
- A crash in a C plugin ends Flickterm. If that is while plugins are loaded in
  a window, or up to 5 seconds later, the next start leaves all plugins off
  until the user turns them on. An exception in Python is printed,
  and Flickterm goes on. It also tells the user, once for a plugin: a line
  above the terminals with the plugin's name and a button that turns it off.
  That covers exceptions nothing catches, in callbacks, timers and threads;
  one that the plugin catches itself is its own matter.
- There is no sandbox. A plugin can do anything you can, so install only
  plugins you trust.

## API reference

Python: `gi.require_version("Flickterm", "1")`, then
`from gi.repository import Flickterm`. C: `#include "flickterm-plugin.h"`.
C names are the Python ones with the prefix `flickterm_`, for example
`flickterm_window_add_panel()`.

What is marked (2) needs `X-Flickterm-Api=2` or later. For (3), use
`X-Flickterm-Api=3`, and so on.

### Methods of `WindowAddin` (2)

- [Program controls](#program-controls-4) (4) follow the program in the
  active pane. One command can appear in its menu, bottom bar and the palette.
- `self.add_controls(button, bar)` (3) puts a button in the header and an
  optional widget below the tabs. Pass `None` for no bar. The plugin controls
  the bar's visibility and Flickterm removes both widgets on unload. The user
  can hide the button (main menu > Header Buttons), so give what it does an
  action too. A hidden `Gtk.MenuButton` shows while its popover is open.
- `self.add_start_button(button)` (3): the same for the start of the header,
  after New Tab, without a bar.
- `self.add_bar(bar)` (5) puts a widget right below the tabs, in the colors of
  the header and without a button there. The plugin controls its visibility.
- `self.add_panel(widget, title, icon_name, position)` and
  `self.add_tab(widget, title)`: as the functions below, and gone with the
  plugin.
- `self.add_split(widget, title, place)` (7) shows `widget` beside
  (`Flickterm.Place.SPLIT_RIGHT`, `SPLIT_LEFT` (8)), under (`SPLIT_DOWN`) or
  above (`SPLIT_UP` (8)) the active terminal,
  with a header like a terminal's, and gives it the keyboard. The terminal
  stays the active one. If no terminal is active it opens in a tab, and it
  becomes a tab when the last terminal beside it ends. In all else it is like
  a tab: `tab_closed` and `window_remove_tab` are for both. It is not
  restored with the session.
- `self.set_busy(widget, message)` (7): while there is a message, the user is
  asked before that tab or split closes, unless they turned such questions
  off. The message is a sentence that says what closing would stop. `None`
  once it is done.
- `self.add_action(name, title, accels, callback)`: a command. With a `title`
  it is in the command palette and, where the user can change its keys, in
  Preferences > Shortcuts. `accels` is written as `<Control><Alt>j`, or `None`.
  Keys that Flickterm or an earlier plugin uses stay theirs. `callback` gets
  the addin. Returns a `Gio.SimpleAction`: `set_enabled(False)` turns it off.
- `self.add_menu_item(menu, label, name)`: an item for one of the addin's
  actions in `Flickterm.Menu.MAIN` or `Flickterm.Menu.TERMINAL` (the menu of a
  right click). `Flickterm.Menu.SPLIT` (7) puts it in Split in both menus, after
  the directions: for what opens next to a terminal.
- `self.watch_output(terminal, callback)`: `callback(addin, terminal, data)`
  gets a `GLib.Bytes` with all that the terminal's program writes, escape
  sequences included. A piece can end in the middle of one, or of a character.
  Do little there: it holds up the terminal. Returns a number for
  `self.unwatch_output(number)`.
- `self.get_window()`: its window, `None` after it is unloaded.

### Program controls (4)

Register once in `do_load`. This example gives people reading a file in
`less` a button for a reminder of its keys. It needs no input to the pager.

```python
def do_load(self, window):
    self.watch_program(["less"], "Less", self.pager)

def pager(self, addin, terminal, pid, session):
    if terminal is None:
        return
    self.add_program_command(session, "Reading Tips", "help-about-symbolic",
                             True, False, lambda _: Flickterm.terminal_notify(
                                 terminal, "Reading Tips", "Press Space for the next page or q to quit."))
```

- `watch_program(names, title, callback)` matches exact local process names.
  On Linux only the first 15 bytes count, all that the system keeps.
  Each match calls `callback(addin, terminal, pid, session)` on the main thread.
  The PID is the foreground group leader. The session is an opaque number.
  A switch, suspension or exit ends the attachment. The callback then gets
  `(addin, None, 0, 0)`. Also release timers and connections in `do_unload`.
- `add_program_command(session, label, icon_name, quick, toggle, callback)`
  adds a menu entry and a palette command. Set `quick` for a bottom button.
  Use `None` for no icon. Actions follow declaration order within the menu and
  bar. Multiple providers share the menu with a section each. The first
  provider with commands supplies its title.
- The return value is a `Gio.SimpleAction` or `None` for an expired session.
  Call `set_enabled(False)` while waiting for an answer. For toggles, publish
  the actual state with `set_state(GLib.Variant("b", checked))`. Activation
  calls `callback(addin)`. Flickterm removes the actions on detach, including
  when the plugin is turned off. Discard references from the old session.
- `set_program_command_keys(action, keys)` (6) shows what to type in the
  program for the same, beside the command in the menu and the palette and as
  the button's tooltip. Write it as the program's users do, such as `:w`.
  Flickterm only shows it.
- Register commands once the target is ready. On activation Flickterm checks
  the pane, process name, PID and start time again. A program can still exit
  between that check and a keystroke. Prefer a dedicated connection for
  edits. Verify the target and its current state before acting. See
  [Vim Controls](../plugins/vimcontrols/) for a working adapter.
- Local foreground detection is implemented on Linux and macOS. It skips
  Windows pseudo consoles and terminals hosted outside Flatpak. With SSH,
  tmux or a pipeline, only the local foreground group leader is visible.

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

### `Flickterm.window_show_panel(window, widget, show)` (2)

Brings a panel into view, or hides the panels in its place.

### `Flickterm.window_add_tab(window, widget, title)`

Opens `widget` in a new tab and selects it. The user can close it like any
other tab, or move it to another window.

### `Flickterm.window_remove_tab(window, widget)` (2)

Closes the tab or split with `widget`, the one it was added with, in whichever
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

### `Flickterm.window_list_terminals(window)` (2)

Returns the widgets of all terminals in the window, tab by tab.

### `Flickterm.window_send_text(window, text)`

Types `text` into the active terminal, as a paste. It does not press Enter.
A line break in the text may run it at once or not, depending on the program:
bash and zsh wait for Enter. The user is not asked first, so do not send text
from a source you do not trust.

Returns `False` if there is no active terminal, or its program has ended or
has left 16 MiB of input unread. Nothing was sent then.

### `Flickterm.window_open_terminal(window, place, command, directory, environment, profile)` (2)

Opens a terminal, makes it the active one and returns its widget.

- `place`: `Flickterm.Place.TAB`, `SPLIT_RIGHT`, `SPLIT_DOWN`, `SPLIT_LEFT` (8),
  `SPLIT_UP` (8) (that side of the active terminal; a tab if there is none) or
  `WINDOW`
- `command`: a list with the program and its arguments, or `None` for the
  user's shell
- `directory`: where it starts, or `None` for the active terminal's folder
- `environment`: a list of `NAME=value`, added to the usual ones, or `None`. In
  the Flatpak it needs a `command`
- `profile`: a profile's name, or `None` for the default one

### `Flickterm.list_windows()` (2)

Returns Flickterm's windows, without one that is kept ready and not shown yet.

### `Flickterm.terminal_send_text(terminal, text)` (2)

The same for a terminal you name, whichever is active. Use it when the text
comes later than the click, or goes to several terminals. Returns `False` if
the terminal is closed or, as above, does not take the text.

### `Flickterm.terminal_run_command(terminal, command)` (2)

Like `terminal_send_text`, and presses Enter. It goes to whatever runs in the
terminal, which may be an editor and not the shell. Text and Enter go together:
after `False`, neither was sent.

### `Flickterm.terminal_get_directory(terminal)` (2)

Returns that terminal's folder, or `None` if it is closed. In a remote shell
(ssh) it is the local one.

### Other functions for a terminal (2)

Those that do something return `False` if the terminal is closed.
Those that send or paste also do when the program has left 16 MiB of input
unread: try again later.

| Function | |
|---|---|
| `terminal_send_input(terminal, bytes)` | Sends a `GLib.Bytes` as it is, as keys would: `b"\x03"` is Ctrl+C |
| `terminal_paste(terminal, text)` | Pastes as the user would: text that could run commands is asked about first, which returns `True` |
| `terminal_get_text(terminal)` | The screen and the history, as text |
| `terminal_get_selection(terminal)` | The selected text, or `None` |
| `terminal_get_title(terminal)` | What its tab shows |
| `terminal_get_window(terminal)` | Its window, or `None` if it is closed |
| `terminal_get_profile(terminal)` | The ID of its profile, or `None` |
| `terminal_is_busy(terminal)` | Whether a program other than the idle shell runs in it |
| `terminal_change_directory(terminal, folder)` (3) | Has its shell go to a folder: without a command on the screen where bash, zsh or fish have shell integration, else by typing one. `False`, with nothing typed, if a program runs there or the shell is not one Flickterm knows |
| `terminal_get_program(terminal)` (3) | That program's name, such as `vim`, or `None` |
| `terminal_get_exit_status(terminal)` | Whether its program has ended by itself, and the status. Also for a closed terminal, as in `terminal_removed` |
| `terminal_focus(terminal)` | Brings it into view and gives it the keyboard |
| `terminal_close(terminal)` | Closes it without asking |
| `terminal_move(terminal, place)` | Moves it, program and all, to a `TAB` or `WINDOW` |
| `terminal_notify(terminal, title, body)` | A desktop notification that leads back to the terminal |

### `Flickterm.get_config_dir(module)` (2)

Returns a folder for the plugin's settings, which it makes if it is not there.

### `Flickterm.get_api_version()` (2)

Returns the version of the plugin interface.

## Common tasks

These are methods for a class like the one in [First plugin](#first-plugin).

### Following the current folder

```python
def do_active_directory_changed(self, window, directory):
    ...   # update your widgets here; directory can be None
```

This works without shell integration too, on systems where Flickterm can see
the shell's folder. In a remote shell (ssh) it is the local folder.

### A tab that opens once

```python
def do_load(self, window):
    self.notes = None
    self.add_action("open", "Open Notes", "<Control><Alt>n", self.on_open)

def on_open(self, *args):
    if self.notes is None:
        self.notes = Gtk.TextView()
        self.add_tab(self.notes, "Notes")
    self.notes.grab_focus()

def do_tab_closed(self, window, widget):
    self.notes = None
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

Their names are in `src/flick-shortcuts-table.c`. They are not part of the plugin
API and may change between versions.

### Keyboard

In a terminal, Flickterm's shortcuts come first. In a plugin's panel or tab the
widget with the focus does: it gets every key, and Flickterm's shortcuts and
the plugins' work for those it does not use. So a `Gtk.ShortcutController` on
your widget can have any keys, also ones Flickterm uses.

Copy, Paste and Select All (Ctrl+Shift+C, V and A) work in a plugin's text
field when it has the focus.

## Plugins in C

You need the development files of GTK 4 and libpeas 2, and Flickterm's own: a
header, a library to link with and a pkg-config file, `flickterm-plugin-1`.

| | Flickterm's development files |
|---|---|
| Linux packages, and an installation from source | Included |
| Windows (MSYS2 UCRT64) | [flickterm-windows-x86_64-plugin-sdk.zip](https://github.com/mfat/flickterm/releases/latest/download/flickterm-windows-x86_64-plugin-sdk.zip) |
| macOS (Homebrew) | [flickterm-macos-arm64-plugin-sdk.tar.gz](https://github.com/mfat/flickterm/releases/latest/download/flickterm-macos-arm64-plugin-sdk.tar.gz) |

For the last two, add the `lib/pkgconfig` folder in it to `PKG_CONFIG_PATH`.
The AppImage and the Flatpak come without these files; plugins built with those
of the same system's package work in the AppImage.

`examples/plugins/hello-c` is a complete plugin with a Meson build file for all
systems. The shortest one:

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

Build it on Linux:

```sh
cc -shared -fPIC -o libhello.so hello.c \
  $(pkg-config --cflags --libs flickterm-plugin-1 libpeas-2)
```

Put `hello.plugin` and `libhello.so` in `~/.local/share/flickterm/plugins/hello`.

On macOS do not link with Homebrew's libraries: Flickterm.app has its own, and
with two copies of GTK the plugin does not work. Take only the headers, and
the functions as they are in the app:

```sh
cc -bundle -undefined dynamic_lookup -o libhello.dylib hello.c \
  $(pkg-config --cflags flickterm-plugin-1 libpeas-2)
```

Everything in the interface is for the main thread. The comments in the header
say what each function takes and returns, and who owns it:

`flickterm_window_get_active_directory()` returns a string to free with
`g_free()`. `flickterm_window_get_active_terminal()` returns a widget that is
not yours to unref. `flickterm_window_list_terminals()` returns a list to free
with `g_list_free()`; the widgets in it are not yours. To keep a terminal for
later, take a reference: the functions then return `FALSE` or `NULL` once it is
closed.

## Versions

The interface has a number, now 8, raised whenever something is added.
Nothing is taken away or changes its meaning within `Flickterm` 1: a plugin
goes on working, a C plugin without building it again. A change that breaks
plugins would come as `Flickterm` 2, beside it.

`X-Flickterm-Api=2` in the `.plugin` file says which number a plugin needs. An
older Flickterm then does not run it and tells the user why. (Version 0.1.5 and
earlier are 1, and do not look at the key.)

Not part of the interface: the names of Flickterm's own actions, the widgets
around yours, and `flickterm-plugin-host.h`.

## Sharing a plugin

Users can install plugins from Preferences > Plugins > Browse Plugins. How to
get yours there, and what is looked at, is in
[The plugin catalog](PLUGIN-CATALOG.md). A plugin does not have to be there:
anyone can put it in their plugins folder.

## Finding problems

Start Flickterm from another terminal, as a separate process, to see what the
plugin prints. Python errors appear there too:

```sh
G_MESSAGES_DEBUG=flickterm flickterm --new-process
```

| Problem | Likely cause |
|---|---|
| The plugin is not in Preferences | Preferences was open all along, the `.plugin` file is not in a folder of its own, or `Module` or `Name` is missing |
| It is listed, but could not be turned on | An error in the code, a missing plugin it depends on, or PyGObject is not installed: see the output. Restart Flickterm before trying again |
| `Namespace Flickterm not available` | The code runs outside Flickterm. The API exists only inside it |
| The active terminal or folder is `None` | Called from `load`, or a plugin's tab is selected |
| It works in one window only, or stops after the window closes | Something shared is kept in a window's addin: use an [application addin](#one-for-the-whole-application) |

To turn a plugin on without opening Preferences:

```sh
gsettings set io.github.mfat.flickterm enabled-plugins "['commands']"
```

This replaces the list of plugins that are on.

## Platforms

| | Python | C |
|---|---|---|
| Linux packages | Yes, with the system's Python and PyGObject | Yes |
| AppImage | Yes, with the Python and PyGObject in it | Yes |
| Flatpak | Yes, with its own | Yes, built against the GNOME runtime |
| Windows, macOS | Yes, with a Python that comes with Flickterm | Yes |

In the Flatpak a plugin runs inside the sandbox, though the terminals do not:
it sees the runtime's files and not yours. To reach yours, run a command in a
terminal, or `flatpak-spawn --host`.

The Python on Windows and macOS has the standard library, PyGObject and nothing
else. A plugin that needs more has to bring it along, in its own folder.

A C plugin has to be built for the system and processor it runs on.
