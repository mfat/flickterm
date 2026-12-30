/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>
#ifdef G_OS_WIN32
# include <windows.h>
# include <winhttp.h>
#endif

#include "flick-bundle.h"
#include "flick-update.h"
#include "flick-version.h"
#include "flick-window.h"

#define LATEST_URL "https://github.com/mfat/flickterm/releases/latest"
#define DAY (24 * 60 * 60)

static FlickApplication *the_app;   /* while it runs */
static GSettings *settings;
static GCancellable *asking;        /* while a check is under way */
static guint timer;
static GtkWidget *bar;              /* weak: in one window at a time */

/* The tests: a server of their own, or "" for no checks at all. */
static const char *
latest_url (void)
{
  const char *other = g_getenv ("FLICKTERM_UPDATE_URL");
  return other != NULL ? other : LATEST_URL;
}

/* ---------------------------------------------- the bar */

static void
hide_bar (void)
{
  GtkWidget *old = bar;
  GtkRoot *root;
  GtkWidget *focus, *before;

  if (old == NULL)
    return;
  /* Not with the keyboard in it: the terminal has that again. */
  root = gtk_widget_get_root (old);
  focus = root != NULL ? gtk_root_get_focus (root) : NULL;
  before = g_object_get_data (G_OBJECT (old), "flick-before");
  if (focus != NULL && before != NULL && gtk_widget_is_ancestor (focus, old))
    gtk_widget_grab_focus (before);
  g_clear_weak_pointer (&bar);
  gtk_box_remove (GTK_BOX (gtk_widget_get_parent (old)), old);
  g_debug ("update: bar gone");
}

/* The user knows of @version: its bar goes, and does not come back. */
static void
told (const char *version)
{
  if (settings != NULL)
    g_settings_set_string (settings, "update-dismissed", version);
  hide_bar ();
}

static void
open_release (const char *version, GtkWindow *window)
{
  g_autofree char *url = g_strdup_printf ("https://github.com/mfat/flickterm/releases/tag/v%s", version);
  g_autoptr (GtkUriLauncher) launcher = gtk_uri_launcher_new (url);

  g_debug ("update: opening %s", url);
  gtk_uri_launcher_launch (launcher, window, NULL, NULL, NULL);
}

static void
on_close (GtkButton *button, gpointer data)
{
  g_autofree char *found = g_settings_get_string (settings, "update-found");
  told (found);
}

static void
on_download (GtkButton *button, gpointer data)
{
  g_autofree char *found = g_settings_get_string (settings, "update-found");
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (button));

  open_release (found, GTK_IS_WINDOW (root) ? GTK_WINDOW (root) : NULL);
  told (found);
}

static FlickWindow *
window_to_tell (void)
{
  GtkWindow *active = gtk_application_get_active_window (GTK_APPLICATION (the_app));

  if (active != NULL && FLICK_IS_WINDOW (active) && gtk_widget_get_mapped (GTK_WIDGET (active)))
    return FLICK_WINDOW (active);
  for (GList *l = gtk_application_get_windows (GTK_APPLICATION (the_app)); l != NULL; l = l->next)
    if (FLICK_IS_WINDOW (l->data) && gtk_widget_get_mapped (l->data))
      return l->data;
  return NULL;
}

/* For the tests, which click on it: once it is drawn. */
static gboolean
note_place (GtkWidget *close, GdkFrameClock *clock, gpointer data)
{
  graphene_point_t place;
  GtkNative *native = gtk_widget_get_native (close);
  double x = 0, y = 0;

  if (gtk_widget_get_width (close) == 0
      || !gtk_widget_compute_point (close, GTK_WIDGET (native), &GRAPHENE_POINT_INIT (
           gtk_widget_get_width (close) / 2, gtk_widget_get_height (close) / 2), &place))
    return G_SOURCE_CONTINUE;
  gtk_native_get_surface_transform (native, &x, &y);
  g_debug ("update: close button at %.0f,%.0f", place.x + x, place.y + y);
  return G_SOURCE_REMOVE;
}

/* The bar, if there is something to say, it is not said yet and there is a
 * window to say it in. */
static void
tell (void)
{
  g_autofree char *found = g_settings_get_string (settings, "update-found");
  g_autofree char *dismissed = g_settings_get_string (settings, "update-dismissed");
  g_autofree char *text = NULL;
  FlickWindow *window;
  GtkWidget *label, *download, *close;

  if (bar != NULL || !g_settings_get_boolean (settings, "notify-updates")
      || !flick_version_is_newer (found, PACKAGE_VERSION) || g_str_equal (found, dismissed))
    return;
  window = window_to_tell ();
  if (window == NULL)
    return;   /* on_active_window() */

  g_set_weak_pointer (&bar, gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 6));
  gtk_widget_add_css_class (bar, "update-bar");
  /* TRANSLATORS: %s is a version, such as 0.2.0 */
  text = g_strdup_printf (_("Flickterm %s is available"), found);
  label = gtk_label_new (text);
  gtk_label_set_ellipsize (GTK_LABEL (label), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign (GTK_LABEL (label), 0);
  gtk_widget_set_hexpand (label, TRUE);
  download = gtk_button_new_with_label (_("Download"));
  g_signal_connect (download, "clicked", G_CALLBACK (on_download), NULL);
  close = gtk_button_new_from_icon_name ("window-close-symbolic");
  gtk_widget_set_tooltip_text (close, _("Close"));
  gtk_widget_add_css_class (close, "flat");
  g_signal_connect (close, "clicked", G_CALLBACK (on_close), NULL);
  /* A click leaves the keyboard with the terminal. */
  gtk_widget_set_focus_on_click (download, FALSE);
  gtk_widget_set_focus_on_click (close, FALSE);
  g_object_set_data_full (G_OBJECT (bar), "flick-version", g_strdup (found), g_free);
  gtk_box_append (GTK_BOX (bar), label);
  gtk_box_append (GTK_BOX (bar), download);
  gtk_box_append (GTK_BOX (bar), close);
  if (gtk_window_get_focus (GTK_WINDOW (window)) != NULL)
    g_object_set_data_full (G_OBJECT (bar), "flick-before", g_object_ref (gtk_window_get_focus (GTK_WINDOW (window))),
                            g_object_unref);
  gtk_box_prepend (GTK_BOX (gtk_widget_get_parent (GTK_WIDGET (flick_window_get_banner (window)))), bar);
  gtk_widget_add_tick_callback (close, note_place, NULL, NULL);
  g_debug ("update: bar shown for %s", found);
}

/* A window at last, or another after the one with the bar was closed. */
static void
on_active_window (void)
{
  tell ();
}

/* ---------------------------------------------- asking */

#ifdef G_OS_WIN32
/* Not with curl, as below: a console program started from one without a
 * console opens a window of its own, here with nobody having asked. */
static char *
ask (const char *url, GCancellable *cancellable, GError **error)
{
  g_autofree wchar_t *wide = g_utf8_to_utf16 (url, -1, NULL, NULL, NULL);
  wchar_t host[256], path[1024], location[2048];
  URL_COMPONENTS parts = { .dwStructSize = sizeof parts, .lpszHostName = host, .dwHostNameLength = G_N_ELEMENTS (host),
                           .lpszUrlPath = path, .dwUrlPathLength = G_N_ELEMENTS (path) };
  DWORD size = sizeof location, no_redirects = WINHTTP_DISABLE_REDIRECTS;
  HINTERNET session = NULL, server = NULL, request = NULL;
  char *result = NULL;

  if (wide != NULL && WinHttpCrackUrl (wide, 0, 0, &parts)
      && (session = WinHttpOpen (L"flickterm", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0)) != NULL
      && WinHttpSetTimeouts (session, 30000, 30000, 30000, 30000)
      && (server = WinHttpConnect (session, host, parts.nPort, 0)) != NULL
      && (request = WinHttpOpenRequest (server, L"HEAD", path, NULL, NULL, NULL,
                                        parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0)) != NULL
      && WinHttpSetOption (request, WINHTTP_OPTION_DISABLE_FEATURE, &no_redirects, sizeof no_redirects)
      && WinHttpSendRequest (request, NULL, 0, NULL, 0, 0, 0)
      && WinHttpReceiveResponse (request, NULL)
      && WinHttpQueryHeaders (request, WINHTTP_QUERY_LOCATION, NULL, location, &size, NULL))
    result = g_utf16_to_utf8 (location, -1, NULL, NULL, NULL);
  if (result == NULL)
    g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s: error %lu", url, GetLastError ());
  if (request != NULL)
    WinHttpCloseHandle (request);
  if (server != NULL)
    WinHttpCloseHandle (server);
  if (session != NULL)
    WinHttpCloseHandle (session);
  return result;
}
#else
/* With curl, as flick-plugin-catalog.c. */
static char *
ask (const char *url, GCancellable *cancellable, GError **error)
{
  g_autofree char *program = flick_bundle_curl ();
  g_autoptr (GSubprocess) curl = NULL;
  g_autoptr (GBytes) output = NULL;
  g_autofree char *headers = NULL;
  char *location;

  curl = g_subprocess_new (G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_SILENCE, error,
                           program, "--fail", "--silent", "--head", "--user-agent", "flickterm",
                           "--proto", g_getenv ("FLICKTERM_UPDATE_URL") != NULL ? "=https,http" : "=https",
                           "--max-time", "30", url, NULL);
  if (curl == NULL || !g_subprocess_communicate (curl, NULL, cancellable, &output, NULL, error))
    return NULL;
  headers = g_strndup (g_bytes_get_data (output, NULL), g_bytes_get_size (output));
  location = g_subprocess_get_successful (curl) ? flick_version_redirect (headers) : NULL;
  if (location == NULL)
    g_set_error (error, G_IO_ERROR, G_IO_ERROR_FAILED, "%s: no answer", url);
  return location;
}
#endif

/* GitHub sends ".../releases/latest" on to the latest release's page, which
 * has its version in the address. */
static void
ask_thread (GTask *task, gpointer source, gpointer data, GCancellable *cancellable)
{
  GError *error = NULL;
  g_autofree char *location = ask (data, cancellable, &error);
  char *version = location != NULL ? flick_version_of_release (location) : NULL;

  if (version != NULL)
    g_task_return_pointer (task, version, g_free);
  else if (error != NULL)
    g_task_return_error (task, error);
  else
    g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_INVALID_DATA, "not a release: %s", location);
}

static void
on_answer (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (GError) error = NULL;
  g_autofree char *version = g_task_propagate_pointer (G_TASK (result), &error);

  if (g_task_get_cancellable (G_TASK (result)) != asking)
    return;   /* turned off meanwhile */
  g_clear_object (&asking);
  if (version == NULL)
    {
      g_debug ("update: %s", error->message);   /* offline, say: again in an hour */
      return;
    }
  g_debug ("update: the latest is %s", version);
  g_settings_set_int64 (settings, "update-checked", g_get_real_time () / G_USEC_PER_SEC);
  if (bar != NULL && g_strcmp0 (version, g_object_get_data (G_OBJECT (bar), "flick-version")) != 0)
    hide_bar ();   /* a newer one still */
  g_settings_set_string (settings, "update-found", version);
  tell ();
}

static void
ask_async (GCancellable *cancellable, GAsyncReadyCallback callback, gpointer data)
{
  g_autoptr (GTask) task = g_task_new (NULL, cancellable, callback, data);

  g_task_set_task_data (task, g_strdup (latest_url ()), g_free);
  g_task_run_in_thread (task, ask_thread);
}

static void
check (void)
{
  gint64 now = g_get_real_time () / G_USEC_PER_SEC;
  gint64 last = g_settings_get_int64 (settings, "update-checked");

  if (asking != NULL || !g_settings_get_boolean (settings, "notify-updates")
      || (last <= now && now - last < DAY) || *latest_url () == '\0')
    return;
  asking = g_cancellable_new ();
  ask_async (asking, on_answer, NULL);
}

static gboolean
on_hour (gpointer data)
{
  check ();
  return G_SOURCE_CONTINUE;
}

static gboolean
on_started (gpointer data)
{
  timer = g_timeout_add_seconds (60 * 60, on_hour, NULL);
  g_debug ("update: started, %s", g_settings_get_boolean (settings, "notify-updates") ? "on" : "off");
  tell ();   /* what was found before */
  check ();
  return G_SOURCE_REMOVE;
}

static void
on_setting (void)
{
  if (g_settings_get_boolean (settings, "notify-updates"))
    {
      tell ();
      check ();
      return;
    }
  if (asking != NULL)
    g_cancellable_cancel (asking);
  g_clear_object (&asking);
  hide_bar ();
}

/* ---------------------------------------------- asked by the user */

static void
on_response (AdwAlertDialog *dialog, const char *response, gpointer data)
{
  const char *version = g_object_get_data (G_OBJECT (dialog), "flick-version");
  GtkRoot *root = gtk_widget_get_root (GTK_WIDGET (dialog));

  if (version == NULL)
    return;
  if (g_str_equal (response, "download"))
    open_release (version, GTK_IS_WINDOW (root) ? GTK_WINDOW (root) : NULL);
  told (version);
}

static void
on_answer_for_user (GObject *source, GAsyncResult *result, gpointer data)
{
  g_autoptr (GSimpleAction) action = data;
  g_autoptr (GError) error = NULL;
  g_autofree char *version = g_task_propagate_pointer (G_TASK (result), &error);
  gboolean newer = version != NULL && flick_version_is_newer (version, PACKAGE_VERSION);
  g_autofree char *heading = NULL;
  g_autofree char *body = NULL;
  FlickWindow *window;
  AdwDialog *dialog;

  g_simple_action_set_enabled (action, TRUE);
  window = window_to_tell ();
  if (window == NULL)
    return;
  if (newer)
    {
      heading = g_strdup_printf (_("Flickterm %s is available"), version);
      body = g_strdup_printf (_("You have version %s."), PACKAGE_VERSION);
    }
  else if (version != NULL)
    {
      heading = g_strdup (_("Flickterm is up to date"));
      body = g_strdup_printf (_("You have version %s."), PACKAGE_VERSION);
    }
  else
    {
      heading = g_strdup (_("Could not check for updates"));
      body = g_strdup (_("Check your internet connection and try again."));
      g_message ("update: %s", error->message);
    }
  dialog = adw_alert_dialog_new (heading, body);
  adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "close", _("_Close"));
  if (newer)
    {
      adw_alert_dialog_add_response (ADW_ALERT_DIALOG (dialog), "download", _("_Download"));
      adw_alert_dialog_set_response_appearance (ADW_ALERT_DIALOG (dialog), "download", ADW_RESPONSE_SUGGESTED);
      adw_alert_dialog_set_default_response (ADW_ALERT_DIALOG (dialog), "download");
      g_object_set_data_full (G_OBJECT (dialog), "flick-version", g_steal_pointer (&version), g_free);
    }
  adw_alert_dialog_set_close_response (ADW_ALERT_DIALOG (dialog), "close");
  g_signal_connect (dialog, "response", G_CALLBACK (on_response), NULL);
  adw_dialog_present (dialog, GTK_WIDGET (window));
  g_debug ("update: dialog: %s", heading);
}

void
flick_update_check_now (GSimpleAction *action)
{
  g_simple_action_set_enabled (action, FALSE);   /* one at a time */
  ask_async (NULL, on_answer_for_user, g_object_ref (action));
}

/* ---------------------------------------------- */

void
flick_update_start (FlickApplication *app)
{
  the_app = app;
  g_set_object (&settings, flick_application_get_settings (app));
  if (settings == NULL)
    return;
  g_signal_connect (settings, "changed::notify-updates", G_CALLBACK (on_setting), NULL);
  g_signal_connect (app, "notify::active-window", G_CALLBACK (on_active_window), NULL);
  /* Not while the first window opens. */
  timer = g_timeout_add_seconds (g_getenv ("FLICKTERM_UPDATE_URL") != NULL ? 1 : 10, on_started, NULL);
}

void
flick_update_stop (void)
{
  if (settings == NULL)
    return;
  g_clear_handle_id (&timer, g_source_remove);
  if (asking != NULL)
    g_cancellable_cancel (asking);
  g_clear_object (&asking);
  g_signal_handlers_disconnect_by_func (settings, on_setting, NULL);
  g_signal_handlers_disconnect_by_func (the_app, on_active_window, NULL);
  g_clear_object (&settings);
}
