/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>

#include <glib/gi18n.h>

#include "flick-application.h"

int
main (int argc, char *argv[])
{
  flick_startup_mark ();

  /* "-e COMMAND ARGS..." (the x-terminal-emulator convention) means the same
   * as "-- COMMAND ARGS...": everything after it is the command. */
  for (int i = 1; i < argc; i++)
    {
      if (strcmp (argv[i], "--") == 0)
        break;
      if (strcmp (argv[i], "-e") == 0)
        {
          argv[i] = (char *) "--";
          break;
        }
    }

  g_autoptr (FlickApplication) app = flick_application_new ();
  int status = g_application_run (G_APPLICATION (app), argc, argv);
  return status != 0 ? status : flick_application_get_exit_status (app);
}
