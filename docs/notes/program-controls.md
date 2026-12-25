# Program controls

[Using the controls](../GUIDE.md#program-controls) ·
[Writing a provider](../PLUGINS.md#program-controls-4) ·
[Original header-only mockup](program-controls.html)

The first design put the quick buttons beside the program name. Testing
the idea against more programs suggested keeping a **complete menu in the
header** and giving **frequent commands a bottom bar**. The bar takes space
from the terminal so it never covers the last line. Header-only mode, the
default, keeps the terminal grid stable. The palette also works when both are hidden.

## What different programs need

| Program | Frequent actions | What the provider needs to know |
| --- | --- | --- |
| Pager | Find, Next Match, Help | Is it reading a search term? Help can open a panel without typing into the pager. |
| Process monitor | Pause, Tree View, Sort | Is the view paused? Does the selected process still exist? |
| File manager | Parent Folder, Preview, Select All | Which side and directory are active? |
| Editor | Save, Undo, Redo, Line Numbers | Which buffer and mode are active? Has the text changed? |

The shipped provider is Vim. These other examples are design cases. A plugin
can open an existing Flickterm dialog or panel for a choice like sort order.
A destructive operation needs its own target checks and confirmation. No
default keybindings are assigned. Only a provider knows how to distinguish
a prompt from ordinary navigation, or a safe operation from a risky one.

## One attachment, several views

The host watches the active foreground group once per mapped window while
there are registrations. A pane change triggers an immediate refresh. A
400 ms poll covers changes within the same pane. The process query is local
and separate from the close-confirmation check, so a directly launched
program can match without redefining a busy terminal.

Each matching registration gets a new token. Plugins can add commands
asynchronously with that token. A single action holds enabled and toggle
state for the menu and quick button. The palette lists enabled commands
when opened. Unique names per attachment prevent delayed palette selections
from activating a replacement session. The host rechecks the focused
terminal, group leader, name and start time on every activation.

A program name is a hint. There is no general way to make sending
keystrokes to a terminal atomic with testing which process will read them.
In particular, never send an edit to a shell that has replaced an editor.

## Vim

**Every option must have Vim's own name**: Write, Quit, Yank and Put, not
Save, Close, Copy and Paste. Name a new one after its Vim command. Where Vim
has no name for it, use the words of Vim's help or its graphical version's
menus (Select All, Next Match). This goes for the menu, the bottom bar, the
palette and the guide. The keys shown beside them are Vim's defaults, written
as in its help (CTRL-R).

The [plugin](../../plugins/vimcontrols/vimcontrols.py) creates a temporary
Unix socket for the foreground PID in the user's runtime directory on
native Linux. The [companion](../../plugins/vimcontrols/flickterm.vim)
connects with a [Vim channel](https://vimhelp.org/channel.txt.html#ch_open%28%29).
The plugin checks the kernel-reported peer PID and user before accepting
state. The first valid state creates the controls. No screen parsing,
terminal input or changes to shell startup files are involved.

Only fixed operation names cross the channel. The editor checks the
expected buffer, window, change count, mode readiness and flags before
acting. It handles the write itself and never forces an overwrite.
The controls are disabled during a request. A timeout closes the connection
without resending an edit. Moving away closes the socket. Returning takes
a fresh snapshot, even if the editor never exited.

The [GUI test](../../tests/plugin-py/programs/programs.py) covers the
generic contract with a direct child and, when a channel-enabled Vim is
available, exercises setup, editing, split changes, exit and plugin unload.
Run it with `tests/run-headless.sh meson test -C build program-controls`.
