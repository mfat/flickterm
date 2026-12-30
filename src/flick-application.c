/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <errno.h>
#ifdef __APPLE__
# include <unistd.h>
#endif
#include <glib/gi18n.h>
#include <glib/gstdio.h>
#include <gtkghostty.h>

#include "flick-link.h"
#include "flick-application.h"
#include "flick-autostart.h"
#include "flick-appearance.h"
#include "flick-diagnostics.h"
#include "flick-dropdown.h"
#include "flick-fonts.h"
#include "flick-hotkey.h"
#include "flick-instance.h"
#include "flick-plugin-host.h"
#include "flick-plugins.h"
#include "flick-preferences.h"
#include "flick-profile.h"
#include "flick-resources.h"
#include "flick-update.h"
#include "flick-window.h"

struct _FlickApplication
{
  AdwApplication parent_instance;

  GSettings *settings;      /* NULL when the schema is not installed */
  int exit_status;          /* of this process's own command, see main() */
  char **arguments;         /* this launch's, for the socket handoff */
  GSocketService *instance; /* listening for launches (no-D-Bus single instance) */
  gboolean held;            /* running with no window: background mode */
  FlickWindow *spare;       /* background mode: built, realized, not shown (weak) */
  GHashTable *notified;     /* notification id -> GWeakRef to its FlickPane */
  gboolean restore_tried;   /* session restore is for the first window only */
  guint spare_source;
  gboolean quitting;        /* app.quit: leave once the windows are gone */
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

void
flick_startup_step (const char *step)
{
  static int enabled = -1;

  if (enabled < 0)
    enabled = g_getenv ("FLICKTERM_STARTUP_TIME") != NULL;
  if (enabled)
    g_printerr ("flickterm: %6.1f ms  %s\n", flick_startup_elapsed () / 1000.0, step);
}

/* The settings, or NULL when the schema is not installed (an uninstalled
 * build outside "meson devenv"): flickterm then runs on its defaults instead
 * of aborting, as g_settings_new() would. */
static GSettings *
load_settings (void)
{
  GSettingsSchemaSource *source = g_settings_schema_source_get_default ();
  g_autoptr (GSettingsSchema) schema = NULL;

  if (source != NULL)
    schema = g_settings_schema_source_lookup (source, APP_ID, TRUE);
  return schema != NULL ? g_settings_new_full (schema, NULL, NULL) : NULL;
}

static gboolean
separate_processes (FlickApplication *self)
{
  return self->settings != NULL &&
         g_settings_get_boolean (self->settings, "separate-processes");
}

/* "-e COMMAND ARGS..." (the x-terminal-emulator convention) means the same as
 * "-- COMMAND ARGS...": everything after it is the command. Done here, not in
 * main(): on Windows GApplication ignores main()'s argv and parses the real
 * command line (g_win32_get_command_line ()), which only this hook sees. */
static gboolean
flick_application_local_command_line (GApplication   *app,
                                      char         ***arguments,
                                      int            *exit_status)
{
  char **argv = *arguments;

  for (int i = 1; argv[i] != NULL; i++)
    {
      if (g_str_equal (argv[i], "--"))
        break;
      if (g_str_equal (argv[i], "-e"))
        {
          g_free (argv[i]);
          argv[i] = g_strdup ("--");
          break;
        }
    }
  g_strfreev (FLICK_APPLICATION (app)->arguments);
  FLICK_APPLICATION (app)->arguments = g_strdupv (argv);
  return G_APPLICATION_CLASS (flick_application_parent_class)->local_command_line (app, arguments, exit_status);
}

static int flick_application_command_line (GApplication *app, GApplicationCommandLine *cmdline);
static gboolean session_restore (FlickApplication *self, const char * const *envp);

/* Background mode: hold the application, so it outlives its windows. */
static void schedule_spare (FlickApplication *self, guint delay_ms);
static void drop_spare (FlickApplication *self);

static void
set_held (FlickApplication *self, gboolean held)
{
  if (held == self->held || (held && self->quitting))
    return;
  self->held = held;
  if (held)
    {
      g_application_hold (G_APPLICATION (self));
      schedule_spare (self, 0);
    }
  else
    {
      drop_spare (self);
      g_application_release (G_APPLICATION (self));
    }
}

static gboolean
run_in_background (FlickApplication *self)
{
  return self->settings != NULL && g_settings_get_boolean (self->settings, "run-in-background");
}

/* The setting changed (in this instance, or with gsettings): follow it,
 * and make the login item match. */
static void
on_background_changed (GSettings *settings, const char *key, FlickApplication *self)
{
  g_autoptr (GError) error = NULL;
  gboolean enabled = run_in_background (self);

  set_held (self, enabled);
  if (!flick_autostart_set (g_application_get_application_id (G_APPLICATION (self)), enabled, &error))
    g_warning ("start at login: %s", error->message);
}

/* flickterm's own options, as handle_local_options() sees them. */
static const char * const option_names[] = { "working-directory", "new-process", "background", "profile",
                                             "dropdown", G_OPTION_REMAINING };

/* The launch as a GApplicationCommandLine would carry it over D-Bus. The
 * options are copied entry by entry: g_variant_dict_end() would leave the
 * dict unusable, and the launch may yet become the instance and need it. */
static gboolean
forward_over_socket (FlickApplication *self, GVariantDict *options, int *exit_status)
{
  GVariantBuilder opts;

  g_variant_builder_init (&opts, G_VARIANT_TYPE_VARDICT);
  for (gsize i = 0; i < G_N_ELEMENTS (option_names); i++)
    {
      GVariant *value = g_variant_dict_lookup_value (options, option_names[i], NULL);
      if (value != NULL)
        {
          g_variant_builder_add (&opts, "{sv}", option_names[i], value);
          g_variant_unref (value);
        }
    }

  g_autofree char *cwd = g_get_current_dir ();
  g_auto (GStrv) env = g_get_environ ();
  GVariantBuilder platform;
  g_variant_builder_init (&platform, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add (&platform, "{sv}", "cwd", g_variant_new_bytestring (cwd));
  g_variant_builder_add (&platform, "{sv}", "environ",
                         g_variant_new_bytestring_array ((const char * const *) env, -1));

  return flick_instance_forward (g_application_get_application_id (G_APPLICATION (self)),
                                 g_variant_new_bytestring_array ((const char * const *) self->arguments, -1),
                                 g_variant_builder_end (&opts), g_variant_builder_end (&platform),
                                 exit_status);
}

#if defined(__APPLE__) || defined(G_OS_WIN32)
/* Opened with the mouse, an app starts in a folder nobody chose: "/" from
 * Finder and the Dock (launchd does it), the program's own from Explorer,
 * System32 as administrator or at login (Windows Terminal leaves that too).
 * Windows then open in the home folder. Started in "/" from a shell on macOS,
 * they stay there. Before the launch is handled or handed over, which both
 * send the current directory. */
static void
leave_unchosen_folder (void)
{
  g_autofree char *cwd = g_get_current_dir ();
# ifdef __APPLE__
  gboolean unchosen = getppid () == 1 && g_str_equal (cwd, "/");
# else
  g_autofree char *program = flick_autostart_program_path ();
  g_autofree char *folder = program != NULL ? g_path_get_dirname (program) : NULL;
  g_autofree char *here = g_canonicalize_filename (cwd, NULL);
  g_autofree char *there = folder != NULL ? g_canonicalize_filename (folder, NULL) : NULL;
  g_autofree char *system = g_build_filename (g_getenv ("SystemRoot") != NULL ? g_getenv ("SystemRoot") : "C:\\Windows",
                                              "System32", NULL);
  g_autofree char *system32 = g_canonicalize_filename (system, NULL);
  gboolean unchosen = (there != NULL && g_ascii_strcasecmp (here, there) == 0)
                      || g_ascii_strcasecmp (here, system32) == 0;
# endif

  if (unchosen && g_chdir (g_get_home_dir ()) != 0)
    g_message ("could not go to the home folder: %s", g_strerror (errno));
}
#endif

/* Runs in the launching process, before it looks for a running instance:
 * the last moment to opt out of the handoff. */
static int
flick_application_handle_local_options (GApplication *app,
                                        GVariantDict *options)
{
  flick_startup_step ("options parsed");
  FlickApplication *self = FLICK_APPLICATION (app);
  GApplicationFlags flags = g_application_get_flags (app);

#if defined(__APPLE__) || defined(G_OS_WIN32)
  leave_unchosen_folder ();
#endif
  /* A D-Bus activated service must register, whatever the settings say. */
  if (!(flags & G_APPLICATION_IS_SERVICE))
    {
      int status = 0;

      self->settings = load_settings ();
      if (g_variant_dict_contains (options, "new-process") || separate_processes (self))
        g_application_set_flags (app, flags | G_APPLICATION_NON_UNIQUE);
      else if (flick_instance_use_socket ())
        {
          /* No D-Bus (macOS): hand the launch over the socket, or become
           * the instance that listens on it. GApplication itself stays out
           * of it (NON_UNIQUE: it would look for a session bus). */
          if (forward_over_socket (self, options, &status))
            return status;
          g_application_set_flags (app, flags | G_APPLICATION_NON_UNIQUE);
          self->instance = flick_instance_listen (g_application_get_application_id (app), app,
                                                  flick_application_command_line);
          /* Lost a race with a launch that started at the same moment. */
          if (self->instance == NULL && forward_over_socket (self, options, &status))
            return status;
        }
    }
  return -1;
}

/* Background mode keeps a spare window: built, realized (renderer and fonts
 * set up), its shell started in the home directory, but not shown. A
 * desktop launch or New Window shows it, and another is made a moment
 * later. Launches with their own directory or command (from a shell) get a
 * new window: a running shell cannot change directory. */
/* The first frame a renderer draws pays for compiling its shaders and
 * filling its glyph cache. The spare's renderer draws a small scene with
 * what a window is made of (colour, monospace and interface text, rounded
 * clips, shadows, borders) into a texture nobody sees, so the window it
 * belongs to is shown without that delay. */
static void
warm_renderer (FlickWindow *window)
{
  GskRenderer *renderer = gtk_native_get_renderer (GTK_NATIVE (window));
  GtkSnapshot *snapshot = gtk_snapshot_new ();
  graphene_rect_t bounds = GRAPHENE_RECT_INIT (0, 0, 256, 128);
  GskRoundedRect rounded;
  GdkRGBA black = { 0, 0, 0, 1 }, white = { 1, 1, 1, 1 }, shade = { 0, 0, 0, 0.3f };

  if (renderer == NULL)
    return;
  gtk_snapshot_append_color (snapshot, &white, &bounds);
  gsk_rounded_rect_init_from_rect (&rounded, &GRAPHENE_RECT_INIT (8, 8, 240, 112), 12);
  gtk_snapshot_append_outset_shadow (snapshot, &rounded, &shade, 0, 2, 1, 8);
  gtk_snapshot_push_rounded_clip (snapshot, &rounded);
  gtk_snapshot_append_color (snapshot, &black, &bounds);
  gtk_snapshot_append_border (snapshot, &rounded, (float[4]) { 1, 1, 1, 1 },
                              (GdkRGBA[4]) { shade, shade, shade, shade });
  for (int i = 0; i < 2; i++)
    {
      PangoLayout *layout = gtk_widget_create_pango_layout (GTK_WIDGET (window), NULL);
      if (i == 0)
        {
          PangoFontDescription *mono = pango_font_description_from_string ("Monospace 11");
          pango_layout_set_font_description (layout, mono);
          pango_font_description_free (mono);
        }
      pango_layout_set_text (layout, "abcdefghijklmnopqrstuvwxyz ABCDEFGHIJKLMNOPQRSTUVWXYZ 0123456789 ~/$#>_-|", -1);
      gtk_snapshot_save (snapshot);
      gtk_snapshot_translate (snapshot, &GRAPHENE_POINT_INIT (16, 16 + 24 * i));
      gtk_snapshot_append_layout (snapshot, layout, &white);
      gtk_snapshot_restore (snapshot);
      g_object_unref (layout);
    }
  gtk_snapshot_pop (snapshot);

  GskRenderNode *node = gtk_snapshot_free_to_node (snapshot);
  if (node != NULL)
    {
      GdkTexture *texture = gsk_renderer_render_texture (renderer, node, &bounds);
      g_clear_object (&texture);
      gsk_render_node_unref (node);
    }
}

static void
make_spare (gpointer data)
{
  FlickApplication *self = data;
  g_auto (GStrv) env = g_get_environ ();   /* not "environ": a macro on Windows */
  gint64 start = g_get_monotonic_time ();

  self->spare_source = 0;
  if (!self->held || self->spare != NULL)
    return;
  FlickWindow *window = flick_window_new (self, (const char * const *) env, g_get_home_dir ());
  flick_window_new_tab (window, NULL, NULL);
  gtk_widget_realize (GTK_WIDGET (window));
  warm_renderer (window);
  g_set_weak_pointer (&self->spare, window);
  if (g_getenv ("FLICKTERM_STARTUP_TIME") != NULL)
    g_printerr ("flickterm: spare window ready in %.1f ms\n", (g_get_monotonic_time () - start) / 1000.0);
}

static void
schedule_spare (FlickApplication *self, guint delay_ms)
{
  if (self->held && self->spare == NULL && self->spare_source == 0)
    self->spare_source = g_timeout_add_once (delay_ms, make_spare, self);
}

static void
drop_spare (FlickApplication *self)
{
  g_clear_handle_id (&self->spare_source, g_source_remove);
  if (self->spare != NULL)
    {
      FlickWindow *spare = self->spare;
      g_clear_weak_pointer (&self->spare);
      gtk_window_destroy (GTK_WINDOW (spare));
    }
}

/* The spare, shown; NULL if there is none. */
static FlickWindow *
take_spare (FlickApplication *self)
{
  FlickWindow *spare = self->spare;

  if (spare == NULL)
    return NULL;
  g_clear_weak_pointer (&self->spare);
  flick_window_note_request (spare);
  schedule_spare (self, 1000);   /* after this window has painted */
  return spare;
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

  /* --dropdown: show or hide the dropdown terminal (bind it to a key in
   * the desktop's settings where flickterm's own hotkey cannot be). */
  if (g_variant_dict_contains (options, "dropdown"))
    {
      flick_dropdown_toggle (FLICK_APPLICATION (app));
      return 0;
    }

  /* --background (the login item): run, without a window. A running
   * instance has nothing to do for it. */
  if (g_variant_dict_contains (options, "background"))
    {
      set_held (FLICK_APPLICATION (app), TRUE);
      return 0;
    }

  if (working_directory != NULL && *working_directory != '\0')
    {
      g_autoptr (GFile) base = g_file_new_for_path (cwd != NULL ? cwd : g_get_home_dir ());
      g_autoptr (GFile) dir = g_file_resolve_relative_path (base, working_directory);
      resolved = g_file_get_path (dir);
      cwd = resolved;
    }

  flick_startup_step ("command line handled");
  /* The first window of the instance, with nothing particular asked for:
   * the saved session, if restoring is on. */
  if ((command == NULL || command[0] == NULL) && working_directory == NULL
      && !g_variant_dict_contains (options, "profile")
      && session_restore (FLICK_APPLICATION (app), g_application_command_line_get_environ (cmdline)))
    return 0;
  FLICK_APPLICATION (app)->restore_tried = TRUE;
  FlickWindow *window = flick_window_new (FLICK_APPLICATION (app),
                                          g_application_command_line_get_environ (cmdline),
                                          cwd);
  flick_startup_step ("window built");
  /* --profile NAME (or id). */
  const char *profile_name = NULL;
  g_autoptr (FlickProfile) profile = NULL;
  FlickPane *pane;
  if (g_variant_dict_lookup (options, "profile", "&s", &profile_name))
    {
      profile = flick_profiles_find (flick_application_get_settings (FLICK_APPLICATION (app)), profile_name);
      if (profile == NULL)
        g_application_command_line_printerr (cmdline, _("flickterm: no profile “%s”\n"), profile_name);
    }
  if (profile != NULL)
    pane = flick_window_new_tab_with_profile (window, (const char * const *) command, NULL, profile);
  else
    pane = flick_window_new_tab (window, (const char * const *) command, NULL);
  flick_startup_step ("tab built, shell started");
  /* With a command (-e, --), the launch waits for it and exits with its
   * status, as x-terminal-emulator callers (git, file managers, scripts)
   * expect, even though the window opened in the running instance. */
  if (command != NULL && command[0] != NULL)
    flick_pane_hold_command_line (pane, cmdline, FLICK_APPLICATION (app));
  gtk_window_present (GTK_WINDOW (window));
  return 0;
}

GSettings *
flick_application_get_settings (FlickApplication *self)
{
  if (self->settings == NULL)
    self->settings = load_settings ();
  return self->settings;
}

void
flick_application_set_exit_status (FlickApplication *self,
                                   int               status)
{
  self->exit_status = status;
}

int
flick_application_get_exit_status (FlickApplication *self)
{
  return self->exit_status;
}

/* With "separate-processes" set, a window this instance is asked for (D-Bus
 * activation from the desktop, app.new-window) opens in a new process. */
static gboolean
spawn_new_process (void)
{
  /* TODO: the running program's path on Windows and macOS. */
  g_autofree char *self_exe = g_file_read_link ("/proc/self/exe", NULL);
  g_autofree char *program = self_exe != NULL ? g_steal_pointer (&self_exe)
                                              : g_find_program_in_path ("flickterm");
  g_autoptr (GError) error = NULL;
  g_autoptr (GSubprocessLauncher) launcher = NULL;
  g_autoptr (GSubprocess) process = NULL;

  if (program == NULL)
    return FALSE;
  launcher = g_subprocess_launcher_new (G_SUBPROCESS_FLAGS_NONE);
  g_subprocess_launcher_set_cwd (launcher, g_get_home_dir ());
  process = g_subprocess_launcher_spawn (launcher, &error, program, "--new-process", NULL);
  if (process == NULL)
    {
      g_warning ("cannot start %s: %s", program, error->message);
      return FALSE;
    }
  return TRUE;
}

/* D-Bus activation (the desktop file, the service file) and app.new-window. */
static void
flick_application_activate (GApplication *app)
{
  FlickApplication *self = FLICK_APPLICATION (app);

  if (self->settings == NULL)
    self->settings = load_settings ();
  if (!(g_application_get_flags (app) & G_APPLICATION_NON_UNIQUE) &&
      separate_processes (self) && spawn_new_process ())
    return;

  g_auto (GStrv) restore_env = g_get_environ ();
  if (session_restore (self, (const char * const *) restore_env))
    return;
  FlickWindow *window = take_spare (self);
  if (window == NULL)
    {
      g_auto (GStrv) env = g_get_environ ();   /* not "environ": a macro on Windows */
      window = flick_window_new (self, (const char * const *) env, g_get_home_dir ());
      flick_window_new_tab (window, NULL, NULL);
    }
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
  adw_about_dialog_set_application_name (ADW_ABOUT_DIALOG (dialog), "Flickterm");
  adw_about_dialog_set_application_icon (ADW_ABOUT_DIALOG (dialog), APP_ID);
  adw_about_dialog_set_version (ADW_ABOUT_DIALOG (dialog), PACKAGE_VERSION);
  adw_about_dialog_set_comments (ADW_ABOUT_DIALOG (dialog), _("Cross-platform terminal app powered by libghostty and GTK4."));
  adw_about_dialog_set_developer_name (ADW_ABOUT_DIALOG (dialog), "mFat");
  adw_about_dialog_set_license_type (ADW_ABOUT_DIALOG (dialog), GTK_LICENSE_GPL_3_0);
  adw_about_dialog_add_legal_section (ADW_ABOUT_DIALOG (dialog), "gtkghostty", NULL,
                                      GTK_LICENSE_LGPL_2_1, NULL);
  adw_about_dialog_add_legal_section (ADW_ABOUT_DIALOG (dialog), "libghostty-vt", NULL,
                                      GTK_LICENSE_MIT_X11, NULL);
  adw_about_dialog_add_legal_section (ADW_ABOUT_DIALOG (dialog), "JetBrains Mono",
                                      "© 2020 The JetBrains Mono Project Authors",
                                      GTK_LICENSE_CUSTOM,
                                      "SIL Open Font License, Version 1.1");
  adw_about_dialog_add_legal_section (ADW_ABOUT_DIALOG (dialog), _("Themes"),
                                      "iTerm2-Color-Schemes, © 2011 to present Mark Badolato",
                                      GTK_LICENSE_MIT_X11, NULL);
  adw_dialog_present (dialog, GTK_WIDGET (gtk_application_get_active_window (app)));
}

static void
diagnostics_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  flick_diagnostics_present (GTK_APPLICATION (app));
}

static void
check_updates_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  flick_update_check_now (action);
}

/* From plugin-api/python: the files of the code an error was in. */
static void
plugin_failed_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  g_autofree const char **files = g_variant_get_strv (parameter, NULL);

  flick_plugins_failed (FLICK_APPLICATION (app), files);
}

/* Close every window, as if one by one, rather than stopping the main loop
 * under them: each program is hung up on and each waiting launch gets its
 * status. The application ends with its last window. */
/* Session restore (the restore-session setting): the windows, tabs,
 * splits and directories, saved on Quit and when the last window closes,
 * restored on the first launch. A readable GVariant text file in the
 * user's state directory. */

static char *
session_path (void)
{
  return g_build_filename (g_get_user_state_dir (), "flickterm", "session.gvariant", NULL);
}

static gboolean
restore_enabled (FlickApplication *self)
{
  GSettings *settings = flick_application_get_settings (self);
  return settings != NULL && g_settings_get_boolean (settings, "restore-session");
}

static void
session_save (FlickApplication *self, GList *windows)
{
  g_autofree char *path = session_path ();
  g_autofree char *dir = g_path_get_dirname (path);
  GVariantBuilder builder;

  g_variant_builder_init (&builder, G_VARIANT_TYPE ("av"));
  for (GList *l = windows; l != NULL; l = l->next)
    if (FLICK_IS_WINDOW (l->data) && l->data != self->spare && l->data != flick_dropdown_get_window ())
      g_variant_builder_add (&builder, "v", flick_window_save (l->data));
  g_autofree char *text = g_variant_print (g_variant_builder_end (&builder), TRUE);
  if (g_mkdir_with_parents (dir, 0700) != 0 || !g_file_set_contents (path, text, -1, NULL))
    g_warning ("cannot save the session to %s", path);
  else
    g_debug ("session saved: %s", path);
}

void
flick_application_window_closing (FlickApplication *self,
                                  FlickWindow      *window)
{
  if (!restore_enabled (self) || self->quitting || window == flick_dropdown_get_window ())
    return;
  for (GList *l = gtk_application_get_windows (GTK_APPLICATION (self)); l != NULL; l = l->next)
    if (l->data != window && l->data != self->spare && l->data != flick_dropdown_get_window ()
        && FLICK_IS_WINDOW (l->data))
      return;   /* not the last: the others stay open */
  GList one = { .data = window };
  session_save (self, &one);
}

/* The saved windows, shown; FALSE if there was nothing to restore. */
static gboolean
session_restore (FlickApplication *self, const char * const *envp)
{
  g_autofree char *path = session_path ();
  g_autofree char *text = NULL;
  g_autoptr (GVariant) windows = NULL;
  gboolean restored = FALSE;

  if (self->restore_tried)
    return FALSE;
  self->restore_tried = TRUE;
  if (!restore_enabled (self) || !g_file_get_contents (path, &text, NULL, NULL))
    return FALSE;
  windows = g_variant_parse (G_VARIANT_TYPE ("av"), text, NULL, NULL, NULL);
  for (gsize i = 0; windows != NULL && i < g_variant_n_children (windows); i++)
    {
      g_autoptr (GVariant) boxed = g_variant_get_child_value (windows, i);
      g_autoptr (GVariant) saved = g_variant_get_variant (boxed);
      if (!g_variant_is_of_type (saved, G_VARIANT_TYPE_VARDICT))
        continue;
      gtk_window_present (GTK_WINDOW (flick_window_new_from_saved (self, saved, envp)));
      restored = TRUE;
    }
  g_debug ("session %s", restored ? "restored" : "empty");
  return restored;
}

/* Notifications name their terminal by an id, not a pointer: clicking one
 * comes back through D-Bus (app.show-terminal), where only ids we handed
 * out are accepted. */
typedef struct
{
  FlickApplication *app;
  char *id;
  GWeakRef pane;
  gint64 since;           /* when the second began in which @sent were */
  guint sent;
  guint timer;            /* for the latest of those that were too many: */
  char *title, *body;
} Notified;

static void
notified_free (gpointer data)
{
  Notified *notified = data;

  g_weak_ref_clear (&notified->pane);
  g_clear_handle_id (&notified->timer, g_source_remove);
  g_free (notified->id);
  g_free (notified->title);
  g_free (notified->body);
  g_free (notified);
}

gboolean
flick_application_is_spare (FlickApplication *self,
                            FlickWindow      *window)
{
  return self->spare == window;
}

static void
send_notification (FlickApplication *self, const char *id, const char *title, const char *body)
{
  g_autoptr (GNotification) notification = NULL;

  /* Tests: log instead of showing (the session's notifications are the
   * user's). */
  if (g_getenv ("FLICKTERM_NOTIFY_LOG") != NULL)
    {
      g_debug ("notification: %s | %s", title, body);
      return;
    }
  notification = g_notification_new (title);
  g_notification_set_body (notification, body);
  g_notification_set_default_action_and_target (notification, "app.show-terminal", "s", id);
  g_application_send_notification (G_APPLICATION (self), id, notification);
}

static gboolean
send_latest (gpointer data)
{
  Notified *notified = data;
  g_autoptr (FlickPane) pane = g_weak_ref_get (&notified->pane);

  notified->timer = 0;
  notified->since = g_get_monotonic_time ();
  notified->sent = 1;
  if (pane != NULL)
    send_notification (notified->app, notified->id, notified->title, notified->body);
  return G_SOURCE_REMOVE;
}

void
flick_application_notify (FlickApplication *self,
                          FlickPane        *pane,
                          const char       *title,
                          const char       *body)
{
  enum { AT_ONCE = 3 };
  g_autofree char *id = g_strdup_printf ("terminal-%p", (void *) pane);
  g_autofree char *shown_title = flick_text_shown (title, 200);
  g_autofree char *shown_body = NULL;
  g_autoptr (GString) plain = g_string_new (NULL);
  Notified *notified;
  gint64 now = g_get_monotonic_time ();

  /* Some desktops read markup in it (links, pictures), others show what we
   * would escape: so what looks like a tag starts with another character. */
  for (const char *p = body; *p != '\0'; p++)
    if (*p == '<' && (g_ascii_isalpha (p[1]) || p[1] == '/' || p[1] == '!'))
      g_string_append (plain, "‹");
    else
      g_string_append_c (plain, *p);
  shown_body = flick_text_shown (plain->str, 1000);

  if (self->notified == NULL)
    self->notified = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, notified_free);
  notified = g_hash_table_lookup (self->notified, id);
  if (notified == NULL)
    {
      notified = g_new0 (Notified, 1);
      notified->app = self;
      notified->id = g_strdup (id);
      g_weak_ref_init (&notified->pane, pane);
      g_hash_table_insert (self->notified, g_strdup (id), notified);
    }
  /* A terminal has one notification, which a new one replaces. From a
   * program that sends them without end only a few and then the latest of
   * each second are shown. */
  if (now - notified->since > G_USEC_PER_SEC && notified->timer == 0)
    {
      notified->since = now;
      notified->sent = 0;
    }
  if (notified->sent < AT_ONCE && notified->timer == 0)
    {
      notified->sent++;
      send_notification (self, id, shown_title, shown_body);
      return;
    }
  g_free (notified->title);
  g_free (notified->body);
  notified->title = g_steal_pointer (&shown_title);
  notified->body = g_steal_pointer (&shown_body);
  if (notified->timer == 0)
    notified->timer = g_timeout_add_seconds (1, send_latest, notified);
}

static void
show_terminal_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  FlickApplication *self = FLICK_APPLICATION (app);
  Notified *notified = self->notified != NULL
                       ? g_hash_table_lookup (self->notified, g_variant_get_string (parameter, NULL)) : NULL;
  g_autoptr (FlickPane) pane = notified != NULL ? g_weak_ref_get (&notified->pane) : NULL;
  GtkRoot *root = pane != NULL ? gtk_widget_get_root (GTK_WIDGET (pane)) : NULL;

  if (FLICK_IS_WINDOW (root))
    flick_window_show_pane (FLICK_WINDOW (root), pane);
}

static void
update_hotkey (FlickApplication *self)
{
  GSettings *settings = flick_application_get_settings (self);
  g_autofree char *keys = NULL;

  /* The instance that owns windows only: a launch handed on has none. */
  if (settings == NULL || !g_settings_get_boolean (settings, "dropdown-hotkey"))
    {
      flick_hotkey_stop ();
      return;
    }
  keys = g_settings_get_string (settings, "dropdown-shortcut");
  if (!flick_hotkey_start (self, keys))
    g_message ("the dropdown hotkey is not available here: bind “flickterm --dropdown” in the system's settings");
}

/* While Preferences records a new hotkey, the old one must not take the keys. */
void
flick_application_pause_hotkey (FlickApplication *self,
                                gboolean          paused)
{
  if (paused)
    flick_hotkey_stop ();
  else
    update_hotkey (self);
}

static void
dropdown_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  flick_dropdown_toggle (FLICK_APPLICATION (app));
}

static void
preferences_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  GSettings *settings = flick_application_get_settings (FLICK_APPLICATION (app));

  static GtkWindow *open;   /* weak: one Preferences at a time */

  if (settings == NULL)   /* without the schema there is nothing to set */
    return;
  /* A window of its own: beside the terminal's, the changes show as they are
   * made. Not the application's, which would keep it running. */
  if (open == NULL)
    {
      open = flick_preferences_new (settings);
      g_object_add_weak_pointer (G_OBJECT (open), (gpointer *) &open);
    }
  gtk_window_present (open);
}

static void
quit_activated (GSimpleAction *action, GVariant *parameter, gpointer app)
{
  /* Quit means quit, background mode or not: let go of the hold (and the
   * spare window, before the list of windows is taken), so the application
   * ends with its last window. */
  set_held (FLICK_APPLICATION (app), FALSE);

  GList *windows = g_list_copy (gtk_application_get_windows (app));
  if (restore_enabled (FLICK_APPLICATION (app)) && windows != NULL)
    session_save (FLICK_APPLICATION (app), windows);
  FLICK_APPLICATION (app)->quitting = TRUE;
  if (windows == NULL)
    g_application_quit (G_APPLICATION (app));

  for (GList *l = windows; l != NULL; l = l->next)
    gtk_window_close (l->data);
  g_list_free (windows);
}

static const GActionEntry app_actions[] = {
  { .name = "new-window", .activate = new_window_activated },
  { .name = "about", .activate = about_activated },
  { .name = "check-updates", .activate = check_updates_activated },
  { .name = "diagnostics", .activate = diagnostics_activated },
  { .name = "plugin-failed", .parameter_type = "as", .activate = plugin_failed_activated },
  { .name = "preferences", .activate = preferences_activated },
  { .name = "toggle-dropdown", .activate = dropdown_activated },
  { .name = "show-terminal", .activate = show_terminal_activated, .parameter_type = "s" },
  { .name = "quit", .activate = quit_activated },
};

/* Pane headers are compact; the dimming layer (inactive panes of a split)
 * darkens like Ghostty's unfocused-split-opacity 0.7. */
static const char css[] =
  ".pane-header { padding: 0 2px 0 8px; min-height: 24px; background-color: alpha(currentColor, 0.05); }"
  ".pane-header label { opacity: 0.7; }"
  ".pane-header.active label { opacity: 1; font-weight: bold; }"
  ".pane-header button, .pane-header splitbutton > button, .pane-header splitbutton > menubutton > button"
  "  { min-height: 20px; min-width: 20px; padding: 1px 3px; }"
  ".pane-dim { background-color: alpha(black, 0.3); }"
  ".pane-flash { background-color: alpha(currentColor, 0.15); }"
  /* What a program reports of its progress: a line along the top. */
  ".pane-progress, .pane-progress trough { min-height: 3px; margin: 0; padding: 0; border: none;"
  "  border-radius: 0; background: none; }"
  ".pane-progress progress { min-height: 3px; border-radius: 0; }"
  ".pane-progress.error progress { background-color: @error_color; }"
  ".pane-progress.paused progress { background-color: @warning_color; }"
  ".find-box { margin-top: 6px; padding: 4px; border-radius: 12px;"
  "  background-color: @popover_bg_color; box-shadow: 0 2px 8px alpha(black, 0.3); }"
  /* The style switcher in the window menu: three round buttons, as in
   * Ptyxis and Text Editor; the chosen one ringed and ticked. */
  ".style-switcher { margin: 6px 9px; }"
  ".style-switcher checkbutton { padding: 1px; min-width: 44px; min-height: 44px; border-radius: 9999px;"
  "  background-clip: content-box; box-shadow: inset 0 0 0 1px alpha(currentColor, 0.15); }"
  ".style-switcher checkbutton:checked { box-shadow: inset 0 0 0 2px var(--accent-bg-color); }"
  ".style-switcher checkbutton.follow { background-image: linear-gradient(to bottom right, #fff 49.99%, #202020 50.01%); }"
  ".style-switcher checkbutton.light { background-color: #fff; }"
  ".style-switcher checkbutton.dark { background-color: #202020; }"
  ".style-switcher checkbutton radio { -gtk-icon-source: none; border: none; background: none; box-shadow: none;"
  "  min-width: 12px; min-height: 12px; padding: 2px; transform: translate(27px, 14px); }"
  ".style-switcher checkbutton radio:checked { -gtk-icon-source: -gtk-icontheme('object-select-symbolic');"
  "  background-color: var(--accent-bg-color); color: var(--accent-fg-color); border-radius: 9999px; }"
  ".update-bar { padding: 4px 6px 4px 12px; background-color: alpha(var(--accent-bg-color), 0.2); }"
  ".palette-search { padding: 14px 16px; }"
  /* The setting a search in Preferences led to. */
  ".found-setting { background-color: alpha(var(--accent-bg-color), 0.25); transition: background-color 300ms; }"
  /* The dropdown's overlay (flick_window_set_overlay): see-through below the terminals. */
  "window.dropdown-overlay, window.dropdown-overlay.background { background: none; box-shadow: none; }"
  /* See-through while it slides (flick_window_set_slide), but for a tint
   * nobody can see: GTK draws no frame for a window with nothing in it, and
   * the old one would stay on screen. */
  "window.dropdown.sliding, window.dropdown.sliding.background { background: rgba(0,0,0,0.004); box-shadow: none; }"
  /* The dropdown placed by its X11 window (X11, XWayland): no shadow around
   * it, so the window is what shows and sits exactly at the top. */
  "window.dropdown.csd { box-shadow: none; margin: 0; border-radius: 0; }"
#ifdef __APPLE__
  /* GTK 4.22 on macOS can leave parts of a window unpainted when it has no
   * rounded clip at the top of its render tree, which libadwaita drops by
   * squaring maximized, full screen and tiled windows (GTK work item 8214,
   * gaphor#4330; sshPilot 44a2dd28). A 1px radius keeps the clip. */
  "window.maximized, window.fullscreen, window.tiled, window.tiled-top,"
  " window.tiled-bottom, window.tiled-left, window.tiled-right { border-radius: 1px; }"
#endif
  ;

static GtkCssProvider *app_css;

void
flick_application_style_display (GdkDisplay *display)
{
  if (app_css != NULL)
    gtk_style_context_add_provider_for_display (display, GTK_STYLE_PROVIDER (app_css),
                                                GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  flick_resources_add_icons (display);
  flick_appearance_add_display (flick_appearance_get_default (), display);
}

/* For the tests, which change settings from outside. */
static void
on_setting_changed (GSettings *settings, const char *key, gpointer data)
{
  g_debug ("setting changed: %s", key);
}

static void
on_windows_changed (GtkApplication *app, GtkWindow *window, gpointer data)
{
  flick_diagnostics_watch (gtk_application_get_windows (app) != NULL);
}

static void
flick_application_startup (GApplication *app)
{
  flick_startup_step ("startup: GTK and libadwaita init begin");
  flick_diagnostics_start (PACKAGE_VERSION);   /* before GTK: its warnings, and a crash there */
  G_APPLICATION_CLASS (flick_application_parent_class)->startup (app);
  flick_startup_step ("startup: GTK and libadwaita ready");
#ifdef __APPLE__
  flick_fonts_ensure ();   /* whatever font is chosen: not once there are widgets */
#endif

  /* A build tree run may have left an entry that hides the installed app
   * from the desktop's app search. One stat when there is none. */
  flick_hotkey_tidy_desktop_file ();

  app_css = gtk_css_provider_new ();
  gtk_css_provider_load_from_string (app_css, css);
  gtk_style_context_add_provider_for_display (gdk_display_get_default (), GTK_STYLE_PROVIDER (app_css),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
  flick_resources_add_icons (gdk_display_get_default ());

  /* Only the instance that opens windows starts up: a launch handed to a
   * running instance never gets here. The smoke test counts these lines. */
  if (g_getenv ("FLICKTERM_STARTUP_TIME") != NULL)
    g_printerr ("flickterm: instance started (%s)\n",
                FLICK_APPLICATION (app)->instance != NULL ? "single instance, socket"
                : (g_application_get_flags (app) & G_APPLICATION_NON_UNIQUE) ? "separate process"
                : "single instance");
  g_signal_connect_after (app, "window-added", G_CALLBACK (on_windows_changed), NULL);
  g_signal_connect_after (app, "window-removed", G_CALLBACK (on_windows_changed), NULL);
  g_action_map_add_action_entries (G_ACTION_MAP (app), app_actions, G_N_ELEMENTS (app_actions), app);
  /* The style switcher at the top of the window menu (follow, light, dark). */
  if (flick_application_get_settings (FLICK_APPLICATION (app)) != NULL)
    {
      g_autoptr (GAction) scheme = g_settings_create_action (flick_application_get_settings (FLICK_APPLICATION (app)),
                                                             "color-scheme");
      g_autoptr (GAction) controls = g_settings_create_action (flick_application_get_settings (FLICK_APPLICATION (app)),
                                                               "program-controls");
      g_action_map_add_action (G_ACTION_MAP (app), controls);
      g_action_map_add_action (G_ACTION_MAP (app), scheme);
    }
  flick_plugin_host_install ();
  flick_plugins_start (FLICK_APPLICATION (app), FALSE);   /* only if one is enabled */

  /* Background mode, from the setting. The login item is written when the
   * setting changes (on_background_changed), so a normal start touches no
   * files. */
  FlickApplication *self = FLICK_APPLICATION (app);
  GSettings *settings = flick_application_get_settings (self);
  if (settings != NULL)
    {
      g_signal_connect (settings, "changed", G_CALLBACK (on_setting_changed), NULL);
      /* The dropdown terminal's hotkey, when turned on (and as it changes). */
      g_signal_connect_swapped (settings, "changed::dropdown-hotkey", G_CALLBACK (update_hotkey), self);
      g_signal_connect_swapped (settings, "changed::dropdown-shortcut", G_CALLBACK (update_hotkey), self);
      update_hotkey (self);
      g_signal_connect (settings, "changed::run-in-background", G_CALLBACK (on_background_changed), self);
      if (run_in_background (self))
        set_held (self, TRUE);
    }
  flick_update_start (self);
}

static void
flick_application_shutdown (GApplication *app)
{
  FlickApplication *self = FLICK_APPLICATION (app);

  if (self->instance != NULL)
    {
      flick_instance_unlisten (self->instance, g_application_get_application_id (app));
      g_clear_object (&self->instance);
    }
  flick_update_stop ();
  G_APPLICATION_CLASS (flick_application_parent_class)->shutdown (app);
  flick_diagnostics_stop ();
}

static void
flick_application_dispose (GObject *object)
{
  g_clear_pointer (&FLICK_APPLICATION (object)->arguments, g_strfreev);
  g_clear_pointer (&FLICK_APPLICATION (object)->notified, g_hash_table_unref);
  g_clear_object (&FLICK_APPLICATION (object)->settings);
  G_OBJECT_CLASS (flick_application_parent_class)->dispose (object);
}

static void
flick_application_class_init (FlickApplicationClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GApplicationClass *app_class = G_APPLICATION_CLASS (klass);

  object_class->dispose = flick_application_dispose;
  app_class->local_command_line = flick_application_local_command_line;
  app_class->shutdown = flick_application_shutdown;
  app_class->handle_local_options = flick_application_handle_local_options;
  app_class->startup = flick_application_startup;
  app_class->activate = flick_application_activate;
  app_class->command_line = flick_application_command_line;
}

static const GOptionEntry options[] = {
  { "new-process", 0, 0, G_OPTION_ARG_NONE, NULL,
    N_("Run in a new process instead of the running instance"), NULL },
  { "profile", 'p', 0, G_OPTION_ARG_STRING, NULL,
    N_("Open the terminal with the profile NAME"), N_("NAME") },
  { "dropdown", 0, 0, G_OPTION_ARG_NONE, NULL,
    N_("Show or hide the dropdown terminal"), NULL },
  { "background", 0, 0, G_OPTION_ARG_NONE, NULL,
    N_("Start without a window and keep running, so windows open at once"), NULL },
  { "working-directory", 'w', 0, G_OPTION_ARG_FILENAME, NULL,
    N_("Start the shell in DIR"), N_("DIR") },
  { G_OPTION_REMAINING, 0, 0, G_OPTION_ARG_FILENAME_ARRAY, NULL,
    NULL, NULL },
  { NULL }
};

static void
flick_application_init (FlickApplication *self)
{
  g_application_add_main_option_entries (G_APPLICATION (self), options);
  g_application_set_option_context_parameter_string (G_APPLICATION (self), N_("[-e COMMAND [ARGS...]]"));
  g_application_set_option_context_summary (G_APPLICATION (self), N_("Cross-platform terminal app powered by libghostty and GTK4."));
}

FlickApplication *
flick_application_new (void)
{
  return g_object_new (FLICK_TYPE_APPLICATION,
                       "application-id", APP_ID,
                       /* CAN_OVERRIDE_APP_ID: --gapplication-app-id, so tests
                        * (and side-by-side builds) never reach a running flickterm. */
                       "flags", G_APPLICATION_HANDLES_COMMAND_LINE | G_APPLICATION_CAN_OVERRIDE_APP_ID,
                       NULL);
}
