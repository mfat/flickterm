/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <adwaita.h>

G_BEGIN_DECLS

/* The dialog itself: a sidebar of pages, and search
 * (flick-preferences-sidebar.c). */
#define FLICK_TYPE_PREFERENCES (flick_preferences_get_type ())
G_DECLARE_FINAL_TYPE (FlickPreferences, flick_preferences, FLICK, PREFERENCES, AdwDialog)

/* Add @page, an AdwPreferencesPage with a title and an icon. */
void       flick_preferences_add_page  (FlickPreferences *self,
                                        GtkWidget        *page);
void       flick_preferences_add_toast (FlickPreferences *self,
                                        AdwToast         *toast);

/* The preferences dialog over @settings: Appearance (style, light and dark
 * themes, font, cursor) and Behavior (closing, scrollback, startup). */
AdwDialog *flick_preferences_new (GSettings *settings);

/* The Profiles page (flick-preferences-profiles.c). */
GtkWidget *flick_preferences_profiles_page (GSettings *settings);

/* The Shortcuts page (flick-preferences-shortcuts.c). */
GtkWidget *flick_preferences_shortcuts_page (GSettings        *settings,
                                             FlickPreferences *dialog);

G_END_DECLS
