/* SPDX-License-Identifier: GPL-3.0-or-later */
/* An example plugin in C: a command, in the palette and the terminals' menu,
 * that types into the active terminal. */
#include <libpeas.h>

#include <flickterm-plugin.h>

#define HELLO_TYPE_ADDIN (hello_addin_get_type ())
G_DECLARE_FINAL_TYPE (HelloAddin, hello_addin, HELLO, ADDIN, GObject)

struct _HelloAddin
{
  GObject parent_instance;
};

static void hello_addin_iface_init (FlicktermWindowAddinInterface *iface);

G_DEFINE_DYNAMIC_TYPE_EXTENDED (HelloAddin, hello_addin, G_TYPE_OBJECT, G_TYPE_FLAG_FINAL,
                                G_IMPLEMENT_INTERFACE_DYNAMIC (FLICKTERM_TYPE_WINDOW_ADDIN, hello_addin_iface_init))

static void
on_hello (FlicktermWindowAddin *addin, gpointer user_data)
{
  GtkWidget *terminal = flickterm_window_get_active_terminal (flickterm_window_addin_get_window (addin));

  if (terminal != NULL)
    flickterm_terminal_run_command (terminal, "echo Hello from C");
}

/* No unload: flickterm takes back what an addin adds with its own functions. */
static void
hello_addin_load (FlicktermWindowAddin *addin, GtkWindow *window)
{
  flickterm_window_addin_add_action (addin, "hello", "Hello from C", NULL, on_hello, NULL, NULL);
  flickterm_window_addin_add_menu_item (addin, FLICKTERM_MENU_TERMINAL, "Hello from C", "hello");
}

static void
hello_addin_iface_init (FlicktermWindowAddinInterface *iface)
{
  iface->load = hello_addin_load;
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
