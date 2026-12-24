/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-path.h"

#include <string.h>

static gboolean
is_slash (char c)
{
  return c == '/' || c == '\\';
}

/* @path after @prefix, whichever slashes it has; NULL if it starts otherwise. */
static const char *
after (const char *path, const char *prefix)
{
  for (; *prefix != '\0'; path++, prefix++)
    if (*prefix == '/' ? !is_slash (*path) : *path != *prefix)
      return NULL;
  return path;
}

char *
flick_path_to_windows (const char *path)
{
  static const char * const mounts[] = { "/cygdrive/", "/mnt/", "/" };
  const char *drive = NULL, *rest = NULL;
  char *windows;

  if (path == NULL)
    return NULL;
  if (g_ascii_isalpha (path[0]) && path[1] == ':' && (path[2] == '\0' || is_slash (path[2])))
    {
      drive = path;
      rest = path + 2;
    }
  for (gsize i = 0; drive == NULL && i < G_N_ELEMENTS (mounts); i++)
    {
      const char *letter = after (path, mounts[i]);
      if (letter != NULL && g_ascii_isalpha (letter[0]) && (letter[1] == '\0' || is_slash (letter[1])))
        {
          drive = letter;
          rest = letter + 1;
        }
    }
  if (drive == NULL)
    return NULL;
  windows = g_strdup_printf ("%c:%s", g_ascii_toupper (*drive), *rest != '\0' ? rest : "\\");
  return g_strdelimit (windows, "/", '\\');
}
