/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

/* The preferences dialog over @settings: Appearance (style, light and dark
 * themes, font, cursor) and Behavior (closing, scrollback, startup). */
AdwDialog *flick_preferences_new (GSettings *settings);

/* The Profiles page (flick-preferences-profiles.c). */
GtkWidget *flick_preferences_profiles_page (GSettings *settings);

/* The Shortcuts page (flick-preferences-shortcuts.c). */
GtkWidget *flick_preferences_shortcuts_page (GSettings            *settings,
                                             AdwPreferencesDialog *dialog);

G_END_DECLS
