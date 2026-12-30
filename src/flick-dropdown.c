/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>

#include "flick-dropdown.h"
#include "flick-shortcuts.h"
#include "flick-slide.h"
#include "flick-window.h"

#ifdef GDK_WINDOWING_X11
# include <gdk/x11/gdkx.h>
# include <X11/Xlib.h>
#endif
#ifdef GDK_WINDOWING_WIN32
# include <gdk/win32/gdkwin32.h>
# include <windows.h>
#endif
#ifdef GDK_WINDOWING_WAYLAND
# include <gdk/wayland/gdkwayland.h>
#endif
#ifdef HAVE_GTK4_LAYER_SHELL
# include <gtk4-layer-shell.h>
#endif
#ifdef __APPLE__
# include "flick-macos.h"
#endif

static FlickWindow *dropdown;   /* weak */
static gboolean overlay;        /* Wayland without layer-shell: see flick_window_set_overlay() */

static GSettings *
app_settings (void)
{
  GApplication *app = g_application_get_default ();
  return FLICK_IS_APPLICATION (app) ? flick_application_get_settings (FLICK_APPLICATION (app)) : NULL;
}

static int
height_percent (void)
{
  GSettings *settings = app_settings ();
  return settings != NULL ? (int) g_settings_get_uint (settings, "dropdown-height") : 45;
}

/* The monitor the dropdown belongs on: the one with the pointer if GDK can
 * tell (X11), else the first. */
static GdkMonitor *
target_monitor (GdkDisplay *display)
{
  GListModel *monitors = gdk_display_get_monitors (display);
  GdkMonitor *first = g_list_model_get_n_items (monitors) > 0 ? g_list_model_get_item (monitors, 0) : NULL;

  if (first != NULL)
    g_object_unref (first);   /* the display's list keeps it */
  return first;
}

#ifdef HAVE_GTK4_LAYER_SHELL
/* On X11 the library would complain about being asked. */
static gboolean
has_layer_shell (void)
{
# ifdef GDK_WINDOWING_WAYLAND
  return GDK_IS_WAYLAND_DISPLAY (gdk_display_get_default ()) && gtk_layer_is_supported ();
# else
  return FALSE;
# endif
}
#endif

/* Top of the screen, full width, part of the height. */
static void
place (FlickWindow *window)
{
  GdkMonitor *monitor = target_monitor (gtk_widget_get_display (GTK_WIDGET (window)));
  GdkRectangle area = { 0, 0, 1280, 800 };
  int height;

  if (monitor != NULL)
    gdk_monitor_get_geometry (monitor, &area);
  height = area.height * height_percent () / 100;
  g_debug ("dropdown: place at %d,%d %dx%d", area.x, area.y, area.width, height);
  if (overlay)
    {
      /* Maximized (not full screen: GNOME draws nothing under a full-screen
       * window, so its see-through part would be black); the terminals
       * take the top part of the work area. */
      flick_window_set_overlay (window, height);
      gtk_window_maximize (GTK_WINDOW (window));
      return;
    }
  gtk_window_set_default_size (GTK_WINDOW (window), area.width, height);

#ifdef HAVE_GTK4_LAYER_SHELL
  if (has_layer_shell () && gtk_layer_is_layer_window (GTK_WINDOW (window)))
    {
      gtk_layer_set_monitor (GTK_WINDOW (window), monitor);
      gtk_widget_set_size_request (GTK_WIDGET (window), -1, height);
      return;
    }
#endif
  if (!gtk_widget_get_realized (GTK_WIDGET (window)))
    gtk_widget_realize (GTK_WIDGET (window));
  GdkSurface *surface = gtk_native_get_surface (GTK_NATIVE (window));
#ifdef GDK_WINDOWING_X11
  if (GDK_IS_X11_SURFACE (surface))
    {
      /* GTK has deprecated its X11 backend's API; it is still the way to
       * place an X11 window. */
      G_GNUC_BEGIN_IGNORE_DEPRECATIONS
      Display *xdisplay = gdk_x11_display_get_xdisplay (gdk_surface_get_display (surface));
      XMoveResizeWindow (xdisplay, gdk_x11_surface_get_xid (surface), area.x, area.y, area.width, height);
      G_GNUC_END_IGNORE_DEPRECATIONS
      return;
    }
#endif
#ifdef GDK_WINDOWING_WIN32
  if (GDK_IS_WIN32_SURFACE (surface))
    {
      HWND hwnd = gdk_win32_surface_get_handle (surface);
      MONITORINFO info = { .cbSize = sizeof info };
      /* GTK keeps an invisible border around the window, once it is shown. */
      double left = 0, top = 0;
      gtk_native_get_surface_transform (GTK_NATIVE (window), &left, &top);
      int scale = gdk_surface_get_scale_factor (surface);
      int dx = (int) left * scale, dy = (int) top * scale;
      if (GetMonitorInfoW (MonitorFromWindow (hwnd, MONITOR_DEFAULTTONEAREST), &info))
        {
          /* Of the work area, without the taskbar, and told to GTK too, or
           * it would resize the window each time it is shown. */
          int full_width = info.rcWork.right - info.rcWork.left;
          int part_height = (info.rcWork.bottom - info.rcWork.top) * height_percent () / 100;
          gtk_window_set_default_size (GTK_WINDOW (window), full_width / scale, part_height / scale);
          SetWindowPos (hwnd, HWND_TOPMOST, info.rcWork.left - dx, info.rcWork.top - dy,
                        full_width + 2 * dx, part_height + 2 * dy, SWP_NOACTIVATE);
        }
      return;
    }
#endif
#ifdef __APPLE__
  flick_macos_place_dropdown (surface, height_percent ());
  return;
#endif
  (void) surface;
}

#if defined(GDK_WINDOWING_WAYLAND) && defined(GDK_WINDOWING_X11)
/* XWayland, for "xwayland" placement: a second display, styled like the
 * first. NULL when there is none. */
static GdkDisplay *
xwayland_display (void)
{
  static GdkDisplay *display;
  static gboolean tried;
  const char *name = g_getenv ("DISPLAY");

  if (tried)
    return display;
  tried = TRUE;
  if (name == NULL || *name == '\0')
    return NULL;
  display = gdk_display_open (name);
  if (display != NULL && !GDK_IS_X11_DISPLAY (display))
    {
      gdk_display_close (display);
      display = NULL;
    }
  if (display != NULL)
    flick_application_style_display (display);
  g_debug ("dropdown: XWayland display %s", display != NULL ? "open" : "unavailable");
  return display;
}
#endif

/* Wayland with nothing that lets us place a window: GNOME's. */
static gboolean
unplaceable_wayland (void)
{
#ifdef GDK_WINDOWING_WAYLAND
  if (!GDK_IS_WAYLAND_DISPLAY (gdk_display_get_default ()))
    return FALSE;
# ifdef HAVE_GTK4_LAYER_SHELL
  if (has_layer_shell ())
    return FALSE;
# endif
  return TRUE;
#else
  return FALSE;
#endif
}

#if defined(GDK_WINDOWING_X11) || defined(GDK_WINDOWING_WIN32)
/* A window manager (GNOME's on XWayland, any on X11) places a new window
 * itself, and so does GTK on Windows: move it again once it is on screen,
 * before it slides in (flick-slide.c). */
static gboolean
place_again (gpointer data)
{
  FlickWindow *window = data;
  GdkSurface *surface = gtk_native_get_surface (GTK_NATIVE (window));
  gboolean ours = FALSE;
# ifdef GDK_WINDOWING_X11
  ours = ours || (surface != NULL && GDK_IS_X11_SURFACE (surface));
# endif
# ifdef GDK_WINDOWING_WIN32
  ours = ours || (surface != NULL && GDK_IS_WIN32_SURFACE (surface));
# endif
  if (ours && gtk_widget_get_visible (GTK_WIDGET (window)))
    place (window);
  return G_SOURCE_REMOVE;
}

static void
on_mapped (GtkWidget *widget, gpointer data)
{
  g_timeout_add_full (G_PRIORITY_DEFAULT, 50, place_again, g_object_ref (widget), g_object_unref);
}
#endif

/* The hotkey's own key never reaches the dropdown's terminals: the desktop
 * takes it everywhere anyway, and XWayland can miss its release when the
 * dropdown takes the focus mid-press and then repeat it ("~~~~"). */
static gboolean
on_key (GtkEventControllerKey *controller, guint keyval, guint keycode, GdkModifierType state, gpointer data)
{
  GSettings *settings = app_settings ();
  g_autofree char *accel = NULL;
  guint hot_keyval = 0;
  GdkModifierType hot_mods = 0;

  if (settings == NULL || !g_settings_get_boolean (settings, "dropdown-hotkey"))
    return GDK_EVENT_PROPAGATE;
  accel = g_settings_get_string (settings, "dropdown-shortcut");
  if (!gtk_accelerator_parse (accel, &hot_keyval, &hot_mods) || hot_keyval == 0)
    return GDK_EVENT_PROPAGATE;
  hot_keyval = gdk_keyval_to_lower (hot_keyval);
  if ((gdk_keyval_to_lower (keyval) == hot_keyval
       || gdk_keyval_to_lower (flick_shortcuts_latin_keyval (gtk_widget_get_display (gtk_event_controller_get_widget (
            GTK_EVENT_CONTROLLER (controller))), keyval, keycode)) == hot_keyval)
      && (state & gtk_accelerator_get_default_mod_mask ()) == hot_mods)
    {
      g_debug ("dropdown: its hotkey's key ignored");
      return GDK_EVENT_STOP;
    }
  return GDK_EVENT_PROPAGATE;
}

static FlickWindow *
create (FlickApplication *app)
{
  g_auto (GStrv) env = g_get_environ ();   /* not "environ": a macro on Windows */
  FlickWindow *window = flick_window_new (app, (const char * const *) env, g_get_home_dir ());
  GSettings *settings = app_settings ();
  g_autofree char *placement = settings != NULL ? g_settings_get_string (settings, "dropdown-wayland-placement")
                                                : g_strdup ("overlay");

  overlay = FALSE;
  if (unplaceable_wayland ())
    {
#if defined(GDK_WINDOWING_WAYLAND) && defined(GDK_WINDOWING_X11)
      GdkDisplay *x11 = g_str_equal (placement, "xwayland") ? xwayland_display () : NULL;
      if (x11 != NULL)
        gtk_window_set_display (GTK_WINDOW (window), x11);
      else
#endif
        overlay = TRUE;
      g_debug ("dropdown: Wayland without layer-shell: %s", overlay ? "overlay" : "XWayland");
    }

  gtk_window_set_title (GTK_WINDOW (window), _("Flickterm (dropdown)"));
  flick_window_set_dropdown (window);
#ifdef HAVE_GTK4_LAYER_SHELL
  /* Wayland compositors with layer-shell (KDE, wlroots; not GNOME): a
   * panel along the top edge, above windows. */
  if (has_layer_shell ())
    {
      gtk_layer_init_for_window (GTK_WINDOW (window));
      gtk_layer_set_namespace (GTK_WINDOW (window), "flickterm-dropdown");
      gtk_layer_set_layer (GTK_WINDOW (window), GTK_LAYER_SHELL_LAYER_TOP);
      gtk_layer_set_anchor (GTK_WINDOW (window), GTK_LAYER_SHELL_EDGE_TOP, TRUE);
      gtk_layer_set_anchor (GTK_WINDOW (window), GTK_LAYER_SHELL_EDGE_LEFT, TRUE);
      gtk_layer_set_anchor (GTK_WINDOW (window), GTK_LAYER_SHELL_EDGE_RIGHT, TRUE);
      gtk_layer_set_keyboard_mode (GTK_WINDOW (window), GTK_LAYER_SHELL_KEYBOARD_MODE_ON_DEMAND);
    }
#endif
#if defined(GDK_WINDOWING_X11) || defined(GDK_WINDOWING_WIN32)
  g_signal_connect (window, "map", G_CALLBACK (on_mapped), NULL);
#endif
  {
    GtkEventController *keys = gtk_event_controller_key_new ();
    gtk_event_controller_set_propagation_phase (keys, GTK_PHASE_CAPTURE);
    g_signal_connect (keys, "key-pressed", G_CALLBACK (on_key), NULL);
    gtk_widget_add_controller (GTK_WIDGET (window), keys);
  }
  /* Before there is a terminal: these take the window's content out and put
   * it back, and the focus would go to the first header button. */
  if (overlay)
    flick_window_set_overlay (window, 0);   /* place() has the height */
#ifdef __APPLE__
  flick_window_allow_slide (window);
#endif
  flick_window_new_tab (window, NULL, NULL);
  flick_slide_setup (window);
  g_set_weak_pointer (&dropdown, window);
  return window;
}

void
flick_dropdown_toggle (FlickApplication *app)
{
  flick_dropdown_toggle_with_token (app, NULL);
}

/* @token: the desktop's permission to take the focus (Wayland's
 * xdg-activation, which the hotkey portal hands over), or NULL. */
void
flick_dropdown_toggle_with_token (FlickApplication *app,
                                  const char       *token)
{
  if (dropdown == NULL)
    {
      FlickWindow *window = create (app);
      place (window);
      flick_slide_prepare (window);
      if (token != NULL)
        gtk_window_set_startup_id (GTK_WINDOW (window), token);
      gtk_window_present (GTK_WINDOW (window));
      g_debug ("dropdown: shown (new)");
      return;
    }
  /* On its way up: down again. In front and focused, or on its way down:
   * put away (it keeps its terminals). Otherwise: bring it back. */
  if (flick_slide_turn_back (dropdown))
    g_debug ("dropdown: shown (turned back)");
  else if (gtk_widget_get_visible (GTK_WIDGET (dropdown))
           && (gtk_window_is_active (GTK_WINDOW (dropdown)) || flick_slide_is_opening (dropdown)))
    {
      flick_slide_hide (dropdown);
      g_debug ("dropdown: hidden");
    }
  else
    {
      place (dropdown);
      flick_slide_prepare (dropdown);
      if (token != NULL)
        gtk_window_set_startup_id (GTK_WINDOW (dropdown), token);
      gtk_window_present (GTK_WINDOW (dropdown));
      g_debug ("dropdown: shown");
    }
}

FlickWindow *
flick_dropdown_get_window (void)
{
  return dropdown;
}
