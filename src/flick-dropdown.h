/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The dropdown terminal: a window along the top of the screen that a
 * hotkey (flick-hotkey.c) or `flickterm --dropdown` shows and hides; its
 * terminals stay while it is hidden. Placed at the top on X11, Windows and
 * Wayland compositors with layer-shell; elsewhere (GNOME on Wayland,
 * macOS) wherever the system puts it. */
#pragma once

#include "flick-application.h"

G_BEGIN_DECLS

/* Show it (made on first use), or hide it if it is in front. */
void         flick_dropdown_toggle     (FlickApplication *app);
FlickWindow *flick_dropdown_get_window (void);

G_END_DECLS
