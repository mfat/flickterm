/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The dropdown terminal's slide, down when it is shown and up when it is
 * put away. The terminals keep their size throughout, so text never wraps
 * anew and programs are not told of a resize. How, by platform:
 *
 *  - KDE on Wayland: KWin does it (org_kde_kwin_slide);
 *  - other Wayland compositors with layer-shell: the panel's top margin;
 *  - see-through windows (GNOME's overlay, macOS): the content moves inside
 *    the window (flick_window_set_slide());
 *  - X11 and Windows: the window is uncovered from the top (its shape), as
 *    moving it off the top could show it on a monitor above.
 *
 * None when the desktop asks for no animations. */
#pragma once

#include "flick-window.h"

G_BEGIN_DECLS

/* Once, for a new dropdown window. Showing the window slides it down. */
void     flick_slide_setup      (FlickWindow *window);
/* Before the window is shown, after it was placed. */
void     flick_slide_prepare    (FlickWindow *window);
/* Slide up, then hide the window. */
void     flick_slide_hide       (FlickWindow *window);
/* On its way up: turn around. FALSE if it was not. */
gboolean flick_slide_turn_back  (FlickWindow *window);
/* On its way down. */
gboolean flick_slide_is_opening (FlickWindow *window);

G_END_DECLS
