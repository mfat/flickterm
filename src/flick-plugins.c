/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>

#include "flick-bundle.h"
#include "flick-plugins.h"
#include "flick-window.h"
#include "flickterm-plugin.h"

/* The API, implemented: plugins hand us GtkWindows, which are ours. */

static void
host_add_panel (GtkWindow *window, GtkWidget *widget, const char *title, const char *icon, FlicktermPanelPosition pos)
{
  if (FLICK_IS_WINDOW (window))
    flick_window_add_panel (FLICK_WINDOW (window), widget, title, icon, pos);
}

static void
host_remove_panel (GtkWindow *window, GtkWidget *widget)
{
  if (FLICK_IS_WINDOW (window))
    flick_window_remove_panel (FLICK_WINDOW (window), widget);
}

static void
host_add_tab (GtkWindow *window, GtkWidget *widget, const char *title)
{
  if (FLICK_IS_WINDOW (window))
    flick_window_add_widget_tab (FLICK_WINDOW (window), widget, title);
}

static char *
host_get_active_directory (GtkWindow *window)
{
  FlickPane *pane = FLICK_IS_WINDOW (window) ? flick_window_get_active_pane (FLICK_WINDOW (window)) : NULL;
  return pane != NULL ? flick_pane_get_directory (pane) : NULL;
}

static GtkWidget *
host_get_active_terminal (GtkWindow *window)
{
  FlickPane *pane = FLICK_IS_WINDOW (window) ? flick_window_get_active_pane (FLICK_WINDOW (window)) : NULL;
  return pane != NULL ? GTK_WIDGET (flick_pane_get_terminal (pane)) : NULL;
}

static gboolean
host_remove_tab (GtkWidget *widget)
{
  return flick_window_remove_widget_tab (widget);
}

static GList *
host_list_terminals (GtkWindow *window)
{
  GList *list = FLICK_IS_WINDOW (window) ? flick_window_get_panes (FLICK_WINDOW (window)) : NULL;

  for (GList *l = list; l != NULL; l = l->next)
    l->data = flick_pane_get_terminal (l->data);
  return list;
}

/* The pane of @terminal while it is open, else NULL: a plugin can hold on to
 * the widget for longer. */
static FlickPane *
pane_of (GtkWidget *terminal)
{
  GtkWidget *pane = GTK_GHOSTTY_IS_TERMINAL (terminal) ? gtk_widget_get_ancestor (terminal, FLICK_TYPE_PANE) : NULL;
  return pane != NULL && gtk_widget_get_root (pane) != NULL ? FLICK_PANE (pane) : NULL;
}

static char *
host_terminal_get_directory (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL ? flick_pane_get_directory (pane) : NULL;
}

static gboolean
host_terminal_send_text (GtkWidget *terminal, const char *text, gboolean run)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL && flick_pane_send_text (pane, text, run);
}

static const FlicktermPluginHost host = {
  .add_panel = host_add_panel,
  .remove_panel = host_remove_panel,
  .add_tab = host_add_tab,
  .get_active_directory = host_get_active_directory,
  .get_active_terminal = host_get_active_terminal,
  .remove_tab = host_remove_tab,
  .list_terminals = host_list_terminals,
  .terminal_get_directory = host_terminal_get_directory,
  .terminal_send_text = host_terminal_send_text,
};

void
flick_plugins_set_host (void)
{
  flickterm_plugin_host_set (&host);
}

#ifdef HAVE_PLUGINS

#include <libpeas.h>

static PeasEngine *engine;

/* A window's addins, and what they were last told. Changes are reported a
 * moment after they happen: once however many steps they took, and when the
 * tabs are whole again. */
typedef struct {
  FlickWindow *window;            /* owns this */
  PeasExtensionSet *set;          /* NULL once the window is destroyed */
  GtkGhosttyTerminal *terminal;   /* weak */
  gboolean had_terminal;          /* @terminal can be gone by now */
  char *directory;
  guint terminal_id, directory_id;
} Addins;

#define DIRECTORY_CHECK_MS 300

static void
addin_load (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer window)
{
  g_debug ("plugin %s: loaded in a window", peas_plugin_info_get_module_name (info));
  flickterm_window_addin_load (FLICKTERM_WINDOW_ADDIN (extension), GTK_WINDOW (window));
}

static void
addin_unload (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer window)
{
  g_debug ("plugin %s: unloaded from a window", peas_plugin_info_get_module_name (info));
  flickterm_window_addin_unload (FLICKTERM_WINDOW_ADDIN (extension), GTK_WINDOW (window));
}

static void
tell_terminal (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer data)
{
  Addins *addins = data;
  if (addins->set != NULL)   /* a plugin before this one can have closed the window */
    flickterm_window_addin_active_terminal_changed (FLICKTERM_WINDOW_ADDIN (extension), GTK_WINDOW (addins->window),
                                                    (GtkWidget *) addins->terminal);
}

static void
tell_directory (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer data)
{
  Addins *addins = data;
  if (addins->set != NULL)
    flickterm_window_addin_active_directory_changed (FLICKTERM_WINDOW_ADDIN (extension),
                                                     GTK_WINDOW (addins->window), addins->directory);
}

/* Call @func for each addin; they and the window outlive it. */
static void
tell (Addins *addins, PeasExtensionSetForeachFunc func)
{
  g_autoptr (FlickWindow) window = g_object_ref (addins->window);
  g_autoptr (PeasExtensionSet) set = addins->set != NULL ? g_object_ref (addins->set) : NULL;

  if (set != NULL)
    peas_extension_set_foreach (set, func, addins);
}

static void
check_directory (gpointer data)
{
  Addins *addins = data;
  FlickPane *pane = flick_window_get_active_pane (addins->window);
  g_autofree char *directory = pane != NULL ? flick_pane_get_directory (pane) : NULL;

  addins->directory_id = 0;
  if (g_strcmp0 (directory, addins->directory) == 0)
    return;
  g_free (addins->directory);
  addins->directory = g_steal_pointer (&directory);
  tell (addins, tell_directory);
}

/* The shell said where it is, or something was printed: without shell
 * integration, the new prompt is all there is to see of a cd. */
static void
on_terminal_activity (Addins *addins)
{
  if (addins->directory_id == 0)
    addins->directory_id = g_timeout_add_once (DIRECTORY_CHECK_MS, check_directory, addins);
}

static void
set_terminal (Addins *addins, GtkGhosttyTerminal *terminal)
{
  if (addins->terminal != NULL)
    g_signal_handlers_disconnect_by_data (addins->terminal, addins);
  g_set_weak_pointer (&addins->terminal, terminal);
  addins->had_terminal = terminal != NULL;
  if (terminal == NULL)
    return;
  g_signal_connect_swapped (terminal, "notify::current-directory-uri", G_CALLBACK (on_terminal_activity), addins);
  g_signal_connect_swapped (terminal, "contents-changed", G_CALLBACK (on_terminal_activity), addins);
}

static void
check_terminal (gpointer data)
{
  Addins *addins = data;
  FlickPane *pane = flick_window_get_active_pane (addins->window);
  GtkGhosttyTerminal *terminal = pane != NULL ? flick_pane_get_terminal (pane) : NULL;
  g_autoptr (FlickWindow) window = g_object_ref (addins->window);   /* and with it @addins */

  addins->terminal_id = 0;
  if (terminal != addins->terminal || addins->had_terminal != (terminal != NULL))
    {
      set_terminal (addins, terminal);
      tell (addins, tell_terminal);
    }
  if (addins->set == NULL)
    return;
  g_clear_handle_id (&addins->directory_id, g_source_remove);
  check_directory (addins);
}

static void
on_active_pane_changed (Addins *addins)
{
  if (addins->terminal_id == 0)
    addins->terminal_id = g_idle_add_once (check_terminal, addins);
}

static void
addins_stop (Addins *addins)
{
  g_clear_handle_id (&addins->terminal_id, g_source_remove);
  g_clear_handle_id (&addins->directory_id, g_source_remove);
  set_terminal (addins, NULL);
}

static void
addins_free (gpointer data)
{
  Addins *addins = data;

  addins_stop (addins);
  g_clear_object (&addins->set);
  g_free (addins->directory);
  g_free (addins);
}

/* Unload once, here: the set would report its addins as removed again when
 * the plugin is turned off, or when the set itself goes. */
static void
addins_unload (Addins *addins)
{
  FlickWindow *window = addins->window;
  g_autoptr (PeasExtensionSet) set = g_steal_pointer (&addins->set);

  if (set == NULL)
    return;
  addins_stop (addins);
  g_signal_handlers_disconnect_by_data (window, addins);
  g_signal_handlers_disconnect_by_data (set, window);
  peas_extension_set_foreach (set, addin_unload, window);
}

/* The window closes. Not "destroy", which comes with the last reference to
 * it: a plugin that keeps one (self.window) would never be unloaded. */
static void
on_window_removed (GtkApplication *app, GtkWindow *removed, FlickWindow *window)
{
  if (removed != GTK_WINDOW (window))
    return;
  g_object_ref (window);   /* the plugin's can be the last */
  addins_unload (g_object_get_data (G_OBJECT (window), "flick-addins"));
  g_object_unref (window);
}

void
flick_plugins_attach (FlickWindow *window)
{
  Addins *addins;

  if (engine == NULL || g_object_get_data (G_OBJECT (window), "flick-addins") != NULL)
    return;
  addins = g_new0 (Addins, 1);
  addins->window = window;
  addins->set = peas_extension_set_new (engine, FLICKTERM_TYPE_WINDOW_ADDIN, NULL);
  g_object_set_data_full (G_OBJECT (window), "flick-addins", addins, addins_free);
  peas_extension_set_foreach (addins->set, addin_load, window);   /* already loaded plugins */
  g_signal_connect (addins->set, "extension-added", G_CALLBACK (addin_load), window);
  g_signal_connect (addins->set, "extension-removed", G_CALLBACK (addin_unload), window);
  g_signal_connect_swapped (window, "active-pane-changed", G_CALLBACK (on_active_pane_changed), addins);
  g_signal_connect_object (gtk_window_get_application (GTK_WINDOW (window)), "window-removed",
                           G_CALLBACK (on_window_removed), window, 0);
  on_active_pane_changed (addins);
}

void
flick_plugins_start (FlickApplication *app,
                     gboolean          force)
{
  GSettings *settings = flick_application_get_settings (app);
  g_auto (GStrv) enabled = settings != NULL ? g_settings_get_strv (settings, "enabled-plugins") : NULL;
  g_autofree char *user_dir = NULL;
  g_autofree char *typelibs = NULL;
  g_autofree char *typelib_dir = flick_bundle_installed_path (PRIVATE_TYPELIB_DIR);
  g_autofree char *plugins_dir = flick_bundle_installed_path (PLUGINS_DIR);
  const char *old_path;

  if (engine != NULL || (!force && (enabled == NULL || enabled[0] == NULL)))
    return;

  /* Python plugins import "Flickterm", whose typelib is flickterm's own:
   * in the build tree (meson devenv sets it) or installed privately. */
  old_path = g_getenv ("GI_TYPELIB_PATH");
  typelibs = old_path != NULL && *old_path != '\0'
             ? g_strconcat (old_path, G_SEARCHPATH_SEPARATOR_S, typelib_dir, NULL)
             : g_strdup (typelib_dir);
  g_setenv ("GI_TYPELIB_PATH", typelibs, TRUE);

  engine = peas_engine_get_default ();
  peas_engine_enable_loader (engine, "python");
  user_dir = g_build_filename (g_get_user_data_dir (), "flickterm", "plugins", NULL);
  peas_engine_add_search_path (engine, user_dir, user_dir);
  peas_engine_add_search_path (engine, plugins_dir, plugins_dir);
  if (settings != NULL)
    g_settings_bind (settings, "enabled-plugins", engine, "loaded-plugins", G_SETTINGS_BIND_DEFAULT);

  for (GList *l = gtk_application_get_windows (GTK_APPLICATION (app)); l != NULL; l = l->next)
    if (FLICK_IS_WINDOW (l->data))
      flick_plugins_attach (l->data);
  g_debug ("plugins: engine started");
}

GListModel *
flick_plugins_get_list (FlickApplication *app)
{
  flick_plugins_start (app, TRUE);
  return G_LIST_MODEL (engine);
}

gboolean
flick_plugins_set_enabled (FlickApplication *app,
                           const char       *module,
                           gboolean          enabled)
{
  PeasPluginInfo *info;
  g_autoptr (GError) error = NULL;

  flick_plugins_start (app, TRUE);
  info = peas_engine_get_plugin_info (engine, module);
  if (info == NULL)
    return FALSE;
  if (enabled ? peas_engine_load_plugin (engine, info) : peas_engine_unload_plugin (engine, info))
    return TRUE;
  peas_plugin_info_is_available (info, &error);
  g_message ("plugin %s: could not be turned %s%s%s", module, enabled ? "on" : "off",
             error != NULL ? ": " : "", error != NULL ? error->message : "");
  return FALSE;
}

/* Preferences > Plugins: a switch per plugin, which shows whether it runs,
 * not only what was asked for. */
static void on_plugin_switch (AdwSwitchRow *row, GParamSpec *pspec, FlickApplication *app);

static void
sync_row (AdwSwitchRow *row)
{
  PeasPluginInfo *info = peas_engine_get_plugin_info (engine, g_object_get_data (G_OBJECT (row), "flick-module"));

  g_signal_handlers_block_matched (row, G_SIGNAL_MATCH_FUNC, 0, 0, NULL, on_plugin_switch, NULL);
  adw_switch_row_set_active (row, info != NULL && peas_plugin_info_is_loaded (info));
  g_signal_handlers_unblock_matched (row, G_SIGNAL_MATCH_FUNC, 0, 0, NULL, on_plugin_switch, NULL);
}

static void
on_plugin_switch (AdwSwitchRow *row, GParamSpec *pspec, FlickApplication *app)
{
  const char *module = g_object_get_data (G_OBJECT (row), "flick-module");
  gboolean enabled = adw_switch_row_get_active (row);

  if (flick_plugins_set_enabled (app, module, enabled))
    return;
  adw_action_row_set_subtitle (ADW_ACTION_ROW (row), enabled ? _("This plugin could not be turned on.")
                                                             : _("This plugin could not be turned off."));
  sync_row (row);
}

/* Also when a plugin goes on or off with another that needs it. */
static void
on_loaded_plugins (PeasEngine *e, GParamSpec *pspec, AdwSwitchRow *row)
{
  sync_row (row);
}

GtkWidget *
flick_plugins_preferences_page (FlickApplication *app)
{
  GListModel *list = flick_plugins_get_list (app);
  GtkWidget *page = adw_preferences_page_new ();
  GtkWidget *group = adw_preferences_group_new ();
  guint shown = 0;

  adw_preferences_page_set_title (ADW_PREFERENCES_PAGE (page), _("Plugins"));
  adw_preferences_page_set_icon_name (ADW_PREFERENCES_PAGE (page), "application-x-addon-symbolic");
  adw_preferences_group_set_title (ADW_PREFERENCES_GROUP (group), _("Plugins"));
  for (guint i = 0; list != NULL && i < g_list_model_get_n_items (list); i++)
    {
      g_autoptr (PeasPluginInfo) info = g_list_model_get_item (list, i);
      GtkWidget *row;

      if (peas_plugin_info_is_hidden (info) || peas_plugin_info_is_builtin (info))
        continue;
      row = adw_switch_row_new ();
      adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);   /* names as they are */
      adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), peas_plugin_info_get_name (info));
      adw_action_row_set_subtitle (ADW_ACTION_ROW (row), peas_plugin_info_get_description (info));
      adw_switch_row_set_active (ADW_SWITCH_ROW (row), peas_plugin_info_is_loaded (info));
      g_object_set_data_full (G_OBJECT (row), "flick-module", g_strdup (peas_plugin_info_get_module_name (info)),
                              g_free);
      g_signal_connect (row, "notify::active", G_CALLBACK (on_plugin_switch), app);
      g_signal_connect_object (engine, "notify::loaded-plugins", G_CALLBACK (on_loaded_plugins), row, 0);
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
      shown++;
    }
  if (shown == 0)
    {
      GtkWidget *row = adw_action_row_new ();
      adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), _("No plugins found"));
      adw_preferences_group_add (ADW_PREFERENCES_GROUP (group), row);
    }
  adw_preferences_page_add (ADW_PREFERENCES_PAGE (page), ADW_PREFERENCES_GROUP (group));
  return page;
}

#else /* no libpeas */

GtkWidget *flick_plugins_preferences_page (FlickApplication *app) { return NULL; }

void flick_plugins_start (FlickApplication *app, gboolean force) {}
void flick_plugins_attach (FlickWindow *window) {}
GListModel *flick_plugins_get_list (FlickApplication *app) { return NULL; }
gboolean flick_plugins_set_enabled (FlickApplication *app, const char *module, gboolean enabled) { return FALSE; }

#endif
