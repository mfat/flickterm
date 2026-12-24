/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Theme previews for Preferences: a card with the light and the dark theme
 * as small terminals (sample output and the 16 colors), following the
 * settings; and a list item factory that shows each theme with a swatch. */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

GtkWidget          *flick_theme_button_new         (GSettings *settings);
GtkWidget          *flick_theme_preview_new        (GSettings *settings);
GtkListItemFactory *flick_theme_swatch_factory_new (void);

G_END_DECLS
