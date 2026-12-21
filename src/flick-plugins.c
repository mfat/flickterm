/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>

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

static void
host_send_text (GtkWindow *window, const char *text)
{
  FlickPane *pane = FLICK_IS_WINDOW (window) ? flick_window_get_active_pane (FLICK_WINDOW (window)) : NULL;
  if (pane != NULL && text != NULL)
    gtk_ghostty_terminal_paste_text (flick_pane_get_terminal (pane), text);
}

static const FlicktermPluginHost host = {
  .add_panel = host_add_panel,
  .remove_panel = host_remove_panel,
  .add_tab = host_add_tab,
  .get_active_directory = host_get_active_directory,
  .get_active_terminal = host_get_active_terminal,
  .send_text = host_send_text,
};

void
flick_plugins_set_host (void)
{
  flickterm_plugin_host_set (&host);
}

#ifdef HAVE_PLUGINS

#include <libpeas.h>

static PeasEngine *engine;

/* @path under PREFIX, moved to where flickterm actually is (an AppImage, or
 * any relocated copy): <prefix>/bin/flickterm decides. */
static char *
installed_path (const char *path)
{
#if defined(G_OS_WIN32) || defined(__linux__)
# ifdef G_OS_WIN32
  /* The folder above bin\, wherever the installer put it. */
  g_autofree char *prefix = g_win32_get_package_installation_directory_of_module (NULL);
# else
  g_autofree char *exe = g_file_read_link ("/proc/self/exe", NULL);
  g_autofree char *bin = exe != NULL ? g_path_get_dirname (exe) : NULL;
  g_autofree char *prefix = bin != NULL ? g_path_get_dirname (bin) : NULL;
# endif

  if (prefix != NULL && g_str_has_prefix (path, PREFIX) && g_strcmp0 (prefix, PREFIX) != 0)
    {
      g_autofree char *moved = g_strconcat (prefix, path + strlen (PREFIX), NULL);
      if (g_file_test (moved, G_FILE_TEST_IS_DIR))
        return g_steal_pointer (&moved);
    }
#endif
  return g_strdup (path);
}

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
on_window_destroy (GtkWidget *window, PeasExtensionSet *set)
{
  peas_extension_set_foreach (set, addin_unload, window);
}

void
flick_plugins_attach (FlickWindow *window)
{
  PeasExtensionSet *set;

  if (engine == NULL || g_object_get_data (G_OBJECT (window), "flick-addins") != NULL)
    return;
  set = peas_extension_set_new (engine, FLICKTERM_TYPE_WINDOW_ADDIN, NULL);
  g_object_set_data_full (G_OBJECT (window), "flick-addins", set, g_object_unref);
  peas_extension_set_foreach (set, addin_load, window);   /* already loaded plugins */
  g_signal_connect (set, "extension-added", G_CALLBACK (addin_load), window);
  g_signal_connect (set, "extension-removed", G_CALLBACK (addin_unload), window);
  g_signal_connect (window, "destroy", G_CALLBACK (on_window_destroy), set);
}

void
flick_plugins_start (FlickApplication *app,
                     gboolean          force)
{
  GSettings *settings = flick_application_get_settings (app);
  g_auto (GStrv) enabled = settings != NULL ? g_settings_get_strv (settings, "enabled-plugins") : NULL;
  g_autofree char *user_dir = NULL;
  g_autofree char *typelibs = NULL;
  g_autofree char *typelib_dir = installed_path (PRIVATE_TYPELIB_DIR);
  g_autofree char *plugins_dir = installed_path (PLUGINS_DIR);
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

void
flick_plugins_set_enabled (FlickApplication *app,
                           const char       *module,
                           gboolean          enabled)
{
  PeasPluginInfo *info;

  flick_plugins_start (app, TRUE);
  info = peas_engine_get_plugin_info (engine, module);
  if (info == NULL)
    return;
  if (enabled)
    peas_engine_load_plugin (engine, info);
  else
    peas_engine_unload_plugin (engine, info);
}

/* Preferences > Plugins: a switch per plugin. */
static void
on_plugin_switch (AdwSwitchRow *row, GParamSpec *pspec, FlickApplication *app)
{
  flick_plugins_set_enabled (app, g_object_get_data (G_OBJECT (row), "flick-module"),
                             adw_switch_row_get_active (row));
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
  adw_preferences_group_set_description (ADW_PREFERENCES_GROUP (group),
    _("In C or Python, from ~/.local/share/flickterm/plugins and flickterm's own"));
  for (guint i = 0; list != NULL && i < g_list_model_get_n_items (list); i++)
    {
      g_autoptr (PeasPluginInfo) info = g_list_model_get_item (list, i);
      GtkWidget *row;

      if (peas_plugin_info_is_hidden (info) || peas_plugin_info_is_builtin (info))
        continue;
      row = adw_switch_row_new ();
      adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), peas_plugin_info_get_name (info));
      adw_action_row_set_subtitle (ADW_ACTION_ROW (row), peas_plugin_info_get_description (info));
      adw_switch_row_set_active (ADW_SWITCH_ROW (row), peas_plugin_info_is_loaded (info));
      g_object_set_data_full (G_OBJECT (row), "flick-module", g_strdup (peas_plugin_info_get_module_name (info)),
                              g_free);
      g_signal_connect (row, "notify::active", G_CALLBACK (on_plugin_switch), app);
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
void flick_plugins_set_enabled (FlickApplication *app, const char *module, gboolean enabled) {}

#endif
