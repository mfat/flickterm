/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib.h>
#include <string.h>

#ifdef G_OS_UNIX
# include <pwd.h>
# include <unistd.h>
#endif

#include <glib/gi18n.h>
#include <gtkghostty.h>

#include "flick-window.h"

struct _FlickWindow
{
  AdwApplicationWindow parent_instance;

  GtkGhosttyTerminal *terminal;
  GtkGhosttyPty *pty;
  GApplicationCommandLine *cmdline;   /* a launch waiting for the program */
  FlickApplication *app;              /* to report a local cmdline's status; outlives us */
};

G_DEFINE_FINAL_TYPE (FlickWindow, flick_window, ADW_TYPE_APPLICATION_WINDOW)

#define ZOOM_STEP 1.1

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

/* Hand @status to the launch waiting on this window, and let it go. */
static void
release_command_line (FlickWindow *self, int status)
{
  if (self->cmdline == NULL)
    return;
  /* By dispose the window has already left the application, hence self->app. */
  if (g_application_command_line_get_is_remote (self->cmdline))
    g_application_command_line_set_exit_status (self->cmdline, status);
  else
    flick_application_set_exit_status (self->app, status);
  g_clear_object (&self->cmdline);
}

void
flick_window_hold_command_line (FlickWindow             *self,
                                GApplicationCommandLine *cmdline)
{
  g_return_if_fail (self->cmdline == NULL);

  self->cmdline = g_object_ref (cmdline);
  self->app = FLICK_APPLICATION (gtk_window_get_application (GTK_WINDOW (self)));
  if (self->pty == NULL)
    release_command_line (self, 127);   /* could not start: the shell's "not found" */
}

static void
on_exited (GtkGhosttyPty *pty, int status, FlickWindow *self)
{
  release_command_line (self, status);
  gtk_window_destroy (GTK_WINDOW (self));
}

static void
on_title_changed (GtkGhosttyTerminal *terminal, GParamSpec *pspec, FlickWindow *self)
{
  const char *title = gtk_ghostty_terminal_get_title (terminal);
  gtk_window_set_title (GTK_WINDOW (self), title != NULL && *title != '\0' ? title : "flickterm");
}

static void
on_first_frame (GdkFrameClock *clock, FlickWindow *self)
{
  g_signal_handlers_disconnect_by_func (clock, on_first_frame, self);
  g_printerr ("flickterm: first frame after %.1f ms\n", flick_startup_elapsed () / 1000.0);
}

static void
on_realize (GtkWidget *widget, gpointer data)
{
  static gboolean reported;

  if (reported || g_getenv ("FLICKTERM_STARTUP_TIME") == NULL)
    return;
  reported = TRUE;
  g_signal_connect (gtk_widget_get_frame_clock (widget), "after-paint",
                    G_CALLBACK (on_first_frame), widget);
}

static void
copy_activated (GtkWidget *widget, const char *name, GVariant *parameter)
{
  gtk_ghostty_terminal_copy_clipboard (FLICK_WINDOW (widget)->terminal);
}

static void
paste_activated (GtkWidget *widget, const char *name, GVariant *parameter)
{
  gtk_ghostty_terminal_paste_clipboard (FLICK_WINDOW (widget)->terminal);
}

static void
zoom_activated (GtkWidget *widget, const char *name, GVariant *parameter)
{
  GtkGhosttyTerminal *terminal = FLICK_WINDOW (widget)->terminal;
  double scale = gtk_ghostty_terminal_get_font_scale (terminal);

  if (g_str_equal (name, "win.zoom-in"))
    scale *= ZOOM_STEP;
  else if (g_str_equal (name, "win.zoom-out"))
    scale /= ZOOM_STEP;
  else
    scale = 1.0;
  gtk_ghostty_terminal_set_font_scale (terminal, scale);
}

static void
close_activated (GtkWidget *widget, const char *name, GVariant *parameter)
{
  gtk_window_close (GTK_WINDOW (widget));
}

static gboolean
flick_window_close_request (GtkWindow *window)
{
  FlickWindow *self = FLICK_WINDOW (window);

  /* Hang up on the program, as closing any terminal does. */
  if (self->pty != NULL && gtk_ghostty_pty_is_running (self->pty))
    gtk_ghostty_pty_terminate (self->pty);
  return GTK_WINDOW_CLASS (flick_window_parent_class)->close_request (window);
}

static void
flick_window_dispose (GObject *object)
{
  FlickWindow *self = FLICK_WINDOW (object);

  /* Closed before the program ended: it was hung up on, 128 + SIGHUP. */
  release_command_line (self, 129);
  if (self->pty != NULL)
    g_signal_handlers_disconnect_by_data (self->pty, self);
  g_clear_object (&self->pty);
  G_OBJECT_CLASS (flick_window_parent_class)->dispose (object);
}

static void
flick_window_class_init (FlickWindowClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);
  GtkWindowClass *window_class = GTK_WINDOW_CLASS (klass);

  object_class->dispose = flick_window_dispose;
  window_class->close_request = flick_window_close_request;

  gtk_widget_class_install_action (widget_class, "win.copy", NULL, copy_activated);
  gtk_widget_class_install_action (widget_class, "win.paste", NULL, paste_activated);
  gtk_widget_class_install_action (widget_class, "win.zoom-in", NULL, zoom_activated);
  gtk_widget_class_install_action (widget_class, "win.zoom-out", NULL, zoom_activated);
  gtk_widget_class_install_action (widget_class, "win.zoom-reset", NULL, zoom_activated);
  gtk_widget_class_install_action (widget_class, "win.close", NULL, close_activated);
}

/* The widget binds no keys, and it takes every key it is given; so the
 * window's shortcuts run in the capture phase, before the terminal sees them. */
static void
add_shortcuts (FlickWindow *self)
{
  static const struct { const char *accel; const char *action; } shortcuts[] = {
    { "<Control><Shift>c", "win.copy" },
    { "<Control><Shift>v", "win.paste" },
    { "<Control>plus|<Control>equal|<Control>KP_Add", "win.zoom-in" },
    { "<Control>minus|<Control>KP_Subtract", "win.zoom-out" },
    { "<Control>0|<Control>KP_0", "win.zoom-reset" },
    { "<Control><Shift>n", "app.new-window" },
    { "<Control><Shift>w", "win.close" },
    { "<Control><Shift>q", "app.quit" },
  };
  GtkEventController *controller = gtk_shortcut_controller_new ();

  gtk_event_controller_set_propagation_phase (controller, GTK_PHASE_CAPTURE);
  gtk_shortcut_controller_set_scope (GTK_SHORTCUT_CONTROLLER (controller), GTK_SHORTCUT_SCOPE_MANAGED);
  for (gsize i = 0; i < G_N_ELEMENTS (shortcuts); i++)
    gtk_shortcut_controller_add_shortcut (GTK_SHORTCUT_CONTROLLER (controller),
      gtk_shortcut_new (gtk_shortcut_trigger_parse_string (shortcuts[i].accel),
                        gtk_named_action_new (shortcuts[i].action)));
  gtk_widget_add_controller (GTK_WIDGET (self), controller);
}

static GtkWidget *
build_menu_button (void)
{
  g_autoptr (GMenu) menu = g_menu_new ();
  g_menu_append (menu, _("New Window"), "app.new-window");
  g_menu_append (menu, _("About flickterm"), "app.about");

  GtkWidget *button = gtk_menu_button_new ();
  gtk_menu_button_set_icon_name (GTK_MENU_BUTTON (button), "open-menu-symbolic");
  gtk_menu_button_set_menu_model (GTK_MENU_BUTTON (button), G_MENU_MODEL (menu));
  gtk_menu_button_set_primary (GTK_MENU_BUTTON (button), TRUE);
  gtk_widget_set_tooltip_text (button, _("Main Menu"));
  return button;
}

static void
flick_window_init (FlickWindow *self)
{
  gtk_window_set_title (GTK_WINDOW (self), "flickterm");
  gtk_window_set_default_size (GTK_WINDOW (self), 900, 560);

  GtkWidget *header = adw_header_bar_new ();
  adw_header_bar_pack_end (ADW_HEADER_BAR (header), build_menu_button ());

  self->terminal = GTK_GHOSTTY_TERMINAL (gtk_ghostty_terminal_new ());
  g_signal_connect (self->terminal, "notify::title", G_CALLBACK (on_title_changed), self);

  /* GtkGhosttyTerminal is a GtkScrollable: the scrollbar follows the history. */
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), GTK_WIDGET (self->terminal));

  GtkWidget *view = adw_toolbar_view_new ();
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), header);
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), scrolled);
  adw_application_window_set_content (ADW_APPLICATION_WINDOW (self), view);
  gtk_window_set_focus (GTK_WINDOW (self), GTK_WIDGET (self->terminal));

  add_shortcuts (self);
  g_signal_connect (self, "realize", G_CALLBACK (on_realize), NULL);
}

FlickWindow *
flick_window_new (FlickApplication   *app,
                  const char * const *command,
                  const char * const *envp,
                  const char         *cwd)
{
  FlickWindow *self = g_object_new (FLICK_TYPE_WINDOW, "application", app, NULL);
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

  /* Start the program now, before the window is even mapped: the shell loads
   * its rc files while GTK builds and paints the first frame. attach() resizes
   * it to the real grid once the widget has its size. */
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
