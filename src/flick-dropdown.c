/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>

#include "flick-dropdown.h"
#include "flick-window.h"

#ifdef GDK_WINDOWING_X11
# include <gdk/x11/gdkx.h>
# include <X11/Xlib.h>
#endif
#ifdef GDK_WINDOWING_WIN32
# include <gdk/win32/gdkwin32.h>
# include <windows.h>
#endif
#ifdef HAVE_GTK4_LAYER_SHELL
# include <gtk4-layer-shell.h>
#endif

static FlickWindow *dropdown;   /* weak */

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
target_monitor (void)
{
  GListModel *monitors = gdk_display_get_monitors (gdk_display_get_default ());
  GdkMonitor *first = g_list_model_get_n_items (monitors) > 0 ? g_list_model_get_item (monitors, 0) : NULL;

  if (first != NULL)
    g_object_unref (first);   /* the display's list keeps it */
  return first;
}

/* Top of the screen, full width, part of the height. */
static void
place (FlickWindow *window)
{
  GdkMonitor *monitor = target_monitor ();
  GdkRectangle area = { 0, 0, 1280, 800 };
  int height;

  if (monitor != NULL)
    gdk_monitor_get_geometry (monitor, &area);
  height = area.height * height_percent () / 100;
  gtk_window_set_default_size (GTK_WINDOW (window), area.width, height);

#ifdef HAVE_GTK4_LAYER_SHELL
  if (gtk_layer_is_layer_window (GTK_WINDOW (window)))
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
      if (GetMonitorInfoW (MonitorFromWindow (hwnd, MONITOR_DEFAULTTONEAREST), &info))
        SetWindowPos (hwnd, HWND_TOPMOST, info.rcWork.left, info.rcWork.top,
                      info.rcWork.right - info.rcWork.left,
                      (info.rcWork.bottom - info.rcWork.top) * height_percent () / 100, SWP_NOACTIVATE);
      return;
    }
#endif
  (void) surface;   /* Wayland without layer-shell (GNOME), macOS: where the system puts it */
}

static FlickWindow *
create (FlickApplication *app)
{
  g_auto (GStrv) env = g_get_environ ();   /* not "environ": a macro on Windows */
  FlickWindow *window = flick_window_new (app, (const char * const *) env, g_get_home_dir ());

  gtk_window_set_title (GTK_WINDOW (window), _("flickterm (dropdown)"));
  gtk_widget_add_css_class (GTK_WIDGET (window), "dropdown");
#ifdef HAVE_GTK4_LAYER_SHELL
  /* Wayland compositors with layer-shell (KDE, wlroots; not GNOME): a
   * panel along the top edge, above windows. */
  if (gtk_layer_is_supported ())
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
  flick_window_new_tab (window, NULL, NULL);
  g_set_weak_pointer (&dropdown, window);
  return window;
}

void
flick_dropdown_toggle (FlickApplication *app)
{
  if (dropdown == NULL)
    {
      FlickWindow *window = create (app);
      place (window);
      gtk_window_present (GTK_WINDOW (window));
      g_debug ("dropdown: shown (new)");
      return;
    }
  /* In front and focused: put away (it keeps its terminals). Otherwise:
   * bring it back. */
  if (gtk_widget_get_visible (GTK_WIDGET (dropdown)) && gtk_window_is_active (GTK_WINDOW (dropdown)))
    {
      gtk_widget_set_visible (GTK_WIDGET (dropdown), FALSE);
      g_debug ("dropdown: hidden");
    }
  else
    {
      place (dropdown);
      gtk_window_present (GTK_WINDOW (dropdown));
      g_debug ("dropdown: shown");
    }
}

FlickWindow *
flick_dropdown_get_window (void)
{
  return dropdown;
}
