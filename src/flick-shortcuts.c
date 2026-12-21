/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <glib/gi18n.h>

#include "flick-shortcuts.h"

/* Splits follow Ghostty's defaults (same core, familiar keys); tabs follow
 * GNOME Terminal and Console. Ctrl+Shift for anything a shell could want
 * plain Ctrl for. */
static const FlickShortcut defaults[] = {
  { "win.copy",            "<Control><Shift>c",                         N_("Copy") },
  { "win.paste",           "<Control><Shift>v",                         N_("Paste") },
  { "win.find",            "<Control><Shift>f",                         N_("Find") },
  { "win.prompt-previous", "<Control><Shift>Up",                        N_("Previous Prompt") },
  { "win.prompt-next",     "<Control><Shift>Down",                      N_("Next Prompt") },
  { "win.zoom-in",         "<Control>plus|<Control>equal|<Control>KP_Add", N_("Zoom In") },
  { "win.zoom-out",        "<Control>minus|<Control>KP_Subtract",       N_("Zoom Out") },
  { "win.zoom-reset",      "<Control>0|<Control>KP_0",                  N_("Reset Zoom") },

  { "win.new-tab",         "<Control><Shift>t",                         N_("New Tab") },
  { "win.next-tab",        "<Control>Page_Down",                        N_("Next Tab") },
  { "win.previous-tab",    "<Control>Page_Up",                          N_("Previous Tab") },
  { "win.move-tab-right",  "<Control><Shift>Page_Down",                 N_("Move Tab Right") },
  { "win.move-tab-left",   "<Control><Shift>Page_Up",                   N_("Move Tab Left") },
  { "win.select-tab(1)",   "<Alt>1",                                    N_("Switch to Tab 1") },
  { "win.select-tab(2)",   "<Alt>2",                                    N_("Switch to Tab 2") },
  { "win.select-tab(3)",   "<Alt>3",                                    N_("Switch to Tab 3") },
  { "win.select-tab(4)",   "<Alt>4",                                    N_("Switch to Tab 4") },
  { "win.select-tab(5)",   "<Alt>5",                                    N_("Switch to Tab 5") },
  { "win.select-tab(6)",   "<Alt>6",                                    N_("Switch to Tab 6") },
  { "win.select-tab(7)",   "<Alt>7",                                    N_("Switch to Tab 7") },
  { "win.select-tab(8)",   "<Alt>8",                                    N_("Switch to Tab 8") },
  { "win.select-tab(0)",   "<Alt>9",                                    N_("Switch to Last Tab") },

  { "win.split-right",     "<Control><Shift>o",                         N_("Split Right") },
  { "win.split-down",      "<Control><Shift>e",                         N_("Split Down") },
  { "win.close-pane",      "<Control><Shift>w",                         N_("Close Terminal") },
  { "win.zoom-pane",       "<Control><Shift>Return",                    N_("Maximize Terminal") },
  { "win.move-pane-to-tab", "<Control><Alt><Shift>t",                   N_("Move Terminal to New Tab") },
  { "win.move-pane-to-window", "<Control><Alt><Shift>n",                N_("Move Terminal to New Window") },
  { "win.equalize",        "<Control><Alt><Shift>equal",                N_("Equalize Splits") },
  { "win.focus('left')",   "<Control><Alt>Left",                        N_("Focus Terminal on the Left") },
  { "win.focus('right')",  "<Control><Alt>Right",                       N_("Focus Terminal on the Right") },
  { "win.focus('up')",     "<Control><Alt>Up",                          N_("Focus Terminal Above") },
  { "win.focus('down')",   "<Control><Alt>Down",                        N_("Focus Terminal Below") },
  { "win.resize('left')",  "<Control><Alt><Shift>Left",                 N_("Move Divider Left") },
  { "win.resize('right')", "<Control><Alt><Shift>Right",                N_("Move Divider Right") },
  { "win.resize('up')",    "<Control><Alt><Shift>Up",                   N_("Move Divider Up") },
  { "win.resize('down')",  "<Control><Alt><Shift>Down",                 N_("Move Divider Down") },

  { "win.toggle-fullscreen", "F11",                                     N_("Fullscreen") },
  { "app.preferences",     "<Control>comma",                            N_("Preferences") },
  { "app.new-window",      "<Control><Shift>n",                         N_("New Window") },
  { "app.quit",            "<Control><Shift>q",                         N_("Quit") },
};

const FlickShortcut *
flick_shortcuts_get_defaults (gsize *n_shortcuts)
{
  *n_shortcuts = G_N_ELEMENTS (defaults);
  return defaults;
}

GtkEventController *
flick_shortcuts_new_controller (void)
{
  GtkEventController *controller = gtk_shortcut_controller_new ();

  gtk_event_controller_set_propagation_phase (controller, GTK_PHASE_CAPTURE);
  gtk_shortcut_controller_set_scope (GTK_SHORTCUT_CONTROLLER (controller), GTK_SHORTCUT_SCOPE_MANAGED);
  for (gsize i = 0; i < G_N_ELEMENTS (defaults); i++)
    {
      g_autofree char *name = NULL;
      g_autoptr (GVariant) target = NULL;
      g_autoptr (GError) error = NULL;

      if (!g_action_parse_detailed_name (defaults[i].action, &name, &target, &error))
        {
          g_critical ("shortcut %s: %s", defaults[i].action, error->message);
          continue;
        }
      GtkShortcut *shortcut = gtk_shortcut_new (gtk_shortcut_trigger_parse_string (defaults[i].accels),
                                                gtk_named_action_new (name));
      if (target != NULL)
        gtk_shortcut_set_arguments (shortcut, target);
      gtk_shortcut_controller_add_shortcut (GTK_SHORTCUT_CONTROLLER (controller), shortcut);
    }
  return controller;
}
