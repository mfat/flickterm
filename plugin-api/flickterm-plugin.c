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
 * flickterm_window_send_text:
 * @window: a flickterm window
 * @text: what to send to the active terminal's program, as if pasted
 */
void
flickterm_window_send_text (GtkWindow *window, const char *text)
{
  g_return_if_fail (host != NULL);
  host->send_text (window, text);
}
