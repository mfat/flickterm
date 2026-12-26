/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Plugins (libpeas 2; C and Python): found in the user's data directory
 * (flickterm/plugins) and flickterm's own; the "enabled-plugins" setting
 * says which run. Nothing is loaded at start unless a plugin is enabled.
 * Without libpeas (the "plugins" build option off) these do nothing. */
#pragma once

#include "flick-application.h"
#include "flick-preferences.h"

G_BEGIN_DECLS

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

/* An error in a Python plugin's code, which goes on: @files are those of the
 * code that ran, the innermost first. The user is told once for a plugin,
 * and can turn it off there; again only after it was off. */
void       flick_plugins_failed   (FlickApplication   *app,
                                   const char * const *files);

/* The user closed a tab with a plugin's @widget. */
void       flick_plugins_tab_closed (GtkWidget *widget);
/* Look for plugins again: new ones appear in the list. (The code of one that
 * has run is not read again.) */
void       flick_plugins_rescan   (void);

/* Why a plugin cannot run; @what gets the plugin that is missing or broken. */
typedef enum {
  FLICK_PLUGIN_FINE,
  FLICK_PLUGIN_FAILED,           /* its code, or no Python */
  FLICK_PLUGIN_TOO_NEW,          /* for a newer flickterm */
  FLICK_PLUGIN_NEEDS_MISSING,
  FLICK_PLUGIN_NEEDS_BROKEN,
} FlickPluginProblem;
FlickPluginProblem flick_plugins_get_problem (const char  *module,
                                              char       **what);

/* The settings of a plugin that runs, or NULL if it has none. */
gboolean   flick_plugins_has_preferences    (const char *module);
GtkWidget *flick_plugins_create_preferences (const char *module);

/* Preferences > Plugins (flick-preferences-plugins.c), or NULL without
 * libpeas. */
GtkWidget *flick_preferences_plugins_page (FlickApplication *app,
                                           FlickPreferences *window);

G_END_DECLS
