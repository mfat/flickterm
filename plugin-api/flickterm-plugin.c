/* SPDX-License-Identifier: GPL-3.0-or-later */
#define FLICKTERM_PLUGIN_COMPILATION
#include "flickterm-plugin.h"

static const FlicktermPluginHost *host;

void
flickterm_plugin_host_set (const FlicktermPluginHost *implementation)
{
  host = implementation;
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
  host->add_panel (window, widget, title, icon_name, position);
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
  host->add_tab (window, widget, title);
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
  g_return_val_if_fail (host != NULL, NULL);
  return host->get_active_directory (window);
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
 * Returns: %FALSE if there is no active terminal or its program has ended
 */
gboolean
flickterm_window_send_text (GtkWindow *window, const char *text)
{
  GtkWidget *terminal = flickterm_window_get_active_terminal (window);
  return terminal != NULL && flickterm_terminal_send_text (terminal, text);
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
 * Returns: %FALSE if the terminal is closed or its program has ended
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
 * Returns: %FALSE if the terminal is closed or its program has ended
 */
gboolean
flickterm_terminal_run_command (GtkWidget *terminal, const char *command)
{
  g_return_val_if_fail (host != NULL, FALSE);
  g_return_val_if_fail (GTK_IS_WIDGET (terminal), FALSE);
  g_return_val_if_fail (command != NULL, FALSE);
  return host->terminal_send_text (terminal, command, TRUE);
}
