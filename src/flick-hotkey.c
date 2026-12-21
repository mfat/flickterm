/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <gtk/gtk.h>

#include "flick-dropdown.h"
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

static FlickApplication *the_app;
static guint keyval;
static GdkModifierType mods;

static void
fire (void)
{
  g_debug ("hotkey: dropdown");
  if (the_app != NULL)
    flick_dropdown_toggle (the_app);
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
    g_debug ("hotkey: the portal answered %u", response);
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
                          G_VARIANT_TYPE ("(o)"), G_DBUS_CALL_FLAGS_NONE, -1, NULL, NULL, NULL);
}

static void
on_activated (GDBusConnection *bus, const char *sender, const char *path, const char *iface,
              const char *signal, GVariant *parameters, gpointer data)
{
  const char *session = NULL, *id = NULL;

  g_variant_get (parameters, "(&o&sta{sv})", &session, &id, NULL, NULL);
  if (g_strcmp0 (session, portal_session) == 0 && g_str_equal (id, SHORTCUT_ID))
    fire ();
}

static void
on_bound (GVariant *results)
{
  g_debug ("hotkey: bound through the portal");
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

static gboolean
portal_start (void)
{
  g_autofree char *token = g_strdup_printf ("flickterm_session_%u", g_random_int ());
  g_autofree char *session_token = g_strdup_printf ("flickterm_%u", g_random_int ());
  GVariantBuilder options;

  portal_bus = g_bus_get_sync (G_BUS_TYPE_SESSION, NULL, NULL);
  if (portal_bus == NULL)
    return FALSE;
  g_variant_builder_init (&options, G_VARIANT_TYPE_VARDICT);
  g_variant_builder_add (&options, "{sv}", "handle_token", g_variant_new_string (token));
  g_variant_builder_add (&options, "{sv}", "session_handle_token", g_variant_new_string (session_token));
  call_with_request ("CreateSession", g_variant_new ("(@a{sv})", g_variant_builder_end (&options)), token, on_session);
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
