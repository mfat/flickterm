/* SPDX-License-Identifier: GPL-3.0-or-later */
#define FLICKTERM_PLUGIN_COMPILATION
#include <string.h>

#include "flickterm-plugin-host.h"

static const FlicktermPluginHost *host;

void
flickterm_plugin_host_set (const FlicktermPluginHost *implementation)
{
  host = implementation;
}

GType
flickterm_place_get_type (void)
{
  static GType type;
  static const GEnumValue values[] = {
    { FLICKTERM_PLACE_TAB, "FLICKTERM_PLACE_TAB", "tab" },
    { FLICKTERM_PLACE_SPLIT_RIGHT, "FLICKTERM_PLACE_SPLIT_RIGHT", "split-right" },
    { FLICKTERM_PLACE_SPLIT_DOWN, "FLICKTERM_PLACE_SPLIT_DOWN", "split-down" },
    { FLICKTERM_PLACE_WINDOW, "FLICKTERM_PLACE_WINDOW", "window" },
    { FLICKTERM_PLACE_SPLIT_LEFT, "FLICKTERM_PLACE_SPLIT_LEFT", "split-left" },
    { FLICKTERM_PLACE_SPLIT_UP, "FLICKTERM_PLACE_SPLIT_UP", "split-up" },
    { 0, NULL, NULL }
  };

  if (g_once_init_enter_pointer (&type))
    g_once_init_leave_pointer (&type, g_enum_register_static ("FlicktermPlace", values));
  return type;
}

GType
flickterm_menu_get_type (void)
{
  static GType type;
  static const GEnumValue values[] = {
    { FLICKTERM_MENU_MAIN, "FLICKTERM_MENU_MAIN", "main" },
    { FLICKTERM_MENU_TERMINAL, "FLICKTERM_MENU_TERMINAL", "terminal" },
    { FLICKTERM_MENU_SPLIT, "FLICKTERM_MENU_SPLIT", "split" },
    { 0, NULL, NULL }
  };

  if (g_once_init_enter_pointer (&type))
    g_once_init_leave_pointer (&type, g_enum_register_static ("FlicktermMenu", values));
  return type;
}

GType
flickterm_panel_position_get_type (void)
{
  static GType type;
  static const GEnumValue values[] = {
    { FLICKTERM_PANEL_LEFT, "FLICKTERM_PANEL_LEFT", "left" },
    { FLICKTERM_PANEL_RIGHT, "FLICKTERM_PANEL_RIGHT", "right" },
    { FLICKTERM_PANEL_BOTTOM, "FLICKTERM_PANEL_BOTTOM", "bottom" },
    { 0, NULL, NULL }
  };

  if (g_once_init_enter_pointer (&type))
    g_once_init_leave_pointer (&type, g_enum_register_static ("FlicktermPanelPosition", values));
  return type;
}

G_DEFINE_INTERFACE (FlicktermWindowAddin, flickterm_window_addin, G_TYPE_OBJECT)

static void
flickterm_window_addin_default_init (FlicktermWindowAddinInterface *iface)
{
}

/**
 * flickterm_window_addin_load:
 * @self: the addin
 * @window: a flickterm window
 */
void
flickterm_window_addin_load (FlicktermWindowAddin *self, GtkWindow *window)
{
  FlicktermWindowAddinInterface *iface = FLICKTERM_WINDOW_ADDIN_GET_IFACE (self);
  if (iface->load != NULL)
    iface->load (self, window);
}

/**
 * flickterm_window_addin_unload:
 * @self: the addin
 * @window: a flickterm window
 */
void
flickterm_window_addin_unload (FlicktermWindowAddin *self, GtkWindow *window)
{
  FlicktermWindowAddinInterface *iface = FLICKTERM_WINDOW_ADDIN_GET_IFACE (self);
  if (iface->unload != NULL)
    iface->unload (self, window);
}

/**
 * flickterm_window_addin_active_terminal_changed:
 * @self: the addin
 * @window: a flickterm window
 * @terminal: (nullable): the terminal that is active now
 */
void
flickterm_window_addin_active_terminal_changed (FlicktermWindowAddin *self, GtkWindow *window, GtkWidget *terminal)
{
  FlicktermWindowAddinInterface *iface = FLICKTERM_WINDOW_ADDIN_GET_IFACE (self);
  if (iface->active_terminal_changed != NULL)
    iface->active_terminal_changed (self, window, terminal);
}

/**
 * flickterm_window_addin_active_directory_changed:
 * @self: the addin
 * @window: a flickterm window
 * @directory: (nullable): the active terminal's directory now
 */
void
flickterm_window_addin_active_directory_changed (FlicktermWindowAddin *self, GtkWindow *window, const char *directory)
{
  FlicktermWindowAddinInterface *iface = FLICKTERM_WINDOW_ADDIN_GET_IFACE (self);
  if (iface->active_directory_changed != NULL)
    iface->active_directory_changed (self, window, directory);
}

/**
 * flickterm_window_addin_terminal_added:
 * @self: the addin
 * @window: a flickterm window
 * @terminal: a terminal that is new in @window
 */
void
flickterm_window_addin_terminal_added (FlicktermWindowAddin *self, GtkWindow *window, GtkWidget *terminal)
{
  FlicktermWindowAddinInterface *iface = FLICKTERM_WINDOW_ADDIN_GET_IFACE (self);
  if (iface->terminal_added != NULL)
    iface->terminal_added (self, window, terminal);
}

/**
 * flickterm_window_addin_terminal_removed:
 * @self: the addin
 * @window: a flickterm window
 * @terminal: a terminal that is no longer in @window
 */
void
flickterm_window_addin_terminal_removed (FlicktermWindowAddin *self, GtkWindow *window, GtkWidget *terminal)
{
  FlicktermWindowAddinInterface *iface = FLICKTERM_WINDOW_ADDIN_GET_IFACE (self);
  if (iface->terminal_removed != NULL)
    iface->terminal_removed (self, window, terminal);
}

/**
 * flickterm_window_addin_tab_closed:
 * @self: the addin
 * @window: the window the addin is for
 * @widget: what the tab showed
 */
void
flickterm_window_addin_tab_closed (FlicktermWindowAddin *self, GtkWindow *window, GtkWidget *widget)
{
  FlicktermWindowAddinInterface *iface = FLICKTERM_WINDOW_ADDIN_GET_IFACE (self);
  if (iface->tab_closed != NULL)
    iface->tab_closed (self, window, widget);
}

/**
 * flickterm_window_addin_get_window:
 * @self: a loaded addin
 *
 * Returns: (transfer none) (nullable): its window; %NULL once unloaded
 */
GtkWindow *
flickterm_window_addin_get_window (FlicktermWindowAddin *self)
{
  g_return_val_if_fail (host != NULL, NULL);
  return host->addin_get_window (self);
}

/**
 * flickterm_window_addin_watch_program:
 * @self: a loaded addin
 * @names: (array zero-terminated=1): exact foreground program names
 * @title: the menu title
 * @callback: (scope notified) (closure user_data) (destroy destroy): on attach and detach
 * @user_data: for @callback
 * @destroy: (nullable): frees @user_data
 *
 * Commands belong to one attachment. On detach the host removes them.
 * Release any remaining resources in unload().
 */
void
flickterm_window_addin_watch_program (FlicktermWindowAddin *self, const char * const *names,
                                      const char *title, FlicktermProgramCallback callback,
                                      gpointer user_data, GDestroyNotify destroy)
{
  g_return_if_fail (flickterm_window_addin_get_window (self) != NULL);
  g_return_if_fail (names != NULL && names[0] != NULL && title != NULL && callback != NULL);
  host->watch_program (self, names, title, callback, user_data, destroy);
}

/**
 * flickterm_window_addin_add_program_command:
 * @self: a loaded addin
 * @session: the token from the watch callback
 * @label: the command title
 * @icon_name: (nullable): optional button icon
 * @quick: also show a button
 * @toggle: the action has boolean state
 * @callback: (scope notified) (closure user_data) (destroy destroy): invoked while still active
 * @user_data: for @callback
 * @destroy: (nullable): frees @user_data
 *
 * Returns: (transfer none) (nullable): action to enable and update, or %NULL for an expired session
 */
GSimpleAction *
flickterm_window_addin_add_program_command (FlicktermWindowAddin *self, guint session, const char *label,
                                            const char *icon_name, gboolean quick, gboolean toggle,
                                            FlicktermActionCallback callback, gpointer user_data, GDestroyNotify destroy)
{
  g_return_val_if_fail (label != NULL && callback != NULL, NULL);
  return host->add_program_command (self, session, label, icon_name, quick, toggle, callback, user_data, destroy);
}

/**
 * flickterm_window_addin_set_program_command_keys:
 * @self: a loaded addin
 * @command: what flickterm_window_addin_add_program_command() returned
 * @keys: (nullable): what to type in the program for the same, as its users
 *   write it, such as ":w"
 *
 * Shown beside the command. Flickterm does not type or listen for it. Does
 * nothing if the command is gone.
 */
void
flickterm_window_addin_set_program_command_keys (FlicktermWindowAddin *self, GSimpleAction *command,
                                                 const char *keys)
{
  g_return_if_fail (G_IS_SIMPLE_ACTION (command));
  host->set_program_command_keys (self, command, keys);
}

/**
 * flickterm_window_addin_add_controls:
 * @self: a window addin
 * @button: a header button
 * @bar: (nullable): a bar below the tabs
 *
 * Both widgets are removed when the addin unloads.
 */
void
flickterm_window_addin_add_controls (FlicktermWindowAddin *self, GtkWidget *button, GtkWidget *bar)
{
  g_return_if_fail (flickterm_window_addin_get_window (self) != NULL);
  g_return_if_fail (GTK_IS_WIDGET (button) && gtk_widget_get_parent (button) == NULL);
  g_return_if_fail (bar == NULL || (GTK_IS_WIDGET (bar) && gtk_widget_get_parent (bar) == NULL && bar != button));
  host->add_controls (self, button, bar);
}

/**
 * flickterm_window_addin_add_start_button:
 * @self: a window addin
 * @button: a button for the start of the header, after New Tab
 *
 * It is removed when the addin unloads.
 */
void
flickterm_window_addin_add_start_button (FlicktermWindowAddin *self, GtkWidget *button)
{
  g_return_if_fail (flickterm_window_addin_get_window (self) != NULL);
  g_return_if_fail (GTK_IS_WIDGET (button) && gtk_widget_get_parent (button) == NULL);
  host->add_start_button (self, button);
}

/**
 * flickterm_window_addin_add_bar:
 * @self: a window addin
 * @bar: a widget for right below the tabs, above the bars that come with
 *   a button
 *
 * It is removed when the addin unloads.
 */
void
flickterm_window_addin_add_bar (FlicktermWindowAddin *self, GtkWidget *bar)
{
  g_return_if_fail (flickterm_window_addin_get_window (self) != NULL);
  g_return_if_fail (GTK_IS_WIDGET (bar) && gtk_widget_get_parent (bar) == NULL);
  host->add_bar (self, bar);
}

/**
 * flickterm_window_addin_add_panel:
 * @self: a loaded addin
 * @widget: what the panel shows
 * @title: the panel's name, for its switcher and tooltip
 * @icon_name: (nullable): an icon for it
 * @position: where it goes
 *
 * As flickterm_window_add_panel(); the panel goes when the addin is
 * unloaded.
 */
void
flickterm_window_addin_add_panel (FlicktermWindowAddin *self, GtkWidget *widget, const char *title,
                                  const char *icon_name, FlicktermPanelPosition position)
{
  GtkWindow *window = flickterm_window_addin_get_window (self);

  g_return_if_fail (window != NULL);
  host->add_panel (window, self, widget, title, icon_name, position);
}

/**
 * flickterm_window_addin_add_tab:
 * @self: a loaded addin
 * @widget: what the tab shows
 * @title: the tab's title
 *
 * As flickterm_window_add_tab(); the tab closes when the addin is unloaded,
 * and the addin hears of it when the user closes it (tab_closed).
 */
void
flickterm_window_addin_add_tab (FlicktermWindowAddin *self, GtkWidget *widget, const char *title)
{
  GtkWindow *window = flickterm_window_addin_get_window (self);

  g_return_if_fail (window != NULL);
  host->add_tab (window, self, widget, title);
}

/**
 * flickterm_window_addin_add_split:
 * @self: a loaded addin
 * @widget: what to show
 * @title: its title
 * @place: one of the splits, such as %FLICKTERM_PLACE_SPLIT_RIGHT
 *
 * Shows @widget on that side of the active terminal, and gives it the
 * keyboard; in a tab if there is no active terminal. If the last terminal
 * beside it ends, it becomes a tab. In all else it is as a tab of the
 * addin's: tab_closed tells when the user closes it, and
 * flickterm_window_remove_tab() removes it.
 */
void
flickterm_window_addin_add_split (FlicktermWindowAddin *self, GtkWidget *widget, const char *title,
                                  FlicktermPlace place)
{
  g_return_if_fail (flickterm_window_addin_get_window (self) != NULL);
  g_return_if_fail (GTK_IS_WIDGET (widget) && gtk_widget_get_parent (widget) == NULL);
  g_return_if_fail (title != NULL);
  host->add_split (self, widget, title, place);
}

/**
 * flickterm_window_addin_set_busy:
 * @self: a loaded addin
 * @widget: a tab or split of the addin's
 * @message: (nullable): what closing it now would stop, as a sentence for
 *   the user; %NULL once it is done
 *
 * While there is a message, the user is asked before @widget closes, as
 * with a terminal that runs a program.
 */
void
flickterm_window_addin_set_busy (FlicktermWindowAddin *self, GtkWidget *widget, const char *message)
{
  g_return_if_fail (flickterm_window_addin_get_window (self) != NULL);
  g_return_if_fail (GTK_IS_WIDGET (widget));
  host->set_busy (self, widget, message);
}

/**
 * flickterm_window_addin_add_action:
 * @self: a loaded addin
 * @name: its name: letters, digits and "-", unique in the plugin
 * @title: (nullable): its title in the command palette and among the
 *   shortcuts in Preferences; %NULL to leave it out of both
 * @accels: (nullable): its keys, in the syntax of
 *   gtk_shortcut_trigger_parse_string()
 * @callback: (scope notified) (closure user_data) (destroy destroy): what it does
 * @user_data: for @callback
 * @destroy: (nullable): frees @user_data
 *
 * Adds a command to the window. The user can change its keys if it has a
 * title. Keys that flickterm or another plugin uses stay theirs.
 *
 * Returns: (transfer none) (nullable): the action, to turn it off and on
 */
GSimpleAction *
flickterm_window_addin_add_action (FlicktermWindowAddin *self, const char *name, const char *title,
                                   const char *accels, FlicktermActionCallback callback, gpointer user_data,
                                   GDestroyNotify destroy)
{
  g_return_val_if_fail (flickterm_window_addin_get_window (self) != NULL, NULL);
  g_return_val_if_fail (name != NULL && callback != NULL, NULL);
  return host->add_action (self, name, title, accels, callback, user_data, destroy);
}

/**
 * flickterm_window_addin_add_menu_item:
 * @self: a loaded addin
 * @menu: the menu it goes in
 * @label: the item's label
 * @action: the name of an action of this addin
 */
void
flickterm_window_addin_add_menu_item (FlicktermWindowAddin *self, FlicktermMenu menu, const char *label,
                                      const char *action)
{
  g_return_if_fail (flickterm_window_addin_get_window (self) != NULL);
  g_return_if_fail (label != NULL && action != NULL);
  host->add_menu_item (self, menu, label, action);
}

/**
 * flickterm_window_addin_watch_output:
 * @self: a loaded addin
 * @terminal: a terminal
 * @callback: (scope notified) (closure user_data) (destroy destroy): gets everything its program writes
 * @user_data: for @callback
 * @destroy: (nullable): frees @user_data
 *
 * Ends with the terminal, or when the addin is unloaded. The
 * callback holds up the terminal: do little in it.
 *
 * Returns: an ID for flickterm_window_addin_unwatch_output(), or 0 if the
 *   terminal is closed
 */
guint
flickterm_window_addin_watch_output (FlicktermWindowAddin *self, GtkWidget *terminal,
                                     FlicktermOutputCallback callback, gpointer user_data, GDestroyNotify destroy)
{
  g_return_val_if_fail (flickterm_window_addin_get_window (self) != NULL, 0);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal) && callback != NULL, 0);
  return host->watch_output (self, terminal, callback, user_data, destroy);
}

/**
 * flickterm_window_addin_unwatch_output:
 * @self: a loaded addin
 * @id: from flickterm_window_addin_watch_output()
 */
void
flickterm_window_addin_unwatch_output (FlicktermWindowAddin *self, guint id)
{
  g_return_if_fail (host != NULL);
  host->unwatch_output (self, id);
}

G_DEFINE_INTERFACE (FlicktermAppAddin, flickterm_app_addin, G_TYPE_OBJECT)

static void
flickterm_app_addin_default_init (FlicktermAppAddinInterface *iface)
{
}

/**
 * flickterm_app_addin_load:
 * @self: the addin
 * @app: flickterm
 */
void
flickterm_app_addin_load (FlicktermAppAddin *self, GtkApplication *app)
{
  FlicktermAppAddinInterface *iface = FLICKTERM_APP_ADDIN_GET_IFACE (self);
  if (iface->load != NULL)
    iface->load (self, app);
}

/**
 * flickterm_app_addin_unload:
 * @self: the addin
 * @app: flickterm
 */
void
flickterm_app_addin_unload (FlicktermAppAddin *self, GtkApplication *app)
{
  FlicktermAppAddinInterface *iface = FLICKTERM_APP_ADDIN_GET_IFACE (self);
  if (iface->unload != NULL)
    iface->unload (self, app);
}

/**
 * flickterm_app_addin_create_preferences:
 * @self: the addin
 *
 * Returns: (transfer none) (nullable): a new widget with its settings
 */
GtkWidget *
flickterm_app_addin_create_preferences (FlicktermAppAddin *self)
{
  FlicktermAppAddinInterface *iface = FLICKTERM_APP_ADDIN_GET_IFACE (self);
  return iface->create_preferences != NULL ? iface->create_preferences (self) : NULL;
}

/**
 * flickterm_get_api_version:
 *
 * Returns: %FLICKTERM_PLUGIN_API_VERSION of the running flickterm
 */
guint
flickterm_get_api_version (void)
{
  return FLICKTERM_PLUGIN_API_VERSION;
}

/**
 * flickterm_list_windows:
 *
 * The windows with terminals, not one that is kept ready and has not been
 * shown yet.
 *
 * Returns: (element-type Gtk.Window) (transfer container): the windows
 */
GList *
flickterm_list_windows (void)
{
  g_return_val_if_fail (host != NULL, NULL);
  return host->list_windows ();
}

/**
 * flickterm_get_config_dir:
 * @module: the plugin's module name
 *
 * A directory for the plugin's settings, made if it is not there.
 *
 * Returns: (transfer full) (type filename): its path
 */
char *
flickterm_get_config_dir (const char *module)
{
  char *dir;

  g_return_val_if_fail (module != NULL && *module != '\0' && strpbrk (module, "/\\") == NULL, NULL);
  dir = g_build_filename (g_get_user_config_dir (), "flickterm", "plugins", module, NULL);
  g_mkdir_with_parents (dir, 0700);
  return dir;
}

/**
 * flickterm_window_add_panel:
 * @window: a flickterm window
 * @widget: what the panel shows
 * @title: the panel's name, for its switcher and tooltip
 * @icon_name: (nullable): an icon for it
 * @position: where it goes
 *
 * Adds a panel beside or under the terminals. Panels in the same place
 * share it, with a switcher.
 */
void
flickterm_window_add_panel (GtkWindow *window, GtkWidget *widget, const char *title, const char *icon_name,
                            FlicktermPanelPosition position)
{
  g_return_if_fail (host != NULL);
  host->add_panel (window, NULL, widget, title, icon_name, position);
}

/**
 * flickterm_window_remove_panel:
 * @window: a flickterm window
 * @widget: a widget given to flickterm_window_add_panel()
 */
void
flickterm_window_remove_panel (GtkWindow *window, GtkWidget *widget)
{
  g_return_if_fail (host != NULL);
  host->remove_panel (window, widget);
}

/**
 * flickterm_window_show_panel:
 * @window: a flickterm window
 * @widget: a widget given to flickterm_window_add_panel()
 * @show: %TRUE to bring it into view, %FALSE to hide the panels in its place
 */
void
flickterm_window_show_panel (GtkWindow *window, GtkWidget *widget, gboolean show)
{
  g_return_if_fail (host != NULL);
  host->show_panel (window, widget, show);
}

/**
 * flickterm_window_add_tab:
 * @window: a flickterm window
 * @widget: what the tab shows
 * @title: the tab's title
 *
 * Opens @widget as a tab next to the terminals' tabs.
 */
void
flickterm_window_add_tab (GtkWindow *window, GtkWidget *widget, const char *title)
{
  g_return_if_fail (host != NULL);
  host->add_tab (window, NULL, widget, title);
}

/**
 * flickterm_window_remove_tab:
 * @window: a flickterm window
 * @widget: a widget given to flickterm_window_add_tab()
 *
 * Closes the tab with @widget, also if the user has moved it to another
 * window since. A window closes with its last tab.
 *
 * Returns: %FALSE if there is none: the user has closed it already
 */
gboolean
flickterm_window_remove_tab (GtkWindow *window, GtkWidget *widget)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (widget), FALSE);
  return host->remove_tab (widget);
}

/**
 * flickterm_window_get_active_directory:
 * @window: a flickterm window
 *
 * Returns: (transfer full) (nullable): the active terminal's working
 *   directory
 */
char *
flickterm_window_get_active_directory (GtkWindow *window)
{
  GtkWidget *terminal = flickterm_window_get_active_terminal (window);
  return terminal != NULL ? flickterm_terminal_get_directory (terminal) : NULL;
}

/**
 * flickterm_window_get_active_terminal:
 * @window: a flickterm window
 *
 * Returns: (transfer none) (nullable): the active terminal widget
 */
GtkWidget *
flickterm_window_get_active_terminal (GtkWindow *window)
{
  g_return_val_if_fail (host != NULL, NULL);
  return host->get_active_terminal (window);
}

/**
 * flickterm_window_list_terminals:
 * @window: a flickterm window
 *
 * Every terminal of @window: tab by tab, and within a tab from left to
 * right and top to bottom.
 *
 * Returns: (element-type Gtk.Widget) (transfer container): the terminals
 */
GList *
flickterm_window_list_terminals (GtkWindow *window)
{
  g_return_val_if_fail (host != NULL, NULL);
  return host->list_terminals (window);
}

/**
 * flickterm_window_send_text:
 * @window: a flickterm window
 * @text: what to send to the active terminal's program, as if pasted
 *
 * Returns: %FALSE, with nothing sent, if there is no active terminal, or its
 *   program has ended or has 16 MiB of input still to read
 */
gboolean
flickterm_window_send_text (GtkWindow *window, const char *text)
{
  GtkWidget *terminal = flickterm_window_get_active_terminal (window);
  return terminal != NULL && flickterm_terminal_send_text (terminal, text);
}

/**
 * flickterm_window_open_terminal:
 * @window: a flickterm window
 * @place: where it opens; a split without an active terminal is a tab
 * @command: (nullable) (array zero-terminated=1): the program and its
 *   arguments; %NULL for the user's shell or what the profile says
 * @directory: (nullable): where it starts; %NULL for the active terminal's
 * @environment: (nullable) (array zero-terminated=1): "NAME=value" strings,
 *   added to the usual environment
 * @profile: (nullable): a profile's name or ID; %NULL for the default one
 *
 * Opens a terminal and makes it the active one. In the Flatpak,
 * @environment needs a @command.
 *
 * Returns: (transfer none) (nullable): the terminal
 */
GtkWidget *
flickterm_window_open_terminal (GtkWindow *window, FlicktermPlace place, const char * const *command,
                                const char *directory, const char * const *environment, const char *profile)
{
  g_return_val_if_fail (host != NULL, NULL);
  return host->open_terminal (window, place, command, directory, environment, profile);
}

/**
 * flickterm_terminal_get_window:
 * @terminal: a terminal
 *
 * Returns: (transfer none) (nullable): the window it is in, %NULL if it is closed
 */
GtkWindow *
flickterm_terminal_get_window (GtkWidget *terminal)
{
  GtkRoot *root;

  g_return_val_if_fail (GTK_IS_WIDGET (terminal), NULL);
  root = gtk_widget_get_root (terminal);
  return GTK_IS_WINDOW (root) ? GTK_WINDOW (root) : NULL;
}

/**
 * flickterm_terminal_get_title:
 * @terminal: a terminal of a flickterm window
 *
 * Returns: (transfer full) (nullable): the title its tab shows
 */
char *
flickterm_terminal_get_title (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, NULL);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), NULL);
  return host->terminal_get_title (terminal);
}

/**
 * flickterm_terminal_get_profile:
 * @terminal: a terminal of a flickterm window
 *
 * Returns: (transfer full) (nullable): the ID of the profile it was opened with
 */
char *
flickterm_terminal_get_profile (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, NULL);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), NULL);
  return host->terminal_get_profile (terminal);
}

/**
 * flickterm_terminal_get_text:
 * @terminal: a terminal of a flickterm window
 *
 * Returns: (transfer full) (nullable): the screen and the history before it, as plain text
 */
char *
flickterm_terminal_get_text (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, NULL);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), NULL);
  return host->terminal_get_text (terminal, FALSE);
}

/**
 * flickterm_terminal_get_selection:
 * @terminal: a terminal of a flickterm window
 *
 * Returns: (transfer full) (nullable): the selected text
 */
char *
flickterm_terminal_get_selection (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, NULL);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), NULL);
  return host->terminal_get_text (terminal, TRUE);
}

/**
 * flickterm_terminal_is_busy:
 * @terminal: a terminal of a flickterm window
 *
 * Returns: whether a program other than the idle shell runs in it
 */
gboolean
flickterm_terminal_is_busy (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_is_busy (terminal);
}

/**
 * flickterm_terminal_get_program:
 * @terminal: a terminal of a flickterm window
 *
 * The program that makes the terminal busy, such as "vim" or "ssh".
 *
 * Returns: (transfer full) (nullable): its name, or %NULL if the terminal is
 *   not busy or the name is not known
 */
char *
flickterm_terminal_get_program (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, NULL);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), NULL);
  return host->terminal_get_program (terminal);
}

/**
 * flickterm_terminal_get_exit_status:
 * @terminal: a terminal of a flickterm window
 * @status: (out) (optional): how its program ended
 *
 * Also for a closed terminal: in terminal_removed, for example.
 *
 * Returns: %FALSE if its program has not ended by itself
 */
gboolean
flickterm_terminal_get_exit_status (GtkWidget *terminal, int *status)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_get_exit_status (terminal, status);
}

/**
 * flickterm_terminal_focus:
 * @terminal: a terminal of a flickterm window
 *
 * Brings the terminal into view, its window too, and gives it the keyboard.
 *
 * Returns: %FALSE if it is closed
 */
gboolean
flickterm_terminal_focus (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_focus (terminal);
}

/**
 * flickterm_terminal_close:
 * @terminal: a terminal of a flickterm window
 *
 * Closes the terminal without asking; its program is told to end.
 *
 * Returns: %FALSE if it is closed already
 */
gboolean
flickterm_terminal_close (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_close (terminal);
}

/**
 * flickterm_terminal_move:
 * @terminal: a terminal of a flickterm window
 * @place: %FLICKTERM_PLACE_TAB or %FLICKTERM_PLACE_WINDOW
 *
 * Moves the terminal, with its program running.
 *
 * Returns: %FALSE if it is closed, or @place is not a tab or a window
 */
gboolean
flickterm_terminal_move (GtkWidget *terminal, FlicktermPlace place)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_move (terminal, place);
}

/**
 * flickterm_terminal_send_input:
 * @terminal: a terminal of a flickterm window
 * @data: what to send
 *
 * Sends bytes as they are, as keys would: "\x03" is Ctrl+C.
 *
 * Returns: %FALSE if the terminal is closed, or its program has ended or has
 *   16 MiB of input still to read
 */
gboolean
flickterm_terminal_send_input (GtkWidget *terminal, GBytes *data)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_send_input (terminal, data);
}

/**
 * flickterm_terminal_paste:
 * @terminal: a terminal of a flickterm window
 * @text: what to paste
 *
 * As when the user pastes: text that could run commands is asked about
 * first, unless they turned that off. What comes of the question is not told.
 *
 * Returns: %FALSE if the terminal is closed, or its program has ended or has
 *   16 MiB of input still to read; %TRUE also when the user is asked
 */
gboolean
flickterm_terminal_paste (GtkWidget *terminal, const char *text)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_paste (terminal, text);
}

/**
 * flickterm_terminal_notify:
 * @terminal: a terminal of a flickterm window
 * @title: the title, plain text
 * @body: (nullable): the text
 *
 * Shows a desktop notification; a click on it brings the terminal into view.
 *
 * Returns: %FALSE if the terminal is closed
 */
gboolean
flickterm_terminal_notify (GtkWidget *terminal, const char *title, const char *body)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  return host->terminal_notify (terminal, title, body);
}

/**
 * flickterm_terminal_get_directory:
 * @terminal: a terminal of a flickterm window
 *
 * Returns: (transfer full) (nullable): its working directory
 */
char *
flickterm_terminal_get_directory (GtkWidget *terminal)
{
  g_return_val_if_fail (host != NULL, NULL);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), NULL);
  return host->terminal_get_directory (terminal);
}

/**
 * flickterm_terminal_send_text:
 * @terminal: a terminal of a flickterm window
 * @text: what to send to its program, as if pasted
 *
 * Sends to @terminal, whichever terminal is active. The user is not asked.
 *
 * Returns: %FALSE, with nothing sent, if the terminal is closed, or its
 *   program has ended or has 16 MiB of input still to read
 */
gboolean
flickterm_terminal_send_text (GtkWidget *terminal, const char *text)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  g_return_val_if_fail (text != NULL, FALSE);
  return host->terminal_send_text (terminal, text, FALSE);
}

/**
 * flickterm_terminal_run_command:
 * @terminal: a terminal of a flickterm window
 * @command: what to send, followed by Enter
 *
 * Like flickterm_terminal_send_text(), and presses Enter after it. It goes
 * to whatever program runs in the terminal, which may not be the shell.
 *
 * Returns: %FALSE, with nothing sent, if the terminal is closed, or its
 *   program has ended or has 16 MiB of input still to read
 */
gboolean
flickterm_terminal_run_command (GtkWidget *terminal, const char *command)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  g_return_val_if_fail (command != NULL, FALSE);
  return host->terminal_send_text (terminal, command, TRUE);
}

/**
 * flickterm_terminal_change_directory:
 * @terminal: a terminal of a flickterm window
 * @directory: where to go
 *
 * Has the terminal's shell go to a folder, by typing the command for it. What
 * was typed there and not entered is cleared.
 *
 * Returns: %FALSE, with nothing typed, if a program runs in the terminal, or
 *   it was not started with a shell that is known
 */
gboolean
flickterm_terminal_change_directory (GtkWidget *terminal, const char *directory)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  g_return_val_if_fail (directory != NULL, FALSE);
  return host->terminal_change_directory (terminal, directory);
}
