/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include "flick-bundle.h"
#include "flick-plugin-host.h"
#include "flick-program.h"
#include "flick-plugins.h"
#include "flick-plugins-guard.h"
#include "flick-window.h"

#ifdef HAVE_PLUGINS

#include <glib/gi18n.h>
#include <libpeas.h>

static PeasEngine *engine;
static PeasExtensionSet *app_addins;
static GHashTable *failed;   /* module: the notice of an error in it */

/* A window's addins, and what they were last told. Changes are reported a
 * moment after they happen: once however many steps they took, and when the
 * tabs are whole again. */
typedef struct {
  FlickWindow *window;            /* owns this */
  PeasExtensionSet *set;          /* NULL once the window is destroyed */
  GPtrArray *terminals;           /* all they know of, with a reference */
  GPtrArray *seen;                /* all there were since; one can be gone already */
  GtkGhosttyTerminal *terminal;   /* the active one; weak */
  gboolean had_terminal;          /* @terminal can be gone by now */
  char *directory;
  guint terminal_id, directory_id;
} Addins;

#define DIRECTORY_CHECK_MS 300
#define SETTLE_SECONDS 5

/* The plugins that are on are not loaded, as flickterm did not get through
 * that the last time; until the user says so, or changes which are on. */
static gboolean paused;
static gulong paused_changed;
static guint settling;

static void pause_notice (FlickApplication *app, FlickWindow *window);

static gboolean
on_settled (gpointer data)
{
  settling = 0;
  flick_plugins_guard_end ();
  g_debug ("plugins: settled");
  return G_SOURCE_REMOVE;
}

/* Plugins are being loaded, and then have a while to show that they work: a
 * crash can also come from what they do first. */
static void
loading (void)
{
  flick_plugins_guard_begin ();
  g_clear_handle_id (&settling, g_source_remove);
  settling = g_timeout_add_seconds (SETTLE_SECONDS, on_settled, NULL);
}

static void on_panes_changed (Addins *addins);

static void
addin_load (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer window)
{
  FlicktermWindowAddin *addin = FLICKTERM_WINDOW_ADDIN (extension), *before;

  g_debug ("plugin %s: loaded in a window", peas_plugin_info_get_module_name (info));
  flick_plugin_host_begin (addin, window, peas_plugin_info_get_module_name (info), peas_plugin_info_get_name (info));
  before = flick_plugin_host_enter (addin);
  flickterm_window_addin_load (addin, GTK_WINDOW (window));
  flick_plugin_host_enter (before);
  /* It has yet to hear what is there. */
  g_object_set_data (extension, "flick-new", GINT_TO_POINTER (TRUE));
  if (g_object_get_data (window, "flick-addins") != NULL)
    on_panes_changed (g_object_get_data (window, "flick-addins"));
}

static void
addin_unload (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer window)
{
  FlicktermWindowAddin *addin = FLICKTERM_WINDOW_ADDIN (extension), *before;

  if (flickterm_window_addin_get_window (addin) == NULL)
    return;   /* already: ahead of its plugin's application addin */
  g_debug ("plugin %s: unloaded from a window", peas_plugin_info_get_module_name (info));
  before = flick_plugin_host_enter (addin);
  flickterm_window_addin_unload (addin, GTK_WINDOW (window));
  flick_plugin_host_enter (before);
  flick_plugin_host_end (addin);
}

/* What happened, for each addin. */
typedef struct {
  Addins *addins;
  enum { TERMINAL_ADDED, TERMINAL_REMOVED, ACTIVE_TERMINAL, ACTIVE_DIRECTORY } what;
  GtkWidget *terminal;
} Event;

static void
tell_one (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer data)
{
  const Event *event = data;
  FlicktermWindowAddin *addin = FLICKTERM_WINDOW_ADDIN (extension), *before;
  GtkWindow *window = flickterm_window_addin_get_window (addin);

  /* No window: a plugin before this one has closed it. */
  if (window == NULL || g_object_get_data (extension, "flick-new") != NULL)
    return;
  before = flick_plugin_host_enter (addin);
  switch (event->what)
    {
    case TERMINAL_ADDED:
      flickterm_window_addin_terminal_added (addin, window, event->terminal);
      break;
    case TERMINAL_REMOVED:
      flickterm_window_addin_terminal_removed (addin, window, event->terminal);
      break;
    case ACTIVE_TERMINAL:
      flickterm_window_addin_active_terminal_changed (addin, window, event->terminal);
      break;
    case ACTIVE_DIRECTORY:
      flickterm_window_addin_active_directory_changed (addin, window, event->addins->directory);
      break;
    }
  flick_plugin_host_enter (before);
}

/* What is there now, for an addin that has just been loaded. */
static void
tell_new (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer data)
{
  Addins *addins = data;
  g_autoptr (GPtrArray) terminals = g_ptr_array_ref (addins->terminals);
  g_autoptr (GtkWidget) active = addins->terminal != NULL ? g_object_ref (GTK_WIDGET (addins->terminal)) : NULL;

  if (g_object_steal_data (extension, "flick-new") == NULL)
    return;
  for (guint i = 0; i < terminals->len; i++)
    tell_one (set, info, extension, &(Event) { addins, TERMINAL_ADDED, terminals->pdata[i] });
  if (active != NULL)
    tell_one (set, info, extension, &(Event) { addins, ACTIVE_TERMINAL, active });
  if (addins->directory != NULL)
    tell_one (set, info, extension, &(Event) { addins, ACTIVE_DIRECTORY, NULL });
}

/* Tell each addin; they and the window outlive it. */
static void
tell (Addins *addins, int what, gpointer terminal)
{
  g_autoptr (FlickWindow) window = g_object_ref (addins->window);
  g_autoptr (PeasExtensionSet) set = addins->set != NULL ? g_object_ref (addins->set) : NULL;
  g_autoptr (GtkWidget) held = terminal != NULL ? g_object_ref (terminal) : NULL;
  Event event = { addins, what, held };

  if (set != NULL)
    peas_extension_set_foreach (set, tell_one, &event);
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
  tell (addins, ACTIVE_DIRECTORY, NULL);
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
check_terminals (Addins *addins)
{
  g_autoptr (GPtrArray) before = g_steal_pointer (&addins->terminals);
  g_autoptr (GPtrArray) now = g_ptr_array_new_with_free_func (g_object_unref);
  g_autoptr (GPtrArray) seen = g_steal_pointer (&addins->seen);
  g_autoptr (GList) panes = flick_window_get_panes (addins->window);

  for (GList *l = panes; l != NULL; l = l->next)
    g_ptr_array_add (now, g_object_ref (flick_pane_get_terminal (l->data)));
  addins->terminals = g_ptr_array_ref (now);
  addins->seen = g_ptr_array_new_with_free_func (g_object_unref);
  /* Each is reported as added and as removed, however short its life. */
  for (guint i = 0; i < seen->len; i++)
    if (!g_ptr_array_find (before, seen->pdata[i], NULL))
      {
        tell (addins, TERMINAL_ADDED, seen->pdata[i]);
        g_ptr_array_add (before, g_object_ref (seen->pdata[i]));
      }
  for (guint i = 0; i < before->len; i++)
    if (!g_ptr_array_find (now, before->pdata[i], NULL))
      tell (addins, TERMINAL_REMOVED, before->pdata[i]);
}

static void
check_terminal (gpointer data)
{
  Addins *addins = data;
  g_autoptr (FlickWindow) window = g_object_ref (addins->window);   /* and with it @addins */
  FlickPane *pane;
  GtkGhosttyTerminal *terminal;

  addins->terminal_id = 0;
  check_terminals (addins);
  if (addins->set == NULL)
    return;
  pane = flick_window_get_active_pane (addins->window);
  terminal = pane != NULL ? flick_pane_get_terminal (pane) : NULL;
  if (terminal != addins->terminal || addins->had_terminal != (terminal != NULL))
    {
      set_terminal (addins, terminal);
      tell (addins, ACTIVE_TERMINAL, terminal);
      if (addins->set != NULL)
        flick_program_refresh (window);
    }
  if (addins->set == NULL)
    return;
  g_clear_handle_id (&addins->directory_id, g_source_remove);
  check_directory (addins);
  if (addins->set != NULL)
    {
      g_autoptr (PeasExtensionSet) set = g_object_ref (addins->set);
      peas_extension_set_foreach (set, tell_new, addins);
    }
}

static void
on_panes_changed (Addins *addins)
{
  g_autoptr (GList) panes = flick_window_get_panes (addins->window);

  for (GList *l = panes; l != NULL; l = l->next)
    {
      GtkGhosttyTerminal *terminal = flick_pane_get_terminal (l->data);
      if (!g_ptr_array_find (addins->seen, terminal, NULL))
        g_ptr_array_add (addins->seen, g_object_ref (terminal));
    }
  /* Once this change is done, not when all is idle: that can take a while. */
  if (addins->terminal_id == 0)
    addins->terminal_id = g_timeout_add_once (0, check_terminal, addins);
}

static void
addins_stop (Addins *addins)
{
  g_clear_handle_id (&addins->terminal_id, g_source_remove);
  g_clear_handle_id (&addins->directory_id, g_source_remove);
  set_terminal (addins, NULL);
  g_ptr_array_set_size (addins->terminals, 0);
  g_ptr_array_set_size (addins->seen, 0);
}

static void
addins_free (gpointer data)
{
  Addins *addins = data;

  addins_stop (addins);
  g_clear_object (&addins->set);
  g_ptr_array_unref (addins->terminals);
  g_ptr_array_unref (addins->seen);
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
  if (paused)
    pause_notice (FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (window))), window);
  else
    {
      g_auto (GStrv) loaded = peas_engine_dup_loaded_plugins (engine);
      if (loaded[0] != NULL)
        loading ();
    }
  addins = g_new0 (Addins, 1);
  addins->window = window;
  addins->terminals = g_ptr_array_new_with_free_func (g_object_unref);
  addins->seen = g_ptr_array_new_with_free_func (g_object_unref);
  addins->set = peas_extension_set_new (engine, FLICKTERM_TYPE_WINDOW_ADDIN, NULL);
  g_object_set_data_full (G_OBJECT (window), "flick-addins", addins, addins_free);
  peas_extension_set_foreach (addins->set, addin_load, window);   /* already loaded plugins */
  g_signal_connect (addins->set, "extension-added", G_CALLBACK (addin_load), window);
  g_signal_connect (addins->set, "extension-removed", G_CALLBACK (addin_unload), window);
  g_signal_connect_swapped (window, "active-pane-changed", G_CALLBACK (on_panes_changed), addins);
  g_signal_connect_swapped (window, "panes-changed", G_CALLBACK (on_panes_changed), addins);
  g_signal_connect_object (gtk_window_get_application (GTK_WINDOW (window)), "window-removed",
                           G_CALLBACK (on_window_removed), window, 0);
  on_panes_changed (addins);
}

/* A plugin's tab, closed by the user. */
void
flick_plugins_tab_closed (GtkWidget *widget)
{
  FlicktermWindowAddin *addin = flick_plugin_host_forget (widget), *before;
  GtkWindow *window = addin != NULL ? flickterm_window_addin_get_window (addin) : NULL;

  if (window == NULL)
    return;
  before = flick_plugin_host_enter (addin);
  flickterm_window_addin_tab_closed (addin, window, widget);
  flick_plugin_host_enter (before);
}

/* A plugin's application addin: there before the windows' and gone after. */

static void
app_addin_load (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer app)
{
  g_debug ("plugin %s: loaded", peas_plugin_info_get_module_name (info));
  flickterm_app_addin_load (FLICKTERM_APP_ADDIN (extension), app);
}

static void
app_addin_unload (PeasExtensionSet *set, PeasPluginInfo *info, GObject *extension, gpointer app)
{
  for (GList *l = gtk_application_get_windows (app); l != NULL; l = l->next)
    {
      Addins *addins = g_object_get_data (l->data, "flick-addins");
      GObject *addin = addins != NULL && addins->set != NULL ? peas_extension_set_get_extension (addins->set, info) : NULL;
      if (addin != NULL)
        addin_unload (addins->set, info, addin, l->data);
    }
  g_debug ("plugin %s: unloaded", peas_plugin_info_get_module_name (info));
  flickterm_app_addin_unload (FLICKTERM_APP_ADDIN (extension), app);
}

static void
on_shutdown (GApplication *app, gpointer data)
{
  g_autoptr (PeasExtensionSet) set = g_steal_pointer (&app_addins);

  g_clear_handle_id (&settling, g_source_remove);
  flick_plugins_guard_end ();   /* it ends as it should */
  if (set == NULL)
    return;
  g_signal_handlers_disconnect_by_data (set, app);
  peas_extension_set_foreach (set, app_addin_unload, app);
}

static guint
needed_api (PeasPluginInfo *info)
{
  const char *api = peas_plugin_info_get_external_data (info, "Flickterm-Api");
  return api != NULL ? (guint) g_ascii_strtoull (api, NULL, 10) : 1;
}

/* However it is turned on: in Preferences, by the setting, for another. */
static void
on_load_plugin (PeasEngine *e, PeasPluginInfo *info, gpointer data)
{
  if (needed_api (info) <= FLICKTERM_PLUGIN_API_VERSION)
    return;
  g_message ("plugin %s: needs version %u of the plugin interface, this is %d",
             peas_plugin_info_get_module_name (info), needed_api (info), FLICKTERM_PLUGIN_API_VERSION);
  g_signal_stop_emission_by_name (e, "load-plugin");
}

#define NOTICE_SECONDS 30

/* What a window's banner says of a plugin, for a while: @module is the
 * plugin it can turn off, or NULL. */
typedef struct {
  AdwBanner *banner;
  guint serial;
} Notice;

static void
notice_free (gpointer data)
{
  Notice *notice = data;

  g_object_unref (notice->banner);
  g_free (notice);
}

static gboolean
notice_over (gpointer data)
{
  Notice *notice = data;

  /* Unless it says something newer by now. */
  if (GPOINTER_TO_UINT (g_object_get_data (G_OBJECT (notice->banner), "flick-notice")) == notice->serial)
    adw_banner_set_revealed (notice->banner, FALSE);
  return G_SOURCE_REMOVE;
}

static void resume (FlickApplication *app);

static void
on_banner_button (AdwBanner *banner, FlickApplication *app)
{
  if (paused)
    {
      resume (app);
      return;
    }

  g_autofree char *module = g_strdup (g_object_get_data (G_OBJECT (banner), "flick-module"));

  /* Turned off, its notice goes: on_unload_plugin(). */
  if (module != NULL && !flick_plugins_set_enabled (app, module, FALSE))
    {
      adw_banner_set_title (banner, _("This plugin could not be turned off"));
      adw_banner_set_button_label (banner, NULL);
      g_object_set_data (G_OBJECT (banner), "flick-module", NULL);
    }
}

static void
banner_connect (FlickApplication *app, AdwBanner *banner)
{
  if (g_object_get_data (G_OBJECT (banner), "flick-connected") != NULL)
    return;
  g_object_set_data (G_OBJECT (banner), "flick-connected", banner);
  g_signal_connect_object (banner, "button-clicked", G_CALLBACK (on_banner_button), app, 0);
}

/* In each window, for as long as it is so. */
static void
pause_notice (FlickApplication *app, FlickWindow *window)
{
  AdwBanner *banner = flick_window_get_banner (window);

  banner_connect (app, banner);
  adw_banner_set_title (banner, _("Plugins are off because Flickterm did not start properly last time"));
  adw_banner_set_button_label (banner, _("Turn On"));
  adw_banner_set_revealed (banner, TRUE);
}

/* Load the plugins that are on, and follow the setting from now on. */
static void
follow_setting (GSettings *settings)
{
  g_auto (GStrv) enabled = g_settings_get_strv (settings, "enabled-plugins");

  if (enabled[0] != NULL)
    loading ();
  g_settings_bind (settings, "enabled-plugins", engine, "loaded-plugins", G_SETTINGS_BIND_DEFAULT);
}

static void
resume (FlickApplication *app)
{
  GSettings *settings = flick_application_get_settings (app);

  if (!paused)
    return;
  paused = FALSE;
  g_clear_signal_handler (&paused_changed, settings);
  for (GList *l = gtk_application_get_windows (GTK_APPLICATION (app)); l != NULL; l = l->next)
    if (FLICK_IS_WINDOW (l->data))
      adw_banner_set_revealed (flick_window_get_banner (l->data), FALSE);
  g_debug ("plugins: on again");
  flick_plugins_guard_reset ();
  follow_setting (settings);
}

static void
notice_show (FlickApplication *app, AdwBanner *banner, const char *module, const char *title)
{
  static guint serials;
  Notice *notice = g_new0 (Notice, 1);

  banner_connect (app, banner);
  notice->banner = g_object_ref (banner);
  notice->serial = ++serials;
  g_object_set_data (G_OBJECT (banner), "flick-notice", GUINT_TO_POINTER (notice->serial));
  g_object_set_data_full (G_OBJECT (banner), "flick-module", g_strdup (module), g_free);
  adw_banner_set_title (banner, title);
  adw_banner_set_button_label (banner, _("Turn Off"));
  adw_banner_set_revealed (banner, TRUE);
  g_timeout_add_seconds_full (G_PRIORITY_DEFAULT, NOTICE_SECONDS, notice_over, notice, notice_free);
}

/* Off: its notice goes, and a new error is told of when it is on again. */
static void
on_unload_plugin (PeasEngine *e, PeasPluginInfo *info, gpointer app)
{
  const char *module = peas_plugin_info_get_module_name (info);

  if (failed == NULL || peas_plugin_info_is_loaded (info) || !g_hash_table_remove (failed, module))
    return;
  for (GList *l = gtk_application_get_windows (app); l != NULL; l = l->next)
    if (FLICK_IS_WINDOW (l->data))
      {
        AdwBanner *banner = flick_window_get_banner (l->data);
        if (g_strcmp0 (g_object_get_data (G_OBJECT (banner), "flick-module"), module) == 0)
          adw_banner_set_revealed (banner, FALSE);
      }
}

static FlickWindow *
window_to_tell (GtkApplication *app)
{
  GtkWindow *active = gtk_application_get_active_window (app);

  if (active != NULL && FLICK_IS_WINDOW (active))
    return FLICK_WINDOW (active);
  for (GList *l = gtk_application_get_windows (app); l != NULL; l = l->next)
    if (FLICK_IS_WINDOW (l->data))
      return l->data;
  return NULL;
}

/* The plugin with code in @file: the one whose folder is nearest to it. */
static PeasPluginInfo *
plugin_of (const char *file)
{
  g_autofree char *path = g_canonicalize_filename (file, NULL);
  PeasPluginInfo *found = NULL;
  gsize longest = 0;

  for (guint i = 0; i < g_list_model_get_n_items (G_LIST_MODEL (engine)); i++)
    {
      g_autoptr (PeasPluginInfo) info = g_list_model_get_item (G_LIST_MODEL (engine), i);
      g_autofree char *dir = g_canonicalize_filename (peas_plugin_info_get_module_dir (info), NULL);
      gsize length = strlen (dir);

      if (peas_plugin_info_is_loaded (info) && length > longest && g_str_has_prefix (path, dir)
          && G_IS_DIR_SEPARATOR (path[length]))
        {
          found = info;   /* the engine keeps it */
          longest = length;
        }
    }
  return found;
}

void
flick_plugins_failed (FlickApplication   *app,
                      const char * const *files)
{
  PeasPluginInfo *info = NULL;
  const char *module;
  FlickWindow *window;
  AdwBanner *banner;
  g_autofree char *title = NULL;

  if (engine == NULL)
    return;
  for (guint i = 0; info == NULL && files[i] != NULL; i++)
    info = plugin_of (files[i]);
  if (info == NULL)
    return;
  module = peas_plugin_info_get_module_name (info);
  if (failed == NULL)
    failed = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
  if (g_hash_table_contains (failed, module))
    return;
  g_message ("plugin %s: an error in its code", module);
  window = window_to_tell (GTK_APPLICATION (app));
  banner = window != NULL ? flick_window_get_banner (window) : NULL;
  /* Without a window, or while it tells of another: at its next error. */
  if (banner == NULL || adw_banner_get_revealed (banner))
    return;
  g_hash_table_add (failed, g_strdup (module));
  title = g_strdup_printf (_("%s ran into a problem"), peas_plugin_info_get_name (info));
  notice_show (app, banner, module, title);
}

void
flick_plugins_start (FlickApplication *app,
                     gboolean          force)
{
  GSettings *settings = flick_application_get_settings (app);
  g_auto (GStrv) enabled = settings != NULL ? g_settings_get_strv (settings, "enabled-plugins") : NULL;
  g_autofree char *user_dir = NULL;
  g_autofree char *typelib_dir = flick_bundle_installed_path (PRIVATE_TYPELIB_DIR);
  /* Set in the build tree (meson devenv, the tests): the plugins as they are
   * there, and its typelib, not what was once installed from it. */
  const char *tree = g_getenv ("FLICKTERM_PLUGINS_DIR");
  g_autofree char *plugins_dir = tree != NULL ? g_strdup (tree) : flick_bundle_installed_path (PLUGINS_DIR);
  const char *python_tree = g_getenv ("FLICKTERM_PYTHON_DIR");
  g_autofree char *python_dir = python_tree != NULL ? g_strdup (python_tree)
                                                    : flick_bundle_installed_path (PRIVATE_PYTHON_DIR);

  g_autoptr (GVariant) chosen = settings ? g_settings_get_user_value (settings, "enabled-plugins") : NULL;
  g_autofree char *bundled = g_build_filename (plugins_dir, "snippets", "snippets.plugin", NULL);
  /* Not over a default of the system's (a distribution's, an administrator's). */
  gboolean defaults = settings != NULL && chosen == NULL && enabled[0] == NULL
                      && g_settings_is_writable (settings, "enabled-plugins")
                      && g_file_test (bundled, G_FILE_TEST_IS_REGULAR);

  if (engine != NULL || (!force && !defaults && (enabled == NULL || enabled[0] == NULL)))
    return;

  /* Python plugins import "Flickterm", whose typelib is flickterm's own:
   * in the build tree (meson devenv sets it) or installed privately. */
  if (tree == NULL)
    flick_bundle_setup_plugins (typelib_dir);
  /* And a module of flickterm's own, which tells of errors in their code. */
  flick_bundle_setup_python (python_dir);

  engine = peas_engine_get_default ();
  peas_engine_enable_loader (engine, "python");
  user_dir = g_build_filename (g_get_user_data_dir (), "flickterm", "plugins", NULL);
  peas_engine_add_search_path (engine, user_dir, user_dir);
  peas_engine_add_search_path (engine, plugins_dir, plugins_dir);
  g_signal_connect (engine, "load-plugin", G_CALLBACK (on_load_plugin), NULL);
  g_signal_connect_after (engine, "unload-plugin", G_CALLBACK (on_unload_plugin), app);
  app_addins = peas_extension_set_new (engine, FLICKTERM_TYPE_APP_ADDIN, NULL);
  g_signal_connect (app_addins, "extension-added", G_CALLBACK (app_addin_load), app);
  g_signal_connect (app_addins, "extension-removed", G_CALLBACK (app_addin_unload), app);
  g_signal_connect (app, "shutdown", G_CALLBACK (on_shutdown), NULL);
  /* Never automatically enable a user plugin with a bundled name. */
  if (defaults)
    {
      const char *modules[] = { "snippets", "broadcast", "pathbar", "filemanager", NULL };
      const char *initial[G_N_ELEMENTS (modules)] = { NULL };
      guint count = 0;
      for (guint i = 0; modules[i] != NULL; i++)
        {
          PeasPluginInfo *info = peas_engine_get_plugin_info (engine, modules[i]);
          g_autofree char *dir = g_build_filename (plugins_dir, modules[i], NULL);
          if (info != NULL && g_str_equal (peas_plugin_info_get_module_dir (info), dir))
            initial[count++] = modules[i];
        }
      g_settings_set_strv (settings, "enabled-plugins", initial);
    }
  if (settings != NULL)
    {
      gboolean any = defaults || enabled[0] != NULL;

      if (!any)
        flick_plugins_guard_reset ();
      paused = any && flick_plugins_guard_tripped ();
      if (paused)
        {
          g_message ("plugins: not loaded, as flickterm did not get through that the last time");
          paused_changed = g_signal_connect_swapped (settings, "changed::enabled-plugins", G_CALLBACK (resume), app);
        }
      else
        follow_setting (settings);
    }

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
  if (paused)
    {
      /* All show as off: from here on they are, but for this one. */
      g_settings_set_strv (flick_application_get_settings (app), "enabled-plugins", (const char *[]) { NULL });
      resume (app);
    }
  if (enabled)
    loading ();
  if (enabled ? peas_engine_load_plugin (engine, info) : peas_engine_unload_plugin (engine, info))
    return TRUE;
  peas_plugin_info_is_available (info, &error);
  g_message ("plugin %s: could not be turned %s%s%s", module, enabled ? "on" : "off",
             error != NULL ? ": " : "", error != NULL ? error->message : "");
  return FALSE;
}

FlickPluginProblem
flick_plugins_get_problem (const char  *module,
                           char       **what)
{
  PeasPluginInfo *info = engine != NULL ? peas_engine_get_plugin_info (engine, module) : NULL;
  const char * const *needs;

  *what = NULL;
  if (info == NULL)
    return FLICK_PLUGIN_FAILED;
  if (needed_api (info) > FLICKTERM_PLUGIN_API_VERSION)
    return FLICK_PLUGIN_TOO_NEW;
  needs = peas_plugin_info_get_dependencies (info);
  for (guint i = 0; needs != NULL && needs[i] != NULL; i++)
    {
      PeasPluginInfo *other = peas_engine_get_plugin_info (engine, needs[i]);
      if (other == NULL)
        {
          *what = g_strdup (needs[i]);
          return FLICK_PLUGIN_NEEDS_MISSING;
        }
      if (!peas_plugin_info_is_available (other, NULL))
        {
          *what = g_strdup (peas_plugin_info_get_name (other));
          return FLICK_PLUGIN_NEEDS_BROKEN;
        }
    }
  return peas_plugin_info_is_available (info, NULL) ? FLICK_PLUGIN_FINE : FLICK_PLUGIN_FAILED;
}

static FlicktermAppAddin *
app_addin_of (const char *module)
{
  PeasPluginInfo *info = engine != NULL ? peas_engine_get_plugin_info (engine, module) : NULL;
  GObject *addin = info != NULL && app_addins != NULL ? peas_extension_set_get_extension (app_addins, info) : NULL;
  return (FlicktermAppAddin *) addin;
}

gboolean
flick_plugins_has_preferences (const char *module)
{
  FlicktermAppAddin *addin = app_addin_of (module);
  return addin != NULL && FLICKTERM_APP_ADDIN_GET_IFACE (addin)->create_preferences != NULL;
}

GtkWidget *
flick_plugins_create_preferences (const char *module)
{
  FlicktermAppAddin *addin = app_addin_of (module);
  return addin != NULL ? flickterm_app_addin_create_preferences (addin) : NULL;
}

void
flick_plugins_rescan (void)
{
  if (engine != NULL)
    peas_engine_rescan_plugins (engine);
}

#else /* no libpeas */

void flick_plugins_start (FlickApplication *app, gboolean force) {}
void flick_plugins_attach (FlickWindow *window) {}
void flick_plugins_tab_closed (GtkWidget *widget) {}
void flick_plugins_failed (FlickApplication *app, const char * const *files) {}
GListModel *flick_plugins_get_list (FlickApplication *app) { return NULL; }
gboolean flick_plugins_set_enabled (FlickApplication *app, const char *module, gboolean enabled) { return FALSE; }
FlickPluginProblem flick_plugins_get_problem (const char *module, char **what) { return FLICK_PLUGIN_FINE; }
gboolean flick_plugins_has_preferences (const char *module) { return FALSE; }
GtkWidget *flick_plugins_create_preferences (const char *module) { return NULL; }
void flick_plugins_rescan (void) {}

#endif
