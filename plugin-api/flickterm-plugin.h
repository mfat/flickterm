/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The flickterm plugin API (libflickterm-plugin-1, GObject introspection
 * namespace "Flickterm" 1): what plugins in C or Python see. A plugin
 * implements FlicktermWindowAddin; flickterm calls load() for each window
 * (and unload() when the plugin is turned off or the window closes). */
#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

/**
 * FLICKTERM_PLUGIN_API_VERSION:
 *
 * The version of this interface: raised when something is added. What is
 * there stays as it is within "Flickterm" 1. A plugin names the version it
 * needs in its .plugin file (X-Flickterm-Api).
 */
#define FLICKTERM_PLUGIN_API_VERSION 8

#if defined(__GI_SCANNER__)
# define FLICKTERM_PLUGIN_API extern
#elif defined(_WIN32) && defined(FLICKTERM_PLUGIN_COMPILATION)
# define FLICKTERM_PLUGIN_API __declspec(dllexport) extern
#elif defined(_WIN32)
# define FLICKTERM_PLUGIN_API __declspec(dllimport) extern
#elif defined(FLICKTERM_PLUGIN_COMPILATION)
# define FLICKTERM_PLUGIN_API __attribute__((visibility("default"))) extern
#else
# define FLICKTERM_PLUGIN_API extern
#endif

/**
 * FlicktermPanelPosition:
 * @FLICKTERM_PANEL_LEFT: a side panel on the left
 * @FLICKTERM_PANEL_RIGHT: a side panel on the right
 * @FLICKTERM_PANEL_BOTTOM: a panel under the terminals
 *
 * Where a panel goes in a window.
 */
typedef enum {
  FLICKTERM_PANEL_LEFT,
  FLICKTERM_PANEL_RIGHT,
  FLICKTERM_PANEL_BOTTOM,
} FlicktermPanelPosition;

FLICKTERM_PLUGIN_API
GType flickterm_panel_position_get_type (void);
#define FLICKTERM_TYPE_PANEL_POSITION (flickterm_panel_position_get_type ())

/**
 * FlicktermPlace:
 * @FLICKTERM_PLACE_TAB: a new tab
 * @FLICKTERM_PLACE_SPLIT_RIGHT: beside the active terminal
 * @FLICKTERM_PLACE_SPLIT_DOWN: under the active terminal
 * @FLICKTERM_PLACE_WINDOW: a new window
 * @FLICKTERM_PLACE_SPLIT_LEFT: beside the active terminal, on its left
 * @FLICKTERM_PLACE_SPLIT_UP: above the active terminal
 *
 * Where a terminal opens or moves to.
 */
typedef enum {
  FLICKTERM_PLACE_TAB,
  FLICKTERM_PLACE_SPLIT_RIGHT,
  FLICKTERM_PLACE_SPLIT_DOWN,
  FLICKTERM_PLACE_WINDOW,
  FLICKTERM_PLACE_SPLIT_LEFT,   /* since 8, so after the others */
  FLICKTERM_PLACE_SPLIT_UP,
} FlicktermPlace;

FLICKTERM_PLUGIN_API
GType flickterm_place_get_type (void);
#define FLICKTERM_TYPE_PLACE (flickterm_place_get_type ())

/**
 * FlicktermMenu:
 * @FLICKTERM_MENU_MAIN: the window's main menu
 * @FLICKTERM_MENU_TERMINAL: the menu of a right click on a terminal
 * @FLICKTERM_MENU_SPLIT: Split in the same menu, after the directions: for
 *   what opens next to a terminal
 *
 * Menus that take a plugin's items.
 */
typedef enum {
  FLICKTERM_MENU_MAIN,
  FLICKTERM_MENU_TERMINAL,
  FLICKTERM_MENU_SPLIT,
} FlicktermMenu;

FLICKTERM_PLUGIN_API
GType flickterm_menu_get_type (void);
#define FLICKTERM_TYPE_MENU (flickterm_menu_get_type ())

#define FLICKTERM_TYPE_WINDOW_ADDIN (flickterm_window_addin_get_type ())
FLICKTERM_PLUGIN_API
G_DECLARE_INTERFACE (FlicktermWindowAddin, flickterm_window_addin, FLICKTERM, WINDOW_ADDIN, GObject)

/**
 * FlicktermWindowAddinInterface:
 * @load: the plugin is turned on for @window: add panels and so on
 * @unload: the plugin is turned off, or the window closes: take back what
 *   load() added
 * @active_terminal_changed: another terminal of @window is the active one,
 *   or none is (NULL: a plugin's tab is selected)
 * @active_directory_changed: the active terminal's directory is another
 *   one, or (NULL) there is none
 * @terminal_added: a terminal opened in @window or was moved to it
 * @terminal_removed: a terminal of @window closed or was moved to another
 *   window
 * @tab_closed: the user closed a tab or split this addin had opened with @widget
 *
 * All are optional, and called on the main thread, never before load() or
 * after unload(). A moment after load() come the terminals that are there
 * already, the active one and its directory, as if they were new.
 */
struct _FlicktermWindowAddinInterface
{
  GTypeInterface parent_iface;

  void (* load)   (FlicktermWindowAddin *self,
                   GtkWindow            *window);
  void (* unload) (FlicktermWindowAddin *self,
                   GtkWindow            *window);
  void (* active_terminal_changed)  (FlicktermWindowAddin *self,
                                     GtkWindow            *window,
                                     GtkWidget            *terminal);
  void (* active_directory_changed) (FlicktermWindowAddin *self,
                                     GtkWindow            *window,
                                     const char           *directory);
  void (* terminal_added)           (FlicktermWindowAddin *self,
                                     GtkWindow            *window,
                                     GtkWidget            *terminal);
  void (* terminal_removed)         (FlicktermWindowAddin *self,
                                     GtkWindow            *window,
                                     GtkWidget            *terminal);
  void (* tab_closed)               (FlicktermWindowAddin *self,
                                     GtkWindow            *window,
                                     GtkWidget            *widget);
};

/**
 * FlicktermActionCallback:
 * @self: the addin that added the action
 * @user_data: what was given with the callback
 */
typedef void (* FlicktermActionCallback) (FlicktermWindowAddin *self,
                                          gpointer              user_data);
/**
 * FlicktermProgramCallback:
 * @self: the addin that watches
 * @terminal: (nullable): the active terminal, or %NULL on detach
 * @pid: the foreground process group leader, or zero
 * @session: opaque token for adding commands, or zero on detach
 * @user_data: what was given with the callback
 */
typedef void (* FlicktermProgramCallback) (FlicktermWindowAddin *self,
                                           GtkWidget            *terminal,
                                           int                   pid,
                                           guint                 session,
                                           gpointer              user_data);

/**
 * FlicktermOutputCallback:
 * @self: the addin that watches
 * @terminal: the terminal
 * @data: what its program wrote, escape sequences and all; it can start or
 *   end in the middle of one, or of a character
 * @user_data: what was given with the callback
 */
typedef void (* FlicktermOutputCallback) (FlicktermWindowAddin *self,
                                          GtkWidget            *terminal,
                                          GBytes               *data,
                                          gpointer              user_data);

#define FLICKTERM_TYPE_APP_ADDIN (flickterm_app_addin_get_type ())
FLICKTERM_PLUGIN_API
G_DECLARE_INTERFACE (FlicktermAppAddin, flickterm_app_addin, FLICKTERM, APP_ADDIN, GObject)

/**
 * FlicktermAppAddinInterface:
 * @load: the plugin is turned on, or flickterm starts with it: once, before
 *   any window's addin
 * @unload: the plugin is turned off, after every window's addin, or
 *   flickterm quits
 * @create_preferences: a widget with the plugin's settings, for a dialog
 *   that Preferences opens. Without it the plugin has no settings button
 *
 * All are optional.
 */
struct _FlicktermAppAddinInterface
{
  GTypeInterface parent_iface;

  void        (* load)               (FlicktermAppAddin *self,
                                      GtkApplication    *app);
  void        (* unload)             (FlicktermAppAddin *self,
                                      GtkApplication    *app);
  GtkWidget * (* create_preferences) (FlicktermAppAddin *self);
};

FLICKTERM_PLUGIN_API
void        flickterm_app_addin_load               (FlicktermAppAddin *self,
                                                    GtkApplication    *app);
FLICKTERM_PLUGIN_API
void        flickterm_app_addin_unload             (FlicktermAppAddin *self,
                                                    GtkApplication    *app);
FLICKTERM_PLUGIN_API
GtkWidget  *flickterm_app_addin_create_preferences (FlicktermAppAddin *self);

FLICKTERM_PLUGIN_API
void        flickterm_window_addin_load   (FlicktermWindowAddin *self,
                                           GtkWindow            *window);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_unload (FlicktermWindowAddin *self,
                                           GtkWindow            *window);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_active_terminal_changed  (FlicktermWindowAddin *self,
                                                             GtkWindow            *window,
                                                             GtkWidget            *terminal);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_active_directory_changed (FlicktermWindowAddin *self,
                                                             GtkWindow            *window,
                                                             const char           *directory);

FLICKTERM_PLUGIN_API
void        flickterm_window_addin_terminal_added   (FlicktermWindowAddin *self,
                                                     GtkWindow            *window,
                                                     GtkWidget            *terminal);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_terminal_removed (FlicktermWindowAddin *self,
                                                     GtkWindow            *window,
                                                     GtkWidget            *terminal);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_tab_closed       (FlicktermWindowAddin *self,
                                                     GtkWindow            *window,
                                                     GtkWidget            *widget);

/* What an addin adds with these goes with it: flickterm takes it back after
 * unload(). */
FLICKTERM_PLUGIN_API
GtkWindow  *flickterm_window_addin_get_window    (FlicktermWindowAddin    *self);
FLICKTERM_PLUGIN_API
void flickterm_window_addin_watch_program (FlicktermWindowAddin *self, const char * const *names,
                                           const char *title, FlicktermProgramCallback callback,
                                           gpointer user_data, GDestroyNotify destroy);
FLICKTERM_PLUGIN_API
GSimpleAction *flickterm_window_addin_add_program_command (FlicktermWindowAddin *self, guint session,
                                                           const char *label, const char *icon_name,
                                                           gboolean quick, gboolean toggle,
                                                           FlicktermActionCallback callback,
                                                           gpointer user_data, GDestroyNotify destroy);
FLICKTERM_PLUGIN_API
void flickterm_window_addin_set_program_command_keys (FlicktermWindowAddin *self, GSimpleAction *command,
                                                      const char *keys);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_add_controls  (FlicktermWindowAddin *self,
                                                   GtkWidget            *button,
                                                   GtkWidget            *bar);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_add_start_button (FlicktermWindowAddin *self,
                                                      GtkWidget            *button);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_add_bar       (FlicktermWindowAddin    *self,
                                                  GtkWidget               *bar);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_add_panel     (FlicktermWindowAddin    *self,
                                                  GtkWidget               *widget,
                                                  const char              *title,
                                                  const char              *icon_name,
                                                  FlicktermPanelPosition   position);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_add_tab       (FlicktermWindowAddin    *self,
                                                  GtkWidget               *widget,
                                                  const char              *title);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_add_split     (FlicktermWindowAddin    *self,
                                                  GtkWidget               *widget,
                                                  const char              *title,
                                                  FlicktermPlace           place);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_set_busy      (FlicktermWindowAddin    *self,
                                                  GtkWidget               *widget,
                                                  const char              *message);
FLICKTERM_PLUGIN_API
GSimpleAction *
            flickterm_window_addin_add_action    (FlicktermWindowAddin    *self,
                                                  const char              *name,
                                                  const char              *title,
                                                  const char              *accels,
                                                  FlicktermActionCallback  callback,
                                                  gpointer                 user_data,
                                                  GDestroyNotify           destroy);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_add_menu_item (FlicktermWindowAddin    *self,
                                                  FlicktermMenu            menu,
                                                  const char              *label,
                                                  const char              *action);
FLICKTERM_PLUGIN_API
guint       flickterm_window_addin_watch_output  (FlicktermWindowAddin    *self,
                                                  GtkWidget               *terminal,
                                                  FlicktermOutputCallback  callback,
                                                  gpointer                 user_data,
                                                  GDestroyNotify           destroy);
FLICKTERM_PLUGIN_API
void        flickterm_window_addin_unwatch_output (FlicktermWindowAddin   *self,
                                                   guint                   id);

FLICKTERM_PLUGIN_API
void        flickterm_window_add_panel    (GtkWindow              *window,
                                           GtkWidget              *widget,
                                           const char             *title,
                                           const char             *icon_name,
                                           FlicktermPanelPosition  position);
FLICKTERM_PLUGIN_API
void        flickterm_window_remove_panel (GtkWindow              *window,
                                           GtkWidget              *widget);
FLICKTERM_PLUGIN_API
void        flickterm_window_show_panel   (GtkWindow              *window,
                                           GtkWidget              *widget,
                                           gboolean                show);
FLICKTERM_PLUGIN_API
void        flickterm_window_add_tab      (GtkWindow              *window,
                                           GtkWidget              *widget,
                                           const char             *title);
FLICKTERM_PLUGIN_API
gboolean    flickterm_window_remove_tab   (GtkWindow              *window,
                                           GtkWidget              *widget);
FLICKTERM_PLUGIN_API
char       *flickterm_window_get_active_directory (GtkWindow *window);
FLICKTERM_PLUGIN_API
GtkWidget  *flickterm_window_get_active_terminal  (GtkWindow *window);
FLICKTERM_PLUGIN_API
GList      *flickterm_window_list_terminals       (GtkWindow *window);
FLICKTERM_PLUGIN_API
gboolean    flickterm_window_send_text    (GtkWindow              *window,
                                           const char             *text);

FLICKTERM_PLUGIN_API
GtkWidget  *flickterm_window_open_terminal (GtkWindow              *window,
                                            FlicktermPlace          place,
                                            const char * const     *command,
                                            const char             *directory,
                                            const char * const     *environment,
                                            const char             *profile);

FLICKTERM_PLUGIN_API
GtkWindow  *flickterm_terminal_get_window    (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
char       *flickterm_terminal_get_title     (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
char       *flickterm_terminal_get_profile   (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
char       *flickterm_terminal_get_text      (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
char       *flickterm_terminal_get_selection (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_is_busy       (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
char       *flickterm_terminal_get_program   (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_get_exit_status (GtkWidget *terminal,
                                                int       *status);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_focus         (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_close         (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_move          (GtkWidget  *terminal,
                                              FlicktermPlace place);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_send_input    (GtkWidget  *terminal,
                                              GBytes     *data);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_paste         (GtkWidget  *terminal,
                                              const char *text);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_notify        (GtkWidget  *terminal,
                                              const char *title,
                                              const char *body);
FLICKTERM_PLUGIN_API
char       *flickterm_terminal_get_directory (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_send_text     (GtkWidget  *terminal,
                                              const char *text);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_change_directory (GtkWidget  *terminal,
                                                 const char *directory);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_run_command   (GtkWidget  *terminal,
                                              const char *command);

FLICKTERM_PLUGIN_API
guint       flickterm_get_api_version     (void);
FLICKTERM_PLUGIN_API
GList      *flickterm_list_windows        (void);
FLICKTERM_PLUGIN_API
char       *flickterm_get_config_dir      (const char             *module);

G_END_DECLS
