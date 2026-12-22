/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Plugins (libpeas 2; C and Python): found in the user's data directory
 * (flickterm/plugins) and flickterm's own; the "enabled-plugins" setting
 * says which run. Nothing is loaded at start unless a plugin is enabled.
 * Without libpeas (the "plugins" build option off) these do nothing. */
#pragma once

#include "flick-application.h"

G_BEGIN_DECLS

/* Implement the plugin API (flickterm-plugin.h) with flickterm's windows. */
void       flick_plugins_set_host (void);

/* Start the plugin engine if a plugin is enabled (or @force), and follow
 * the setting from then on. */
void       flick_plugins_start    (FlickApplication *app,
                                   gboolean          force);
/* Give @window its plugins' addins (if the engine runs). */
void       flick_plugins_attach   (FlickWindow      *window);
/* The engine as a list of plugin infos, or NULL without libpeas. Starts it. */
GListModel *flick_plugins_get_list (FlickApplication *app);
/* Turn a plugin on or off (by module name). FALSE if that did not work. */
gboolean   flick_plugins_set_enabled (FlickApplication *app,
                                      const char       *module,
                                      gboolean          enabled);

/* Preferences > Plugins, or NULL without libpeas. */
GtkWidget *flick_plugins_preferences_page (FlickApplication *app);

G_END_DECLS
