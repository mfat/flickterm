# Startup: where the time goes

Measured 2026-12-21 with `FLICKTERM_STARTUP_TIME=1`, which prints each step
(`flick_startup_step()`) and, for every window, the time from being asked
for to its first painted frame. Numbers are from Xvfb (no GPU, software
rendering): absolute times on a desktop are lower, the proportions hold.

## A cold start (no instance running)

| Step | ms |
|---|---|
| `main()` to GTK start-up | 3 |
| GTK and libadwaita initialised | ~400 |
| window and tab built, shell started | ~30 |
| window realized | ~150–190 |
| first frame | ~230 |

Of the ~400 ms, `gtk_init()` is ~100 and **`adw_init()` ~130–280**
(measured alone in a minimal program). Not the portals
(`ADW_DISABLE_PORTAL`, `GDK_DEBUG=no-portals`: no change) and not fonts
(fontconfig and Pango are ready after `gtk_init()`). The renderer matters
for the first frame (cairo was ~300 ms faster on Xvfb, where GL is
software; not a reason to change the default on real GPUs). Profiling
inside `adw_init()` was not possible here (`perf_event_paranoid` 4).

flickterm's own code is ~30 ms of it: the toolkit is the cost, so the way
to an instant window is not to pay it per window.

## Running instance

- A launch handed to a running instance (D-Bus or the macOS socket): the
  launching process exits as soon as the instance has the command line.
- Background mode (`run-in-background`, opt-in; `--background` at login):
  the instance outlives its windows and keeps a **spare window**: built,
  realized, its shell started in the home directory, and its renderer
  warmed by drawing a small offscreen scene (shaders, glyph cache). A
  desktop launch or New Window shows it.

| Window shown after being asked for | ms |
|---|---|
| first window, background instance, no spare | ~400 |
| first window, spare without warmed renderer | ~310 |
| first window, spare with warmed renderer | ~150 |
| later windows (spare) | ~25–30 |
| later windows, launched with a directory or command (no spare) | ~60–90 |

## Not done (yet)

- Anything inside `adw_init()`: libadwaita's own start-up.
- The first window of a cold start: everything above is about not having a
  cold start.
