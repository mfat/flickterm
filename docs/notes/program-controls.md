# Program controls

Design proposal for Flickterm. [Try the interactive mockup](program-controls.html)
in a browser. Its two panes simulate Vim and a shell. No files are written.

## What the user sees

With the integration enabled, start Vim in a shell. A **Vim ▾** menu appears
beside **Save** and **Undo** in the header. The menu also offers **Show Line
Numbers**. Save dims after a successful write. Switch to a shell split and
the whole group disappears. Switch back and it reflects the current buffer.
The terminal grid keeps its size throughout.

Use the same styling, icon theme, keyboard navigation and accessible names as
other header controls. The group sits on the plugin side of the header, leaving
the main menu and window controls in place. Only the focused pane supplies
controls. Opening a popover keeps that pane as the target. Escape dismisses it
and returns focus. On narrow windows drop quick buttons in reverse priority,
then collapse the program label to an accessible menu icon. Every command
remains in the menu. Respect Header Buttons and full-screen hiding. Keep
commands available in the command palette even with the header hidden.

Start with a curated set of common actions. Leave Vim's mode, messages and
buffer name in the terminal. Avoid another status line, persistent toolbar,
or any overlay on the editing area.

## Plugin contract

Extend [WindowAddin](../PLUGINS.md#methods-of-windowaddin-2) in the next
plugin API revision. Existing plugins keep working. The following is a sketch
of the proposed Python binding. The implementation would expose the same
objects and callbacks to C through the introspected library.

```python
def do_load(self, window):
    vim = self.add_program("vim", _("Vim"), ["vim", "vim.basic", "vim.gtk3"])
    vim.add_command("save", _("Save"), group="file", quick=1)
    vim.add_command("undo", _("Undo"), group="edit", quick=2,
                    icon="edit-undo-symbolic")
    vim.add_command("numbers", _("Show Line Numbers"), group="view",
                    toggle=True)
    vim.connect("attached", self.attach)
    vim.connect("invoked", self.invoke)
    vim.connect("detached", self.detach)

def attach(self, program, session):
    # Plugin-owned adapter. Commands start disabled.
    self.bridge.bind(session, self.update)

def update(self, session, state):
    session.set_enabled("save", state.ready and state.can_write and state.changed)
    session.set_enabled("undo", state.ready and state.can_undo)
    session.set_enabled("numbers", state.ready)
    session.set_checked("numbers", state.numbers)

def invoke(self, program, session, command, desired_value):
    self.bridge.request(session, command, desired_value)

def detach(self, program, session):
    self.bridge.unbind(session)
```

- **Program** is a registration owned by the window addin. Match exact
  executable names. Aliases are explicit. A name is a discovery hint.
  A plugin must establish its target before enabling actions.
- **Command** has a stable ID scoped by plugin and program. Groups become
  menu sections in declaration order. Quick placement is a hint, capped at
  two buttons. Buttons, menu items and palette rows share enabled and checked
  state. Prefix palette titles with the program name. Bind no keys by default.
  A toggle receives the requested boolean, other commands receive no value.
  Refresh from the application's reply before changing the check mark.
- **Session** binds one terminal and one running program instance to a
  registration. It holds per-instance state, never window-global action
  state. If several plugins contribute to one instance, use one menu with
  sections labeled by plugin, keeping command IDs distinct. Break quick
  placement ties by plugin ID and then declaration order.

For example, a pager plugin could offer a menu of help topics that open in
a Flickterm panel, with no need to send input to the pager. A source control
tool could expose a checked **Show Ignored Files** command through its own
adapter. First support actions and toggles. Add more control types when a
second integration demonstrates a shared need.

## Host responsibilities

Flickterm already exposes active-terminal changes, `terminal_get_program`,
`add_controls` and window actions. Reuse the header and palette rendering,
but give program commands a separate active set. A permanent window menu
item cannot safely capture the target of a transient action.

1. **Discover.** Run a single observer per visible window with registrations.
   Refresh on activation, focus changes and connection events. Where needed,
   sample only the active pane at a modest interval (start at 500 ms).
   Coalesce work and discard late observations. Keep host inspection off
   the UI thread. Stop when hidden or when the last registration goes away.
2. **Attach.** Resolve the foreground job to an instance identity, such as
   process group plus process start time and a live adapter connection.
   Issue an opaque generation token. Keep registrations separate from
   sessions. Publish only after the plugin reports a usable command set.
3. **Invoke.** Capture the session token when presenting a command. Recheck
   focus, generation, enabled state and foreground ownership on activation.
   Reject stale requests. Never look up a replacement terminal for a pending
   click. The adapter checks application state again when handling it.
4. **Detach.** Invalidate the token first, dismiss popovers, remove palette
   entries and controls, cancel pending work and notify the addin. Do this
   on pane change, tab move, suspension, exit, disconnect or plugin unload.
   Ignore late replies. Returning to the pane creates a fresh session and
   requests current state. Keep the session while focus is in its own UI.

The current lookup in `src/flick-process.c` reports a name for a foreground
job distinct from the initial child. That misses a directly launched editor
and cannot distinguish two successive copies of Vim. Extend internal
observation before relying on it. Keep existing busy/close behavior intact.
Treat unknown identity as unavailable. Do not infer Vim from a title, screen
text or escape sequence. SSH and multiplexers require explicit support.

## How Vim would work

Prototype with a local Linux shell and a small opt-in Vim companion.
The Flickterm plugin supplies a private per-user endpoint. The companion
connects through a [Vim channel](https://vimhelp.org/channel.txt.html#ch_open%28%29).
Use a line-oriented data protocol with strict message schemas. Bind the
connection to the observed local foreground process using peer credentials
and terminal ownership. Reject ambiguity. Do not accept arbitrary editor
expressions, shell commands or UI definitions from the terminal.

The companion reports buffer and window identity, a revision, mode, write
eligibility, modified state, undo availability and line numbering. Use
[Vim's SafeState event](https://vimhelp.org/autocmd.txt.html#SafeState)
to refresh readiness. Limit this first version to idle Normal mode. Recheck
readiness, buffer, window and revision inside Vim before acting. Reject
stale requests immediately, even if the user later returns to Normal mode.

| Command | Companion behavior |
| --- | --- |
| Save | Write the current named, modified, writable file without forcing. Report errors and refresh state. |
| Undo | Undo one change in that buffer when available. |
| Show Line Numbers | Set the current window's numbering to the requested value. |

Send a request ID and wait for a matching reply. Disable pending actions.
On timeout, refresh state without retrying a write or undo. Never fall back
to typing Escape and a command into the terminal. Vim may have exited and
the shell may now be reading input. Without a companion, omit these controls.
Document the setup alongside the plugin and offer a setup action in Preferences.

## Delivery and acceptance

1. Build the host renderer with a fake provider. Test two Vim splits with
   different states, keyboard navigation, narrow layouts, hidden header,
   palette filtering, competing plugins and unloading with a menu open.
2. Prove foreground identification and the companion separately. Test
   suspension, direct launches, rapid restart, stale replies, buffer changes
   during a click, a failed write and a blocked editor. Assert no terminal
   input is sent on any failure.
3. Connect the three commands. Verify ordinary typing and shortcuts are
   unaffected, including with Broadcast enabled. Measure idle observation
   cost. Validate macOS, Windows and Flatpak identity and transport separately
   before enabling each. A missing adapter must leave a usable terminal.

The key product tradeoff is setup. A companion adds installation work but
can answer whether an edit is currently valid. Ship the framework only
after testing whether enabling the Vim integration is simple enough.
