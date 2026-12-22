/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Preferences > Plugins: a switch per plugin, which shows whether it runs
 * and not only what was asked for, its settings and details, and the
 * catalog of reviewed plugins to install from. */
#include "config.h"

#include <glib/gi18n.h>

#include "flick-plugin-catalog.h"
#include "flick-plugins.h"
#include "flickterm-plugin.h"

#ifdef HAVE_PLUGINS

#include <libpeas.h>

typedef struct {
  FlickApplication *app;
  FlickPreferences *window;
  AdwPreferencesPage *page;
  AdwPreferencesGroup *installed;
  AdwPreferencesGroup *more;
  GPtrArray *installed_rows, *more_rows;
  GtkWidget *browse;            /* a button, or a spinner's place */
  GPtrArray *catalog;           /* FlickCatalogPlugin, once loaded */
  GCancellable *cancellable;    /* the page is gone */
} Page;

static void fill_installed (Page *page);
static void fill_more (Page *page);

static void
page_free (gpointer data)
{
  Page *page = data;

  g_cancellable_cancel (page->cancellable);
  g_object_unref (page->cancellable);
  g_ptr_array_unref (page->installed_rows);
  g_ptr_array_unref (page->more_rows);
  g_clear_pointer (&page->catalog, g_ptr_array_unref);
  g_free (page);
}

static PeasPluginInfo *
info_of (Page *page, gpointer row)
{
  return peas_engine_get_plugin_info (PEAS_ENGINE (flick_plugins_get_list (page->app)),
                                      g_object_get_data (G_OBJECT (row), "flick-module"));
}

static gboolean
runs (Page *page, const char *module)
{
  PeasPluginInfo *info = peas_engine_get_plugin_info (PEAS_ENGINE (flick_plugins_get_list (page->app)), module);
  return info != NULL && peas_plugin_info_is_loaded (info);
}

/* The installed ones. */

static char *
problem_text (const char *module)
{
  g_autofree char *what = NULL;

  switch (flick_plugins_get_problem (module, &what))
    {
    case FLICK_PLUGIN_FAILED:        return g_strdup (_("This plugin could not be turned on."));
    case FLICK_PLUGIN_TOO_NEW:       return g_strdup (_("This plugin needs a newer version of Flickterm."));
    /* Translators: %s is the name of another plugin */
    case FLICK_PLUGIN_NEEDS_MISSING: return g_strdup_printf (_("This plugin needs “%s”, which is not installed."), what);
    case FLICK_PLUGIN_NEEDS_BROKEN:  return g_strdup_printf (_("This plugin needs “%s”, which could not be turned on."), what);
    default:                         return NULL;
    }
}

static void on_switch (GtkSwitch *toggle, GParamSpec *pspec, Page *page);

static void
sync_row (Page *page, GtkWidget *row)
{
  PeasPluginInfo *info = info_of (page, row);
  gboolean loaded = info != NULL && peas_plugin_info_is_loaded (info);
  g_autofree char *problem = problem_text (g_object_get_data (G_OBJECT (row), "flick-module"));
  GtkWidget *settings = g_object_get_data (G_OBJECT (row), "flick-settings");
  GtkWidget *toggle = g_object_get_data (G_OBJECT (row), "flick-switch");

  g_signal_handlers_block_by_func (toggle, on_switch, page);
  gtk_switch_set_active (GTK_SWITCH (toggle), loaded);
  g_signal_handlers_unblock_by_func (toggle, on_switch, page);
  if (info != NULL)
    adw_action_row_set_subtitle (ADW_ACTION_ROW (row), !loaded && problem != NULL ? problem
                                                       : peas_plugin_info_get_description (info));
  gtk_widget_set_visible (settings, loaded && flick_plugins_has_preferences (peas_plugin_info_get_module_name (info)));
}

static void
on_switch (GtkSwitch *toggle, GParamSpec *pspec, Page *page)
{
  GtkWidget *row = gtk_widget_get_ancestor (GTK_WIDGET (toggle), ADW_TYPE_ACTION_ROW);
  gboolean enabled = gtk_switch_get_active (toggle);

  if (!flick_plugins_set_enabled (page->app, g_object_get_data (G_OBJECT (row), "flick-module"), enabled))
    {
      sync_row (page, row);
      if (!enabled)
        flick_preferences_add_toast (page->window, adw_toast_new (_("This plugin could not be turned off")));
    }
}

/* A plugin has gone on or off, perhaps with another that needs it; its
 * application addin, which has the settings, too. */
static void
on_plugin_changed (PeasEngine *engine, PeasPluginInfo *info, GtkWidget *widget)
{
  Page *page = g_object_get_data (G_OBJECT (widget), "flick-plugins-page");

  for (guint i = 0; i < page->installed_rows->len; i++)
    if (g_object_get_data (page->installed_rows->pdata[i], "flick-module") != NULL)
      sync_row (page, page->installed_rows->pdata[i]);
}

static void
on_settings (GtkButton *button, Page *page)
{
  PeasPluginInfo *info = info_of (page, button);
  GtkWidget *content = info != NULL ? flick_plugins_create_preferences (peas_plugin_info_get_module_name (info)) : NULL;
  AdwDialog *dialog;
  GtkWidget *view;

  if (content == NULL)
    return;
  dialog = adw_dialog_new ();
  view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), adw_header_bar_new ());
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), content);
  adw_dialog_set_title (dialog, peas_plugin_info_get_name (info));
  adw_dialog_set_child (dialog, view);
  adw_dialog_set_content_width (dialog, 480);
  adw_dialog_present (dialog, GTK_WIDGET (page->window));
  g_debug ("plugin settings: %s", peas_plugin_info_get_module_name (info));
}

static void
on_details_response (AdwAlertDialog *dialog, const char *response, Page *page)
{
  PeasPluginInfo *info = info_of (page, dialog);
  const char *module = g_object_get_data (G_OBJECT (dialog), "flick-module");

  if (g_str_equal (response, "website") && info != NULL)
    {
      g_autoptr (GtkUriLauncher) launcher = gtk_uri_launcher_new (peas_plugin_info_get_website (info));
      gtk_uri_launcher_launch (launcher, GTK_WINDOW (page->window), NULL, NULL, NULL);
    }
  else if (g_str_equal (response, "remove"))
    {
      g_autoptr (GError) error = NULL;

      if (info != NULL && peas_plugin_info_is_loaded (info))
        flick_plugins_set_enabled (page->app, module, FALSE);
      if (!flick_plugin_catalog_remove (module, &error))
        g_message ("plugin %s: %s", module, error->message);
      flick_plugins_rescan ();
      fill_installed (page);
      fill_more (page);
    }
}

static void
on_details (GtkButton *button, Page *page)
{
  PeasPluginInfo *info = info_of (page, button);
  g_autoptr (GString) body = g_string_new (NULL);
  g_autofree char *from_catalog = NULL;
  const char * const *authors;
  const char * const *needs;
  AdwDialog *dialog;

  if (info == NULL)
    return;
  authors = peas_plugin_info_get_authors (info);
  needs = peas_plugin_info_get_dependencies (info);
  if (peas_plugin_info_get_description (info) != NULL)
    g_string_append_printf (body, "%s\n\n", peas_plugin_info_get_description (info));
  if (peas_plugin_info_get_version (info) != NULL)
    g_string_append_printf (body, _("Version: %s"), peas_plugin_info_get_version (info));
  if (authors != NULL && authors[0] != NULL)
    {
      g_autofree char *names = g_strjoinv (", ", (char **) authors);
      g_string_append (body, body->len > 0 && body->str[body->len - 1] != '\n' ? "\n" : "");
      g_string_append_printf (body, _("By: %s"), names);
    }
  if (needs != NULL && needs[0] != NULL)
    {
      g_autofree char *names = g_strjoinv (", ", (char **) needs);
      g_string_append (body, body->len > 0 && body->str[body->len - 1] != '\n' ? "\n" : "");
      g_string_append_printf (body, _("Needs: %s"), names);
    }
  dialog = adw_alert_dialog_new (peas_plugin_info_get_name (info), g_strstrip (body->str));
  g_object_set_data_full (G_OBJECT (dialog), "flick-module", g_strdup (peas_plugin_info_get_module_name (info)), g_free);
  from_catalog = flick_plugin_catalog_get_installed (peas_plugin_info_get_module_name (info));
  if (from_catalog != NULL)
    {
      adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "remove", _("_Remove"));
      adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "remove", ADW_RESPONSE_DESTRUCTIVE);
    }
  if (peas_plugin_info_get_website (info) != NULL)
    adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "website", _("_Website"));
  adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "close", _("_Close"));
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "close");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "close");
  g_signal_connect (dialog, "response", G_CALLBACK (on_details_response), page);
  adw_dialog_present (dialog, GTK_WIDGET (page->window));
  g_debug ("plugin details: %s", peas_plugin_info_get_module_name (info));
}

static GtkWidget *
row_button (Page *page, GtkWidget *row, const char *icon, const char *tooltip, GCallback clicked)
{
  GtkWidget *button = gtk_button_new_from_icon_name (icon);

  gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
  gtk_widget_add_css_class (button, "flat");
  gtk_widget_set_tooltip_text (button, tooltip);
  g_object_set_data_full (G_OBJECT (button), "flick-module",
                          g_strdup (g_object_get_data (G_OBJECT (row), "flick-module")), g_free);
  g_signal_connect (button, "clicked", clicked, page);
  adw_action_row_add_suffix (ADW_ACTION_ROW (row), button);
  return button;
}

static void
add_row (AdwPreferencesGroup *group, GPtrArray *rows, GtkWidget *row)
{
  adw_preferences_group_add (group, row);
  g_ptr_array_add (rows, row);
}

static void
clear_rows (AdwPreferencesGroup *group, GPtrArray *rows)
{
  for (guint i = 0; i < rows->len; i++)
    adw_preferences_group_remove (group, rows->pdata[i]);
  g_ptr_array_set_size (rows, 0);
}

static GtkWidget *
text_row (const char *title)
{
  GtkWidget *row = adw_action_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), title);
  return row;
}

/* One whose files are gone stays in the engine's list. */
static gboolean
is_there (PeasPluginInfo *info)
{
  g_autoptr (GDir) dir = g_dir_open (peas_plugin_info_get_module_dir (info), 0, NULL);
  const char *name;

  while (dir != NULL && (name = g_dir_read_name (dir)) != NULL)
    if (g_str_has_suffix (name, ".plugin"))
      return TRUE;
  return FALSE;
}

static void
fill_installed (Page *page)
{
  GListModel *list = flick_plugins_get_list (page->app);

  clear_rows (page->installed, page->installed_rows);
  for (guint i = 0; i < g_list_model_get_n_items (list); i++)
    {
      g_autoptr (PeasPluginInfo) info = g_list_model_get_item (list, i);
      const char *module = peas_plugin_info_get_module_name (info);
      GtkWidget *row, *toggle;

      if (peas_plugin_info_is_hidden (info) || peas_plugin_info_is_builtin (info) || !is_there (info))
        continue;
      row = adw_action_row_new ();
      adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);   /* names as they are */
      adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), peas_plugin_info_get_name (info));
      g_object_set_data_full (G_OBJECT (row), "flick-module", g_strdup (module), g_free);
      g_object_set_data (G_OBJECT (row), "flick-settings",
                         row_button (page, row, "emblem-system-symbolic", _("Settings"), G_CALLBACK (on_settings)));
      row_button (page, row, "help-about-symbolic", _("Details"), G_CALLBACK (on_details));
      /* Last, where switches are (AdwSwitchRow would have it before the buttons). */
      toggle = gtk_switch_new ();
      gtk_widget_set_valign (toggle, GTK_ALIGN_CENTER);
      gtk_accessible_update_property (GTK_ACCESSIBLE (toggle), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                      peas_plugin_info_get_name (info), -1);
      g_signal_connect (toggle, "notify::active", G_CALLBACK (on_switch), page);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), toggle);
      adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), toggle);
      g_object_set_data (G_OBJECT (row), "flick-switch", toggle);
      sync_row (page, row);
      add_row (page->installed, page->installed_rows, row);
    }
  if (page->installed_rows->len == 0)
    add_row (page->installed, page->installed_rows, text_row (_("No plugins found")));
  g_debug ("plugins listed: %u", page->installed_rows->len);
}

/* The catalog. */

typedef struct {
  Page *page;
  char *module;
  gboolean ran;                /* its old code runs until the next start */
} Install;

static void
on_installed (GObject *source, GAsyncResult *result, gpointer data)
{
  Install *install = data;
  g_autoptr (GError) error = NULL;
  gboolean done = flick_plugin_catalog_install_finish (result, &error);

  if (!g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED)
      && !g_cancellable_is_cancelled (g_task_get_cancellable (G_TASK (result))))
    {
      Page *page = install->page;

      if (done)
        {
          g_debug ("plugin installed: %s", install->module);
          flick_plugins_rescan ();
          if (install->ran)
            flick_preferences_add_toast (page->window, adw_toast_new (_("Restart Flickterm to use the new version")));
          else
            flick_plugins_set_enabled (page->app, install->module, TRUE);
          fill_installed (page);
        }
      else
        {
          g_message ("plugin %s: not installed: %s", install->module, error->message);
          flick_preferences_add_toast (page->window, adw_toast_new (_("The plugin could not be installed")));
        }
      fill_more (page);
    }
  g_free (install->module);
  g_free (install);
}

static void
on_install (GtkButton *button, Page *page)
{
  const char *module = g_object_get_data (G_OBJECT (button), "flick-module");

  for (guint i = 0; page->catalog != NULL && i < page->catalog->len; i++)
    {
      const FlickCatalogPlugin *plugin = page->catalog->pdata[i];
      if (!g_str_equal (plugin->module, module))
        continue;
      Install *install = g_new0 (Install, 1);
      install->page = page;
      install->module = g_strdup (module);
      install->ran = runs (page, module);
      gtk_widget_set_sensitive (GTK_WIDGET (button), FALSE);
      flick_plugin_catalog_install_async (plugin, page->cancellable, on_installed, install);
      return;
    }
}

static void
fill_more (Page *page)
{
  PeasEngine *engine = PEAS_ENGINE (flick_plugins_get_list (page->app));

  clear_rows (page->more, page->more_rows);
  gtk_widget_set_visible (page->browse, page->catalog == NULL);
  if (page->catalog == NULL)
    return;
  for (guint i = 0; i < page->catalog->len; i++)
    {
      const FlickCatalogPlugin *plugin = page->catalog->pdata[i];
      g_autofree char *installed = flick_plugin_catalog_get_installed (plugin->module);
      PeasPluginInfo *info = peas_engine_get_plugin_info (engine, plugin->module);
      gboolean own = installed == NULL && info != NULL && is_there (info);
      gboolean too_new = plugin->api > FLICKTERM_PLUGIN_API_VERSION;
      GtkWidget *row, *button;

      if (own || g_strcmp0 (installed, plugin->version) == 0)
        continue;   /* listed above */
      row = adw_action_row_new ();
      adw_preferences_row_set_use_markup (ADW_PREFERENCES_ROW (row), FALSE);
      adw_preferences_row_set_title (ADW_PREFERENCES_ROW (row), plugin->name);
      adw_action_row_set_subtitle (ADW_ACTION_ROW (row), too_new ? _("This plugin needs a newer version of Flickterm.")
                                                                 : plugin->description);
      button = gtk_button_new_with_label (installed != NULL ? _("Update") : _("Install"));
      gtk_widget_set_valign (button, GTK_ALIGN_CENTER);
      gtk_widget_set_sensitive (button, !too_new);
      g_object_set_data_full (G_OBJECT (button), "flick-module", g_strdup (plugin->module), g_free);
      g_signal_connect (button, "clicked", G_CALLBACK (on_install), page);
      adw_action_row_add_suffix (ADW_ACTION_ROW (row), button);
      adw_action_row_set_activatable_widget (ADW_ACTION_ROW (row), button);
      add_row (page->more, page->more_rows, row);
    }
  if (page->more_rows->len == 0)
    add_row (page->more, page->more_rows, text_row (_("Nothing new to install")));
  g_debug ("catalog listed: %u", page->catalog->len);
}

static void
on_catalog (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (GError) error = NULL;
  GPtrArray *catalog = flick_plugin_catalog_load_finish (result, &error);
  Page *page = data;

  if (g_error_matches (error, G_IO_ERROR, G_IO_ERROR_CANCELLED)
      || g_cancellable_is_cancelled (g_task_get_cancellable (G_TASK (result))))
    {
      g_clear_pointer (&catalog, g_ptr_array_unref);
      return;   /* the page is gone */
    }
  gtk_widget_set_sensitive (page->browse, TRUE);
  if (catalog == NULL)
    {
      g_message ("plugin catalog: %s", error->message);
      flick_preferences_add_toast (page->window, adw_toast_new (_("The list of plugins could not be loaded")));
      return;
    }
  page->catalog = catalog;
  fill_more (page);
}

static void
on_browse (AdwButtonRow *row, Page *page)
{
  gtk_widget_set_sensitive (page->browse, FALSE);
  flick_plugin_catalog_load_async (page->cancellable, on_catalog, page);
}

GtkWidget *
flick_preferences_plugins_page (FlickApplication *app,
                                FlickPreferences *window)
{
  GListModel *list = flick_plugins_get_list (app);
  GtkWidget *widget = adw_preferences_page_new ();
  Page *page = g_new0 (Page, 1);

  page->app = app;
  page->window = window;
  page->page = ADW_PREFERENCES_PAGE (widget);
  page->installed_rows = g_ptr_array_new ();
  page->more_rows = g_ptr_array_new ();
  page->cancellable = g_cancellable_new ();
  page->installed = ADW_PREFERENCES_GROUP (adw_preferences_group_new ());
  page->more = ADW_PREFERENCES_GROUP (adw_preferences_group_new ());
  g_object_set_data_full (G_OBJECT (widget), "flick-plugins-page", page, page_free);
  adw_preferences_page_set_title (page->page, _("Plugins"));
  adw_preferences_page_set_icon_name (page->page, "application-x-addon-symbolic");
  adw_preferences_group_set_title (page->installed, _("Plugins"));
  adw_preferences_group_set_title (page->more, _("More Plugins"));
  page->browse = adw_button_row_new ();
  adw_preferences_row_set_title (ADW_PREFERENCES_ROW (page->browse), _("Browse Plugins"));
  g_signal_connect (page->browse, "activated", G_CALLBACK (on_browse), page);
  adw_preferences_group_add (page->more, page->browse);
  adw_preferences_page_add (page->page, page->installed);
  adw_preferences_page_add (page->page, page->more);

  flick_plugins_rescan ();   /* new ones, without a restart */
  fill_installed (page);
  fill_more (page);
  g_signal_connect_object (list, "load-plugin", G_CALLBACK (on_plugin_changed), widget, G_CONNECT_AFTER);
  g_signal_connect_object (list, "unload-plugin", G_CALLBACK (on_plugin_changed), widget, G_CONNECT_AFTER);
  return widget;
}

#else /* no libpeas */

GtkWidget *flick_preferences_plugins_page (FlickApplication *app, FlickPreferences *window) { return NULL; }

#endif
