# Unsafe paste confirmation review

Reviewed commit `258a55a01e0dbdfb1cd4f4ea65006038914fe42d`.

## P1 — Closing a pane during a clipboard read can leave a dangling pointer

The [clipboard read](https://github.com/mfat/flickterm/blob/258a55a01e0dbdfb1cd4f4ea65006038914fe42d/vendor/gtkghostty/src/gtk-ghostty-terminal.c#L2513-L2529) retains the terminal until completion. The [unsafe-paste handler](https://github.com/mfat/flickterm/blob/258a55a01e0dbdfb1cd4f4ea65006038914fe42d/src/flick-pane.c#L732) receives an unowned pane pointer. Pane disposal disconnects handlers on the PTY but leaves this terminal handler connected.

If the pane closes before the clipboard returns multiline text, the terminal can emit the signal and the handler can access a freed pane. The reference taken when opening the dialog comes too late.

Use `g_signal_connect_object()` to disconnect the handler when the pane is destroyed. Add a regression test that delays clipboard delivery, closes the pane, and then completes the read. Check that no dialog opens and the application remains responsive.

## Verification

The headless paste integration test passed. It does not exercise the pending-read lifetime issue, which was identified by source inspection.
