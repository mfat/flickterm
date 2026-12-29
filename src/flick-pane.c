/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib.h>
#include <string.h>

#ifdef G_OS_UNIX
# include <pwd.h>
# include <unistd.h>
#endif

#include <glib/gi18n.h>
#include <glib/gstdio.h>

#include "flick-link.h"
#include "flick-appearance.h"
#include "flick-host.h"
#include "flick-bundle.h"
#include "flick-pane.h"
#include "flick-pane-menu.h"
#include "flick-path.h"
#include "flick-process.h"
#include "flick-profile.h"
#include "flick-shell-integration.h"
#include "flick-split-drag.h"
#include "flick-window.h"

struct _FlickPane
{
  AdwBin parent_instance;

  GtkGhosttyTerminal *terminal;
  GtkWidget *header;                  /* shown while the tab is split */
  GtkWidget *title_label;
  AdwSplitButton *zoom_button;
  GtkWidget *dim;                     /* over the terminal while inactive */
  GtkWidget *flash;                   /* the visual bell, for a moment */
  guint flash_id;
  GtkRevealer *find_revealer;         /* the find box, top right */
  GtkSearchEntry *find_entry;
  GtkToggleButton *find_regex, *find_case;
  char *command;                      /* running, from shell integration */
  FlickProfile *profile;              /* started with, or NULL */
  gint64 command_start;
  GtkGhosttyPty *pty;
  char *spawn_cwd;
  AdwDialog *paste_question;          /* open now, about a paste (weak) */
  char *launch_command;               /* started instead of the shell, or NULL */
  GStrv shell_argv;                   /* what was started, as asked for */
  GtkProgressBar *progress;           /* what the program reports of its progress, at the top */
  guint progress_pulse_id;            /* while it does not say how far */
  guint progress_stale_id;            /* until a report without news is dropped */
  gboolean working;                   /* a report is shown, and not of a failure */
  char *cd_file;                      /* where its shell reads the folder to go to, or NULL */
  guint cd_typed_id;                  /* until the folder is typed instead */
  char *title;                        /* shown: the program's, or a default */
  GApplicationCommandLine *cmdline;   /* a launch waiting for the program */
  FlickApplication *app;              /* for a local cmdline's status; outlives us */
};

G_DEFINE_FINAL_TYPE (FlickPane, flick_pane, ADW_TYPE_BIN)

enum { PROP_0, PROP_TITLE, PROP_WORKING, N_PROPS };
static GParamSpec *properties[N_PROPS];

enum { SIGNAL_EXITED, SIGNAL_FOCUS_ENTERED, SIGNAL_TYPED, SIGNAL_COMMAND_DONE, SIGNAL_NOTIFY, N_SIGNALS };
static guint signals[N_SIGNALS];

static char *
user_shell (const char * const *envp)
{
#ifdef G_OS_WIN32
  const char *comspec = g_environ_getenv ((char **) envp, "ComSpec");
  return g_strdup (comspec != NULL && *comspec != '\0' ? comspec : "cmd.exe");
#else
  const char *shell = g_environ_getenv ((char **) envp, "SHELL");
  if (shell != NULL && *shell != '\0')
    return g_strdup (shell);

  struct passwd *pw = getpwuid (getuid ());
  if (pw != NULL && pw->pw_shell != NULL && *pw->pw_shell != '\0')
    return g_strdup (pw->pw_shell);

  return g_strdup ("/bin/sh");
#endif
}

static gboolean
shell_integration_enabled (void)
{
  GApplication *app = g_application_get_default ();
  GSettings *settings = FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app))
                                                   : NULL;
  return settings == NULL || g_settings_get_boolean (settings, "shell-integration");
}

static char **
child_environment (const char * const *envp)
{
  char **env = g_strdupv ((char **) envp);

  /* A bundle (AppImage, .app) points GTK at its own files; the shell gets
   * the user's values back, so what runs in it doesn't load the bundle's. */
  env = flick_bundle_child_environment (env);
  /* The size and abilities of the terminal flickterm was started from. */
  env = g_environ_unsetenv (env, "COLUMNS");
  env = g_environ_unsetenv (env, "LINES");
  env = g_environ_unsetenv (env, "TERMCAP");
  env = g_environ_setenv (env, "TERM", "xterm-256color", TRUE);
  env = g_environ_setenv (env, "COLORTERM", "truecolor", TRUE);
  env = g_environ_setenv (env, "TERM_PROGRAM", "flickterm", TRUE);
  env = g_environ_setenv (env, "TERM_PROGRAM_VERSION", PACKAGE_VERSION, TRUE);
  return env;
}

/* Going to a folder without a command on screen: the shell's integration
 * script makes this file once it has bound CD_KEY, which has it read the
 * folder from here and empty the file. One the host sees, in the Flatpak.
 * The key is one no keyboard has, written as fish 4 takes keys. */
#define CD_KEY "\x1b[63742u"
#define CD_TYPED_AFTER_MS 500

static char *
new_cd_file (void)
{
  static guint count;
  g_autofree char *dir = g_build_filename (flick_host_is_sandboxed () ? g_get_user_cache_dir ()
                                                                      : g_get_user_runtime_dir (),
                                           "flickterm", "cd", NULL);
  g_autofree char *name = g_strdup_printf ("%08x-%u", g_random_int (), count++);
  char *path = g_build_filename (dir, name, NULL);

  if (g_mkdir_with_parents (dir, 0700) != 0)
    g_clear_pointer (&path, g_free);
  return path;
}

/* Hand @status to the launch waiting on this pane, and let it go. */
static void
release_command_line (FlickPane *self, int status)
{
  if (self->cmdline == NULL)
    return;
  if (g_application_command_line_get_is_remote (self->cmdline))
    g_application_command_line_set_exit_status (self->cmdline, status);
  else
    flick_application_set_exit_status (self->app, status);
  g_clear_object (&self->cmdline);
}

static void
on_exited (GtkGhosttyPty *pty, int status, FlickPane *self)
{
  release_command_line (self, status);
  g_object_set_data (G_OBJECT (self->terminal), "flick-exited", GINT_TO_POINTER (TRUE));
  g_object_set_data (G_OBJECT (self->terminal), "flick-exit-status", GINT_TO_POINTER (status));
  g_signal_emit (self, signals[SIGNAL_EXITED], 0, status);
}

/* An OSC 7 URI's path, when it names this machine. The host is taken off
 * here: g_filename_from_uri() refuses names it finds invalid, which machines
 * have all the same ("my_pc", and with older GLib "3com"). */
static char *
local_path_from_uri (const char *uri)
{
  static const char scheme[] = "file://";

  if (uri == NULL)
    return NULL;
  if (g_ascii_strncasecmp (uri, scheme, strlen (scheme)) != 0)
#ifdef G_OS_WIN32
    return flick_path_to_windows (uri);   /* a prompt's bare "C:\x" (OSC 9;9), as for Windows Terminal */
#else
    return NULL;
#endif
  const char *host = uri + strlen (scheme);
  const char *path = strchr (host, '/');
  if (path == NULL)
    return NULL;

  g_autofree char *hostname = g_strndup (host, path - host);
  if (*hostname != '\0'
      && g_ascii_strcasecmp (hostname, "localhost") != 0
      && g_ascii_strcasecmp (hostname, g_get_host_name ()) != 0)
    return NULL;   /* a remote shell's directory (ssh) */

  g_autofree char *local = g_strconcat (scheme, path, NULL);
  char *file = g_filename_from_uri (local, NULL, NULL);
#ifdef G_OS_WIN32
  char *windows = flick_path_to_windows (file);   /* Git Bash says /c/x */
  if (windows != NULL)
    {
      g_free (file);
      file = windows;
    }
#endif
  return file;
}

/* The title until a program sets one, as many shells' prompts never do: the
 * command the pane was started with, else "user@host: directory", which is
 * what Debian's and Ubuntu's prompts set, so theirs doesn't flash by. */
static char *
default_title (FlickPane *self)
{
  if (self->launch_command != NULL)
    return g_strdup (self->launch_command);

  /* Not the process's own directory: a shell just forked may still be in ours. */
  g_autofree char *reported = local_path_from_uri (gtk_ghostty_terminal_get_current_directory_uri (self->terminal));
  const char *path = reported != NULL ? reported : self->spawn_cwd;
  if (path == NULL)
    return NULL;

  const char *home = g_get_home_dir ();
  gsize home_length = strlen (home);
  g_autofree char *shown = NULL;
  if (home_length > 1 && strncmp (path, home, home_length) == 0
      && (path[home_length] == '\0' || G_IS_DIR_SEPARATOR (path[home_length])))
    shown = g_strconcat ("~", path + home_length, NULL);
  else
    shown = g_strdup (path);
  g_autofree char *display = g_filename_display_name (shown);
  g_autofree char *user = g_filename_display_name (g_get_user_name ());
  g_auto (GStrv) host = g_strsplit (g_get_host_name (), ".", 2);   /* as \h in a prompt */
  return g_strdup_printf ("%s@%s: %s", user, host[0] != NULL ? host[0] : "", display);
}

static void
update_title (FlickPane *self)
{
  const char *set = gtk_ghostty_terminal_get_title (self->terminal);
  g_autofree char *title = set != NULL && *set != '\0' ? g_strdup (set) : default_title (self);

  if (g_strcmp0 (title, self->title) == 0)
    return;
  g_free (self->title);
  self->title = g_steal_pointer (&title);
  gtk_label_set_label (GTK_LABEL (self->title_label), self->title != NULL ? self->title : "Flickterm");
  g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_TITLE]);
}

/* The program's title or its directory changed. */
static void
on_title_changed (GtkGhosttyTerminal *terminal, GParamSpec *pspec, FlickPane *self)
{
  update_title (self);
}

/* The header's buttons act on this pane, whichever has focus. Closing and
 * moving belong to the window (closing may ask first). Called directly,
 * not through window actions: those are exported on D-Bus, where a pane
 * cannot be named safely. */
static void
pane_action (GtkWidget *widget, const char *action_name, GVariant *parameter)
{
  FlickPane *self = FLICK_PANE (widget);
  GtkRoot *root = gtk_widget_get_root (widget);

  if (!FLICK_IS_WINDOW (root))
    return;
  if (g_str_equal (action_name, "pane.close"))
    flick_window_close_pane (FLICK_WINDOW (root), self);
  else if (g_str_equal (action_name, "pane.zoom"))
    flick_window_zoom_pane (FLICK_WINDOW (root), self);
  else if (g_str_equal (action_name, "pane.to-tab"))
    flick_window_move_pane (FLICK_WINDOW (root), self, FALSE);
  else if (g_str_equal (action_name, "pane.to-window"))
    flick_window_move_pane (FLICK_WINDOW (root), self, TRUE);
}

/* Find: gtkghostty searches, selects the hit and scrolls to it. "Up" is
 * older output, the usual direction in a terminal. */

static void
find_set_error (FlickPane *self, gboolean error, const char *tooltip)
{
  if (error)
    gtk_widget_add_css_class (GTK_WIDGET (self->find_entry), "error");
  else
    gtk_widget_remove_css_class (GTK_WIDGET (self->find_entry), "error");
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->find_entry), tooltip);
}

gboolean
flick_pane_find (FlickPane  *self,
                 const char *text,
                 gboolean    backwards)
{
  gboolean found = FALSE, valid = TRUE;

  if (text == NULL || *text == '\0')
    {
      gtk_ghostty_terminal_search_set_pattern (self->terminal, NULL, FALSE, FALSE);
      find_set_error (self, FALSE, NULL);
      return FALSE;
    }
  valid = gtk_ghostty_terminal_search_set_pattern (self->terminal, text,
                                                   gtk_toggle_button_get_active (self->find_regex),
                                                   gtk_toggle_button_get_active (self->find_case));
  found = gtk_ghostty_terminal_search_find (self->terminal, backwards);
  find_set_error (self, !found || !valid,
                  !valid ? _("Invalid pattern, searching as plain text")
                  : !found ? _("No results") : NULL);
  g_debug ("find: \"%s\" %s", text, found ? "found" : "not found");
  return found;
}

static void
find_step (FlickPane *self, gboolean backwards)
{
  flick_pane_find (self, gtk_editable_get_text (GTK_EDITABLE (self->find_entry)), backwards);
}

static void on_find_changed (GtkSearchEntry *entry, FlickPane *self)    { find_step (self, TRUE); }
static void on_find_activate (GtkSearchEntry *entry, FlickPane *self)   { find_step (self, TRUE); }
static void on_find_previous (GtkSearchEntry *entry, FlickPane *self)   { find_step (self, TRUE); }
static void on_find_next (GtkSearchEntry *entry, FlickPane *self)       { find_step (self, FALSE); }
static void on_find_option (GtkToggleButton *button, FlickPane *self)   { find_step (self, TRUE); }
static void on_find_up (GtkButton *button, FlickPane *self)             { find_step (self, TRUE); }
static void on_find_down (GtkButton *button, FlickPane *self)           { find_step (self, FALSE); }

void
flick_pane_find_stop (FlickPane *self)
{
  gtk_revealer_set_reveal_child (self->find_revealer, FALSE);
  gtk_ghostty_terminal_search_set_pattern (self->terminal, NULL, FALSE, FALSE);
  gtk_widget_grab_focus (GTK_WIDGET (self->terminal));
}

static void
on_find_stop (GtkSearchEntry *entry, FlickPane *self)
{
  flick_pane_find_stop (self);
}

static void
on_find_close (GtkButton *button, FlickPane *self)
{
  flick_pane_find_stop (self);
}

/* Shift+Enter: down (Enter, from "activate", goes up). */
static gboolean
on_find_key (GtkEventControllerKey *controller, guint keyval, guint keycode,
             GdkModifierType state, FlickPane *self)
{
  if ((keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter) && (state & GDK_SHIFT_MASK))
    {
      find_step (self, FALSE);
      return GDK_EVENT_STOP;
    }
  return GDK_EVENT_PROPAGATE;
}

static void
on_find_shown (GtkWidget *entry, gpointer data)
{
  g_debug ("find ready");   /* for the tests: it takes keys now */
}

void
flick_pane_find_start (FlickPane *self)
{
  g_autofree char *selected = gtk_ghostty_terminal_get_selected_text (self->terminal);

  /* A one-line selection is what to look for. */
  if (selected != NULL && *selected != '\0' && strchr (selected, '\n') == NULL)
    gtk_editable_set_text (GTK_EDITABLE (self->find_entry), selected);
  gtk_revealer_set_reveal_child (self->find_revealer, TRUE);
  gtk_widget_grab_focus (GTK_WIDGET (self->find_entry));
  gtk_editable_select_region (GTK_EDITABLE (self->find_entry), 0, -1);
}

void
flick_pane_find_again (FlickPane *self,
                       gboolean   backwards)
{
  if (*gtk_editable_get_text (GTK_EDITABLE (self->find_entry)) == '\0')
    flick_pane_find_start (self);
  else
    find_step (self, backwards);
}

void
flick_pane_scroll (FlickPane    *self,
                   GtkScrollType scroll)
{
  GtkAdjustment *position = gtk_scrollable_get_vadjustment (GTK_SCROLLABLE (self->terminal));
  double page = gtk_adjustment_get_page_size (position);
  double value = gtk_adjustment_get_value (position);

  /* A line of the old page stays in view; the adjustment keeps to its range. */
  gtk_adjustment_set_value (position, scroll == GTK_SCROLL_START ? gtk_adjustment_get_lower (position)
                                      : scroll == GTK_SCROLL_END ? gtk_adjustment_get_upper (position) - page
                                      : scroll == GTK_SCROLL_PAGE_UP ? value - (page - 1) : value + (page - 1));
  g_debug ("scrolled to %.0f of %.0f", gtk_adjustment_get_value (position),
           gtk_adjustment_get_upper (position) - page);
}

static GtkWidget *
find_icon_button (const char *icon, const char *tooltip, GCallback callback, FlickPane *self)
{
  GtkWidget *button = gtk_button_new_from_icon_name (icon);
  gtk_widget_set_tooltip_text (button, tooltip);
  gtk_widget_add_css_class (button, "flat");
  g_signal_connect (button, "clicked", callback, self);
  return button;
}

static GtkToggleButton *
find_toggle (const char *label, const char *tooltip, FlickPane *self)
{
  GtkWidget *button = gtk_toggle_button_new_with_label (label);
  gtk_widget_set_tooltip_text (button, tooltip);
  gtk_widget_add_css_class (button, "flat");
  gtk_widget_add_css_class (button, "monospace");
  g_signal_connect (button, "toggled", G_CALLBACK (on_find_option), self);
  return GTK_TOGGLE_BUTTON (button);
}

static GtkWidget *
build_find (FlickPane *self)
{
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 2);
  gtk_widget_add_css_class (box, "toolbar");
  gtk_widget_add_css_class (box, "find-box");

  self->find_entry = GTK_SEARCH_ENTRY (gtk_search_entry_new ());
  gtk_search_entry_set_placeholder_text (self->find_entry, _("Find"));
  gtk_widget_set_size_request (GTK_WIDGET (self->find_entry), 220, -1);
  g_signal_connect (self->find_entry, "map", G_CALLBACK (on_find_shown), NULL);
  g_signal_connect (self->find_entry, "search-changed", G_CALLBACK (on_find_changed), self);
  g_signal_connect (self->find_entry, "activate", G_CALLBACK (on_find_activate), self);
  g_signal_connect (self->find_entry, "previous-match", G_CALLBACK (on_find_previous), self);
  g_signal_connect (self->find_entry, "next-match", G_CALLBACK (on_find_next), self);
  g_signal_connect (self->find_entry, "stop-search", G_CALLBACK (on_find_stop), self);
  GtkEventController *keys = gtk_event_controller_key_new ();
  gtk_event_controller_set_propagation_phase (keys, GTK_PHASE_CAPTURE);
  g_signal_connect (keys, "key-pressed", G_CALLBACK (on_find_key), self);
  gtk_widget_add_controller (GTK_WIDGET (self->find_entry), keys);
  gtk_box_append (GTK_BOX (box), GTK_WIDGET (self->find_entry));

  self->find_regex = find_toggle (".*", _("Regular Expression"), self);
  self->find_case = find_toggle ("Aa", _("Match Case"), self);
  gtk_box_append (GTK_BOX (box), GTK_WIDGET (self->find_regex));
  gtk_box_append (GTK_BOX (box), GTK_WIDGET (self->find_case));
  gtk_box_append (GTK_BOX (box), find_icon_button ("go-up-symbolic", _("Previous (Older)"),
                                                   G_CALLBACK (on_find_up), self));
  gtk_box_append (GTK_BOX (box), find_icon_button ("go-down-symbolic", _("Next (Newer)"),
                                                   G_CALLBACK (on_find_down), self));
  gtk_box_append (GTK_BOX (box), find_icon_button ("window-close-symbolic", _("Close"),
                                                   G_CALLBACK (on_find_close), self));

  self->find_revealer = GTK_REVEALER (gtk_revealer_new ());
  gtk_revealer_set_transition_type (self->find_revealer, GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN);
  gtk_revealer_set_child (self->find_revealer, box);
  gtk_widget_set_halign (GTK_WIDGET (self->find_revealer), GTK_ALIGN_END);
  gtk_widget_set_valign (GTK_WIDGET (self->find_revealer), GTK_ALIGN_START);
  gtk_widget_set_margin_end (GTK_WIDGET (self->find_revealer), 18);   /* clear of the scrollbar */
  return GTK_WIDGET (self->find_revealer);
}

static void
on_move_menu_closed (GtkPopover *popover, FlickPane *self)
{
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (self));
  if (FLICK_IS_WINDOW (root))
    flick_window_keep_focus (FLICK_WINDOW (root), GTK_WIDGET (self->zoom_button), GTK_WIDGET (self->terminal));
}

static GtkWidget *
build_header (FlickPane *self)
{
  GtkWidget *header = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 2);
  gtk_widget_add_css_class (header, "pane-header");

  self->title_label = gtk_label_new ("Flickterm");
  gtk_label_set_ellipsize (GTK_LABEL (self->title_label), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign (GTK_LABEL (self->title_label), 0.0f);
  gtk_widget_set_hexpand (self->title_label, TRUE);
  gtk_widget_add_css_class (self->title_label, "caption");
  gtk_box_append (GTK_BOX (header), self->title_label);

  g_autoptr (GMenu) move = g_menu_new ();
  g_menu_append (move, _("Move to New _Tab"), "pane.to-tab");
  g_menu_append (move, _("Move to New _Window"), "pane.to-window");
  self->zoom_button = ADW_SPLIT_BUTTON (adw_split_button_new ());
  adw_split_button_set_icon_name (self->zoom_button, "view-fullscreen-symbolic");
  adw_split_button_set_menu_model (self->zoom_button, G_MENU_MODEL (move));
  adw_split_button_set_dropdown_tooltip (self->zoom_button, _("Move Terminal"));
  g_signal_connect_object (adw_split_button_get_popover (self->zoom_button), "closed",
                           G_CALLBACK (on_move_menu_closed), self, 0);
  gtk_actionable_set_action_name (GTK_ACTIONABLE (self->zoom_button), "pane.zoom");
  gtk_widget_add_css_class (GTK_WIDGET (self->zoom_button), "flat");
  gtk_box_append (GTK_BOX (header), GTK_WIDGET (self->zoom_button));

  GtkWidget *close = gtk_button_new_from_icon_name ("window-close-symbolic");
  gtk_actionable_set_action_name (GTK_ACTIONABLE (close), "pane.close");
  gtk_widget_set_tooltip_text (close, _("Close Terminal"));
  gtk_widget_add_css_class (close, "flat");
  gtk_widget_add_css_class (close, "circular");
  gtk_box_append (GTK_BOX (header), close);

  /* Buttons that take focus would take it from the terminal. */
  gtk_widget_set_focus_on_click (GTK_WIDGET (self->zoom_button), FALSE);
  gtk_widget_set_focus_on_click (close, FALSE);
  gtk_widget_set_visible (header, FALSE);
  return header;
}

/* A key that reaches the terminal (the window's shortcuts never do). Not
 * the terminal's "input" signal: that also carries focus reports, which
 * Windows' pseudo console turns on, so a focus change would count. */
static gboolean
on_key_pressed (GtkEventControllerKey *controller, guint keyval, guint keycode,
                GdkModifierType state, FlickPane *self)
{
  GdkEvent *event = gtk_event_controller_get_current_event (GTK_EVENT_CONTROLLER (controller));

  if (event == NULL || !gdk_key_event_is_modifier (event))
    g_signal_emit (self, signals[SIGNAL_TYPED], 0);
  return GDK_EVENT_PROPAGATE;
}

/* What a program reports of its progress (OSC 9;4): a bar at the top of
 * the terminal, as in Ghostty, and "working" for the tab. A program that
 * ends without taking its report back would leave it there: it goes with
 * the command, where the shell says when that ends, and after a while
 * without news: 15 seconds, as in Ghostty (its GTK surface's
 * progress_bar_timeout_seconds). */
#define PROGRESS_STALE_MS 15000

static gboolean
on_progress_pulse (gpointer user_data)
{
  gtk_progress_bar_pulse (FLICK_PANE (user_data)->progress);
  return G_SOURCE_CONTINUE;
}

static void
show_progress (FlickPane *self, GtkGhosttyProgressState state, int percent)
{
  GtkWidget *bar = GTK_WIDGET (self->progress);
  gboolean working = state != GTK_GHOSTTY_PROGRESS_STATE_NONE && state != GTK_GHOSTTY_PROGRESS_STATE_ERROR;

  g_clear_handle_id (&self->progress_pulse_id, g_source_remove);
  gtk_widget_remove_css_class (bar, "error");
  gtk_widget_remove_css_class (bar, "paused");
  switch (state)
    {
    case GTK_GHOSTTY_PROGRESS_STATE_NORMAL:
      gtk_progress_bar_set_fraction (self->progress, MAX (percent, 0) / 100.0);   /* 0 if not said */
      break;
    case GTK_GHOSTTY_PROGRESS_STATE_INDETERMINATE:
      gtk_progress_bar_pulse (self->progress);
      self->progress_pulse_id = g_timeout_add (120, on_progress_pulse, self);
      break;
    case GTK_GHOSTTY_PROGRESS_STATE_ERROR:
    case GTK_GHOSTTY_PROGRESS_STATE_PAUSED:
      gtk_widget_add_css_class (bar, state == GTK_GHOSTTY_PROGRESS_STATE_ERROR ? "error" : "paused");
      gtk_progress_bar_set_fraction (self->progress, percent < 0 ? 1.0 : percent / 100.0);   /* all of it, if not said */
      break;
    default:
      break;
    }
  gtk_widget_set_visible (bar, state != GTK_GHOSTTY_PROGRESS_STATE_NONE);
  if (working != self->working)
    {
      self->working = working;
      g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_WORKING]);
    }
}

static void
drop_progress (FlickPane *self, const char *why)
{
  g_clear_handle_id (&self->progress_stale_id, g_source_remove);
  if (!gtk_widget_get_visible (GTK_WIDGET (self->progress)))
    return;
  g_debug ("progress dropped: %s", why);
  show_progress (self, GTK_GHOSTTY_PROGRESS_STATE_NONE, -1);
}

static gboolean
on_progress_stale (gpointer user_data)
{
  FlickPane *self = user_data;

  self->progress_stale_id = 0;
  drop_progress (self, "no news");
  return G_SOURCE_REMOVE;
}

static void
on_progress_changed (GtkGhosttyTerminal *terminal, GParamSpec *pspec, FlickPane *self)
{
  GtkGhosttyProgressState state = gtk_ghostty_terminal_get_progress_state (terminal);
  const char *stale_env = g_getenv ("FLICKTERM_PROGRESS_STALE_MS");   /* for the tests */

  g_clear_handle_id (&self->progress_stale_id, g_source_remove);
  g_debug ("progress: state %d, %d%%", (int) state, gtk_ghostty_terminal_get_progress (terminal));
  show_progress (self, state, gtk_ghostty_terminal_get_progress (terminal));
  if (state != GTK_GHOSTTY_PROGRESS_STATE_NONE)
    self->progress_stale_id = g_timeout_add (stale_env != NULL ? (guint) g_ascii_strtoull (stale_env, NULL, 10)
                                                               : PROGRESS_STALE_MS,
                                             on_progress_stale, self);
}

/* Shell integration: time each command, report it when it ends. */
static void
on_command_started (GtkGhosttyTerminal *terminal, const char *command, FlickPane *self)
{
  g_free (self->command);
  self->command = g_strdup (command);
  self->command_start = g_get_monotonic_time ();
  g_debug ("command started: \"%s\"", command != NULL ? command : "");
}

static void
on_shell_prompt (GtkGhosttyTerminal *terminal, FlickPane *self)
{
  g_debug ("shell prompt");
}

static void
on_command_finished (GtkGhosttyTerminal *terminal, gboolean known, int code, FlickPane *self)
{
  gint64 duration_ms = self->command_start != 0 ? (g_get_monotonic_time () - self->command_start) / 1000 : 0;

  g_debug ("command finished: %s%d after %" G_GINT64_FORMAT " ms", known ? "exit " : "unknown ", code, duration_ms);
  drop_progress (self, "the command ended");
  g_signal_emit (self, signals[SIGNAL_COMMAND_DONE], 0, self->command, known, code, duration_ms);
  g_clear_pointer (&self->command, g_free);
  self->command_start = 0;
}

static void
on_notification (GtkGhosttyTerminal *terminal, const char *title, const char *body, FlickPane *self)
{
  g_signal_emit (self, signals[SIGNAL_NOTIFY], 0, title, body);
}

void
flick_pane_scroll_to_prompt (FlickPane *self, int prompts)
{
  gtk_ghostty_terminal_scroll_to_prompt (self->terminal, prompts);
}

static void
on_focus_enter (GtkEventControllerFocus *controller, FlickPane *self)
{
  g_signal_emit (self, signals[SIGNAL_FOCUS_ENTERED], 0);
}

static void
apply_appearance (FlickPane *self)
{
  if (self->profile != NULL)
    flick_appearance_apply_profile (flick_appearance_get_default (), self->terminal, self->profile->font,
                                    self->profile->theme_light, self->profile->theme_dark);
  else
    flick_appearance_apply (flick_appearance_get_default (), self->terminal);
}

static void
on_appearance_changed (FlickAppearance *appearance, FlickPane *self)
{
  apply_appearance (self);
}

static void
flick_pane_dispose (GObject *object)
{
  FlickPane *self = FLICK_PANE (object);

  g_signal_handlers_disconnect_by_func (flick_appearance_get_default (), on_appearance_changed, self);
  g_clear_handle_id (&self->flash_id, g_source_remove);
  g_clear_handle_id (&self->cd_typed_id, g_source_remove);
  g_clear_handle_id (&self->progress_pulse_id, g_source_remove);
  g_clear_handle_id (&self->progress_stale_id, g_source_remove);
  if (self->cd_file != NULL)
    g_unlink (self->cd_file);
  if (self->paste_question != NULL)
    {
      AdwDialog *question = self->paste_question;
      g_clear_weak_pointer (&self->paste_question);
      adw_dialog_force_close (question);
    }

  /* Gone before the program ended: it was hung up on, 128 + SIGHUP. */
  release_command_line (self, 129);
  if (self->pty != NULL)
    {
      g_signal_handlers_disconnect_by_data (self->pty, self);
      flick_pane_terminate (self);
    }
  g_clear_object (&self->pty);
  G_OBJECT_CLASS (flick_pane_parent_class)->dispose (object);
}

static void
flick_pane_finalize (GObject *object)
{
  g_free (FLICK_PANE (object)->spawn_cwd);
  g_strfreev (FLICK_PANE (object)->shell_argv);
  g_free (FLICK_PANE (object)->cd_file);
  g_free (FLICK_PANE (object)->launch_command);
  g_free (FLICK_PANE (object)->title);
  g_free (FLICK_PANE (object)->command);
  flick_profile_free (FLICK_PANE (object)->profile);
  G_OBJECT_CLASS (flick_pane_parent_class)->finalize (object);
}

static void
flick_pane_get_property (GObject *object, guint prop_id, GValue *value, GParamSpec *pspec)
{
  switch (prop_id)
    {
    case PROP_TITLE: g_value_set_string (value, flick_pane_get_title (FLICK_PANE (object))); break;
    case PROP_WORKING: g_value_set_boolean (value, FLICK_PANE (object)->working); break;
    default: G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static gboolean
flick_pane_grab_focus (GtkWidget *widget)
{
  return gtk_widget_grab_focus (GTK_WIDGET (FLICK_PANE (widget)->terminal));
}

static void
flick_pane_snapshot (GtkWidget *widget, GtkSnapshot *snapshot)
{
  GTK_WIDGET_CLASS (flick_pane_parent_class)->snapshot (widget, snapshot);
  flick_split_drag_snapshot (widget, snapshot);
}

#ifdef __APPLE__
static void
edit_menu_action (GtkWidget *widget, const char *name, GVariant *parameter)
{
  gtk_widget_activate_action (widget, g_str_equal (name, "clipboard.copy") ? "win.copy"
                              : g_str_equal (name, "clipboard.paste") ? "win.paste" : "win.select-all", NULL);
}
#endif

static void
flick_pane_class_init (FlickPaneClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->dispose = flick_pane_dispose;
  object_class->finalize = flick_pane_finalize;
  object_class->get_property = flick_pane_get_property;
  widget_class->grab_focus = flick_pane_grab_focus;
  widget_class->snapshot = flick_pane_snapshot;

  gtk_widget_class_install_action (widget_class, "pane.close", NULL, pane_action);
  gtk_widget_class_install_action (widget_class, "pane.zoom", NULL, pane_action);
  gtk_widget_class_install_action (widget_class, "pane.to-tab", NULL, pane_action);
  gtk_widget_class_install_action (widget_class, "pane.to-window", NULL, pane_action);

#ifdef __APPLE__
  /* What the Mac's Edit menu calls them: it goes by the widget with the
   * keyboard, and only offers what that has. */
  gtk_widget_class_install_action (widget_class, "clipboard.copy", NULL, edit_menu_action);
  gtk_widget_class_install_action (widget_class, "clipboard.paste", NULL, edit_menu_action);
  gtk_widget_class_install_action (widget_class, "selection.select-all", NULL, edit_menu_action);
#endif

  properties[PROP_TITLE] = g_param_spec_string ("title", NULL, NULL, NULL,
                                                G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  properties[PROP_WORKING] = g_param_spec_boolean ("working", NULL, NULL, FALSE,
                                                   G_PARAM_READABLE | G_PARAM_STATIC_STRINGS | G_PARAM_EXPLICIT_NOTIFY);
  g_object_class_install_properties (object_class, N_PROPS, properties);

  signals[SIGNAL_EXITED] = g_signal_new ("exited", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                         0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_INT);
  signals[SIGNAL_FOCUS_ENTERED] = g_signal_new ("focus-entered", G_TYPE_FROM_CLASS (klass),
                                                G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL,
                                                G_TYPE_NONE, 0);
  signals[SIGNAL_TYPED] = g_signal_new ("typed", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                        0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  /* command, has exit code, exit code, duration in ms */
  signals[SIGNAL_COMMAND_DONE] = g_signal_new ("command-done", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                               0, NULL, NULL, NULL, G_TYPE_NONE, 4,
                                               G_TYPE_STRING, G_TYPE_BOOLEAN, G_TYPE_INT, G_TYPE_INT64);
  /* title, body: a program's own notification (OSC 9, OSC 777) */
  signals[SIGNAL_NOTIFY] = g_signal_new ("notify-request", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                         0, NULL, NULL, NULL, G_TYPE_NONE, 2, G_TYPE_STRING, G_TYPE_STRING);
  gtk_widget_class_set_css_name (widget_class, "flick-pane");
}

/* A paste that could run commands by itself (gtkghostty judges it, as
 * Ghostty does): show it and ask. */

typedef struct {
  FlickPane *pane;           /* weak: the question goes with it */
  char *text;
  GtkCheckButton *dont_ask;
} Paste;

static GSettings *app_settings (void);

static void
on_paste_response (GObject *source, GAsyncResult *result, gpointer data)
{
  Paste *paste = data;
  const char *response = adw_alert_dialog_choose_finish (ADW_ALERT_DIALOG (source), result);

  if (paste->pane != NULL && g_str_equal (response, "paste"))
    {
      if (gtk_check_button_get_active (paste->dont_ask) && app_settings () != NULL)
        g_settings_set_boolean (app_settings (), "confirm-unsafe-paste", FALSE);
      gtk_ghostty_terminal_paste_text (paste->pane->terminal, paste->text);
    }
  g_debug ("paste: %s", response);
  g_clear_weak_pointer (&paste->pane);
  g_free (paste->text);
  g_free (paste);
}

static void
on_question_ready (GtkEventControllerFocus *controller, gpointer data)
{
  g_debug ("paste: question ready");   /* for the tests: it takes keys now */
}

static void
on_question_gone (GtkWidget *dialog, gpointer data)
{
  g_debug ("paste: question gone");   /* and faded out: clicks reach the terminal */
}

/* Files dropped on the terminal: their paths, to go on typing after. Other
 * text as it is. Both as a paste, with its question if it could run. */
static gboolean
on_drop (GtkDropTarget *target, const GValue *value, double x, double y, FlickPane *self)
{
  g_autoptr (GString) text = g_string_new (NULL);

  if (G_VALUE_HOLDS (value, GDK_TYPE_FILE_LIST))
    {
      g_autoptr (GSList) files = gdk_file_list_get_files (g_value_get_boxed (value));
      for (GSList *l = files; l != NULL; l = l->next)
        {
          const char *path = g_file_peek_path (l->data);
          g_autofree char *uri = path == NULL ? g_file_get_uri (l->data) : NULL;
          g_autofree char *word = flick_path_as_word (path != NULL ? path : uri);
          if (word != NULL)
            g_string_append_printf (text, "%s ", word);
        }
    }
  else if (g_value_get_string (value) != NULL)
    g_string_append (text, g_value_get_string (value));

  if (text->len == 0 || !flick_pane_paste (self, text->str))
    return FALSE;
  g_debug ("dropped on a terminal");
  gtk_widget_grab_focus (GTK_WIDGET (self->terminal));
  return TRUE;
}

static gboolean
on_unsafe_paste (GtkGhosttyTerminal *terminal, const char *text, FlickPane *self)
{
  enum { PREVIEW_CHARS = 5000 };
  GSettings *settings = app_settings ();

  g_debug ("paste: could run commands");

  if (settings != NULL && !g_settings_get_boolean (settings, "confirm-unsafe-paste"))
    return FALSE;
  if (self->paste_question != NULL)
    return TRUE;   /* one question at a time */

  AdwDialog *dialog = adw_alert_dialog_new (_("Paste This Text?"),
                                            _("It could run commands as soon as it is pasted."));
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
  GtkWidget *view = gtk_text_view_new ();
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gboolean cut = g_utf8_strlen (text, -1) > PREVIEW_CHARS;
  g_autofree char *start = cut ? g_utf8_substring (text, 0, PREVIEW_CHARS) : g_strdup (text);
  g_autofree char *shown = flick_text_revealed (start);
  g_autofree char *preview = g_strconcat (shown, cut ? "…" : "", NULL);
  Paste *paste = g_new0 (Paste, 1);

  gtk_text_buffer_set_text (gtk_text_view_get_buffer (GTK_TEXT_VIEW (view)), preview, -1);
  gtk_text_view_set_editable (GTK_TEXT_VIEW (view), FALSE);
  gtk_text_view_set_cursor_visible (GTK_TEXT_VIEW (view), FALSE);
  gtk_text_view_set_monospace (GTK_TEXT_VIEW (view), TRUE);
  gtk_text_view_set_left_margin (GTK_TEXT_VIEW (view), 12);
  gtk_text_view_set_right_margin (GTK_TEXT_VIEW (view), 12);
  gtk_text_view_set_top_margin (GTK_TEXT_VIEW (view), 12);
  gtk_text_view_set_bottom_margin (GTK_TEXT_VIEW (view), 12);
  gtk_widget_set_focusable (view, FALSE);   /* the buttons get the keyboard */
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), view);
  gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (scrolled), TRUE);
  gtk_scrolled_window_set_max_content_height (GTK_SCROLLED_WINDOW (scrolled), 180);
  gtk_widget_set_size_request (scrolled, 280, -1);
  gtk_widget_add_css_class (scrolled, "card");
  gtk_box_append (GTK_BOX (box), scrolled);
  paste->dont_ask = GTK_CHECK_BUTTON (gtk_check_button_new_with_mnemonic (_("_Do not ask again")));
  gtk_widget_set_halign (GTK_WIDGET (paste->dont_ask), GTK_ALIGN_CENTER);
  gtk_box_append (GTK_BOX (box), GTK_WIDGET (paste->dont_ask));

  adw_alert_dialog_set_extra_child (ADW_ALERT_DIALOG (dialog), box);
  adw_alert_dialog_add_responses (ADW_ALERT_DIALOG (dialog), "cancel", _("_Cancel"), "paste", _("_Paste"), NULL);
  adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "paste", ADW_RESPONSE_DESTRUCTIVE);
  adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "cancel");
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "cancel");

  g_set_weak_pointer (&paste->pane, self);
  paste->text = g_strdup (text);
  g_set_weak_pointer (&self->paste_question, dialog);
  GtkEventController *focus = gtk_event_controller_focus_new ();
  g_signal_connect (focus, "enter", G_CALLBACK (on_question_ready), NULL);
  gtk_widget_add_controller (GTK_WIDGET (dialog), focus);
  g_signal_connect (dialog, "unmap", G_CALLBACK (on_question_gone), NULL);
  g_debug ("paste: asking");
  adw_alert_dialog_choose (ADW_ALERT_DIALOG (dialog), GTK_WIDGET (self), NULL, on_paste_response, paste);
  return TRUE;
}

/* A program's bell: the system's alert sound and/or a flash, as set. */
static gboolean
end_flash (gpointer data)
{
  FlickPane *self = data;
  self->flash_id = 0;
  gtk_widget_set_visible (self->flash, FALSE);
  return G_SOURCE_REMOVE;
}

static void
on_bell (GtkGhosttyTerminal *terminal, FlickPane *self)
{
  GApplication *app = g_application_get_default ();
  GSettings *settings = FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;

  if (settings != NULL && g_settings_get_boolean (settings, "audible-bell"))
    gtk_widget_error_bell (GTK_WIDGET (terminal));   /* follows the desktop's alert sound setting */
  if (settings == NULL || g_settings_get_boolean (settings, "visual-bell"))
    {
      gtk_widget_set_visible (self->flash, TRUE);
      g_clear_handle_id (&self->flash_id, g_source_remove);
      self->flash_id = g_timeout_add (150, end_flash, self);
    }
  g_debug ("bell");
}

static void
flick_pane_init (FlickPane *self)
{
  self->terminal = GTK_GHOSTTY_TERMINAL (gtk_ghostty_terminal_new ());
  g_signal_connect (flick_appearance_get_default (), "changed", G_CALLBACK (on_appearance_changed), self);
  /* As objects: a clipboard read keeps the terminal beyond this pane, and a
   * late answer must not find its handlers. */
  g_signal_connect_object (self->terminal, "notify::title", G_CALLBACK (on_title_changed), self, 0);
  g_signal_connect_object (self->terminal, "notify::current-directory-uri", G_CALLBACK (on_title_changed), self, 0);
  g_signal_connect_object (self->terminal, "shell-prompt", G_CALLBACK (on_shell_prompt), self, 0);
  g_signal_connect_object (self->terminal, "command-started", G_CALLBACK (on_command_started), self, 0);
  g_signal_connect_object (self->terminal, "command-finished", G_CALLBACK (on_command_finished), self, 0);
  g_signal_connect_object (self->terminal, "notification", G_CALLBACK (on_notification), self, 0);
  g_signal_connect_object (self->terminal, "notify::progress-state", G_CALLBACK (on_progress_changed), self, 0);
  g_signal_connect_object (self->terminal, "notify::progress", G_CALLBACK (on_progress_changed), self, 0);
  g_signal_connect_object (self->terminal, "bell", G_CALLBACK (on_bell), self, 0);
  g_signal_connect_object (self->terminal, "unsafe-paste", G_CALLBACK (on_unsafe_paste), self, 0);
  GtkEventController *keys = gtk_event_controller_key_new ();
  gtk_event_controller_set_propagation_phase (keys, GTK_PHASE_CAPTURE);
  g_signal_connect (keys, "key-pressed", G_CALLBACK (on_key_pressed), self);
  gtk_widget_add_controller (GTK_WIDGET (self->terminal), keys);

  flick_pane_menu_attach (GTK_WIDGET (self), self->terminal);

  GtkEventController *focus = gtk_event_controller_focus_new ();
  g_signal_connect (focus, "enter", G_CALLBACK (on_focus_enter), self);
  gtk_widget_add_controller (GTK_WIDGET (self->terminal), focus);

  GType dropped[] = { GDK_TYPE_FILE_LIST, G_TYPE_STRING };   /* the first that is offered */
  GtkDropTarget *drop = gtk_drop_target_new (G_TYPE_INVALID, GDK_ACTION_COPY);
  gtk_drop_target_set_gtypes (drop, dropped, G_N_ELEMENTS (dropped));
  g_signal_connect (drop, "drop", G_CALLBACK (on_drop), self);
  gtk_widget_add_controller (GTK_WIDGET (self->terminal), GTK_EVENT_CONTROLLER (drop));

  /* GtkGhosttyTerminal is a GtkScrollable: the scrollbar follows the history. */
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), GTK_WIDGET (self->terminal));
  /* The terminal's natural size (the grid below) sizes a new window. */
  gtk_scrolled_window_set_propagate_natural_width (GTK_SCROLLED_WINDOW (scrolled), TRUE);
  gtk_scrolled_window_set_propagate_natural_height (GTK_SCROLLED_WINDOW (scrolled), TRUE);
  {
    GApplication *app = g_application_get_default ();
    GSettings *settings = FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
    guint columns = 80, rows = 24;
    if (settings != NULL && g_settings_get_boolean (settings, "restore-window-size"))
      g_settings_get (settings, "window-size", "(uu)", &columns, &rows);
    else if (settings != NULL)
      {
        columns = g_settings_get_uint (settings, "default-columns");
        rows = g_settings_get_uint (settings, "default-rows");
      }
    gtk_ghostty_terminal_set_grid_size (self->terminal, CLAMP (columns, 20, 500), CLAMP (rows, 5, 200));
  }
  gtk_widget_set_hexpand (scrolled, TRUE);
  gtk_widget_set_vexpand (scrolled, TRUE);

  /* Inactive panes of a split are dimmed, as in Ghostty, by a layer that
   * takes no input over the terminal. */
  self->dim = gtk_drawing_area_new ();
  gtk_widget_add_css_class (self->dim, "pane-dim");
  gtk_widget_set_can_target (self->dim, FALSE);
  gtk_widget_set_can_focus (self->dim, FALSE);
  gtk_widget_set_visible (self->dim, FALSE);
  GtkWidget *overlay = gtk_overlay_new ();
  gtk_overlay_set_child (GTK_OVERLAY (overlay), scrolled);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), self->dim);
  self->flash = gtk_drawing_area_new ();
  gtk_widget_add_css_class (self->flash, "pane-flash");
  gtk_widget_set_can_target (self->flash, FALSE);
  gtk_widget_set_can_focus (self->flash, FALSE);
  gtk_widget_set_visible (self->flash, FALSE);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), self->flash);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), build_find (self));
  self->progress = GTK_PROGRESS_BAR (gtk_progress_bar_new ());
  gtk_widget_add_css_class (GTK_WIDGET (self->progress), "pane-progress");
  gtk_widget_set_valign (GTK_WIDGET (self->progress), GTK_ALIGN_START);
  gtk_widget_set_can_target (GTK_WIDGET (self->progress), FALSE);
  gtk_widget_set_can_focus (GTK_WIDGET (self->progress), FALSE);
  gtk_widget_set_visible (GTK_WIDGET (self->progress), FALSE);
  gtk_overlay_add_overlay (GTK_OVERLAY (overlay), GTK_WIDGET (self->progress));

  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  self->header = build_header (self);
  gtk_box_append (GTK_BOX (box), self->header);
  gtk_box_append (GTK_BOX (box), overlay);
  adw_bin_set_child (ADW_BIN (self), box);
  flick_split_drag_setup (GTK_WIDGET (self), self->title_label);
}

static GSettings *
app_settings (void)
{
  GApplication *app = g_application_get_default ();
  return FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
}

FlickPane *
flick_pane_new (const char * const *command,
                const char * const *envp,
                const char         *cwd)
{
  g_autoptr (FlickProfile) profile = flick_profiles_default (app_settings ());
  return flick_pane_new_with_profile (command, envp, cwd, profile);
}

const char *
flick_pane_get_profile_id (FlickPane *self)
{
  return self->profile != NULL ? self->profile->id : NULL;
}

FlickPane *
flick_pane_new_with_profile (const char * const *command,
                             const char * const *envp,
                             const char         *cwd,
                             const FlickProfile *profile)
{
  FlickPane *self = g_object_new (FLICK_TYPE_PANE, NULL);
  g_auto (GStrv) profile_argv = NULL;

  /* The profile's font and themes; its command and directory unless the
   * launch named its own command. */
  self->profile = profile != NULL ? flick_profile_copy (profile) : NULL;
  apply_appearance (self);
  if (profile != NULL && (command == NULL || command[0] == NULL))
    {
      profile_argv = flick_profile_argv (profile);
      if (profile_argv != NULL)
        command = (const char * const *) profile_argv;
      if (profile->directory != NULL && *profile->directory != '\0')
        cwd = profile->directory;
    }
  if (command != NULL && command[0] != NULL)
    {
      g_autofree char *line = g_strjoinv (" ", (char **) command);
      self->launch_command = g_utf8_make_valid (line, -1);
    }
  g_autofree char *shell = NULL;
  g_auto (GStrv) env = child_environment (envp);
  const char *shell_argv[2] = { NULL, NULL };
  g_auto (GStrv) full_argv = NULL;
  g_autoptr (GError) error = NULL;

  /* Start the program now, before the pane is even mapped: the shell loads
   * its rc files while GTK lays out and paints. attach() resizes it to the
   * real grid once the widget has its size. */
  gboolean integrate = command == NULL || command[0] == NULL ? shell_integration_enabled () : FALSE;

  if (command != NULL && command[0] != NULL)
    self->shell_argv = g_strdupv ((char **) command);

  gboolean login = profile != NULL ? profile->login_shell : FLICK_LOGIN_SHELL_DEFAULT;

  if (integrate)
    self->cd_file = new_cd_file ();

  if (flick_host_is_sandboxed ())
    {
      /* Flatpak: on the host, with the host's shell and environment (the
       * sandbox's describe the sandbox); the directory is the host's to
       * judge. Shell integration is set up on the host, which knows the
       * shell (src/flick-host.c). */
      g_autofree char *si = integrate && flick_shell_integration_dir () != NULL
                            ? g_strconcat ("FLICKTERM_SHELL_INTEGRATION=", flick_shell_integration_dir (), NULL)
                            : NULL;
      g_autofree char *cd = si != NULL && self->cd_file != NULL
                            ? g_strconcat ("FLICKTERM_CD_FILE=", self->cd_file, NULL)
                            : NULL;
      const char *term_env[] = {
        "TERM=xterm-256color", "COLORTERM=truecolor", "TERM_PROGRAM=flickterm",
        "TERM_PROGRAM_VERSION=" PACKAGE_VERSION, NULL, NULL, NULL, NULL
      };
      gsize n = 4;
      if (si != NULL)
        term_env[n++] = si;
      if (cd != NULL)
        term_env[n++] = cd;
      if (login && (command == NULL || command[0] == NULL))
        term_env[n++] = "FLICKTERM_LOGIN_SHELL=1";
      self->spawn_cwd = g_strdup (cwd != NULL ? cwd : g_get_home_dir ());
      self->pty = flick_host_spawn (command, (const char * const *) term_env, self->spawn_cwd,
                                    gtk_ghostty_terminal_get_columns (self->terminal),
                                    gtk_ghostty_terminal_get_rows (self->terminal),
                                    &error);
      if (command == NULL || command[0] == NULL)
        {
          shell_argv[0] = "sh";   /* the host's, whichever: they all quote as sh does */
          self->shell_argv = g_strdupv ((char **) shell_argv);
          shell_argv[0] = "your shell";   /* for the error message below */
          command = shell_argv;
        }
    }
  else
    {
      if (command == NULL || command[0] == NULL)
        {
          shell = user_shell (envp);
          shell_argv[0] = shell;
          command = shell_argv;
          self->shell_argv = g_strdupv ((char **) shell_argv);
          full_argv = g_strdupv ((char **) shell_argv);
          if (login)
            flick_shell_make_login (&full_argv);
          if (integrate && flick_shell_integration_apply (&full_argv, &env) && self->cd_file != NULL)
            env = g_environ_setenv (env, "FLICKTERM_CD_FILE", self->cd_file, TRUE);
          command = (const char * const *) full_argv;
        }
      if (cwd == NULL || !g_file_test (cwd, G_FILE_TEST_IS_DIR))
        cwd = g_get_home_dir ();
      self->spawn_cwd = g_strdup (cwd);
      self->pty = gtk_ghostty_pty_spawn (command, (const char * const *) env, cwd,
                                         gtk_ghostty_terminal_get_columns (self->terminal),
                                         gtk_ghostty_terminal_get_rows (self->terminal),
                                         &error);
    }
  update_title (self);
  if (self->pty == NULL)
    {
      g_autofree char *message = g_strdup_printf ("flickterm: cannot run %s: %s\r\n",
                                                  command[0], error->message);
      gtk_ghostty_terminal_feed_data (self->terminal, (const guint8 *) message, strlen (message));
      return self;
    }

  gtk_ghostty_pty_attach (self->pty, self->terminal);
  g_signal_connect (self->pty, "exited", G_CALLBACK (on_exited), self);
  return self;
}

GtkGhosttyTerminal *
flick_pane_get_terminal (FlickPane *self)
{
  return self->terminal;
}

gboolean
flick_pane_get_working (FlickPane *self)
{
  return self->working;
}

const char *
flick_pane_get_title (FlickPane *self)
{
  return self->title;
}

char *
flick_pane_get_directory (FlickPane *self)
{
  char *path = local_path_from_uri (gtk_ghostty_terminal_get_current_directory_uri (self->terminal));

  if (path == NULL && self->pty != NULL && gtk_ghostty_pty_is_running (self->pty))
    path = flick_process_get_cwd (self->pty);
  if (path == NULL)
    path = g_strdup (self->spawn_cwd);
  return path;
}

gboolean
flick_pane_send_text (FlickPane  *self,
                      const char *text,
                      gboolean    run)
{
  if (self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty))
    return FALSE;
  /* With Enter in one piece: refused, nothing is left half typed. */
  return run ? gtk_ghostty_terminal_paste_line (self->terminal, text)
             : gtk_ghostty_terminal_paste_text (self->terminal, text);
}

gboolean
flick_pane_paste (FlickPane  *self,
                  const char *text)
{
  if (self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty))
    return FALSE;
  if (!gtk_ghostty_terminal_paste_is_safe (text) && on_unsafe_paste (self->terminal, text, self))
    return TRUE;   /* the user is asked */
  return gtk_ghostty_terminal_paste_text (self->terminal, text);
}

gboolean
flick_pane_send_input (FlickPane *self,
                       GBytes    *data)
{
  gsize size = 0;
  const guint8 *bytes = g_bytes_get_data (data, &size);

  if (self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty))
    return FALSE;
  return size == 0 || gtk_ghostty_pty_write_data (self->pty, bytes, size);
}

static gboolean
cd_file_is_read (FlickPane *self)
{
  GStatBuf info;
  return g_stat (self->cd_file, &info) != 0 || info.st_size == 0;
}

/* The shell did not take the folder from the file: one that replaced the
 * user's, or that lost the key. The command clears what the key left. */
static gboolean
on_cd_typed (gpointer user_data)
{
  FlickPane *self = user_data;
  g_autofree char *input = g_object_steal_data (G_OBJECT (self), "flick-cd-input");

  self->cd_typed_id = 0;
  if (self->cd_file == NULL || cd_file_is_read (self))
    return G_SOURCE_REMOVE;
  g_unlink (self->cd_file);   /* typed from now on */
  g_clear_pointer (&self->cd_file, g_free);
  if (input != NULL && self->pty != NULL && gtk_ghostty_pty_is_running (self->pty)
      && !flick_pane_is_busy (self, NULL))
    gtk_ghostty_pty_write_data (self->pty, (const guint8 *) input, strlen (input));
  return G_SOURCE_REMOVE;
}

gboolean
flick_pane_change_directory (FlickPane  *self,
                             const char *directory)
{
  g_autofree char *input = flick_path_cd_input ((const char * const *) self->shell_argv, directory);

  if (input == NULL || self->command != NULL || self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty)
      || flick_pane_is_busy (self, NULL))
    return FALSE;
  /* The file is there once the shell reads it at this key. */
  if (self->cd_file != NULL && g_file_test (self->cd_file, G_FILE_TEST_EXISTS)
      && g_file_set_contents (self->cd_file, directory, -1, NULL)
      && gtk_ghostty_pty_write_data (self->pty, (const guint8 *) CD_KEY, strlen (CD_KEY)))
    {
      g_clear_handle_id (&self->cd_typed_id, g_source_remove);
      g_object_set_data_full (G_OBJECT (self), "flick-cd-input", g_steal_pointer (&input), g_free);
      self->cd_typed_id = g_timeout_add (CD_TYPED_AFTER_MS, on_cd_typed, self);
      return TRUE;
    }
  return gtk_ghostty_pty_write_data (self->pty, (const guint8 *) input, strlen (input));
}

GtkGhosttyPty *
flick_pane_get_pty (FlickPane *self)
{
  return self->pty;
}

gboolean
flick_pane_get_exit_status (GtkGhosttyTerminal *terminal,
                            int                *status)
{
  if (status != NULL)
    *status = GPOINTER_TO_INT (g_object_get_data (G_OBJECT (terminal), "flick-exit-status"));
  return g_object_get_data (G_OBJECT (terminal), "flick-exited") != NULL;
}

gboolean
flick_pane_is_busy (FlickPane *self,
                    char     **program)
{
  if (program != NULL)
    *program = NULL;
  if (self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty))
    return FALSE;
  return flick_process_is_busy (self->pty, program);
}

gboolean
flick_pane_is_elsewhere (FlickPane *self)
{
  static const char * const names[] = { "ssh", "mosh", "mosh-client", "telnet", "et", "ssh.exe", NULL };
  const char *directory = gtk_ghostty_terminal_get_current_directory_uri (self->terminal);
  g_autofree char *reported = local_path_from_uri (directory);
  g_autofree char *program = NULL;
  guint64 started;

  if (directory != NULL && reported == NULL)
    return TRUE;   /* its shell said so */
  if (self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty))
    return FALSE;
  if (flick_process_foreground (self->pty, &program, &started) <= 0 && !flick_process_is_busy (self->pty, &program)
      && self->launch_command != NULL)
    {
      /* Started as the terminal's program, where the system does not tell. */
      g_auto (GStrv) words = g_strsplit (self->launch_command, " ", 2);
      program = words[0] != NULL ? g_path_get_basename (words[0]) : NULL;
    }
  return program != NULL && g_strv_contains (names, program);
}

void
flick_pane_terminate (FlickPane *self)
{
  if (self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty))
    return;
  if (flick_host_owns (self->pty))
    flick_host_terminate (self->pty);   /* a host pid: Flatpak signals it */
  else
    gtk_ghostty_pty_terminate (self->pty);
}

void
flick_pane_hold_command_line (FlickPane               *self,
                              GApplicationCommandLine *cmdline,
                              FlickApplication        *app)
{
  g_return_if_fail (self->cmdline == NULL);

  self->cmdline = g_object_ref (cmdline);
  self->app = app;
  if (self->pty == NULL)
    release_command_line (self, 127);   /* could not start: the shell's "not found" */
}

void
flick_pane_set_split_state (FlickPane *self,
                            gboolean   split,
                            gboolean   active,
                            gboolean   zoomed)
{
  gtk_widget_set_visible (self->header, split);
  gtk_widget_set_visible (self->dim, split && !active && !zoomed);
  if (active)
    gtk_widget_add_css_class (self->header, "active");
  else
    gtk_widget_remove_css_class (self->header, "active");
  adw_split_button_set_icon_name (self->zoom_button, zoomed ? "view-restore-symbolic"
                                                            : "view-fullscreen-symbolic");
  gtk_widget_set_tooltip_text (GTK_WIDGET (self->zoom_button),
                               zoomed ? _("Restore Terminal") : _("Maximize Terminal"));
}

/* A shell at its prompt draws it again on Ctrl+L; a running program is
 * left alone (it would get a stray ^L). */
static void
redraw_prompt (FlickPane *self)
{
  static const guint8 ctrl_l = 0x0c;

  if (self->pty != NULL && gtk_ghostty_pty_is_running (self->pty) && !flick_pane_is_busy (self, NULL))
    gtk_ghostty_pty_write_data (self->pty, &ctrl_l, 1);
}

void
flick_pane_clear (FlickPane *self)
{
  g_return_if_fail (FLICK_IS_PANE (self));
  gtk_ghostty_terminal_clear (self->terminal);
  redraw_prompt (self);
  g_debug ("terminal cleared");
}

void
flick_pane_reset (FlickPane *self)
{
  g_return_if_fail (FLICK_IS_PANE (self));
  gtk_ghostty_terminal_reset (self->terminal);
  redraw_prompt (self);
  g_debug ("terminal reset");
}
