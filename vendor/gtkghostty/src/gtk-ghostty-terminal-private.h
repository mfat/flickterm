/* SPDX-License-Identifier: LGPL-2.1-or-later
 * Copyright 2026 mFat <newmfat@gmail.com> and the gtkghostty contributors
 */
/* What GtkGhosttyPty tells the terminal it is attached to. Private. */
#pragma once

#include "gtk-ghostty-terminal.h"

G_BEGIN_DECLS

/* From a handler of "input": the program did not get these bytes. */
void gtk_ghostty_terminal_refuse_input (GtkGhosttyTerminal *self);

G_END_DECLS
