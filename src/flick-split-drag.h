/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "flick-tab.h"

G_BEGIN_DECLS

/* Moving a split with the mouse: dragged by @handle, its header's title, to a
 * side of another one in its tab. @leaf is a FlickPane or a FlickGuest, whose
 * class draws where a drop would put the dragged one. */
void flick_split_drag_setup    (GtkWidget   *leaf,
                                GtkWidget   *handle);
void flick_split_drag_snapshot (GtkWidget   *leaf,
                                GtkSnapshot *snapshot);

G_END_DECLS
