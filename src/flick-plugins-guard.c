/* SPDX-License-Identifier: GPL-3.0-or-later */
/* flock(): hidden by strict C11. */
#ifndef _WIN32
# define _DEFAULT_SOURCE 1
# define _DARWIN_C_SOURCE 1
#endif

#include "flick-plugins-guard.h"

#include <fcntl.h>
#include <glib/gstdio.h>

#ifdef G_OS_WIN32
# include <io.h>
# include <windows.h>
#else
# include <sys/file.h>
# include <unistd.h>
#endif

static int held = -1;   /* the file, while this process loads plugins */

/* The file, for this process alone, or -1: another has it, or it cannot be
 * made. The system lets go of it when the process ends, however it does. */
static int
take (void)
{
  g_autofree char *dir = g_build_filename (g_get_user_state_dir (), "flickterm", NULL);
  g_autofree char *path = g_build_filename (dir, "loading-plugins", NULL);

  if (g_mkdir_with_parents (dir, 0700) != 0)
    return -1;
#ifdef G_OS_WIN32
  g_autofree gunichar2 *wide = g_utf8_to_utf16 (path, -1, NULL, NULL, NULL);
  HANDLE handle = wide != NULL ? CreateFileW (wide, GENERIC_READ | GENERIC_WRITE, 0 /* not shared */, NULL,
                                              OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL)
                               : INVALID_HANDLE_VALUE;
  if (handle == INVALID_HANDLE_VALUE)
    return -1;
  int file = _open_osfhandle ((intptr_t) handle, _O_RDWR | _O_BINARY);
  if (file < 0)
    CloseHandle (handle);
  return file;
#else
  int file = g_open (path, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
  if (file >= 0 && flock (file, LOCK_EX | LOCK_NB) != 0)
    {
      close (file);
      return -1;
    }
  return file;
#endif
}

static void
empty (int file)
{
#ifdef G_OS_WIN32
  if (_chsize (file, 0) != 0)
#else
  if (ftruncate (file, 0) != 0)
#endif
    g_message ("plugins: cannot note that they are loaded");
}

gboolean
flick_plugins_guard_tripped (void)
{
  int file = held < 0 ? take () : -1;
  gboolean tripped = file >= 0 && lseek (file, 0, SEEK_END) > 0;

  if (file >= 0)
    close (file);
  return tripped;
}

void
flick_plugins_guard_begin (void)
{
  if (held >= 0 || (held = take ()) < 0)
    return;
  empty (held);
  if (write (held, "loading\n", 8) != 8)
    g_message ("plugins: cannot note that they are being loaded");
}

void
flick_plugins_guard_end (void)
{
  if (held < 0)
    return;
  empty (held);
  close (held);
  held = -1;
}

void
flick_plugins_guard_reset (void)
{
  if (!flick_plugins_guard_tripped ())
    return;
  flick_plugins_guard_begin ();
  flick_plugins_guard_end ();
}
