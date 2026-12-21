/* SPDX-License-Identifier: GPL-3.0-or-later */
/* A plugin in C, for tests/plugins.py: a bottom panel with a label. */
#include <libpeas.h>

#include "flickterm-plugin.h"

#define HELLO_TYPE_ADDIN (hello_addin_get_type ())
G_DECLARE_FINAL_TYPE (HelloAddin, hello_addin, HELLO, ADDIN, GObject)

struct _HelloAddin
{
  GObject parent_instance;
  GtkWidget *panel;
};

static void hello_addin_iface_init (FlicktermWindowAddinInterface *iface);

G_DEFINE_DYNAMIC_TYPE_EXTENDED (HelloAddin, hello_addin, G_TYPE_OBJECT, G_TYPE_FLAG_FINAL,
                                G_IMPLEMENT_INTERFACE_DYNAMIC (FLICKTERM_TYPE_WINDOW_ADDIN, hello_addin_iface_init))

static void
hello_addin_load (FlicktermWindowAddin *addin, GtkWindow *window)
{
  HelloAddin *self = HELLO_ADDIN (addin);

  self->panel = gtk_label_new ("Hello from C");
  flickterm_window_add_panel (window, self->panel, "Hello", "dialog-information-symbolic", FLICKTERM_PANEL_BOTTOM);
}

static void
hello_addin_unload (FlicktermWindowAddin *addin, GtkWindow *window)
{
  HelloAddin *self = HELLO_ADDIN (addin);

  flickterm_window_remove_panel (window, self->panel);
  self->panel = NULL;
}

static void
hello_addin_iface_init (FlicktermWindowAddinInterface *iface)
{
  iface->load = hello_addin_load;
  iface->unload = hello_addin_unload;
}

static void hello_addin_class_init (HelloAddinClass *klass) {}
static void hello_addin_class_finalize (HelloAddinClass *klass) {}
static void hello_addin_init (HelloAddin *self) {}

G_MODULE_EXPORT void
peas_register_types (PeasObjectModule *module)
{
  hello_addin_register_type (G_TYPE_MODULE (module));
  peas_object_module_register_extension_type (module, FLICKTERM_TYPE_WINDOW_ADDIN, HELLO_TYPE_ADDIN);
}
