/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A terminal's context menu (right click, Menu, Shift+F10) and its links:
 * OSC 8 links and plain URLs are underlined under the pointer and open
 * with Ctrl+click, or from the menu. */
#pragma once

#include <gtkghostty.h>

G_BEGIN_DECLS

void flick_pane_menu_attach (GtkWidget          *pane,
                             GtkGhosttyTerminal *terminal);

G_END_DECLS
