/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <glib/gi18n.h>

#include "flick-shortcuts.h"

/* Splits follow Ghostty's defaults (same core, familiar keys); tabs follow
 * GNOME Terminal and Console. Ctrl+Shift for anything a shell could want
 * plain Ctrl for. */
static const FlickShortcut defaults[] = {
  { "win.copy",            "<Control><Shift>c",                         N_("Copy") },
  { "win.paste",           "<Control><Shift>v",                         N_("Paste") },
  { "win.select-all",      "<Control><Shift>a",                         N_("Select All") },
  { "win.find",            "<Control><Shift>f",                         N_("Find") },
  { "win.find-previous",   "",                                          N_("Find Previous") },
  { "win.find-next",       "",                                          N_("Find Next") },
  { "win.scroll-top",      "",                                          N_("Scroll to Top") },
  { "win.scroll-bottom",   "",                                          N_("Scroll to Bottom") },
  { "win.scroll-page-up",  "",                                          N_("Scroll Up One Page") },
  { "win.scroll-page-down", "",                                         N_("Scroll Down One Page") },
  { "win.clear",           "<Control><Shift>k",                         N_("Clear") },
  { "win.reset",           "",                                          N_("Reset") },
  { "win.context-menu",    "Menu|<Shift>F10",                           N_("Open Menu") },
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

  { "win.split-left",      "",                                          N_("Split Left") },
  { "win.split-right",     "<Control><Shift>o",                         N_("Split Right") },
  { "win.split-up",        "",                                          N_("Split Up") },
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
  { "win.move-split('left')", "",                                       N_("Move Split Left") },
  { "win.move-split('right')", "",                                      N_("Move Split Right") },
  { "win.move-split('up')", "",                                         N_("Move Split Up") },
  { "win.move-split('down')", "",                                       N_("Move Split Down") },
  { "win.resize('left')",  "<Control><Alt><Shift>Left",                 N_("Move Divider Left") },
  { "win.resize('right')", "<Control><Alt><Shift>Right",                N_("Move Divider Right") },
  { "win.resize('up')",    "<Control><Alt><Shift>Up",                   N_("Move Divider Up") },
  { "win.resize('down')",  "<Control><Alt><Shift>Down",                 N_("Move Divider Down") },

  { "win.toggle-fullscreen", "F11",                                     N_("Fullscreen") },
  { "win.command-palette", "<Control><Shift>p",                         N_("Command Palette") },
  { "app.preferences",     "<Control>comma",                            N_("Preferences") },
  { "app.new-window",      "<Control><Shift>n",                         N_("New Window") },
  { "app.quit",            "<Control><Shift>q",                         N_("Quit") },
};

/* A Mac's instead: Command, which no shell wants, so without Shift. As in
 * Ghostty and Terminal there. The others are the same everywhere. */
static const struct { const char *action, *accels; } macos[] = {
  { "win.copy",            "<Meta>c" },
  { "win.paste",           "<Meta>v" },
  { "win.select-all",      "<Meta>a" },
  { "win.find",            "<Meta>f" },
  { "win.find-previous",   "<Meta><Shift>g" },
  { "win.find-next",       "<Meta>g" },
  { "win.scroll-top",      "<Meta>Home" },
  { "win.scroll-bottom",   "<Meta>End" },
  { "win.scroll-page-up",  "<Meta>Page_Up" },
  { "win.scroll-page-down", "<Meta>Page_Down" },
  { "win.clear",           "<Meta>k" },
  { "win.prompt-previous", "<Meta>Up" },
  { "win.prompt-next",     "<Meta>Down" },
  { "win.zoom-in",         "<Meta>plus|<Meta>equal|<Meta>KP_Add" },
  { "win.zoom-out",        "<Meta>minus|<Meta>KP_Subtract" },
  { "win.zoom-reset",      "<Meta>0|<Meta>KP_0" },
  { "win.new-tab",         "<Meta>t" },
  /* The brackets with Shift are braces. */
  { "win.next-tab",        "<Meta><Shift>bracketright|<Meta><Shift>braceright|<Control>Tab" },
  { "win.previous-tab",    "<Meta><Shift>bracketleft|<Meta><Shift>braceleft|<Control><Shift>Tab|<Control><Shift>ISO_Left_Tab" },
  { "win.select-tab(1)",   "<Meta>1" },
  { "win.select-tab(2)",   "<Meta>2" },
  { "win.select-tab(3)",   "<Meta>3" },
  { "win.select-tab(4)",   "<Meta>4" },
  { "win.select-tab(5)",   "<Meta>5" },
  { "win.select-tab(6)",   "<Meta>6" },
  { "win.select-tab(7)",   "<Meta>7" },
  { "win.select-tab(8)",   "<Meta>8" },
  { "win.select-tab(0)",   "<Meta>9" },
  { "win.split-right",     "<Meta>d" },
  { "win.split-down",      "<Meta><Shift>d" },
  { "win.close-pane",      "<Meta>w" },
  { "win.zoom-pane",       "<Meta><Shift>Return" },
  { "win.move-pane-to-tab", "<Meta><Alt><Shift>t" },
  { "win.move-pane-to-window", "<Meta><Alt><Shift>n" },
  { "win.equalize",        "<Meta><Control>equal" },
  { "win.focus('left')",   "<Meta><Alt>Left" },
  { "win.focus('right')",  "<Meta><Alt>Right" },
  { "win.focus('up')",     "<Meta><Alt>Up" },
  { "win.focus('down')",   "<Meta><Alt>Down" },
  { "win.resize('left')",  "<Meta><Control>Left" },
  { "win.resize('right')", "<Meta><Control>Right" },
  { "win.resize('up')",    "<Meta><Control>Up" },
  { "win.resize('down')",  "<Meta><Control>Down" },
  { "win.toggle-fullscreen", "<Meta><Control>f|F11" },
  { "win.command-palette", "<Meta><Shift>p" },
  { "app.preferences",     "<Meta>comma" },
  { "app.new-window",      "<Meta>n" },
  { "app.quit",            "<Meta>q" },
};

char *
flick_shortcuts_for_macos (const char *action,
                           const char *accels)
{
  for (gsize i = 0; i < G_N_ELEMENTS (macos); i++)
    if (g_str_equal (macos[i].action, action))
      return g_strdup (macos[i].accels);
  if (!g_str_has_prefix (action, "win.plugin."))
    return g_strdup (accels);
  /* A plugin gives the keys of other systems: Command for their Ctrl. */
  g_auto (GStrv) parts = g_strsplit (accels, "<Control>", -1);
  return g_strjoinv ("<Meta>", parts);
}

const FlickShortcut *
flick_shortcuts_table (gsize *n_shortcuts)
{
  *n_shortcuts = G_N_ELEMENTS (defaults);
  return defaults;
}
