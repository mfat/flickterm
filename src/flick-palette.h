/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The command palette, as Ghostty's: a search over the actions that can be
 * done now (with their shortcuts), the open terminals, profiles and styles. */
#pragma once

#include "flick-window.h"

G_BEGIN_DECLS

/* Open it over @window, whose active terminal the actions are for. */
void flick_palette_show (FlickWindow *window);

G_END_DECLS
