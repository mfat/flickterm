/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gstdio.h>
#include <gtk/gtk.h>

#include "flick-dropdown.h"
#include "flick-host.h"
#include "flick-hotkey.h"

#ifdef GDK_WINDOWING_X11
# include <gdk/x11/gdkx.h>
# include <glib-unix.h>
# include <X11/Xlib.h>
#endif
#ifdef GDK_WINDOWING_WAYLAND
# include <gdk/wayland/gdkwayland.h>
#endif
#ifdef G_OS_WIN32
# include <windows.h>
#endif
#ifdef __APPLE__
# include "flick-macos.h"
#endif

static FlickApplication *the_app;
static guint keyval;
static GdkModifierType mods;

static void
fire_with_token (const char *token)
{
  g_debug ("hotkey: dropdown%s", token != NULL ? " (with an activation token)" : "");
  if (the_app != NULL)
    flick_dropdown_toggle_with_token (the_app, token);
}

static void
fire (void)
{
  fire_with_token (NULL);
}

/* ---------------------------------------------- Wayland: the portal */

#define PORTAL_BUS "org.freedesktop.portal.Desktop"
#define PORTAL_PATH "/org/freedesktop/portal/desktop"
#define PORTAL_IFACE "org.freedesktop.portal.GlobalShortcuts"
#define SHORTCUT_ID "toggle-dropdown"

static GDBusConnection *portal_bus;
static char *portal_session;
static guint portal_activated_id;

/* The XDG shortcut syntax: "CTRL+ALT+grave". */
static char *
portal_trigger (void)
{
  GString *trigger = g_string_new (NULL);

  if (mods & GDK_CONTROL_MASK) g_string_append (trigger, "CTRL+");
  if (mods & GDK_ALT_MASK)     g_string_append (trigger, "ALT+");
  if (mods & GDK_SHIFT_MASK)   g_string_append (trigger, "SHIFT+");
  if (mods & GDK_SUPER_MASK)   g_string_append (trigger, "LOGO+");
  g_string_append (trigger, gdk_keyval_name (keyval));
  return g_string_free (trigger, FALSE);
}

/* A request's object path is predictable: subscribe to it before asking,
 * or the answer could come first. */
static char *
request_path (const char *token)
{
  g_autofree char *sender = g_strdup (g_dbus_connection_get_unique_name (portal_bus) + 1);
  g_strdelimit (sender, ".", '_');
  return g_strdup_printf ("/org/freedesktop/portal/desktop/request/%s/%s", sender, token);
}

typedef void (*ResponseFunc) (GVariant *results);

static void
on_response (GDBusConnection *bus, const char *sender, const char *path, const char *iface,
             const char *signal, GVariant *parameters, gpointer data)
{
  guint32 response = 2;
  g_autoptr (GVariant) results = NULL;
  guint *subscription = g_object_get_data (G_OBJECT (bus), path);

  g_variant_get (parameters, "(u@a{sv})", &response, &results);
  if (subscription != NULL)
    g_dbus_connection_signal_unsubscribe (bus, *subscription);
  if (response == 0)
    ((ResponseFunc) data) (results);
  else
    g_warning ("dropdown hotkey: the desktop answered %u (1: you declined, 2: it failed)", response);
}

/* The portal refuses at once (rather than through a Response) for an app
 * it does not know: say so, or the hotkey just never works. */
static void
on_call_done (GObject *source, GAsyncResult *result, gpointer method)
{
  g_autoptr (GError) error = NULL;
  g_autoptr (GVariant) reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source), result, &error);

  if (reply == NULL)
    g_warning ("dropdown hotkey: the desktop refused %s: %s", (const char *) method, error->message);
}

static void
call_with_request (const char *method, GVariant *parameters, const char *token, ResponseFunc done)
{
  g_autofree char *path = request_path (token);
  guint *subscription = g_new (guint, 1);

  *subscription = g_dbus_connection_signal_subscribe (portal_bus, PORTAL_BUS, "org.freedesktop.portal.Request",
                                                      "Response", path, NULL, G_DBUS_SIGNAL_FLAGS_NO_MATCH_RULE,
                                                      on_response, (gpointer) done, NULL);
  g_object_set_data_full (G_OBJECT (portal_bus), path, subscription, g_free);
  g_dbus_connection_call (portal_bus, PORTAL_BUS, PORTAL_PATH, PORTAL_IFACE, method, parameters,
                          G_VARIANT_TYPE ("(o)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, on_call_done,
                          (gpointer) method);
}

static void
on_activated (GDBusConnection *bus, const char *sender, const char *path, const char *iface,
              const char *signal, GVariant *parameters, gpointer data)
{
  const char *session = NULL, *id = NULL, *token = NULL;
  guint64 timestamp = 0;
  g_autoptr (GVariant) options = NULL;

  g_variant_get (parameters, "(&o&st@a{sv})", &session, &id, &timestamp, &options);
  /* The desktop's permission to take the focus (newer portals). */
  g_variant_lookup (options, "activation_token", "&s", &token);
  if (g_strcmp0 (session, portal_session) == 0 && g_str_equal (id, SHORTCUT_ID))
    fire_with_token (token);
}

static void
on_bound (GVariant *results)
{
  g_message ("dropdown hotkey: the desktop has the shortcut");
}

static void
on_session (GVariant *results)
{
  const char *session = NULL;
  g_autofree char *trigger = portal_trigger ();
  g_autofree char *token = g_strdup_printf ("flickterm_bind_%u", g_random_int ());
  GVariantBuilder shortcuts, details, options;

  if (!g_variant_lookup (results, "session_handle", "&s", &session))
    return;
  g_free (portal_session);
  portal_session = g_strdup (session);
  portal_activated_id = g_dbus_connection_signal_subscribe (portal_bus, PORTAL_BUS, PORTAL_IFACE, "Activated",
                                                            PORTAL_PATH, NULL, G_DBUS_SIGNAL_FLAGS_NONE,
                                                            on_activated, NULL, NULL);
  g_variant_builder_init (&details, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add (&details, "{sv}", "description", g_variant_new_string ("Show or hide the dropdown terminal"));
  g_variant_builder_add (&details, "{sv}", "preferred_trigger", g_variant_new_string (trigger));
  g_variant_builder_init (&shortcuts, G_VARIANT_TYPE ("a(sa{sv})"));
  g_variant_builder_add (&shortcuts, "(s@a{sv})", SHORTCUT_ID, g_variant_builder_end (&details));
  g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add (&options, "{sv}", "handle_token", g_variant_new_string (token));
  call_with_request ("BindShortcuts",
                     g_variant_new ("(o@a(sa{sv})s@a{sv})", portal_session, g_variant_builder_end (&shortcuts), "",
                                    g_variant_builder_end (&options)),
                     token, on_bound);
}

static void
create_session (void)
{
  g_autofree char *token = g_strdup_printf ("flickterm_session_%u", g_random_int ());
  g_autofree char *session_token = g_strdup_printf ("flickterm_%u", g_random_int ());
  GVariantBuilder options;

  g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add (&options, "{sv}", "handle_token", g_variant_new_string (token));
  g_variant_builder_add (&options, "{sv}", "session_handle_token", g_variant_new_string (session_token));
  call_with_request ("CreateSession", g_variant_new ("(@a{sv})", g_variant_builder_end (&options)), token, on_session);
}

/* Marks the desktop file add_desktop_file() writes, so it can be removed
 * again. Copies older than the mark are known by their Comment. */
#define ADDED_KEY "X-Flickterm-Added"

static gboolean
installed_desktop_file_exists (void)
{
  const char *const *dirs = g_get_system_data_dirs ();

  for (; *dirs != NULL; dirs++)
    {
      g_autofree char *path = g_build_filename (*dirs, "applications", APP_ID ".desktop", NULL);
      if (g_file_test (path, G_FILE_TEST_EXISTS))
        return TRUE;
    }
  return FALSE;
}

void
flick_hotkey_tidy_desktop_file (void)
{
#ifdef __linux__
  g_autofree char *desktop = g_build_filename (g_get_user_data_dir (), "applications", APP_ID ".desktop", NULL);
  g_autoptr (GKeyFile) file = NULL;
  g_autofree char *comment = NULL;
  g_auto (GStrv) argv = NULL;
  g_autofree char *exec = NULL;
  gboolean ours;

  if (!g_file_test (desktop, G_FILE_TEST_EXISTS))
    return;
  file = g_key_file_new ();
  if (!g_key_file_load_from_file (file, desktop, G_KEY_FILE_NONE, NULL))
    return;
  comment = g_key_file_get_string (file, G_KEY_FILE_DESKTOP_GROUP, G_KEY_FILE_DESKTOP_KEY_COMMENT, NULL);
  ours = g_key_file_get_boolean (file, G_KEY_FILE_DESKTOP_GROUP, ADDED_KEY, NULL)
         || g_strcmp0 (comment, "Terminal (not installed: for its dropdown hotkey)") == 0
         || g_strcmp0 (comment, "Terminal (AppImage)") == 0;
  if (!ours)
    return;   /* the user's own */
  /* A package's entry is hidden behind this one (it may say NoDisplay), and
   * an entry for a program that is gone only gets in the way. */
  exec = g_key_file_get_string (file, G_KEY_FILE_DESKTOP_GROUP, G_KEY_FILE_DESKTOP_KEY_EXEC, NULL);
  if (!installed_desktop_file_exists ()
      && (exec == NULL || !g_shell_parse_argv (exec, NULL, &argv, NULL) || g_file_test (argv[0], G_FILE_TEST_IS_EXECUTABLE)))
    return;
  if (g_remove (desktop) == 0)
    g_message ("removed %s, which hid the installed flickterm", desktop);
#endif
}

/* The desktop knows apps by their desktop file, which a package installs.
 * A copy that was not installed (an AppImage, a build tree) adds one to the
 * user's applications when the hotkey needs it: for an AppImage a real
 * entry that starts the image, otherwise a hidden one. It must not shadow
 * a package's entry, so none is added when one is installed, and
 * flick_hotkey_tidy_desktop_file() removes it once one is. */
static gboolean
add_desktop_file (void)
{
  const char *image = g_getenv ("APPIMAGE");
  const char *appdir = g_getenv ("APPDIR");
  gboolean appimage = image != NULL && appdir != NULL && g_path_is_absolute (image);
  g_autofree char *exe = NULL;
  g_autofree char *apps = g_build_filename (g_get_user_data_dir (), "applications", NULL);
  g_autofree char *desktop = g_build_filename (apps, APP_ID ".desktop", NULL);
  g_autofree char *quoted = NULL;
  g_autofree char *contents = NULL;
  g_autoptr (GError) error = NULL;

#ifdef __linux__
  exe = appimage ? g_strdup (image) : g_file_read_link ("/proc/self/exe", NULL);
#endif
  if (exe == NULL || g_file_test (desktop, G_FILE_TEST_EXISTS) || installed_desktop_file_exists ()
      || g_mkdir_with_parents (apps, 0755) != 0)
    return FALSE;
  if (appimage)
    {
      g_autofree char *icons = g_build_filename (g_get_user_data_dir (), "icons", "hicolor", "scalable", "apps", NULL);
      g_autofree char *icon = g_build_filename (icons, APP_ID ".svg", NULL);
      g_autofree char *bundled = g_build_filename (appdir, APP_ID ".svg", NULL);
      g_autofree char *svg = NULL;
      gsize length;
      if (g_mkdir_with_parents (icons, 0755) == 0 && g_file_get_contents (bundled, &svg, &length, NULL))
        g_file_set_contents (icon, svg, length, NULL);
    }
  quoted = g_shell_quote (exe);
  contents = g_strdup_printf ("[Desktop Entry]\n"
                              "Type=Application\n"
                              "Name=Flickterm\n"
                              "Comment=%s\n"
                              "Exec=%s\n"
                              "Icon=" APP_ID "\n"
                              "Terminal=false\n"
                              "Categories=System;TerminalEmulator;\n"
                              "StartupWMClass=" APP_ID "\n"
                              ADDED_KEY "=true\n"
                              "%s",
                              appimage ? "Terminal (AppImage)" : "Terminal (not installed: for its dropdown hotkey)",
                              quoted, appimage ? "" : "NoDisplay=true\n");
  if (!g_file_set_contents (desktop, contents, -1, &error))
    {
      g_warning ("dropdown hotkey: %s", error->message);
      return FALSE;
    }
  g_message ("dropdown hotkey: added %s, so the desktop knows flickterm", desktop);
  return TRUE;
}

static void register_app (gboolean retry);

static void
register_again (gpointer data)
{
  if (portal_bus != NULL)
    register_app (FALSE);
}

static void
on_registered (GObject *source, GAsyncResult *result, gpointer retry)
{
  g_autoptr (GError) error = NULL;
  g_autoptr (GVariant) reply = g_dbus_connection_call_finish (G_DBUS_CONNECTION (source), result, &error);

  if (portal_bus == NULL)
    return;   /* stopped meanwhile */
  if (reply == NULL && GPOINTER_TO_INT (retry) && add_desktop_file ())
    {
      /* Give the desktop a moment to notice the new file. */
      g_timeout_add_seconds_once (2, register_again, NULL);
      return;
    }
  if (reply == NULL && !g_dbus_error_is_remote_error (error))
    {
      g_warning ("dropdown hotkey: %s", error->message);
      return;
    }
  if (reply == NULL)
    {
      /* No registry (older portals): try anyway. */
      g_autofree char *remote = g_dbus_error_get_remote_error (error);
      if (g_strcmp0 (remote, "org.freedesktop.DBus.Error.UnknownMethod") != 0
          && g_strcmp0 (remote, "org.freedesktop.DBus.Error.UnknownInterface") != 0)
        {
          g_warning ("dropdown hotkey: the desktop does not know flickterm (%s); bind “flickterm --dropdown” in the "
                     "system's shortcut settings instead", error->message);
          return;
        }
    }
  g_debug ("hotkey: registered as " APP_ID);
  create_session ();
}

/* A program the desktop did not start from a sandbox says which app it is
 * (its desktop file) before its first portal call on the connection. */
static void
register_app (gboolean retry)
{
  GVariantBuilder options;

  g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
  g_dbus_connection_call (portal_bus, PORTAL_BUS, PORTAL_PATH, "org.freedesktop.host.portal.Registry", "Register",
                          g_variant_new ("(s@a{sv})", APP_ID, g_variant_builder_end (&options)), NULL,
                          G_DBUS_CALL_FLAGS_NONE, -1, NULL, on_registered, GINT_TO_POINTER (retry));
}

static gboolean
portal_start (void)
{
  g_autofree char *address = g_dbus_address_get_for_bus_sync (G_BUS_TYPE_SESSION, NULL, NULL);
  g_autoptr (GError) error = NULL;

  /* A connection of our own: the app ID must be registered before any
   * other portal call on it, and GTK has used the shared one already. */
  if (address != NULL)
    portal_bus = g_dbus_connection_new_for_address_sync (address,
                                                         G_DBUS_CONNECTION_FLAGS_AUTHENTICATION_CLIENT
                                                         | G_DBUS_CONNECTION_FLAGS_MESSAGE_BUS_CONNECTION,
                                                         NULL, NULL, &error);
  if (portal_bus == NULL)
    {
      g_warning ("dropdown hotkey: no session bus: %s", error != NULL ? error->message : "no address");
      return FALSE;
    }
  if (flick_host_is_sandboxed ())
    create_session ();   /* a Flatpak's app ID is known */
  else
    register_app (TRUE);
  return TRUE;
}

static void
portal_stop (void)
{
  if (portal_bus == NULL)
    return;
  if (portal_activated_id != 0)
    g_dbus_connection_signal_unsubscribe (portal_bus, portal_activated_id);
  portal_activated_id = 0;
  if (portal_session != NULL)
    g_dbus_connection_call (portal_bus, PORTAL_BUS, portal_session, "org.freedesktop.portal.Session", "Close",
                            NULL, NULL, G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
  g_clear_pointer (&portal_session, g_free);
  g_clear_object (&portal_bus);
}

/* ---------------------------------------------- X11: a key grab */

#ifdef GDK_WINDOWING_X11
/* A connection of our own for the grab, watched with a GLib fd source: GTK
 * does not pass on key events that come through a grab on the root. */
static Display *x11_display;
static KeyCode x11_keycode;
static unsigned int x11_mods;
static guint x11_source;

/* Caps Lock and Num Lock must not stop the hotkey: grab with each. */
static const unsigned int lock_variants[] = { 0, LockMask, Mod2Mask, LockMask | Mod2Mask };

static gboolean
on_x11_readable (int fd, GIOCondition condition, gpointer data)
{
  while (XPending (x11_display) > 0)
    {
      XEvent xevent;
      XNextEvent (x11_display, &xevent);
      if (xevent.type == KeyPress && xevent.xkey.keycode == x11_keycode
          && (xevent.xkey.state & ~(LockMask | Mod2Mask)) == x11_mods)
        fire ();
    }
  return G_SOURCE_CONTINUE;
}

static gboolean
x11_start (void)
{
  Window root;

  x11_display = XOpenDisplay (NULL);
  if (x11_display == NULL)
    return FALSE;
  root = DefaultRootWindow (x11_display);
  x11_keycode = XKeysymToKeycode (x11_display, keyval);
  x11_mods = ((mods & GDK_SHIFT_MASK) ? ShiftMask : 0) | ((mods & GDK_CONTROL_MASK) ? ControlMask : 0)
             | ((mods & GDK_ALT_MASK) ? Mod1Mask : 0) | ((mods & GDK_SUPER_MASK) ? Mod4Mask : 0);
  if (x11_keycode == 0)
    {
      g_clear_pointer (&x11_display, XCloseDisplay);
      return FALSE;
    }
  for (gsize i = 0; i < G_N_ELEMENTS (lock_variants); i++)
    XGrabKey (x11_display, x11_keycode, x11_mods | lock_variants[i], root, False, GrabModeAsync, GrabModeAsync);
  XSync (x11_display, False);
  x11_source = g_unix_fd_add (ConnectionNumber (x11_display), G_IO_IN, on_x11_readable, NULL);
  g_debug ("hotkey: grabbed on X11");
  return TRUE;
}

static void
x11_stop (void)
{
  if (x11_display == NULL)
    return;
  g_clear_handle_id (&x11_source, g_source_remove);
  for (gsize i = 0; i < G_N_ELEMENTS (lock_variants); i++)
    XUngrabKey (x11_display, x11_keycode, x11_mods | lock_variants[i], DefaultRootWindow (x11_display));
  g_clear_pointer (&x11_display, XCloseDisplay);
}
#endif

/* ---------------------------------------------- Windows: RegisterHotKey */

#ifdef G_OS_WIN32
static HWND hotkey_window;

static LRESULT CALLBACK
hotkey_proc (HWND hwnd, UINT message, WPARAM wparam, LPARAM lparam)
{
  if (message == WM_HOTKEY)
    {
      fire ();
      return 0;
    }
  return DefWindowProcW (hwnd, message, wparam, lparam);
}

static UINT
win32_vk (void)
{
  guint upper = gdk_keyval_to_upper (keyval);

  if (keyval >= GDK_KEY_F1 && keyval <= GDK_KEY_F24)
    return VK_F1 + (keyval - GDK_KEY_F1);
  if ((upper >= 'A' && upper <= 'Z') || (upper >= '0' && upper <= '9'))
    return upper;
  switch (keyval)
    {
    case GDK_KEY_grave: return VK_OEM_3;
    case GDK_KEY_space: return VK_SPACE;
    case GDK_KEY_Return: return VK_RETURN;
    case GDK_KEY_Escape: return VK_ESCAPE;
    default: return 0;
    }
}

static gboolean
win32_start (void)
{
  WNDCLASSW cls = { .lpfnWndProc = hotkey_proc, .hInstance = GetModuleHandleW (NULL),
                    .lpszClassName = L"flickterm-hotkey" };
  UINT vk = win32_vk ();
  UINT modifiers = MOD_NOREPEAT | ((mods & GDK_CONTROL_MASK) ? MOD_CONTROL : 0) | ((mods & GDK_ALT_MASK) ? MOD_ALT : 0)
                   | ((mods & GDK_SHIFT_MASK) ? MOD_SHIFT : 0) | ((mods & GDK_SUPER_MASK) ? MOD_WIN : 0);

  if (vk == 0)
    return FALSE;
  RegisterClassW (&cls);   /* fails harmlessly the second time */
  /* A message-only window: GDK's message loop dispatches its WM_HOTKEY. */
  hotkey_window = CreateWindowExW (0, cls.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, cls.hInstance, NULL);
  if (hotkey_window == NULL || !RegisterHotKey (hotkey_window, 1, modifiers, vk))
    return FALSE;
  g_debug ("hotkey: registered on Windows");
  return TRUE;
}

static void
win32_stop (void)
{
  if (hotkey_window == NULL)
    return;
  UnregisterHotKey (hotkey_window, 1);
  DestroyWindow (hotkey_window);
  hotkey_window = NULL;
}
#endif

/* ---------------------------------------------- the switch */

static gboolean running;

void
flick_hotkey_stop (void)
{
  if (!running)
    return;
  running = FALSE;
  portal_stop ();
#ifdef __APPLE__
  flick_macos_hotkey_stop ();
#endif
#ifdef GDK_WINDOWING_X11
  x11_stop ();
#endif
#ifdef G_OS_WIN32
  win32_stop ();
#endif
}

gboolean
flick_hotkey_start (FlickApplication *app,
                    const char       *accelerator)
{
  GdkDisplay *display = gdk_display_get_default ();

  flick_hotkey_stop ();
  the_app = app;
  if (!gtk_accelerator_parse (accelerator, &keyval, &mods) || keyval == 0)
    {
      g_warning ("dropdown hotkey: cannot read “%s”", accelerator);
      return FALSE;
    }
#ifdef G_OS_WIN32
  running = win32_start ();
  return running;
#endif
#ifdef __APPLE__
  (void) display;
  running = flick_macos_hotkey_start (keyval, mods, fire);
  return running;
#endif
#ifdef GDK_WINDOWING_X11
  if (GDK_IS_X11_DISPLAY (display))
    {
      running = x11_start ();
      return running;
    }
#endif
  /* Wayland (and anything else with the portal). */
  (void) display;
  running = portal_start ();
  return running;
}
