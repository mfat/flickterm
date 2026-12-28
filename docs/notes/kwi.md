# Notes from Kwi

[Kwi](https://invent.kde.org/utilities/kwi) is KDE's terminal on libghostty-vt
(Qt, Kirigami, KPty): the closest relative flickterm has. What it does, and
what we take from it. Paths are in Kwi's tree; read 2026-12-21.

## Taken

- **Busy check before closing** (`libs/kwi-terminal/src/process/NativeProcessInfo.cpp`):
  the PTY's foreground process group (`tcgetpgrp` on the master) is not the
  shell's own. No list of ignored programs; a "Do not ask again" checkbox
  turns the setting off. flickterm: `gtk_ghostty_pty_get_foreground_pid()`
  (gtkghostty) and `src/flick-process.c`; on Windows, a child of the shell.
- **Splits as a binary tree** (`src/PaneNode.*`, `src/TerminalTab.cpp`):
  directional focus by geometry (nearest centre on that side that overlaps
  across), resize moves the nearest divider of that orientation, equalize
  weights by pane count, auto-split along the longer side. flickterm keeps
  the tree in the widgets themselves (nested `GtkPaned`), `src/flick-tab.c`,
  and measures directions on the tree's ratios, not on allocations.

- **Flatpak host shell** (`libs/kwi-terminal/src/process/HostProcess*.cpp`):
  HostCommand called directly, the PTY opened in the sandbox and its
  terminal side passed as fds 0–2, resizing local. Without Kwi's three
  serial host queries before the shell starts: the host's passwd shell is
  looked up by the command itself (`src/flick-host.c`). The busy check and
  working directory ask the host too, like `data/process/inspect-process.sh`
  (tpgid from `/proc/PID/stat`, then `comm` and `cwd`), only on demand and
  without Kwi's 1 s polling.

Also taken, from Ghostty: splits keep a ratio, not a pixel position, so they
scale with the window; inactive panes of a split are dimmed. From Ptyxis and
Ghostty: new tabs open next to the current one; a tab context menu (move,
move to new window, close others, close).

## To take later

- **Prompt marks** (`libs/ghostty-qt/src/Terminal.cpp`): OSC 133 from
  libghostty-vt's semantic-prompt data gives jump-to-prompt and copy last
  output; OSC 9/777 notifications come through a libghostty-vt option.
- **ssh tab titles** (`SshMetadataResolver.cpp`): with `ssh` in the
  foreground, `ssh -G <its args>` resolves `user@host:port`.
- **Scripting**: each shell gets `KWI_SESSION_ID`; `--split <dir> --target
  <id>` splits a given pane from the command line.

## Its tests

Read 2026-12-28 at 063bc0e (`autotests/`, `libs/*/autotests/`). They test the
layer around libghostty-vt, which Ghostty's own tests do not. Ours are written
anew, with real input; only the cases are Kwi's.

Found with them, fixed and tested:

- A wrapped address or file name is a link as a whole (`terminalinputtest`:
  clippedLinks, linkSelectionAcrossViewport).
- Shift+click extends the selection (shiftClick...).
- `COLUMNS`, `LINES` and `TERMCAP` of the terminal flickterm was started from
  do not reach its shells (`ptyprocesstest`: terminalEnvironmentPolicy).
- The question about a paste writes out characters that turn the direction of
  text, and control characters (`applicationtest`: pastePreview).
- Dark and light are told to programs that ask, mode 2031 (`terminaltest`:
  colorSchemeChangesReportedWhenRequested).
- A composition does not outlive the focus (`imetest`: focusSessionAndReadOnly).
- Half a wheel step scrolled here is not reported to a program
  (wheelReportsDropLocalRemainders). By reading only: xdotool has no half steps.
- A paused progress keeps its percentage (progressReports).
- Screen readers get no blank for a cell a wide character left free
  (`accessibilitytest`: logicalText).

Right already, and tested now: search while output comes, after a resize, in
a history that lost lines and on the other screen (`terminalsearchtest`); all
of a last long output (drainsOutputBeforeExit).

Not taken:

- A double click selects a whole address (linkSelection). Here it still
  selects the part between punctuation. Worth having.
- Names of files without a folder, as `ls` prints them (`terminallinkstest`).
  Ghostty's cases say that `baz.txt` alone is no link.
- Programs that ask for Shift+clicks (XTSHIFTESCAPE, mouseShiftCapture):
  needs libghostty-vt 1.1.
- A closed terminal's program that ignores the hangup is killed after a while
  (closesStubbornChildAndReaps). As in other terminals it goes on here: that
  is what `nohup` is for.
- The tab of a program that crashed stays (preservesCrashedSession).
- Selecting with the keyboard, read-only terminals, saving the output,
  sessions that detach: flickterm has none of these.

## Not taken

- systemd scope per shell with the child waiting (up to 5 s) for the scope
  job before `exec`: start the shell first, move it into a scope afterwards.
- Single instance without forwarding the caller's environment, and `-e`
  that does not wait: flickterm does both (docs/DECISIONS.md).
- Konsole `.colorscheme` themes: flickterm reads Ghostty themes. (Kwi's 13
  Konsole schemes are GPL-2.0-or-later, usable by GPL-3.0 flickterm.)
- Kwi needs libghostty-vt 1.1; the only 1.1 identifier it uses that 1.0
  lacks is `GHOSTTY_TERMINAL_DATA_MOUSE_SHIFT_CAPTURE`.
