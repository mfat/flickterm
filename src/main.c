/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <glib/gi18n.h>

#include "flick-application.h"
#include "flick-bundle.h"
#include "flick-diagnostics.h"

int
main (int argc, char *argv[])
{
  flick_startup_mark ();
  flick_diagnostics_init ();
  flick_bundle_setup ();   /* before GLib reads its environment */

  g_autoptr (FlickApplication) app = flick_application_new ();
  flick_startup_step ("application object created");
  int status = g_application_run (G_APPLICATION (app), argc, argv);
  return status != 0 ? status : flick_application_get_exit_status (app);
}
