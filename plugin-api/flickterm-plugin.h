/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The flickterm plugin API (libflickterm-plugin-1, GObject introspection
 * namespace "Flickterm" 1): what plugins in C or Python see. A plugin
 * implements FlicktermWindowAddin; flickterm calls load() for each window
 * (and unload() when the plugin is turned off or the window closes). */
#pragma once

#include <gtk/gtk.h>

G_BEGIN_DECLS

#if defined(_WIN32) && defined(FLICKTERM_PLUGIN_COMPILATION)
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

#define FLICKTERM_TYPE_WINDOW_ADDIN (flickterm_window_addin_get_type ())
FLICKTERM_PLUGIN_API
G_DECLARE_INTERFACE (FlicktermWindowAddin, flickterm_window_addin, FLICKTERM, WINDOW_ADDIN, GObject)

/**
 * FlicktermWindowAddinInterface:
 * @load: the plugin is turned on for @window: add panels and so on
 * @unload: the plugin is turned off, or the window closes: take back what
 *   load() added
 * @active_terminal_changed: another terminal of @window is the active one,
 *   or none is (NULL: a plugin's tab is selected). Also called once a new
 *   window has its first terminal
 * @active_directory_changed: the active terminal's directory is another
 *   one, or (NULL) there is none
 *
 * All are optional, and called on the main thread, never before load() or
 * after unload().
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
};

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
void        flickterm_window_add_panel    (GtkWindow              *window,
                                           GtkWidget              *widget,
                                           const char             *title,
                                           const char             *icon_name,
                                           FlicktermPanelPosition  position);
FLICKTERM_PLUGIN_API
void        flickterm_window_remove_panel (GtkWindow              *window,
                                           GtkWidget              *widget);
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
char       *flickterm_terminal_get_directory (GtkWidget  *terminal);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_send_text     (GtkWidget  *terminal,
                                              const char *text);
FLICKTERM_PLUGIN_API
gboolean    flickterm_terminal_run_command   (GtkWidget  *terminal,
                                              const char *command);

/*< private >*/
/* flickterm itself supplies what the functions above do. */
typedef struct {
  void       (* add_panel)            (GtkWindow *window, GtkWidget *widget, const char *title,
                                       const char *icon_name, FlicktermPanelPosition position);
  void       (* remove_panel)         (GtkWindow *window, GtkWidget *widget);
  void       (* add_tab)              (GtkWindow *window, GtkWidget *widget, const char *title);
  char      *(* get_active_directory) (GtkWindow *window);
  GtkWidget *(* get_active_terminal)  (GtkWindow *window);
  gboolean   (* remove_tab)           (GtkWidget *widget);
  GList     *(* list_terminals)       (GtkWindow *window);
  char      *(* terminal_get_directory) (GtkWidget *terminal);
  gboolean   (* terminal_send_text)   (GtkWidget *terminal, const char *text, gboolean run);
} FlicktermPluginHost;

FLICKTERM_PLUGIN_API
void        flickterm_plugin_host_set     (const FlicktermPluginHost *host);

G_END_DECLS
