/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include <glib/gi18n.h>

#include "flick-guest.h"
#include "flick-split-drag.h"
#include "flick-window.h"

struct _FlickGuest
{
  AdwBin parent_instance;

  GtkWidget *box;
  GtkWidget *header;
  GtkWidget *title;
  GtkWidget *zoom_button;
  GtkWidget *overlay;  /* holds the plugin's widget */
  GtkWidget *dim;      /* over it while inactive, as over a terminal */
  GtkWidget *widget;   /* the plugin's */
};

G_DEFINE_FINAL_TYPE (FlickGuest, flick_guest, ADW_TYPE_BIN)

enum { SIGNAL_FOCUS_ENTERED, N_SIGNALS };
static guint signals[N_SIGNALS];

static void
on_focus_enter (GtkEventControllerFocus *controller, FlickGuest *self)
{
  g_signal_emit (self, signals[SIGNAL_FOCUS_ENTERED], 0);
}

static void
guest_action (GtkWidget *widget, const char *action_name, GVariant *parameter)
{
  GtkRoot *root = gtk_widget_get_root (widget);

  if (!FLICK_IS_WINDOW (root))
    return;
  if (g_str_equal (action_name, "guest.close"))
    flick_window_close_guest (FLICK_WINDOW (root), FLICK_GUEST (widget));
  else
    flick_window_zoom_guest (FLICK_WINDOW (root), FLICK_GUEST (widget));
}

/* To what the plugin wants focused, not to the header's buttons. */
static gboolean
flick_guest_grab_focus (GtkWidget *widget)
{
  FlickGuest *self = FLICK_GUEST (widget);
  return self->widget != NULL && gtk_widget_grab_focus (self->widget);
}

static void
flick_guest_snapshot (GtkWidget *widget, GtkSnapshot *snapshot)
{
  GTK_WIDGET_CLASS (flick_guest_parent_class)->snapshot (widget, snapshot);
  flick_split_drag_snapshot (widget, snapshot);
}

static void
flick_guest_class_init (FlickGuestClass *klass)
{
  GtkWidgetClass *widget_class = GTK_WIDGET_CLASS (klass);

  widget_class->grab_focus = flick_guest_grab_focus;
  widget_class->snapshot = flick_guest_snapshot;
  signals[SIGNAL_FOCUS_ENTERED] = g_signal_new ("focus-entered", G_TYPE_FROM_CLASS (klass), G_SIGNAL_RUN_LAST,
                                                0, NULL, NULL, NULL, G_TYPE_NONE, 0);
  gtk_widget_class_install_action (widget_class, "guest.close", NULL, guest_action);
  gtk_widget_class_install_action (widget_class, "guest.zoom", NULL, guest_action);
  gtk_widget_class_set_css_name (widget_class, "flick-guest");
}

static GtkWidget *
header_button (FlickGuest *self, const char *icon, const char *action)
{
  GtkWidget *button = gtk_button_new_from_icon_name (icon);

  gtk_actionable_set_action_name (GTK_ACTIONABLE (button), action);
  gtk_widget_add_css_class (button, "flat");
  gtk_widget_set_focus_on_click (button, FALSE);
  gtk_box_append (GTK_BOX (self->header), button);
  return button;
}

static void
flick_guest_init (FlickGuest *self)
{
  GtkEventController *focus = gtk_event_controller_focus_new ();
  GtkWidget *close;

  self->box = gtk_box_new (GTK_ORIENTATION_VERTICAL, 0);
  self->header = gtk_box_new (GTK_ORIENTATION_HORIZONTAL, 2);
  gtk_widget_add_css_class (self->header, "pane-header");
  self->title = gtk_label_new (NULL);
  gtk_label_set_ellipsize (GTK_LABEL (self->title), PANGO_ELLIPSIZE_END);
  gtk_label_set_xalign (GTK_LABEL (self->title), 0.0f);
  gtk_widget_set_hexpand (self->title, TRUE);
  gtk_widget_add_css_class (self->title, "caption");
  gtk_box_append (GTK_BOX (self->header), self->title);
  self->zoom_button = header_button (self, "view-fullscreen-symbolic", "guest.zoom");
  close = header_button (self, "window-close-symbolic", "guest.close");
  gtk_widget_set_tooltip_text (close, _("Close"));
  gtk_widget_add_css_class (close, "circular");
  gtk_box_append (GTK_BOX (self->box), self->header);
  self->dim = gtk_drawing_area_new ();
  gtk_widget_add_css_class (self->dim, "pane-dim");
  gtk_widget_set_can_target (self->dim, FALSE);
  gtk_widget_set_can_focus (self->dim, FALSE);
  self->overlay = gtk_overlay_new ();
  gtk_overlay_add_overlay (GTK_OVERLAY (self->overlay), self->dim);
  gtk_box_append (GTK_BOX (self->box), self->overlay);
  adw_bin_set_child (ADW_BIN (self), self->box);
  flick_split_drag_setup (GTK_WIDGET (self), self->title);

  g_signal_connect (focus, "enter", G_CALLBACK (on_focus_enter), self);
  gtk_widget_add_controller (GTK_WIDGET (self), focus);
}

FlickGuest *
flick_guest_new (GtkWidget  *widget,
                 const char *title)
{
  FlickGuest *self = g_object_new (FLICK_TYPE_GUEST, NULL);

  self->widget = widget;
  gtk_label_set_label (GTK_LABEL (self->title), title);
  gtk_widget_set_vexpand (widget, TRUE);
  gtk_overlay_set_child (GTK_OVERLAY (self->overlay), widget);
  flick_guest_set_state (self, FALSE, FALSE);
  return self;
}

GtkWidget *
flick_guest_get_widget (FlickGuest *self)
{
  return self->widget;
}

const char *
flick_guest_get_title (FlickGuest *self)
{
  return gtk_label_get_label (GTK_LABEL (self->title));
}

GtkWidget *
flick_guest_take_widget (FlickGuest *self)
{
  GtkWidget *widget = g_object_ref (self->widget);

  self->widget = NULL;
  gtk_overlay_set_child (GTK_OVERLAY (self->overlay), NULL);
  return widget;
}

FlickGuest *
flick_guest_of (GtkWidget *widget)
{
  GtkWidget *guest = gtk_widget_get_ancestor (widget, FLICK_TYPE_GUEST);
  return guest != NULL && FLICK_GUEST (guest)->widget == widget ? FLICK_GUEST (guest) : NULL;
}

void
flick_guest_set_state (FlickGuest *self,
                       gboolean    active,
                       gboolean    zoomed)
{
  gtk_widget_set_visible (self->dim, !active && !zoomed);
  if (active)
    gtk_widget_add_css_class (self->header, "active");
  else
    gtk_widget_remove_css_class (self->header, "active");
  gtk_button_set_icon_name (GTK_BUTTON (self->zoom_button), zoomed ? "view-restore-symbolic"
                                                                 : "view-fullscreen-symbolic");
  gtk_widget_set_tooltip_text (self->zoom_button, zoomed ? _("Restore") : _("Maximize"));
}
