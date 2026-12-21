/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Ghostty themes: "key = value" lines (background, foreground, cursor-color,
 * palette = N=#rrggbb, ...). Found by name in the user's theme directories
 * (~/.config/flickterm/themes, then ~/.config/ghostty/themes, as Ghostty
 * looks), then among the 907 bundled ones (iTerm2-Color-Schemes, compiled
 * in as a GResource: data/themes/themes.txt). */
#pragma once

#include <gdk/gdk.h>

G_BEGIN_DECLS

typedef struct {
  char *name;
  GdkRGBA foreground, background, cursor;
  gboolean has_foreground, has_background, has_cursor;
  GdkRGBA palette[256];
  gsize palette_size;        /* entries set from the start: usually 16 */
} FlickTheme;

/* Parse a theme's text. Unknown keys are ignored (Ghostty's are many). */
FlickTheme *flick_theme_parse (const char *name,
                               const char *text,
                               gssize      length);
/* The theme called @name, or NULL. */
FlickTheme *flick_theme_load  (const char *name);
void        flick_theme_free  (FlickTheme *theme);

/* Every theme's name, the user's and the bundled, sorted, without repeats. */
GStrv       flick_theme_list  (void);

/* The background is dark (for the window's own style next to it). */
gboolean    flick_theme_is_dark (const FlickTheme *theme);

G_DEFINE_AUTOPTR_CLEANUP_FUNC (FlickTheme, flick_theme_free)

G_END_DECLS
