/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The dropdown terminal: a window along the top of the screen that a
 * hotkey (flick-hotkey.c) or `flickterm --dropdown` shows and hides; its
 * terminals stay while it is hidden. Placed at the top: on X11, Windows,
 * macOS and Wayland compositors with layer-shell directly; on Wayland
 * without it (GNOME) as a see-through full-screen overlay, or through
 * XWayland ("dropdown-wayland-placement"). */
#pragma once

#include "flick-application.h"

G_BEGIN_DECLS

/* Show it (made on first use), or hide it if it is in front. */
void         flick_dropdown_toggle     (FlickApplication *app);
void         flick_dropdown_toggle_with_token (FlickApplication *app,
                                               const char       *token);
FlickWindow *flick_dropdown_get_window (void);

G_END_DECLS
