# User guide

## Portable version for Windows

The portable version runs without being installed. Unpack the `.zip` anywhere
and start `flickterm.exe` in the folder `flickterm\bin`. To remove it, delete
the folder. Settings are kept in your Windows account and shared with an
installed Flickterm.

Up to 0.1.17 it was one `.exe`, which left a folder of its own: you can delete
`%LOCALAPPDATA%\flickterm-portable`.

## Command line

```sh
flickterm                    # open a window
flickterm -w ~/src           # start in a folder
flickterm -e htop            # run a command; waits for it and returns its exit status
flickterm --profile Work     # use a profile
flickterm --dropdown         # show or hide the dropdown terminal
flickterm --new-process      # run separately from the windows already open
flickterm --background       # start without a window
```

All windows normally belong to one process. To give each its own, turn on
Preferences > Behavior > Separate Process for Each Window.

## Selecting, copying and pasting

- On Linux, a middle click pastes the last text you selected.
- Ctrl+click opens a link, or a file or folder named in the output. A file
  that can run is shown in its folder instead. Links for apps Flickterm does
  not know ask first.
- Point at a link behind other text to see where it leads.
- A double click selects a word, or all of a link.
- Shift+click extends the selection to where you click.
- Ctrl+Alt and dragging selects a rectangle. Ctrl and three clicks select all
  output of a command (with shell integration).
- Preferences > Behavior has settings to copy text as you select it, and to
  paste with a right click. Shift+right click then opens the menu.
- In programs that use the mouse, such as htop, hold Shift to select. Output
  is held back until you release the button.
- Flickterm asks before pasting text with line breaks into a program that
  would run each line at once. bash and zsh do not do that at their prompts,
  so you will not be asked there. Preferences > Behavior turns this off.

## Shell integration

With bash, zsh and fish, Flickterm knows when a command starts and ends and
which folder the shell is in. It uses this to:

- notify you when a command that took 10 seconds or more finishes in a
  terminal you are not looking at
- open new tabs and splits in the same folder
- jump between prompts with Ctrl+Shift+Up and Ctrl+Shift+Down
- go to a folder you pick, in the path bar or among your favorites, without a
  command: the prompt shows the new folder, what you were typing stays, and
  nothing is added to your history. bash shows the new folder in a prompt on
  the next line. Other shells, and bash, zsh and fish without shell
  integration, get a `cd` command typed for you

Your own shell startup files are still read. The bash that comes with macOS
is not supported. Preferences > Behavior turns shell integration off.

## Login shells

On macOS shells start as login shells, as in other terminals there. On Linux
they do not, unless the profile has Use Login Shell turned on.

## Themes

Use the palette button in the header to search for a theme and choose it for
the current style. Point at a tile to see its name; the theme in use has a
ring. Profiles with their own theme keep it.

Preferences > Appearance sets one theme for the light style and one for the
dark style. To add your own, put Ghostty theme files in
`~/.config/flickterm/themes`. Themes in `~/.config/ghostty/themes` are found
too. A theme of yours replaces an included one with the same name.

## Images

Programs can show images with the Kitty graphics protocol, for example
`kitten icat`, `chafa -f kitty`, `timg` and yazi. Sixel is not supported.

## Progress and the pointer

A program that reports how far it is (OSC 9;4), as some package managers and
build tools do, gets a thin bar along the top of its terminal: red when it
reports a failure, yellow while it waits. Its tab shows that it is at work,
so you can tell from another tab. The bar goes when the program takes it
back, when the command ends, or after 15 seconds without news.

Programs can also choose the mouse pointer (OSC 22), a hand over something
you can click for example.

## Dropdown terminal

Turn on Preferences > Behavior > Global Hotkey (F12 by default), or bind
`flickterm --dropdown` to a key in your desktop's settings. On Wayland the
desktop may ask you to confirm the hotkey.

The terminal opens along the top of the screen on Windows, macOS, X11, and
Wayland desktops that allow it, such as KDE, Sway and Hyprland. GNOME on
Wayland does not let apps position their windows, so Flickterm uses a
transparent maximized window there instead; clicks below the terminal go
through it. Preferences has an alternative that uses XWayland.

It slides in and out. To stop that, turn off animations in your desktop's
settings.

## Tab bar

To hide the tab bar while there is only one tab, turn off Preferences >
Appearance > Always Show Tab Bar.

## Splits

Split a terminal to any side from **Split** in its right-click menu or in the
main menu. Drag the line between two splits to resize them.

To move a split, drag it by its title to a side of another one in the same
tab: the half where it will be is marked. What runs in it goes on. Move Split
Left, Right, Up and Down in the command palette do the same, and you can give
them keys in Preferences > Shortcuts.

## Header buttons

The buttons for themes, snippets and broadcast are at the right of the header,
the one for folders, if that is on, at the left.
Choose which ones show in the main menu, under Header Buttons. Hidden ones
still work from the command palette, and themes from Preferences.

## Folders

With **Folders** on, the folder button next to New Tab lists your favorites and the folders you
visited, below the one you are in.

- Click a folder to go there in the current tab. Middle-click it, hold Ctrl, or
  click the button beside it, to open it in a new tab. While a program runs in
  the current tab, it opens in a new one.
- Type to search. The arrow keys choose a folder, Enter goes there and
  Ctrl+Enter opens a new tab.
- Add makes the current folder a favorite, Choose Folder any other. The star
  of a folder adds it or takes it off.
- Drag a favorite to move it, or right-click it for Move Up and Move Down. The
  same menu opens a folder in a split and copies its path.
- A folder that is not there anymore says Not found, with a button to remove
  it.
- Undo brings back what you removed or cleared, until the list closes.

Turn it on in Preferences > Plugins. Without it, the path bar has the same
list. On Windows, visited folders are listed for shells that tell where they
are, such as Git Bash with a prompt set up for it.

## Path bar

The bar below the tabs shows the current folder, part by part from
the root. With plugin support it is on by default for new users. Turn it on or
off in Preferences > Plugins.

- Click a part to go there in the current tab. Middle-click it, or hold Ctrl,
  to open it in a new tab. While a program runs in the current tab, it opens
  in a new one.
- After you go up, the folders you came from stay, dimmed: click one to go
  back.
- The arrow after a folder lists the folders inside it.
- Click the empty part of the bar, or press Ctrl+Shift+L, to type a path. Tab
  completes it, Enter goes there and Ctrl+Enter opens a new tab. A name
  without a slash looks through the folders you visited.
- Right-click a folder to copy its path.
- The star opens the same list as [Folders](#folders): Add in it makes the
  current folder a favorite. The star is filled when it is one.
- Hidden folders are listed once you type a dot.

It does not need Folders. With both on, they show the same favorites and
visited folders.

In the Flatpak the bar cannot list folders: it has no arrows, and a typed path
is not completed.

## Snippets and Broadcast

With plugin support, both are on by default for new users. You can turn each
one on or off in Preferences > Plugins.

- **Snippets** opens saved commands. Choose New Snippet to save a command
  or script, optionally in a folder. Click one to paste it. Run, or a click
  with Ctrl held, runs it: in a new tab with the same folder while another
  program, such as an editor, runs in the current one. A shell on another
  computer (ssh) gets it where it is. Type to search names, folders and commands: the
  arrow keys choose one, Enter pastes it and Ctrl+Enter runs it. The pencil
  lets you edit or delete it, and Undo brings a deleted one back until the list
  closes. If the editor closes before you save, open Snippets again to
  continue. Snippets are saved as plain text, so keep passwords out of them.
- **Broadcast Command** opens a bar below the tabs. Check the list of
  terminals before sending. All terminals in this window start selected,
  except those running a program other than ssh when you open the bar.
  Terminals opened later are selected too. A terminal where a program has
  started since is skipped when you send, and the bar says so: select it
  yourself to send there anyway. Type a command
  or pick a snippet. Shift+Enter adds a line, Enter sends, and Escape closes
  the bar. Input goes to whichever program is running in each terminal.

## File browser

Five commands open the terminal's folder in a file browser.
They come with the **File Browser** plugin, which is on by default for new
users: turn it on or off in Preferences > Plugins. They are under Split in the
right-click menu and the main menu, and in the command palette. You can give
them keys in Preferences > Shortcuts:

- **Split Left (File Browser)**
- **Split Right (File Browser)**
- **Split Up (File Browser)**
- **Split Down (File Browser)**
- **New Tab (File Browser)**

It shows one pane. Press F3, or choose Two Panes from its view menu, for two:
it then opens that way until you change it back.

- Beside or under a terminal it is like any other split: drag the divider,
  move to it with Ctrl+Alt+Arrow, or let it fill the tab. Close it with the
  button in its header, or with Ctrl+Shift+W while it has the keyboard.
- If the last terminal beside it ends, it stays open as a tab.
- It works without the mouse: the arrow keys and Enter go through the folders,
  Backspace goes up (Cmd+Up on a Mac), letters jump to a name, and Tab goes to
  its toolbar and back.
- Open in Terminal, in its right-click menu, opens a new tab in that folder.
- Drag files to a terminal to type their paths there, in quotes where they need
  them. For files on a server it is the path there. This works with files from
  other applications too.
- In a terminal connected with ssh, it opens the server's files instead: see
  below. For any other server, press Ctrl+K in it.
- Flickterm asks before closing it while files are being copied.

In a terminal connected with ssh:

- It makes a connection of its own, with the options of the `ssh` you ran and
  your ssh settings. A password or passphrase is asked for again, unless you
  use a key agent or have ssh share its connections.
- It opens the server's current folder if the shell there reports it or shows it
  in the title, as in `me@server: ~/site`, else your home folder. Started
  from another terminal, Flickterm says there why it was the home folder. The second pane (F3) has the folder on this computer.
- Open in Terminal connects to the server again, in that folder.
- It stays connected when you log out in the terminal, until you close it,
  unless it shares the terminal's connection.
- It knows the first server only, if you go on from there to another. With ssh
  inside tmux or a script it opens the folder on this computer.

On Windows, a file on a server whose name Windows cannot have, such as `a:b`,
cannot be copied here, nor can a folder with one in it: the File Browser says so.

In the Flatpak it sees only the folders you share with it. For any other it
offers **Choose Folder…**: choose that folder, or one above it such as your
home folder, and it stays shared. Deleting there is permanent. In a terminal connected with ssh it shows the
files on this computer; Ctrl+K connects to a server, without your ssh settings
and keys.

It is [mfatfm](https://github.com/mfat/mfatfm), which comes with the plugin.

## Plugins

Plugins go in `~/.local/share/flickterm/plugins`, or
`%LOCALAPPDATA%\flickterm\plugins` on Windows, each in its own folder. Restart
Flickterm, then turn them on in Preferences > Plugins. Python plugins need
Python and PyGObject. Plugins
can do anything you can, so install only ones you trust.

If a plugin runs into a problem, Flickterm says so above the terminals, with
a button to turn that plugin off. Your terminals are not affected. It says it
once for a plugin, and again only after the plugin was off.

If Flickterm crashes or freezes while it starts its plugins, or in the first
seconds after, the next start leaves them all off and says so. Your terminals
work as usual. **Turn On** starts them again. To find the one at fault, turn them on
one by one in Preferences > Plugins instead.

To make one, see [Writing plugins](PLUGINS.md).

### Program controls

While a supported program is active, choose **Program Controls** from the
main menu. Show the header menu (the default), the bottom bar, both or
neither. The bottom bar takes a little height from the terminals while it
shows, and scrolls when space is tight. In full screen, move the pointer to
the bottom edge to bring it in. Enabled commands also appear in the command
palette (Ctrl+Shift+P). The controls follow the focused split.

On native Linux, enable **Vim Controls** in Preferences → Plugins, then
reopen Vim if it is running. While the plugin is on, Flickterm keeps
`~/.vim/plugin/flickterm.vim` there and up to date, and removes it when you
turn the plugin off. Where Vim's settings are in `~/.config/vim` and not in the
home folder, the file is `~/.config/vim/plugin/flickterm.vim`. If you have a file of your own with that name, Flickterm
leaves it alone and the controls do not show.

The menu has Vim's own names for what it does: Write, Write and Quit, Quit,
Undo, Redo, Select All, Yank, Put, Search, Next Match, Previous Match, No
Highlight Search, Split, Next Window, Next Buffer, Number and Wrap. The bottom
bar has only Write, Undo, Redo and Number. Beside each is what to type in Vim for
the same, such as `:w`; on the bottom bar, point at a button to see it. These are
Vim's defaults, not your own mappings. Use them in Normal mode. Write
requires a named, changed buffer that allows writing. Vim handles write
errors. Quit is `:quit`: it closes the current window, and never forces it.

Yank needs a selection, from Select All or Visual mode. Yank and Put use the
system clipboard, and show only if Vim can reach it: on Debian and Ubuntu that
takes the `vim-gtk3` package, not plain `vim`.

This needs local Vim with channels, timers and plugins enabled,
and a private `XDG_RUNTIME_DIR`. It does not cover Neovim, remote sessions,
multiplexers or the Flatpak build.

## New versions

When there is a newer version, a bar at the top of the window says so.
**Download** opens its page on GitHub. Close the bar and it does not come back
for that version. Flickterm installs nothing by itself.

To find out, Flickterm asks GitHub once a day which version is the latest. To
turn both off, turn off Preferences > Behavior > Notify About New Versions.
**Help > Check for Updates** in the main menu asks at any time.
On Linux this needs `curl`, which the AppImage has.

## Reporting a problem

**Help > Share Diagnostic Info** in the main menu shows what helps to find a
problem: versions, system, displays, the size of your terminals, settings you
changed, and recent crashes, freezes and warnings. Copy it, save it, or choose
**Report a Problem**, which copies it and opens a new report on GitHub to paste
it into. Nothing is sent until you do.

It has nothing of what your terminals show or run, and your home folder is left
out. Your name and the computer's are left out of the crashes and warnings.
Reports on GitHub are public, so look through it first.

After Flickterm crashed or had to be killed, start it again and share the info
then: what happened is kept in `~/.local/state/flickterm`
(`%LOCALAPPDATA%\flickterm` on Windows), on your computer only.
