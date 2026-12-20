/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>

#include "flick-application.h"
#include "flick-window.h"

struct _FlickApplication
{
  AdwApplication parent_instance;
};

G_DEFINE_FINAL_TYPE (FlickApplication, flick_application, ADW_TYPE_APPLICATION)

static gint64 startup_time;

void
flick_startup_mark (void)
{
  startup_time = g_get_monotonic_time ();
}

gint64
flick_startup_elapsed (void)
{
  return g_get_monotonic_time () - startup_time;
}

/* Every launch after the first is forwarded over D-Bus to the running
 * instance, which opens the window: no second GTK startup, so new windows
 * appear at once. The caller's directory and environment come along, so the
 * shell starts where the user launched flickterm from. */
static int
flick_application_command_line (GApplication            *app,
                                GApplicationCommandLine *cmdline)
{
  GVariantDict *options = g_application_command_line_get_options_dict (cmdline);
  const char *cwd = g_application_command_line_get_cwd (cmdline);
  const char *working_directory = NULL;
  g_auto (GStrv) command = NULL;
  g_autofree char *resolved = NULL;

  g_variant_dict_lookup (options, "working-directory", "^&ay", &working_directory);
  g_variant_dict_lookup (options, G_OPTION_REMAINING, "^aay", &command);

  if (working_directory != NULL && *working_directory != '\0')
    {
      g_autoptr (GFile) base = g_file_new_for_path (cwd != NULL ? cwd : g_get_home_dir ());
      g_autoptr (GFile) dir = g_file_resolve_relative_path (base, working_directory);
      resolved = g_file_get_path (dir);
      cwd = resolved;
    }

  FlickWindow *window = flick_window_new (FLICK_APPLICATION (app),
                                          (const char * const *) command,
                                          g_application_command_line_get_environ (cmdline),
                                          cwd);
  gtk_window_present (GTK_WINDOW (window));
  return 0;
}

/* D-Bus activation (the desktop file, the service file) and app.new-window. */
static void
flick_application_activate (GApplication *app)
{
  g_auto (GStrv) environ = g_get_environ ();
  FlickWindow *window = flick_window_new (FLICK_APPLICATION (app), NULL,
                                          (const char * const *) environ,
                                          g_get_home_dir ());
  gtk_window_present (GTK_WINDOW (window));
}

static void
new_window_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  g_application_activate (G_APPLICATION (app));
}

static void
about_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  AdwDialog *dialog = adw_about_dialog_new ();
  adw_about_dialog_set_application_name (ADW_ABOUT_DIALOG (dialog), "flickterm");
  adw_about_dialog_set_application_icon (ADW_ABOUT_DIALOG (dialog), APP_ID);
  adw_about_dialog_set_version (ADW_ABOUT_DIALOG (dialog), PACKAGE_VERSION);
  adw_about_dialog_set_comments (ADW_ABOUT_DIALOG (dialog), _("Your terminal, in an instant."));
  adw_about_dialog_set_developer_name (ADW_ABOUT_DIALOG (dialog), "mFat");
  adw_about_dialog_set_license_type (ADW_ABOUT_DIALOG (dialog), GTK_LICENSE_GPL_3_0);
  adw_about_dialog_add_legal_section (ADW_ABOUT_DIALOG (dialog), "gtkghostty", NULL,
                                      GTK_LICENSE_LGPL_2_1, NULL);
  adw_about_dialog_add_legal_section (ADW_ABOUT_DIALOG (dialog), "libghostty-vt", NULL,
                                      GTK_LICENSE_MIT_X11, NULL);
  adw_dialog_present (dialog, GTK_WIDGET (gtk_application_get_active_window (app)));
}

static void
quit_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  g_application_quit (G_APPLICATION (app));
}

static const GActionEntry app_actions[] = {
  { .name = "new-window", .activate = new_window_activated },
  { .name = "about", .activate = about_activated },
  { .name = "quit", .activate = quit_activated },
};

static void
flick_application_startup (GApplication *app)
{
  G_APPLICATION_CLASS (flick_application_parent_class)->startup (app);
  g_action_map_add_action_entries (G_ACTION_MAP (app), app_actions, G_N_ELEMENTS (app_actions), app);
}

static void
flick_application_class_init (FlickApplicationClass *klass)
{
  GApplicationClass *app_class = G_APPLICATION_CLASS (klass);

  app_class->startup = flick_application_startup;
  app_class->activate = flick_application_activate;
  app_class->command_line = flick_application_command_line;
}

static const GOptionEntry options[] = {
  { "working-directory", 'w', 0, G_OPTION_ARG_FILENAME, NULL,
    N_("Start the shell in DIR"), N_("DIR") },
  { G_OPTION_REMAINING, 0, 0, G_OPTION_ARG_FILENAME_ARRAY, NULL,
    NULL, N_("[-- COMMAND [ARGS...]]") },
  { NULL }
};

static void
flick_application_init (FlickApplication *self)
{
  g_application_add_main_option_entries (G_APPLICATION (self), options);
  g_application_set_option_context_parameter_string (G_APPLICATION (self), N_("[-e COMMAND [ARGS...]]"));
  g_application_set_option_context_summary (G_APPLICATION (self), N_("Your terminal, in an instant."));
}

FlickApplication *
flick_application_new (void)
{
  return g_object_new (FLICK_TYPE_APPLICATION,
                       "application-id", APP_ID,
                       "flags", G_APPLICATION_HANDLES_COMMAND_LINE,
                       NULL);
}
