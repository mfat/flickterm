/* SPDX-License-Identifier: GPL-3.0-or-later */
/* How terminals look, from the settings: the Ghostty theme for the current
 * style (a light and a dark one; the style follows the system unless the
 * user picks one), the font, the cursor and the scrollback. One object for
 * the application; every terminal is applied to it and follows "changed". */
#pragma once

#include <gtkghostty.h>

G_BEGIN_DECLS

#define FLICK_TYPE_APPEARANCE (flick_appearance_get_type ())
G_DECLARE_FINAL_TYPE (FlickAppearance, flick_appearance, FLICK, APPEARANCE, GObject)

#define FLICK_DEFAULT_LIGHT_THEME "Adwaita"
#define FLICK_DEFAULT_DARK_THEME "Adwaita Dark"

/* The application's (made on first use). */
FlickAppearance *flick_appearance_get_default (void);

/* Give @terminal the current look. */
void             flick_appearance_apply       (FlickAppearance    *self,
                                               GtkGhosttyTerminal *terminal);

/* The current look with a profile's font and themes over it (empty
 * strings: the global ones). */
void             flick_appearance_apply_profile (FlickAppearance    *self,
                                                 GtkGhosttyTerminal *terminal,
                                                 const char         *font,
                                                 const char         *theme_light,
                                                 const char         *theme_dark);

/* The window colours on another display too (the dropdown through XWayland). */
void             flick_appearance_add_display (FlickAppearance    *self,
                                               GdkDisplay         *display);

G_END_DECLS
