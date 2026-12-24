/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include "flick-slide.h"

#ifdef GDK_WINDOWING_X11
# include <gdk/x11/gdkx.h>
#endif
#ifdef HAVE_XSHAPE
# include <X11/Xlib.h>
# include <X11/extensions/shape.h>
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
#ifdef HAVE_KDE_SLIDE
# include "kde-slide-client-protocol.h"
#endif

#define DURATION_US (200 * 1000)
/* A frame that took longer counts as this: a slow first one (the terminal's
 * start) does not swallow the slide. */
#define LONGEST_FRAME_US (34 * 1000)
/* Before the first step, on desktops that animate or move a new window
 * themselves (GNOME zooms it, X11 window managers and GTK on Windows place
 * it): that happens while there is nothing to see yet. */
#define HOLD_US (80 * 1000)
/* No frames come for a window that nobody can see: finish regardless. */
#define GIVE_UP_MS 1000
/* Frames without the terminal before a see-through window goes: a desktop
 * that animates that would still show what the last one had. */
#define EMPTY_FRAMES 1

typedef enum { VIA_NOTHING, VIA_CONTENT, VIA_SHAPE, VIA_MARGIN, VIA_KWIN } Method;

typedef struct {
  FlickWindow *window;   /* its owner */
  Method method;
  double at;             /* 0: away, 1: all there; linear in time */
  gboolean opening;      /* where it is heading */
  int empty_frames;      /* drawn since it was all gone */
  gint64 hold;           /* left before the first step */
  gint64 last_frame;     /* 0 before the first */
  guint tick_id;
  guint give_up_id;
#ifdef HAVE_KDE_SLIDE
  struct org_kde_kwin_slide *kwin;
#endif
} Slide;

static Slide *
get_slide (FlickWindow *window)
{
  return g_object_get_data (G_OBJECT (window), "flick-slide");
}

static gboolean
animations_enabled (FlickWindow *window)
{
  GtkSettings *settings = gtk_widget_get_settings (GTK_WIDGET (window));
  gboolean enabled = TRUE;

  g_object_get (settings, "gtk-enable-animations", &enabled, NULL);
  /* GTK 4.22; what macOS's own setting ends up in. */
  if (g_object_class_find_property (G_OBJECT_GET_CLASS (settings), "gtk-interface-reduced-motion") != NULL)
    {
      int reduced = 0;
      g_object_get (settings, "gtk-interface-reduced-motion", &reduced, NULL);
      enabled = enabled && reduced == 0;
    }
#ifdef GDK_WINDOWING_WIN32
  {
    BOOL client_area = TRUE;
    if (SystemParametersInfoW (SPI_GETCLIENTAREAANIMATION, 0, &client_area, 0))
      enabled = enabled && client_area;
  }
#endif
  return enabled;
}

/* ---------------------------------------------- KWin */

#ifdef HAVE_KDE_SLIDE
static void
on_global (void *data, struct wl_registry *registry, uint32_t name, const char *interface, uint32_t version)
{
  struct org_kde_kwin_slide_manager **manager = data;

  if (*manager == NULL && g_str_equal (interface, org_kde_kwin_slide_manager_interface.name))
    *manager = wl_registry_bind (registry, name, &org_kde_kwin_slide_manager_interface, 1);
}

static void
on_global_remove (void *data, struct wl_registry *registry, uint32_t name)
{
}

/* NULL where the compositor has none: not KDE, or its effect is off. Asked
 * once, on a queue of its own so that GTK's events wait their turn. */
static struct org_kde_kwin_slide_manager *
kwin_manager (void)
{
  static const struct wl_registry_listener listener = { on_global, on_global_remove };
  static struct org_kde_kwin_slide_manager *manager;
  static gboolean asked;
  GdkDisplay *gdk = gdk_display_get_default ();
  struct wl_display *display, *wrapper;
  struct wl_event_queue *queue;
  struct wl_registry *registry;

  if (asked || !GDK_IS_WAYLAND_DISPLAY (gdk))
    return manager;
  asked = TRUE;
  display = gdk_wayland_display_get_wl_display (gdk);
  queue = wl_display_create_queue (display);
  wrapper = wl_proxy_create_wrapper (display);
  wl_proxy_set_queue ((struct wl_proxy *) wrapper, queue);
  registry = wl_display_get_registry (wrapper);
  wl_proxy_wrapper_destroy (wrapper);
  wl_registry_add_listener (registry, &listener, &manager);
  wl_display_roundtrip_queue (display, queue);
  /* It has no events, and must not outlive its queue. */
  if (manager != NULL)
    wl_proxy_set_queue ((struct wl_proxy *) manager, NULL);
  wl_registry_destroy (registry);
  wl_event_queue_destroy (queue);
  return manager;
}

/* For the surface's next appearance and disappearance. */
static void
tell_kwin (Slide *slide)
{
  GdkSurface *surface = gtk_native_get_surface (GTK_NATIVE (slide->window));
  struct wl_surface *wl_surface = surface != NULL ? gdk_wayland_surface_get_wl_surface (surface) : NULL;

  g_clear_pointer (&slide->kwin, org_kde_kwin_slide_release);
  if (wl_surface == NULL)
    return;
  if (!animations_enabled (slide->window))
    {
      org_kde_kwin_slide_manager_unset (kwin_manager (), wl_surface);
      return;
    }
  slide->kwin = org_kde_kwin_slide_manager_create (kwin_manager (), wl_surface);
  org_kde_kwin_slide_set_location (slide->kwin, ORG_KDE_KWIN_SLIDE_LOCATION_TOP);
  org_kde_kwin_slide_commit (slide->kwin);
}
#endif

/* ---------------------------------------------- one step */

static Method
find_method (FlickWindow *window)
{
  GdkDisplay *display = gtk_widget_get_display (GTK_WIDGET (window));

  if (flick_window_can_slide (window))
    return VIA_CONTENT;
#ifdef HAVE_GTK4_LAYER_SHELL
  if (gtk_layer_is_layer_window (GTK_WINDOW (window)))
    {
# ifdef HAVE_KDE_SLIDE
      if (kwin_manager () != NULL)
        return VIA_KWIN;
# endif
      return VIA_MARGIN;
    }
#endif
#ifdef HAVE_XSHAPE
  if (GDK_IS_X11_DISPLAY (display))
    {
      int event_base, error_base;
      G_GNUC_BEGIN_IGNORE_DEPRECATIONS
      if (XShapeQueryExtension (gdk_x11_display_get_xdisplay (display), &event_base, &error_base))
        return VIA_SHAPE;
      G_GNUC_END_IGNORE_DEPRECATIONS
    }
#endif
#ifdef GDK_WINDOWING_WIN32
  if (GDK_IS_WIN32_DISPLAY (display))
    return VIA_SHAPE;
#endif
  (void) display;
  return VIA_NOTHING;
}

/* Fast at first, then settling; the same curve backwards on the way up. */
static double
ease (double t)
{
  return 1 - (1 - t) * (1 - t) * (1 - t);
}

#ifdef HAVE_XSHAPE
static void
shape_x11 (GdkSurface *surface, double part)
{
  G_GNUC_BEGIN_IGNORE_DEPRECATIONS
  Display *display = gdk_x11_display_get_xdisplay (gdk_surface_get_display (surface));
  Window xid = gdk_x11_surface_get_xid (surface);
  Window root;
  int x, y;
  unsigned int width, height, border, depth;

  if (part >= 1)
    XShapeCombineMask (display, xid, ShapeBounding, 0, 0, None, ShapeSet);
  else if (XGetGeometry (display, xid, &root, &x, &y, &width, &height, &border, &depth))
    {
      /* Never nothing: a window that is all hidden may get no frames. */
      XRectangle top = { 0, 0, (unsigned short) width, (unsigned short) MAX (1, height * part) };
      XShapeCombineRectangles (display, xid, ShapeBounding, 0, 0, &top, 1, ShapeSet, YXBanded);
    }
  G_GNUC_END_IGNORE_DEPRECATIONS
}
#endif

#ifdef GDK_WINDOWING_WIN32
static void
shape_win32 (GdkSurface *surface, double part)
{
  HWND hwnd = gdk_win32_surface_get_handle (surface);
  RECT area;

  if (part >= 1)
    SetWindowRgn (hwnd, NULL, TRUE);
  else if (GetWindowRect (hwnd, &area))
    /* The system owns the region from here. */
    SetWindowRgn (hwnd, CreateRectRgn (0, 0, area.right - area.left,
                                       MAX (1, (int) ((area.bottom - area.top) * part))), TRUE);
}
#endif

static void
apply (Slide *slide)
{
  GdkSurface *surface = gtk_native_get_surface (GTK_NATIVE (slide->window));
  double part = ease (slide->at);

  switch (slide->method)
    {
    case VIA_CONTENT:
      flick_window_set_slide (slide->window, part);
      break;
    case VIA_SHAPE:
      if (surface == NULL)
        break;
#ifdef HAVE_XSHAPE
      if (GDK_IS_X11_SURFACE (surface))
        shape_x11 (surface, part);
#endif
#ifdef GDK_WINDOWING_WIN32
      if (GDK_IS_WIN32_SURFACE (surface))
        shape_win32 (surface, part);
#endif
      break;
    case VIA_MARGIN:
#ifdef HAVE_GTK4_LAYER_SHELL
      {
        int height = 0;
        gtk_widget_get_size_request (GTK_WIDGET (slide->window), NULL, &height);
        /* A line stays on screen: no frames come for a panel off it. */
        gtk_layer_set_margin (GTK_WINDOW (slide->window), GTK_LAYER_SHELL_EDGE_TOP,
                              part >= 1 ? 0 : -MIN (height - 1, (int) (height * (1 - part))));
      }
#endif
      break;
    case VIA_KWIN:
    case VIA_NOTHING:
      break;
    }
}

/* ---------------------------------------------- the slide */

static void
stop (Slide *slide)
{
  if (slide->tick_id != 0)
    gtk_widget_remove_tick_callback (GTK_WIDGET (slide->window), slide->tick_id);
  slide->tick_id = 0;
  g_clear_handle_id (&slide->give_up_id, g_source_remove);
}

static void
finish (Slide *slide)
{
  stop (slide);
  slide->at = slide->opening ? 1 : 0;
  apply (slide);
  g_debug ("dropdown: slid %s", slide->opening ? "down" : "up");
  if (!slide->opening)
    gtk_widget_set_visible (GTK_WIDGET (slide->window), FALSE);
}

static gboolean
on_tick (GtkWidget *widget, GdkFrameClock *clock, gpointer data)
{
  Slide *slide = data;
  gint64 now = gdk_frame_clock_get_frame_time (clock);
  gint64 passed = slide->last_frame == 0 ? 0 : CLAMP (now - slide->last_frame, 0, LONGEST_FRAME_US);

  slide->last_frame = now;
  if (slide->hold > 0)
    {
      slide->hold -= passed;
      return G_SOURCE_CONTINUE;
    }
  slide->at += (slide->opening ? 1.0 : -1.0) * passed / DURATION_US;
  if (slide->at <= 0 || slide->at >= 1)
    {
      if (slide->opening ? slide->at >= 1
                         : slide->at <= 0 && (slide->method != VIA_CONTENT || slide->empty_frames++ >= EMPTY_FRAMES))
        {
          finish (slide);
          return G_SOURCE_REMOVE;
        }
      slide->at = CLAMP (slide->at, 0, 1);
    }
  apply (slide);
  return G_SOURCE_CONTINUE;
}

static gboolean
on_give_up (gpointer data)
{
  Slide *slide = data;

  slide->give_up_id = 0;
  finish (slide);
  return G_SOURCE_REMOVE;
}

static void
start (Slide *slide, gboolean opening)
{
  slide->opening = opening;
  slide->empty_frames = 0;
  if (slide->method == VIA_NOTHING || slide->method == VIA_KWIN || !animations_enabled (slide->window))
    {
      finish (slide);
      return;
    }
  g_clear_handle_id (&slide->give_up_id, g_source_remove);
  slide->give_up_id = g_timeout_add (GIVE_UP_MS, on_give_up, slide);
  if (slide->tick_id == 0)
    {
      slide->last_frame = 0;
      slide->tick_id = gtk_widget_add_tick_callback (GTK_WIDGET (slide->window), on_tick, slide, NULL);
    }
}

/* However it came to be shown (the hotkey, a notification's click). */
static void
on_map (GtkWidget *widget, Slide *slide)
{
#ifdef HAVE_KDE_SLIDE
  if (slide->method == VIA_KWIN)
    tell_kwin (slide);
#endif
  slide->hold = 0;
#ifndef __APPLE__
  if (slide->method == VIA_CONTENT || slide->method == VIA_SHAPE)
    slide->hold = HOLD_US;
#endif
  start (slide, TRUE);
}

static void
on_unmap (GtkWidget *widget, Slide *slide)
{
  stop (slide);
  slide->opening = FALSE;
  slide->at = 0;
}

static void
slide_free (gpointer data)
{
  Slide *slide = data;

  g_clear_handle_id (&slide->give_up_id, g_source_remove);
#ifdef HAVE_KDE_SLIDE
  g_clear_pointer (&slide->kwin, org_kde_kwin_slide_release);
#endif
  g_free (slide);
}

void
flick_slide_setup (FlickWindow *window)
{
  Slide *slide = g_new0 (Slide, 1);

  slide->window = window;
  slide->method = find_method (window);
  g_object_set_data_full (G_OBJECT (window), "flick-slide", slide, slide_free);
  g_signal_connect (window, "map", G_CALLBACK (on_map), slide);
  g_signal_connect (window, "unmap", G_CALLBACK (on_unmap), slide);
  g_debug ("dropdown: slides by method %d", slide->method);
}

void
flick_slide_prepare (FlickWindow *window)
{
  Slide *slide = get_slide (window);

  if (slide == NULL || gtk_widget_get_mapped (GTK_WIDGET (window)))
    return;
  slide->at = animations_enabled (window) ? 0 : 1;
  apply (slide);
}

void
flick_slide_hide (FlickWindow *window)
{
  Slide *slide = get_slide (window);

  if (slide != NULL && gtk_widget_get_mapped (GTK_WIDGET (window)))
    start (slide, FALSE);
  else
    gtk_widget_set_visible (GTK_WIDGET (window), FALSE);
}

gboolean
flick_slide_turn_back (FlickWindow *window)
{
  Slide *slide = get_slide (window);

  if (slide == NULL || slide->tick_id == 0 || slide->opening)
    return FALSE;
  start (slide, TRUE);
  return TRUE;
}

gboolean
flick_slide_is_opening (FlickWindow *window)
{
  Slide *slide = get_slide (window);

  return slide != NULL && slide->tick_id != 0 && slide->opening;
}
