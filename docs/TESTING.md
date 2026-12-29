# Testing Flickterm

Start with the user action that could break. Decide what would prove it worked and what would make the same test fail. For a regression, reproduce the failure before the fix when possible. Keep the failing assertion specific enough to distinguish a product regression from a missing tool or a window that never received focus.

## Run the relevant tests

Follow [Building and development](DEVELOPMENT.md#build) to configure and compile the checkout. Run these examples from the repository root. Meson takes **test names**, which can differ from script names.

```sh
meson test -C build --list
meson test -C build --print-errorlogs units theme
meson test -C build --no-suite gui --print-errorlogs
```

On Linux, give scripts that type, click or change the clipboard their own X display. [The launcher](../tests/run-headless.sh) starts Xvfb and clears `WAYLAND_DISPLAY`. It inherits the session bus. These examples start a fresh D-Bus session as well.

```sh
tests/run-headless.sh dbus-run-session -- meson test -C build --print-errorlogs focus paste selection
tests/run-headless.sh dbus-run-session -- meson test -C build --print-errorlogs plugin-api plugin-features plugin-contract plugin-controls
```

Use the [Meson registrations](../tests/meson.build) to find a test's arguments, schema directory, plugin paths and platform conditions. Keep GUI tests serial on a shared display. Use the build tree's binary and schema, a unique application ID and [throwaway folders](../tests/throwaway.py) for mutable data. Isolate HOME and XDG paths that the scenario writes. Use memory-backed settings for transient state or a temporary keyfile backend when a restart or a second process has to see a change.

## Choose the test by what needs proving

| Change | Start here | Evidence |
| --- | --- | --- |
| Parsing, profiles, key mappings or themes | [C units](../tests/test-units.c), [theme tests](../tests/test-theme.c) | Check the value, error or round trip directly. Include boundary inputs. |
| Launch, forwarding, tabs or splits | [smoke](../tests/smoke.py), [layout](../tests/layout.py) | Verify the receiving instance, exit status, new child or surviving shell. D-Bus actions exercise the action path. |
| Keyboard, pointer, paste or focus | [keys-and-bell](../tests/keys_and_bell.py), [paste](../tests/paste.py), [selection](../tests/selection.py), [focus](../tests/focus.py) | Deliver the actual gesture. Check the correct program received the expected bytes, once, and that cancellation delivered nothing. |
| Plugin API, UI or unloading | [plugin driver](../tests/plugin_driver.py), [API tests](../tests/plugin_api.py), [C contract](../tests/plugin-c/contract.c), [controls probe](../tests/plugin-py/controls/controls.py) | Check load, action, effect, unload and re-enable. Verify that old handlers and controls disappear. |
| File browser or SSH | [ssh-command](../tests/ssh_command.py), [file-manager-ssh](../tests/file_manager_ssh.py) | Test argument parsing separately. Exercise the integration against the disposable loopback server with fixture keys and files. |
| What programs print | [esctest](../tests/esctest.py), [replay-output](../tests/replay_output.py) | See [Ghostty's tests](#ghosttys-tests). |
| Links, titles, notifications from programs | [security](../tests/security.py), [C units](../tests/test-units.c) | See [Hostile output](#hostile-output). |
| Pending callbacks when a pane closes | [teardown](../tests/teardown.py) | Close the intended terminal while work is pending. Confirm the process stays alive, the surviving pane works and no late callback reaches the closed pane. |

## Check the transition and the result

[waiting.py](../tests/waiting.py) has two kinds of wait. What the scenario needs before its next step is waited for with `wait_for`, `Log.wait` or `Log.then`, which **raise `TimedOut` and so end the test**. What is itself the result is asked with `happens`, `Log.happens` or `Log.follows`, which return whether it came, for a check. `Driver` has `wait_for` and `happens` too. An ignored timeout can leave the terminal focused and allow the next typing assertion to pass even though the menu never opened.

For example, a focus regression test should first prove that the menu opened, then prove that it closed, then send fresh input to the terminal. This pattern belongs inside a test with a focused window, a `Log` instance named `says` and helpers for clicking the menu button and clicking outside the menu.

```python
says.ready()
says.then("menu ready", click_menu_button)
says.then("menu closed", click_outside_menu)
# Now type a fresh token, and check that the intended terminal's child received it:
check("the terminal has the keyboard again", happens(lambda: received() == token))
```

- Do not ignore what `happens` and `follows` return: the `waiting` test fails if one does.
- Use `Log.then` for recurring events. It records the previous count before the action. Use `wait_for` for predicates such as a new PID or a completed write. Keep polling predicates free of clicks and keystrokes so a slow response cannot trigger the action twice.
- Make a required setup failure stop the dependent steps. In a plugin test, use `Driver.check` for independent results, verify `probe done`, and propagate `driver.failures` to the exit status as in [plugin-controls](../tests/plugin_controls.py). A printed failure alone cannot fail a Meson test.
- For terminal output, use a receiver file or a result computed by the child. An echoed command can contain the expected text. For repeated commands, check order, count and target pane. For negative checks, wait for a known completion point before inspecting the receiver.
- For pointer regressions, target a visible item, translate its bounds to the correct surface, and verify focus or selection after the gesture. The [controls probe](../tests/plugin-py/controls/controls.py) shows how to move the pointer after a popover closes. Avoid fixed delays used as proof of readiness.
- Include a negative control. For example, suppress the menu-opening action and confirm the test fails at the opening step. Restore the action and rerun the same selection.

## Ghostty's tests

Ghostty's core is libghostty-vt, which we use unchanged, so its unit tests are not repeated here. What can go wrong is how we use it:

- **esctest** runs a conformance suite for terminals twice: in a bare libghostty-vt terminal ([esctest-windowless](../tests/esctest-windowless.c)) and in a flickterm window. Whatever passes in the first has to pass in the second. Get it once with `scripts/fetch-esctest.sh`; without it the test is skipped. `ESCTEST_INCLUDE=DECSTBM` runs only the tests whose names match. It reads the screen through checksums that flickterm never answers by itself: the test preloads [a library](../tests/esctest-checksums.c) that turns them on.
- **replay-output** shows the inputs that Ghostty's fuzzing kept, in the widget, and selects, resizes and searches after each. It says most in the sanitizer build. To repeat one, pass part of its name: `tests/replay_output.py build/tests/replay-output id_005795`.
- **Keys and the mouse** are tested in gtkghostty (`tests/test_input.py`), with cases from Ghostty's tests; its `docs/GHOSTTY_TESTS.md` says where each is. A new one belongs there.
- **Links** are tested in the units, with all of Ghostty's cases ([ghostty-links.h](../tests/ghostty-links.h)).

A newer libghostty-vt can pass more of esctest: raise `AT_LEAST` in the test then.

## Hostile output

Anything a program or a remote machine prints may be an attack. [security.py](../tests/security.py) prints such things in a real window: links that run something, lie or belong elsewhere, and titles and notifications with markup or without end. [flick-link.c](../src/flick-link.c) decides about addresses and has its cases in the units. Files as images, the title typed back, checksums, memory and disguised pastes are the widget's: gtkghostty's `tests/test_security.py`. New text from a program that reaches a label, tooltip or notification goes through `flick_text_shown()`, and `g_markup_escape_text()` where markup is read.

## Keep CI coverage explicit

Register a new test in [tests/meson.build](../tests/meson.build) or [data/meson.build](../data/meson.build). For a GUI driver, follow a neighboring registration with `suite: 'gui'`, `is_parallel: false`, the appropriate environment and a bounded timeout. Update `TESTS` in [ci_complete.py](../tests/ci_complete.py) for the full Linux configuration. For a new prerequisite, check both the tool list and [CI dependencies](../.github/workflows/ci.yml). An unavailable optional prerequisite can return 77 locally. A required scenario that was never exercised must be visible in the result.

For the complete Linux configuration with plugins enabled, run the following as one block.

```sh
(
  set -e
  python3 tests/ci_complete.py --before build
  tests/run-headless.sh dbus-run-session -- meson test -C build --print-errorlogs --verbose
  python3 tests/ci_complete.py --after build
)
```

The first check compares registered names and required tools. The second checks the last Meson JSON log. Use it immediately after a **full** run. It cannot see an omitted assertion or an ignored timeout inside a passing script. When modifying these checks, run `python3 tests/test_ci_complete.py` and include a deliberately missing or skipped case.

For lifetime changes, repeat the affected tests with the [Linux sanitizer configuration](../.github/workflows/ci.yml) in a separate build directory. Keep critical warnings fatal. Stop and reap only the children the test started, release held input and close temporary services in cleanup even after a failed assertion.

Report the command, platform, display backend, tested cases, skips and remaining gaps. Xvfb exercises X11. Record native Wayland, macOS, Windows and packaged-app coverage separately. Inspect `build/meson-logs/testlog.txt` and `testlog.json` on failure. Use `FLICKTERM_KEEP_TEST_FOLDERS=1` only for local diagnosis. Remove retained folders afterward and redact credentials, keys and terminal contents from shared evidence.
