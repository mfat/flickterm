/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include "flick-plugin-host.h"
#include "flick-program.h"
#include "flick-tab.h"
#include "flick-shortcuts.h"
#include "flickterm-plugin-host.h"

/* An addin's own: what it has added. */

typedef struct {
  guint id;
  FlicktermWindowAddin *addin;
  GtkGhosttyPty *pty;            /* weak */
  GtkWidget *terminal;           /* weak */
  FlicktermOutputCallback callback;
  gpointer data;
  GDestroyNotify destroy;
  gulong handler;
} Watch;

typedef struct {
  FlicktermWindowAddin *addin;
  FlicktermActionCallback callback;
  gpointer data;
  GDestroyNotify destroy;
} Command;

typedef struct {
  FlickWindow *window;           /* it outlives this */
  char *module;
  char *name;              /* as Preferences shows it */
  GPtrArray *widgets;            /* panels and tabs, with a reference */
  GPtrArray *actions;            /* their names, without "win." */
  GPtrArray *watches;
} Owned;

static GQuark owned_quark, owner_quark;
static FlicktermWindowAddin *current;
static guint next_watch = 1;

static Owned *
owned_by (FlicktermWindowAddin *addin)
{
  return addin != NULL ? g_object_get_qdata (G_OBJECT (addin), owned_quark) : NULL;
}

static void
watch_free (gpointer data)
{
  Watch *watch = data;

  if (watch->pty != NULL)
    g_signal_handler_disconnect (watch->pty, watch->handler);
  g_clear_weak_pointer (&watch->pty);
  g_clear_weak_pointer (&watch->terminal);
  if (watch->destroy != NULL)
    watch->destroy (watch->data);
  g_free (watch);
}

void
flick_plugin_host_begin (FlicktermWindowAddin *addin, FlickWindow *window, const char *module,
                         const char *name)
{
  Owned *owned = g_new0 (Owned, 1);

  owned->window = window;
  owned->module = g_strdup (module);
  owned->name = g_strdup (name);
  owned->widgets = g_ptr_array_new_with_free_func (g_object_unref);
  owned->actions = g_ptr_array_new_with_free_func (g_free);
  owned->watches = g_ptr_array_new_with_free_func (watch_free);
  g_object_set_qdata (G_OBJECT (addin), owned_quark, owned);
}

static void
remove_menu_items (FlickWindow *window, const char *action)
{
  for (int i = 0; i <= FLICKTERM_MENU_SPLIT; i++)
    {
      GMenu *menu = flick_window_get_plugin_menu (window, i);
      for (int n = g_menu_model_get_n_items (G_MENU_MODEL (menu)) - 1; n >= 0; n--)
        {
          g_autofree char *name = NULL;
          g_menu_model_get_item_attribute (G_MENU_MODEL (menu), n, G_MENU_ATTRIBUTE_ACTION, "s", &name);
          if (g_strcmp0 (name, action) == 0)
            g_menu_remove (menu, n);
        }
    }
}

void
flick_plugin_host_end (FlicktermWindowAddin *addin)
{
  Owned *owned = g_object_steal_qdata (G_OBJECT (addin), owned_quark);

  if (owned == NULL)
    return;
  flick_program_remove (owned->window, addin);
  g_ptr_array_unref (owned->watches);
  for (guint i = 0; i < owned->actions->len; i++)
    {
      g_autofree char *name = g_strconcat ("win.", owned->actions->pdata[i], NULL);
      remove_menu_items (owned->window, name);
      g_action_map_remove_action (G_ACTION_MAP (owned->window), owned->actions->pdata[i]);
      flick_shortcuts_remove (name);
    }
  g_ptr_array_unref (owned->actions);
  for (guint i = 0; i < owned->widgets->len; i++)
    {
      GtkWidget *widget = owned->widgets->pdata[i];
      g_object_set_qdata (G_OBJECT (widget), owner_quark, NULL);
      flick_window_remove_control (owned->window, widget);
      flick_window_remove_panel (owned->window, widget);
      flick_window_remove_widget_tab (widget);
    }
  g_ptr_array_unref (owned->widgets);
  g_free (owned->module);
  g_free (owned->name);
  g_free (owned);
}

FlicktermWindowAddin *
flick_plugin_host_enter (FlicktermWindowAddin *addin)
{
  FlicktermWindowAddin *before = current;
  current = addin;
  return before;
}

static void
own (FlicktermWindowAddin *addin, GtkWidget *widget)
{
  Owned *owned = owned_by (addin != NULL ? addin : current);

  if (owned == NULL)
    return;
  g_object_set_qdata (G_OBJECT (widget), owner_quark, addin != NULL ? addin : current);
  g_ptr_array_add (owned->widgets, g_object_ref (widget));
}

FlicktermWindowAddin *
flick_plugin_host_forget (GtkWidget *widget)
{
  FlicktermWindowAddin *addin = owner_quark != 0 ? g_object_steal_qdata (G_OBJECT (widget), owner_quark) : NULL;
  Owned *owned = owned_by (addin);

  if (owned != NULL)
    g_ptr_array_remove (owned->widgets, widget);
  return addin;
}

/* The API: plugins hand us GtkWindows, which are ours, and terminals. */

/* The pane of @terminal while it is open, else NULL: a plugin can hold on to
 * the widget for longer. */
static FlickPane *
pane_of (GtkWidget *terminal)
{
  GtkWidget *pane = GTK_GHOSTTY_IS_TERMINAL (terminal) ? gtk_widget_get_ancestor (terminal, FLICK_TYPE_PANE) : NULL;
  return pane != NULL && FLICK_IS_WINDOW (gtk_widget_get_root (pane)) ? FLICK_PANE (pane) : NULL;
}

static FlickWindow *
window_of (FlickPane *pane)
{
  return FLICK_WINDOW (gtk_widget_get_root (GTK_WIDGET (pane)));
}

static void
host_add_controls (FlicktermWindowAddin *owner, GtkWidget *button, GtkWidget *bar)
{
  own (owner, button);
  if (bar != NULL)
    own (owner, bar);
  flick_window_add_controls (owned_by (owner)->window, button, bar, owned_by (owner)->module, owned_by (owner)->name,
                             FALSE);
}

static void
host_add_start_button (FlicktermWindowAddin *owner, GtkWidget *button)
{
  own (owner, button);
  flick_window_add_controls (owned_by (owner)->window, button, NULL, owned_by (owner)->module, owned_by (owner)->name,
                             TRUE);
}

static void
host_add_bar (FlicktermWindowAddin *owner, GtkWidget *bar)
{
  own (owner, bar);
  flick_window_add_bar (owned_by (owner)->window, bar);
}

static void
host_add_panel (GtkWindow *window, FlicktermWindowAddin *owner, GtkWidget *widget, const char *title,
                const char *icon, FlicktermPanelPosition position)
{
  g_return_if_fail (FLICK_IS_WINDOW (window) && GTK_IS_WIDGET (widget));
  own (owner, widget);
  flick_window_add_panel (FLICK_WINDOW (window), widget, title, icon, position);
}

static void
host_remove_panel (GtkWindow *window, GtkWidget *widget)
{
  g_autoptr (GtkWidget) held = GTK_IS_WIDGET (widget) ? g_object_ref (widget) : NULL;

  if (held == NULL || !FLICK_IS_WINDOW (window))
    return;
  flick_plugin_host_forget (widget);
  flick_window_remove_panel (FLICK_WINDOW (window), widget);
}

static void
host_show_panel (GtkWindow *window, GtkWidget *widget, gboolean show)
{
  if (FLICK_IS_WINDOW (window) && GTK_IS_WIDGET (widget))
    flick_window_show_panel (FLICK_WINDOW (window), widget, show);
}

static void
host_add_tab (GtkWindow *window, FlicktermWindowAddin *owner, GtkWidget *widget, const char *title)
{
  g_return_if_fail (FLICK_IS_WINDOW (window) && GTK_IS_WIDGET (widget));
  own (owner, widget);
  flick_window_add_widget_tab (FLICK_WINDOW (window), widget, title);
}

static void
host_add_split (FlicktermWindowAddin *owner, GtkWidget *widget, const char *title, FlicktermPlace place)
{
  own (owner, widget);
  flick_window_add_widget_split (owned_by (owner)->window, widget, title, place);
}

#define BUSY "flick-busy"

static void
host_set_busy (FlicktermWindowAddin *owner, GtkWidget *widget, const char *message)
{
  if (g_object_get_qdata (G_OBJECT (widget), owner_quark) == owner)
    g_object_set_data_full (G_OBJECT (widget), BUSY, g_strdup (message), g_free);
}

/* Not once its addin has given it up, or is being unloaded. */
const char *
flick_plugin_host_get_busy (GtkWidget *widget)
{
  return owner_quark != 0 && g_object_get_qdata (G_OBJECT (widget), owner_quark) != NULL
         ? g_object_get_data (G_OBJECT (widget), BUSY) : NULL;
}

static gboolean
host_remove_tab (GtkWidget *widget)
{
  g_autoptr (GtkWidget) held = g_object_ref (widget);

  /* Forgotten first: the addin knows, it need not be told. */
  flick_plugin_host_forget (widget);
  return flick_window_remove_widget_tab (widget);
}

static GtkWidget *
host_get_active_terminal (GtkWindow *window)
{
  FlickPane *pane = FLICK_IS_WINDOW (window) ? flick_window_get_active_pane (FLICK_WINDOW (window)) : NULL;
  return pane != NULL ? GTK_WIDGET (flick_pane_get_terminal (pane)) : NULL;
}

static GList *
host_list_terminals (GtkWindow *window)
{
  GList *list = FLICK_IS_WINDOW (window) ? flick_window_get_panes (FLICK_WINDOW (window)) : NULL;

  for (GList *l = list; l != NULL; l = l->next)
    l->data = flick_pane_get_terminal (l->data);
  return list;
}

static GtkWidget *
host_open_terminal (GtkWindow *window, FlicktermPlace place, const char * const *command, const char *directory,
                    const char * const *environment, const char *profile_name)
{
  GtkApplication *app = FLICK_IS_WINDOW (window) ? gtk_window_get_application (window) : NULL;
  GSettings *settings = app != NULL ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
  g_autoptr (FlickProfile) profile = NULL;

  if (app == NULL)
    return NULL;   /* closed */
  if (profile_name != NULL)
    profile = flick_profiles_find (settings, profile_name);
  else if (place == FLICKTERM_PLACE_TAB || place == FLICKTERM_PLACE_WINDOW)
    profile = flick_profiles_default (settings);
  return GTK_WIDGET (flick_pane_get_terminal (
    flick_window_open_pane (FLICK_WINDOW (window), place, command, directory, environment, profile)));
}

static GList *
host_list_windows (void)
{
  GApplication *app = g_application_get_default ();
  GList *list = NULL;

  if (!FLICK_IS_APPLICATION (app))
    return NULL;
  for (GList *l = gtk_application_get_windows (GTK_APPLICATION (app)); l != NULL; l = l->next)
    if (FLICK_IS_WINDOW (l->data) && !flick_application_is_spare (FLICK_APPLICATION (app), l->data))
      list = g_list_prepend (list, l->data);
  return g_list_reverse (list);
}

static GtkWindow *
host_addin_get_window (FlicktermWindowAddin *addin)
{
  Owned *owned = owned_by (addin);
  return owned != NULL ? GTK_WINDOW (owned->window) : NULL;
}

/* An action's full name in the window: "plugin.<module>.<name>". Module
 * names can have characters that action names cannot. */
static char *
action_name (Owned *owned, const char *name)
{
  g_autofree char *module = g_strdup (owned->module);

  for (char *c = module; *c != '\0'; c++)
    if (!g_ascii_isalnum (*c))
      *c = '-';
  return g_strconcat ("plugin.", module, ".", name, NULL);
}

/* The addin's header button with a menu, which its command may open. */
static GtkWidget *
header_menu (Owned *owned)
{
  for (guint i = 0; owned != NULL && i < owned->widgets->len; i++)
    if (GTK_IS_MENU_BUTTON (owned->widgets->pdata[i]))
      return owned->widgets->pdata[i];
  return NULL;
}

/* It has a bar with the header (flick_window_add_bar), whose commands open
 * something there. */
static gboolean
has_bar (Owned *owned)
{
  for (guint i = 0; owned != NULL && i < owned->widgets->len; i++)
    if (gtk_widget_has_css_class (owned->widgets->pdata[i], "window-bar"))
      return TRUE;
  return FALSE;
}

static void
on_action (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  Command *command = data;
  Owned *owned = owned_by (command->addin);

  if (has_bar (owned) && flick_window_run_with_header (owned->window, g_action_get_name (G_ACTION (action))))
    return;
  g_autoptr (GtkWidget) menu = header_menu (owned);
  if (menu != NULL)
    {
      g_object_ref (menu);
      if (flick_window_run_with_header (owned->window, g_action_get_name (G_ACTION (action))))
        return;
      flick_window_show_control (owned->window, menu, TRUE);
    }
  g_autoptr (GObject) addin = g_object_ref (G_OBJECT (command->addin));
  FlicktermWindowAddin *before = flick_plugin_host_enter (command->addin);

  g_debug ("plugin action: %s", g_action_get_name (G_ACTION (action)));
  command->callback (command->addin, command->data);
  flick_plugin_host_enter (before);
  owned = owned_by (FLICKTERM_WINDOW_ADDIN (addin));   /* it can have been turned off */
  if (menu != NULL && owned != NULL)
    flick_window_show_control (owned->window, menu, FALSE);
}

static void
command_free (gpointer data, GClosure *closure)
{
  Command *command = data;
  if (command->destroy != NULL)
    command->destroy (command->data);
  g_free (command);
}

static GSimpleAction *
host_add_action (FlicktermWindowAddin *addin, const char *name, const char *title, const char *accels,
                 FlicktermActionCallback callback, gpointer user_data, GDestroyNotify destroy)
{
  Owned *owned = owned_by (addin);
  g_autofree char *full = action_name (owned, name);
  g_autofree char *detailed = g_strconcat ("win.", full, NULL);
  g_autoptr (GSimpleAction) action = NULL;
  Command *command;

  if (!g_action_name_is_valid (full) || g_action_map_lookup_action (G_ACTION_MAP (owned->window), full) != NULL)
    {
      g_warning ("plugin %s: “%s” is not a name for an action, or it is taken", owned->module, name);
      if (destroy != NULL)
        destroy (user_data);
      return NULL;
    }
  command = g_new0 (Command, 1);
  command->addin = addin;
  command->callback = callback;
  command->data = user_data;
  command->destroy = destroy;
  action = g_simple_action_new (full, NULL);
  g_signal_connect_data (action, "activate", G_CALLBACK (on_action), command, command_free, 0);
  g_action_map_add_action (G_ACTION_MAP (owned->window), G_ACTION (action));
  g_ptr_array_add (owned->actions, g_strdup (full));
  flick_shortcuts_add (detailed, accels, title);
  return action;   /* the window keeps it */
}

static void
host_add_menu_item (FlicktermWindowAddin *addin, FlicktermMenu menu, const char *label, const char *action)
{
  Owned *owned = owned_by (addin);
  g_autofree char *full = action_name (owned, action);
  g_autofree char *detailed = g_strconcat ("win.", full, NULL);

  g_return_if_fail (menu <= FLICKTERM_MENU_SPLIT);
  if (g_action_map_lookup_action (G_ACTION_MAP (owned->window), full) == NULL)
    g_warning ("plugin %s: a menu item for “%s”, which is not an action yet", owned->module, action);
  else
    g_menu_append (flick_window_get_plugin_menu (owned->window, menu), label, detailed);
}

static void
on_output (GtkGhosttyPty *pty, GBytes *data, Watch *watch)
{
  g_autoptr (GObject) addin = g_object_ref (G_OBJECT (watch->addin));

  if (watch->terminal != NULL)
    watch->callback (watch->addin, watch->terminal, data, watch->data);
}

static guint
host_watch_output (FlicktermWindowAddin *addin, GtkWidget *terminal, FlicktermOutputCallback callback,
                   gpointer user_data, GDestroyNotify destroy)
{
  FlickPane *pane = pane_of (terminal);
  GtkGhosttyPty *pty = pane != NULL ? flick_pane_get_pty (pane) : NULL;
  Watch *watch;

  if (pty == NULL)
    {
      if (destroy != NULL)
        destroy (user_data);
      return 0;
    }
  watch = g_new0 (Watch, 1);
  watch->id = next_watch++;
  watch->addin = addin;
  watch->callback = callback;
  watch->data = user_data;
  watch->destroy = destroy;
  g_set_weak_pointer (&watch->pty, pty);
  g_set_weak_pointer (&watch->terminal, terminal);
  watch->handler = g_signal_connect (pty, "output", G_CALLBACK (on_output), watch);
  g_ptr_array_add (owned_by (addin)->watches, watch);
  return watch->id;
}

static gboolean
free_later (gpointer data)
{
  watch_free (data);
  return G_SOURCE_REMOVE;
}

static void
host_unwatch_output (FlicktermWindowAddin *addin, guint id)
{
  Owned *owned = owned_by (addin);

  for (guint i = 0; owned != NULL && i < owned->watches->len; i++)
    {
      Watch *watch = owned->watches->pdata[i];
      if (watch->id != id)
        continue;
      /* Perhaps from its own callback, which goes on using it. */
      if (watch->pty != NULL)
        g_signal_handler_disconnect (watch->pty, watch->handler);
      g_clear_weak_pointer (&watch->pty);
      g_ptr_array_steal_index (owned->watches, i);
      g_idle_add (free_later, watch);
      return;
    }
}

static char *
host_terminal_get_directory (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL ? flick_pane_get_directory (pane) : NULL;
}

static char *
host_terminal_get_title (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL ? g_strdup (flick_pane_get_title (pane)) : NULL;
}

static char *
host_terminal_get_profile (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL ? g_strdup (flick_pane_get_profile_id (pane)) : NULL;
}

static char *
host_terminal_get_text (GtkWidget *terminal, gboolean selection)
{
  g_autofree char *text = NULL;

  if (!GTK_GHOSTTY_IS_TERMINAL (terminal))
    return NULL;
  text = selection ? gtk_ghostty_terminal_get_selected_text (GTK_GHOSTTY_TERMINAL (terminal))
                   : gtk_ghostty_terminal_get_text (GTK_GHOSTTY_TERMINAL (terminal));
  return text != NULL ? g_utf8_make_valid (text, -1) : NULL;
}

static gboolean
host_terminal_is_busy (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL && flick_pane_is_busy (pane, NULL);
}

static char *
host_terminal_get_program (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  char *program = NULL;

  if (pane != NULL)
    flick_pane_is_busy (pane, &program);
  return program;
}

static gboolean
host_terminal_change_directory (GtkWidget *terminal, const char *directory)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL && flick_pane_change_directory (pane, directory);
}

static gboolean
host_terminal_get_exit_status (GtkWidget *terminal, int *status)
{
  if (status != NULL)
    *status = 0;
  return GTK_GHOSTTY_IS_TERMINAL (terminal) && flick_pane_get_exit_status (GTK_GHOSTTY_TERMINAL (terminal), status);
}

static gboolean
host_terminal_focus (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  if (pane != NULL)
    flick_window_show_pane (window_of (pane), pane);
  return pane != NULL;
}

static gboolean
host_terminal_close (GtkWidget *terminal)
{
  FlickPane *pane = pane_of (terminal);
  GtkWidget *tab = pane != NULL ? gtk_widget_get_ancestor (GTK_WIDGET (pane), FLICK_TYPE_TAB) : NULL;

  if (tab != NULL)
    flick_tab_remove_pane (FLICK_TAB (tab), pane);
  return tab != NULL;
}

static gboolean
host_terminal_move (GtkWidget *terminal, FlicktermPlace place)
{
  FlickPane *pane = pane_of (terminal);

  if (pane == NULL || (place != FLICKTERM_PLACE_TAB && place != FLICKTERM_PLACE_WINDOW))
    return FALSE;
  flick_window_move_pane (window_of (pane), pane, place == FLICKTERM_PLACE_WINDOW);
  return TRUE;
}

static gboolean
host_terminal_send_text (GtkWidget *terminal, const char *text, gboolean run)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL && flick_pane_send_text (pane, text, run);
}

static gboolean
host_terminal_send_input (GtkWidget *terminal, GBytes *data)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL && data != NULL && flick_pane_send_input (pane, data);
}

static gboolean
host_terminal_paste (GtkWidget *terminal, const char *text)
{
  FlickPane *pane = pane_of (terminal);
  return pane != NULL && text != NULL && flick_pane_paste (pane, text);
}

static gboolean
host_terminal_notify (GtkWidget *terminal, const char *title, const char *body)
{
  FlickPane *pane = pane_of (terminal);

  if (pane == NULL || title == NULL)
    return FALSE;
  flick_application_notify (FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (window_of (pane)))), pane,
                            title, body != NULL ? body : "");
  return TRUE;
}

static const FlicktermPluginHost host = {
  .watch_program = flick_program_watch,
  .add_program_command = flick_program_add_command,
  .set_program_command_keys = flick_program_set_command_keys,
  .add_controls = host_add_controls,
  .add_start_button = host_add_start_button,
  .add_bar = host_add_bar,
  .add_panel = host_add_panel,
  .remove_panel = host_remove_panel,
  .show_panel = host_show_panel,
  .add_tab = host_add_tab,
  .add_split = host_add_split,
  .set_busy = host_set_busy,
  .remove_tab = host_remove_tab,
  .get_active_terminal = host_get_active_terminal,
  .list_terminals = host_list_terminals,
  .open_terminal = host_open_terminal,
  .list_windows = host_list_windows,
  .addin_get_window = host_addin_get_window,
  .add_action = host_add_action,
  .add_menu_item = host_add_menu_item,
  .watch_output = host_watch_output,
  .unwatch_output = host_unwatch_output,
  .terminal_get_directory = host_terminal_get_directory,
  .terminal_get_title = host_terminal_get_title,
  .terminal_get_profile = host_terminal_get_profile,
  .terminal_get_text = host_terminal_get_text,
  .terminal_is_busy = host_terminal_is_busy,
  .terminal_get_program = host_terminal_get_program,
  .terminal_change_directory = host_terminal_change_directory,
  .terminal_get_exit_status = host_terminal_get_exit_status,
  .terminal_focus = host_terminal_focus,
  .terminal_close = host_terminal_close,
  .terminal_move = host_terminal_move,
  .terminal_send_text = host_terminal_send_text,
  .terminal_send_input = host_terminal_send_input,
  .terminal_paste = host_terminal_paste,
  .terminal_notify = host_terminal_notify,
};

void
flick_plugin_host_install (void)
{
  owned_quark = g_quark_from_static_string ("flick-plugin-owned");
  owner_quark = g_quark_from_static_string ("flick-plugin-owner");
  flickterm_plugin_host_set (&host);
}
