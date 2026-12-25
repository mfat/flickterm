/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Between libflickterm-plugin-1 and flickterm, which supplies what the
 * functions in flickterm-plugin.h do. Not installed, and not for plugins:
 * it changes with every version. */
#pragma once

#include "flickterm-plugin.h"

G_BEGIN_DECLS

typedef struct {
  void       (* add_controls)         (FlicktermWindowAddin *owner, GtkWidget *button, GtkWidget *bar);
  void       (* add_start_button)     (FlicktermWindowAddin *owner, GtkWidget *button);
  void       (* add_bar)              (FlicktermWindowAddin *owner, GtkWidget *bar);
  void       (* add_panel)            (GtkWindow *window, FlicktermWindowAddin *owner, GtkWidget *widget,
                                       const char *title, const char *icon_name, FlicktermPanelPosition position);
  void       (* remove_panel)         (GtkWindow *window, GtkWidget *widget);
  void       (* show_panel)           (GtkWindow *window, GtkWidget *widget, gboolean show);
  void       (* add_tab)              (GtkWindow *window, FlicktermWindowAddin *owner, GtkWidget *widget,
                                       const char *title);
  void       (* add_split)            (FlicktermWindowAddin *owner, GtkWidget *widget, const char *title,
                                       FlicktermPlace place);
  void       (* set_busy)             (FlicktermWindowAddin *owner, GtkWidget *widget, const char *message);
  gboolean   (* remove_tab)           (GtkWidget *widget);
  GtkWidget *(* get_active_terminal)  (GtkWindow *window);
  GList     *(* list_terminals)       (GtkWindow *window);
  GtkWidget *(* open_terminal)        (GtkWindow *window, FlicktermPlace place, const char * const *command,
                                       const char *directory, const char * const *environment, const char *profile);
  GList     *(* list_windows)         (void);

  GtkWindow *(* addin_get_window)     (FlicktermWindowAddin *addin);
  GSimpleAction *(* add_action)       (FlicktermWindowAddin *addin, const char *name, const char *title,
                                       const char *accels, FlicktermActionCallback callback, gpointer user_data,
                                       GDestroyNotify destroy);
  void       (* add_menu_item)        (FlicktermWindowAddin *addin, FlicktermMenu menu, const char *label,
                                       const char *action);
  guint      (* watch_output)         (FlicktermWindowAddin *addin, GtkWidget *terminal,
                                       FlicktermOutputCallback callback, gpointer user_data, GDestroyNotify destroy);
  void       (* unwatch_output)       (FlicktermWindowAddin *addin, guint id);

  char      *(* terminal_get_directory) (GtkWidget *terminal);
  char      *(* terminal_get_title)   (GtkWidget *terminal);
  char      *(* terminal_get_profile) (GtkWidget *terminal);
  char      *(* terminal_get_text)    (GtkWidget *terminal, gboolean selection);
  gboolean   (* terminal_is_busy)     (GtkWidget *terminal);
  char     * (* terminal_get_program) (GtkWidget *terminal);
  gboolean   (* terminal_change_directory) (GtkWidget *terminal, const char *directory);
  gboolean   (* terminal_get_exit_status) (GtkWidget *terminal, int *status);
  gboolean   (* terminal_focus)       (GtkWidget *terminal);
  gboolean   (* terminal_close)       (GtkWidget *terminal);
  gboolean   (* terminal_move)        (GtkWidget *terminal, FlicktermPlace place);
  gboolean   (* terminal_send_text)   (GtkWidget *terminal, const char *text, gboolean run);
  gboolean   (* terminal_send_input)  (GtkWidget *terminal, GBytes *data);
  gboolean   (* terminal_paste)       (GtkWidget *terminal, const char *text);
  gboolean   (* terminal_notify)      (GtkWidget *terminal, const char *title, const char *body);
  void (* watch_program) (FlicktermWindowAddin *, const char * const *, const char *,
                          FlicktermProgramCallback, gpointer, GDestroyNotify);
  GSimpleAction *(* add_program_command) (FlicktermWindowAddin *, guint, const char *, const char *,
                                          gboolean, gboolean, FlicktermActionCallback, gpointer, GDestroyNotify);
  void (* set_program_command_keys) (FlicktermWindowAddin *, GSimpleAction *, const char *);
} FlicktermPluginHost;

FLICKTERM_PLUGIN_API
void        flickterm_plugin_host_set     (const FlicktermPluginHost *host);

G_END_DECLS
