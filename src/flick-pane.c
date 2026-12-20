/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib.h>
#include <string.h>

#ifdef G_OS_UNIX
# include <pwd.h>
# include <unistd.h>
#endif

#include "flick-pane.h"
#include "flick-process.h"

struct _FlickPane
{
  AdwBin parent_instance;

  GtkGhosttyTerminal *terminal;
  GtkGhosttyPty *pty;
  char *spawn_cwd;
  GApplicationCommandLine *cmdline;   /* a launch waiting for the program */
  FlickApplication *app;              /* for a local cmdline's status; outlives us */
};

G_DEFINE_FINAL_TYPE (FlickPane, flick_pane, ADW_TYPE_BIN)

enum { PROP_0, PROP_TITLE, N_PROPS };
static GParamSpec *properties[N_PROPS];

enum { SIGNAL_EXITED, SIGNAL_FOCUS_ENTERED, N_SIGNALS };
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

static char **
child_environment (const char * const *envp)
{
  char **env = g_strdupv ((char **) envp);
  env = g_environ_setenv (env, "TERM", "xterm-256color", TRUE);
  env = g_environ_setenv (env, "COLORTERM", "truecolor", TRUE);
  env = g_environ_setenv (env, "TERM_PROGRAM", "flickterm", TRUE);
  env = g_environ_setenv (env, "TERM_PROGRAM_VERSION", PACKAGE_VERSION, TRUE);
  return env;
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
  g_signal_emit (self, signals[SIGNAL_EXITED], 0, status);
}

static void
on_title_changed (GtkGhosttyTerminal *terminal, GParamSpec *pspec, FlickPane *self)
{
  g_object_notify_by_pspec (G_OBJECT (self), properties[PROP_TITLE]);
}

static void
on_focus_enter (GtkEventControllerFocus *controller, FlickPane *self)
{
  g_signal_emit (self, signals[SIGNAL_FOCUS_ENTERED], 0);
}

static void
flick_pane_dispose (GObject *object)
{
  FlickPane *self = FLICK_PANE (object);

  /* Gone before the program ended: it was hung up on, 128 + SIGHUP. */
  release_command_line (self, 129);
  if (self->pty != NULL)
    {
      g_signal_handlers_disconnect_by_data (self->pty, self);
      if (gtk_ghostty_pty_is_running (self->pty))
        gtk_ghostty_pty_terminate (self->pty);
    }
  g_clear_object (&self->pty);
  G_OBJECT_CLASS (flick_pane_parent_class)->dispose (object);
}

static void
flick_pane_finalize (GObject *object)
{
  g_free (FLICK_PANE (object)->spawn_cwd);
  G_OBJECT_CLASS (flick_pane_parent_class)->finalize (object);
}

static void
flick_pane_get_property (GObject *object, guint prop_id, GValue *value, GParamSpec *pspec)
{
  switch (prop_id)
    {
    case PROP_TITLE: g_value_set_string (value, flick_pane_get_title (FLICK_PANE (object))); break;
    default: G_OBJECT_WARN_INVALID_PROPERTY_ID (object, prop_id, pspec);
    }
}

static gboolean
flick_pane_grab_focus (GtkWidget *widget)
{
  return gtk_widget_grab_focus (GTK_WIDGET (FLICK_PANE (widget)->terminal));
}

static void
flick_pane_class_init (FlickPaneClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  object_class->dispose = flick_pane_dispose;
  object_class->finalize = flick_pane_finalize;
  object_class->get_property = flick_pane_get_property;
  widget_class->grab_focus = flick_pane_grab_focus;

  properties[PROP_TITLE] = g_param_spec_string ("title", NULL, NULL, NULL,
                                                G_PARAM_READABLE | G_PARAM_STATIC_STRINGS);
  g_object_class_install_properties (object_class, N_PROPS, properties);

  signals[SIGNAL_EXITED] = g_signal_new ("exited", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                         0, NULL, NULL, NULL, G_TYPE_NONE, 1, G_TYPE_INT);
  signals[SIGNAL_FOCUS_ENTERED] = g_signal_new ("focus-entered", G_TYPE_FROM_CLASS (klass),
                                                G_SIGNAL_RUN_LAST, 0, NULL, NULL, NULL,
                                                G_TYPE_NONE, 0);
  gtk_widget_class_set_css_name (widget_class, "flick-pane");
}

static void
flick_pane_init (FlickPane *self)
{
  self->terminal = GTK_GHOSTTY_TERMINAL (gtk_ghostty_terminal_new ());
  g_signal_connect (self->terminal, "notify::title", G_CALLBACK (on_title_changed), self);

  GtkEventController *focus = gtk_event_controller_focus_new ();
  g_signal_connect (focus, "enter", G_CALLBACK (on_focus_enter), self);
  gtk_widget_add_controller (GTK_WIDGET (self->terminal), focus);

  /* GtkGhosttyTerminal is a GtkScrollable: the scrollbar follows the history. */
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), GTK_WIDGET (self->terminal));
  gtk_widget_set_hexpand (scrolled, TRUE);
  gtk_widget_set_vexpand (scrolled, TRUE);
  adw_bin_set_child (ADW_BIN (self), scrolled);
}

FlickPane *
flick_pane_new (const char * const *command,
                const char * const *envp,
                const char         *cwd)
{
  FlickPane *self = g_object_new (FLICK_TYPE_PANE, NULL);
  g_autofree char *shell = NULL;
  g_auto (GStrv) env = child_environment (envp);
  const char *shell_argv[2] = { NULL, NULL };
  g_autoptr (GError) error = NULL;

  if (command == NULL || command[0] == NULL)
    {
      shell = user_shell (envp);
      shell_argv[0] = shell;
      command = shell_argv;
    }
  if (cwd == NULL || !g_file_test (cwd, G_FILE_TEST_IS_DIR))
    cwd = g_get_home_dir ();
  self->spawn_cwd = g_strdup (cwd);

  /* Start the program now, before the pane is even mapped: the shell loads
   * its rc files while GTK lays out and paints. attach() resizes it to the
   * real grid once the widget has its size. */
  self->pty = gtk_ghostty_pty_spawn (command, (const char * const *) env, cwd,
                                     gtk_ghostty_terminal_get_columns (self->terminal),
                                     gtk_ghostty_terminal_get_rows (self->terminal),
                                     &error);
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

const char *
flick_pane_get_title (FlickPane *self)
{
  const char *title = gtk_ghostty_terminal_get_title (self->terminal);
  return title != NULL && *title != '\0' ? title : NULL;
}

/* An OSC 7 URI's path, when it names this machine. */
static char *
local_path_from_uri (const char *uri)
{
  g_autofree char *hostname = NULL;
  char *path = uri != NULL ? g_filename_from_uri (uri, &hostname, NULL) : NULL;

  if (path != NULL && hostname != NULL && *hostname != '\0'
      && g_ascii_strcasecmp (hostname, "localhost") != 0
      && g_ascii_strcasecmp (hostname, g_get_host_name ()) != 0)
    g_clear_pointer (&path, g_free);   /* a remote shell's directory (ssh) */
  return path;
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
flick_pane_is_busy (FlickPane *self,
                    char     **program)
{
  if (program != NULL)
    *program = NULL;
  if (self->pty == NULL || !gtk_ghostty_pty_is_running (self->pty))
    return FALSE;
  return flick_process_is_busy (self->pty, program);
}

void
flick_pane_terminate (FlickPane *self)
{
  if (self->pty != NULL && gtk_ghostty_pty_is_running (self->pty))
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
