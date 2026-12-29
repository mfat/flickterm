/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What the user is shown, and may share, about this flickterm and the
 * computer it runs on. Nothing is sent from here. */
#include "config.h"

#include <adwaita.h>
#include <glib/gi18n.h>
#include <gtkghostty.h>
#include <string.h>

#ifndef G_OS_WIN32
# include <sys/resource.h>
# include <sys/utsname.h>
#endif
#ifdef __APPLE__
# include <sys/sysctl.h>
#endif

#include "flick-application.h"
#include "flick-diagnostics.h"
#include "flick-host.h"
#include "flick-window.h"

#define ISSUES "https://github.com/mfat/flickterm/issues/new"
/* All of it has to fit in one GitHub issue: 65536 characters. */
#define EVENTS_MAX (24 * 1024)
#define CRASH_MAX (24 * 1024)
#define SETTING_MAX 300

static void
section (GString *text, const char *title)
{
  g_string_append_printf (text, "%s## %s\n\n", text->len > 0 ? "\n" : "", title);
}

/* Empty values are left out. */
static void
fact (GString *text, const char *name, const char *value)
{
  if (value != NULL && *value != '\0')
    g_string_append_printf (text, "%s: %s\n", name, value);
}

/* ---------------------------------------------- the computer */

#ifdef __APPLE__
static char *
system_value (const char *name)
{
  char value[256] = "";
  size_t size = sizeof value - 1;
  return sysctlbyname (name, value, &size, NULL, 0) == 0 ? g_strdup (value) : NULL;
}
#endif

static char *
system_name (void)
{
#ifdef __APPLE__
  g_autofree char *version = system_value ("kern.osproductversion");
  return g_strdup_printf ("macOS %s", version != NULL ? version : "?");
#else
  /* The sandbox has its own: the computer's is beside it. */
  g_autofree char *host = NULL;
  if (flick_host_is_sandboxed () && g_file_get_contents ("/run/host/os-release", &host, NULL, NULL))
    {
      g_auto (GStrv) lines = g_strsplit (host, "\n", -1);
      for (char **line = lines; *line != NULL; line++)
        if (g_str_has_prefix (*line, "PRETTY_NAME="))
          return g_shell_unquote (*line + strlen ("PRETTY_NAME="), NULL);
    }
  return g_get_os_info (G_OS_INFO_KEY_PRETTY_NAME);
#endif
}

static const char *
package_kind (void)
{
  if (flick_host_is_sandboxed ())
    return "Flatpak";
#if defined(G_OS_WIN32)
  /* The portable .zip has all the installer brings but the uninstaller. */
  g_autofree char *prefix = g_win32_get_package_installation_directory_of_module (NULL);
  g_autofree char *packaged = g_build_filename (prefix, "lib", "flickterm", "python-bundled", NULL);
  g_autofree char *uninstaller = g_build_filename (prefix, "uninstall.exe", NULL);
  return g_file_test (packaged, G_FILE_TEST_EXISTS) && !g_file_test (uninstaller, G_FILE_TEST_EXISTS)
         ? "Windows, portable" : "Windows";
#elif defined(__APPLE__)
  return "macOS";
#else
  if (g_getenv ("APPIMAGE") != NULL)
    return "AppImage";
  g_autofree char *exe = g_file_read_link ("/proc/self/exe", NULL);
  return g_strcmp0 (exe, BINDIR "/flickterm") != 0 ? "not installed"
         : g_str_equal (PREFIX, "/usr") ? "system package" : "installed from source";
#endif
}

static void
add_system (GString *text)
{
  g_autofree char *name = system_name ();
  g_autofree char *processors = g_strdup_printf ("%u", g_get_num_processors ());

  section (text, "System");
  fact (text, "System", name);
#ifndef G_OS_WIN32
  struct utsname kernel;
  if (uname (&kernel) == 0)
    {
      fact (text, "Kernel", kernel.release);
      fact (text, "Machine", kernel.machine);
    }
#endif
#ifdef __APPLE__
  g_autofree char *model = system_value ("hw.model");
  g_autofree char *chip = system_value ("machdep.cpu.brand_string");
  fact (text, "Model", model);
  fact (text, "Processor", chip);
#endif
  fact (text, "Processors", processors);
  fact (text, "Languages", g_get_language_names ()[0]);

  static const char * const names[] = {
    "XDG_CURRENT_DESKTOP", "XDG_SESSION_TYPE", "LANG", "LC_ALL", "LC_CTYPE", "GTK_THEME", "GTK_IM_MODULE", "GDK_BACKEND",
    "GDK_DEBUG", "GDK_DISABLE", "GDK_SCALE", "GSK_RENDERER", "GTK_DEBUG", "G_DEBUG", "LIBGL_ALWAYS_SOFTWARE", NULL
  };
  for (gsize i = 0; names[i] != NULL; i++)
    fact (text, names[i], g_getenv (names[i]));
}

static void
add_display (GString *text, GtkWindow *window)
{
  GdkDisplay *display = gdk_display_get_default ();
  GskRenderer *renderer = window != NULL ? gtk_native_get_renderer (GTK_NATIVE (window)) : NULL;
  GListModel *monitors = gdk_display_get_monitors (display);

  section (text, "Display");
  fact (text, "Display", G_OBJECT_TYPE_NAME (display));
  fact (text, "Drawn with", renderer != NULL ? G_OBJECT_TYPE_NAME (renderer) : NULL);
  for (guint i = 0; i < g_list_model_get_n_items (monitors); i++)
    {
      g_autoptr (GdkMonitor) monitor = g_list_model_get_item (monitors, i);
      GdkRectangle area;
      gdk_monitor_get_geometry (monitor, &area);
      g_string_append_printf (text, "Monitor: %dx%d, scale %g, %.0f Hz\n", area.width, area.height,
                              gdk_monitor_get_scale (monitor), gdk_monitor_get_refresh_rate (monitor) / 1000.0);
    }
}

/* ---------------------------------------------- flickterm */

static void
add_versions (GString *text)
{
  section (text, "Flickterm");
  fact (text, "Version", PACKAGE_VERSION);
  fact (text, "Package", package_kind ());
  g_string_append_printf (text, "GTK: %u.%u.%u\n", gtk_get_major_version (), gtk_get_minor_version (),
                          gtk_get_micro_version ());
  g_string_append_printf (text, "libadwaita: %u.%u.%u\n", adw_get_major_version (), adw_get_minor_version (),
                          adw_get_micro_version ());
  g_string_append_printf (text, "GLib: %u.%u.%u\n", glib_major_version, glib_minor_version, glib_micro_version);
  g_string_append_printf (text, "gtkghostty: %d.%d.%d\n", GTK_GHOSTTY_MAJOR_VERSION, GTK_GHOSTTY_MINOR_VERSION,
                          GTK_GHOSTTY_MICRO_VERSION);
  g_string_append_printf (text, "Running for: %d min\n",
                          (int) (flick_startup_elapsed () / G_USEC_PER_SEC / 60));
#ifndef G_OS_WIN32
  struct rusage used;
  if (getrusage (RUSAGE_SELF, &used) == 0)
    {
# ifdef __APPLE__
      long megabytes = used.ru_maxrss / 1024 / 1024;
# else
      long megabytes = used.ru_maxrss / 1024;
# endif
      g_string_append_printf (text, "Processor time: %ld s\nMost memory: %ld MB\n",
                              (long) (used.ru_utime.tv_sec + used.ru_stime.tv_sec), megabytes);
    }
#endif
}

/* How many and how large. Not what they show, run or are called. */
static void
add_terminals (GString *text, GtkApplication *app)
{
  section (text, "Terminals");
  for (GList *w = gtk_application_get_windows (app); w != NULL; w = w->next)
    {
      if (!FLICK_IS_WINDOW (w->data))
        continue;
      g_autoptr (GList) panes = flick_window_get_panes (w->data);
      g_string_append_printf (text, "Window, %dx%d, scale %d:\n", gtk_widget_get_width (w->data),
                              gtk_widget_get_height (w->data), gtk_widget_get_scale_factor (w->data));
      for (GList *p = panes; p != NULL; p = p->next)
        {
          GtkGhosttyTerminal *terminal = flick_pane_get_terminal (p->data);
          guint width = 0, height = 0;
          gtk_ghostty_terminal_get_cell_size (terminal, &width, &height);
          g_string_append_printf (text, "- %ux%u, cell %ux%u%s\n", gtk_ghostty_terminal_get_columns (terminal),
                                  gtk_ghostty_terminal_get_rows (terminal), width, height,
                                  gtk_widget_get_mapped (GTK_WIDGET (terminal)) ? ", shown" : "");
        }
    }
}

/* The shell, and what is known to change its prompt: by the files' names,
 * which are not read. */
static void
add_shell (GString *text)
{
  static const struct { const char *path, *name; } setups[] = {
    { ".oh-my-zsh", "Oh My Zsh" }, { ".p10k.zsh", "Powerlevel10k" }, { ".zprezto", "Prezto" }, { ".zinit", "Zinit" },
    { ".local/share/zinit", "Zinit" }, { ".antigenrc", "Antigen" }, { ".config/starship.toml", "Starship" },
    { ".oh-my-bash", "Oh My Bash" }, { ".bash_it", "Bash-it" }, { ".config/fish/conf.d/omf.fish", "Oh My Fish" },
    { ".local/share/atuin", "Atuin" }, { ".config/iterm2", "iTerm2" },
  };
#ifdef G_OS_WIN32
  const char *shell = g_getenv ("ComSpec");
#else
  const char *shell = g_getenv ("SHELL");
#endif
  g_autofree char *name = shell != NULL ? g_path_get_basename (shell) : NULL;
  g_autoptr (GString) found = g_string_new (NULL);

  section (text, "Shell");
  fact (text, "Shell", name);
  for (gsize i = 0; i < G_N_ELEMENTS (setups); i++)
    {
      g_autofree char *path = g_build_filename (g_get_home_dir (), setups[i].path, NULL);
      if (g_file_test (path, G_FILE_TEST_EXISTS))
        g_string_append_printf (found, "%s%s", found->len > 0 ? ", " : "", setups[i].name);
    }
  fact (text, "With", found->str);
}

/* Those the user changed. Profiles only counted: they have commands and
 * folders in them. */
static void
add_settings (GString *text, GSettings *settings)
{
  g_autoptr (GSettingsSchema) schema = NULL;
  g_auto (GStrv) keys = NULL;

  section (text, "Changed settings");
  if (settings == NULL)
    {
      g_string_append (text, "(no settings installed)\n");
      return;
    }
  g_object_get (settings, "settings-schema", &schema, NULL);
  keys = g_settings_schema_list_keys (schema);
  for (char **key = keys; *key != NULL; key++)
    {
      g_autoptr (GVariant) value = g_settings_get_user_value (settings, *key);
      if (value == NULL)
        continue;
      if (g_str_equal (*key, "profiles"))
        g_string_append_printf (text, "profiles: %" G_GSIZE_FORMAT "\n", g_variant_n_children (value));
      else if (g_str_equal (*key, "default-profile"))
        g_string_append (text, "default-profile: (set)\n");
      else
        {
          g_autofree char *shown = g_variant_print (value, FALSE);
          if (strlen (shown) > SETTING_MAX)
            {
              g_autofree char *valid = NULL;
              shown[SETTING_MAX] = '\0';
              valid = g_utf8_make_valid (shown, -1);
              g_string_append_printf (text, "%s: %s…\n", *key, valid);
            }
          else
            g_string_append_printf (text, "%s: %s\n", *key, shown);
        }
    }
}

/* ---------------------------------------------- what went wrong */

static char *
redact (const char *text)
{
  return flick_diagnostics_redact (text, g_get_home_dir (), g_get_user_name (), g_get_host_name ());
}

/* macOS keeps a report of each crash: the start of the newest one. */
static void
add_mac_crash (GString *text)
{
#ifdef __APPLE__
  g_autofree char *folder = g_build_filename (g_get_home_dir (), "Library", "Logs", "DiagnosticReports", NULL);
  g_autoptr (GDir) dir = g_dir_open (folder, 0, NULL);
  g_autofree char *newest = NULL, *contents = NULL;
  gint64 newest_time = 0;
  const char *name;

  while (dir != NULL && (name = g_dir_read_name (dir)) != NULL)
    {
      if (g_ascii_strncasecmp (name, "flickterm", 9) != 0)
        continue;
      g_autofree char *path = g_build_filename (folder, name, NULL);
      g_autoptr (GFile) file = g_file_new_for_path (path);
      g_autoptr (GFileInfo) info = g_file_query_info (file, G_FILE_ATTRIBUTE_TIME_MODIFIED, G_FILE_QUERY_INFO_NONE, NULL, NULL);
      gint64 when = info != NULL ? (gint64) g_file_info_get_attribute_uint64 (info, G_FILE_ATTRIBUTE_TIME_MODIFIED) : 0;
      if (when > newest_time)
        {
          newest_time = when;
          g_set_str (&newest, path);
        }
    }
  gsize length = 0;
  if (newest == NULL || !g_file_get_contents (newest, &contents, &length, NULL))
    return;
  if (length > CRASH_MAX)
    contents[CRASH_MAX] = '\0';
  g_autofree char *valid = g_utf8_make_valid (contents, -1);
  g_autofree char *shown = redact (valid);
  section (text, "Last crash report of macOS");
  g_string_append_printf (text, "%s%s\n", shown, length > CRASH_MAX ? "\n(the rest is left out)" : "");
#endif
}

char *
flick_diagnostics_report (GtkApplication *app)
{
  GString *text = g_string_new (NULL);
  g_autofree char *events = flick_diagnostics_events (EVENTS_MAX);
  g_autofree char *shown = redact (events);

  add_versions (text);
  add_system (text);
  add_display (text, gtk_application_get_active_window (app));
  add_terminals (text, app);
  add_shell (text);
  add_settings (text, flick_application_get_settings (FLICK_APPLICATION (app)));
  section (text, "Events");
  g_string_append (text, *shown != '\0' ? shown : "(none)\n");
  add_mac_crash (text);
  /* The rest by the folder alone: a computer called "ubuntu" is common. */
  g_autofree char *all = g_string_free (text, FALSE);
  return flick_diagnostics_redact (all, g_get_home_dir (), NULL, NULL);
}

/* ---------------------------------------------- the dialog */

typedef struct {
  char *text;
  AdwToastOverlay *toasts;
} Shown;

static void
shown_free (gpointer data)
{
  Shown *shown = data;
  g_free (shown->text);
  g_free (shown);
}

static void
say (Shown *shown, const char *text)
{
  adw_toast_overlay_add_toast (shown->toasts, adw_toast_new (text));
}

static void
copy (GtkWidget *button, Shown *shown)
{
  gdk_clipboard_set_text (gtk_widget_get_clipboard (button), shown->text);
}

static void
on_copy (GtkButton *button, Shown *shown)
{
  copy (GTK_WIDGET (button), shown);
  say (shown, _("Copied"));
}

static void
on_report (GtkButton *button, Shown *shown)
{
  g_autofree char *body = g_uri_escape_string (_("What happened?\n\n\n"
                                                 "What did you do just before?\n\n\n"
                                                 "Diagnostic info (it has been copied: paste it here)\n\n"), NULL, FALSE);
  g_autofree char *uri = g_strconcat (ISSUES "?body=", body, NULL);
  g_autoptr (GtkUriLauncher) launcher = gtk_uri_launcher_new (uri);
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (button));

  copy (GTK_WIDGET (button), shown);
  say (shown, _("Copied. Paste it into the report."));
  g_debug ("diagnostics: report at %s", uri);
  gtk_uri_launcher_launch (launcher, GTK_IS_WINDOW (root) ? GTK_WINDOW (root) : NULL, NULL, NULL, NULL);
}

typedef struct {
  AdwToastOverlay *toasts;   /* held */
  GBytes *text;
} Saving;

static void
on_written (GObject *source, GAsyncResult *result, gpointer data)
{
  Saving *saving = data;
  g_autoptr (GError) error = NULL;
  gboolean done = g_file_replace_contents_finish (G_FILE (source), result, NULL, &error);

  if (!done)
    g_warning ("diagnostics: not saved: %s", error->message);
  adw_toast_overlay_add_toast (saving->toasts, adw_toast_new (done ? _("Saved") : _("The file could not be saved")));
  g_object_unref (saving->toasts);
  g_bytes_unref (saving->text);
  g_free (saving);
}

static void
on_chosen (GObject *source, GAsyncResult *result, gpointer data)
{
  Saving *saving = data;
  g_autoptr (GFile) file = gtk_file_dialog_save_finish (GTK_FILE_DIALOG (source), result, NULL);

  if (file != NULL)
    {
      g_file_replace_contents_bytes_async (file, saving->text, NULL, FALSE, G_FILE_CREATE_PRIVATE, NULL,
                                           on_written, saving);
      return;
    }
  g_object_unref (saving->toasts);
  g_bytes_unref (saving->text);
  g_free (saving);
}

static void
on_save (GtkButton *button, Shown *shown)
{
  g_autoptr (GtkFileDialog) dialog = gtk_file_dialog_new ();
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (button));
  Saving *saving = g_new0 (Saving, 1);

  saving->toasts = g_object_ref (shown->toasts);
  saving->text = g_bytes_new (shown->text, strlen (shown->text));
  gtk_file_dialog_set_initial_name (dialog, "flickterm-diagnostics.txt");
  gtk_file_dialog_save (dialog, GTK_IS_WINDOW (root) ? GTK_WINDOW (root) : NULL, NULL, on_chosen, saving);
}

static GtkWidget *
dialog_button (const char *label, GCallback callback, Shown *shown)
{
  GtkWidget *button = gtk_button_new_with_mnemonic (label);
  g_signal_connect (button, "clicked", callback, shown);
  return button;
}

/* For the tests. */
static void
on_ready (GtkEventControllerFocus *controller, gpointer data)
{
  g_debug ("diagnostics ready");
}

static void
on_closed (AdwDialog *dialog, gpointer data)
{
  g_debug ("diagnostics gone");
}

void
flick_diagnostics_present (GtkApplication *app)
{
  Shown *shown = g_new0 (Shown, 1);
  AdwDialog *dialog = adw_dialog_new ();
  GtkWidget *view = adw_toolbar_view_new ();
  GtkWidget *box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 12);
  GtkWidget *note = gtk_label_new (_("Nothing is sent until you share it. Reports online are public, so check it for anything private first."));
  GtkWidget *scrolled = gtk_scrolled_window_new ();
  GtkWidget *info = gtk_text_view_new ();
  GtkWidget *buttons = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6);
  GtkWidget *save, *copy_button, *report;

  shown->text = flick_diagnostics_report (app);
  shown->toasts = ADW_TOAST_OVERLAY (adw_toast_overlay_new ());

  gtk_label_set_wrap (GTK_LABEL (note), TRUE);
  gtk_label_set_xalign (GTK_LABEL (note), 0);

  gtk_text_buffer_set_text (gtk_text_view_get_buffer (GTK_TEXT_VIEW (info)), shown->text, -1);
  gtk_text_view_set_editable (GTK_TEXT_VIEW (info), FALSE);
  gtk_text_view_set_cursor_visible (GTK_TEXT_VIEW (info), FALSE);
  gtk_text_view_set_monospace (GTK_TEXT_VIEW (info), TRUE);
  gtk_text_view_set_wrap_mode (GTK_TEXT_VIEW (info), GTK_WRAP_WORD_CHAR);
  gtk_text_view_set_accepts_tab (GTK_TEXT_VIEW (info), FALSE);
  gtk_text_view_set_left_margin (GTK_TEXT_VIEW (info), 12);
  gtk_text_view_set_right_margin (GTK_TEXT_VIEW (info), 12);
  gtk_text_view_set_top_margin (GTK_TEXT_VIEW (info), 12);
  gtk_text_view_set_bottom_margin (GTK_TEXT_VIEW (info), 12);
  gtk_accessible_update_property (GTK_ACCESSIBLE (info), GTK_ACCESSIBLE_PROPERTY_LABEL, _("Diagnostic Info"), -1);
  gtk_scrolled_window_set_child (GTK_SCROLLED_WINDOW (scrolled), info);
  gtk_widget_add_css_class (scrolled, "card");
  gtk_widget_set_overflow (scrolled, GTK_OVERFLOW_HIDDEN);
  gtk_widget_set_vexpand (scrolled, TRUE);

  save = dialog_button (_("_Save…"), G_CALLBACK (on_save), shown);
  copy_button = dialog_button (_("_Copy"), G_CALLBACK (on_copy), shown);
  report = dialog_button (_("_Report a Problem"), G_CALLBACK (on_report), shown);
  gtk_widget_add_css_class (report, "suggested-action");
  gtk_widget_set_halign (buttons, GTK_ALIGN_END);
  gtk_box_append (GTK_BOX (buttons), save);
  gtk_box_append (GTK_BOX (buttons), copy_button);
  gtk_box_append (GTK_BOX (buttons), report);

  gtk_box_append (GTK_BOX (box), note);
  gtk_box_append (GTK_BOX (box), scrolled);
  gtk_box_append (GTK_BOX (box), buttons);
  gtk_widget_set_margin_top (box, 6);
  gtk_widget_set_margin_start (box, 18);
  gtk_widget_set_margin_end (box, 18);
  gtk_widget_set_margin_bottom (box, 18);

  adw_toast_overlay_set_child (shown->toasts, box);
  adw_toolbar_view_add_top_bar (ADW_TOOLBAR_VIEW (view), adw_header_bar_new ());
  adw_toolbar_view_set_content (ADW_TOOLBAR_VIEW (view), GTK_WIDGET (shown->toasts));
  adw_dialog_set_title (dialog, _("Diagnostic Info"));
  adw_dialog_set_content_width (dialog, 640);
  adw_dialog_set_content_height (dialog, 560);
  adw_dialog_set_child (dialog, view);
  adw_dialog_set_focus (dialog, copy_button);
  GtkEventController *focus = gtk_event_controller_focus_new ();
  g_signal_connect (focus, "enter", G_CALLBACK (on_ready), NULL);
  gtk_widget_add_controller (copy_button, focus);
  g_signal_connect (dialog, "closed", G_CALLBACK (on_closed), NULL);
  g_object_set_data_full (G_OBJECT (dialog), "flick-shown", shown, shown_free);
  adw_dialog_present (dialog, GTK_WIDGET (gtk_application_get_active_window (app)));
}
