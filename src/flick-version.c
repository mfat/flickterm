/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <string.h>

#include "flick-version.h"

static gboolean
is_version (const char *text)
{
  return strlen (text) < 40 && g_regex_match_simple ("^[0-9]{1,6}(\\.[0-9]{1,6})+$", text, G_REGEX_DOLLAR_ENDONLY, 0);
}

char *
flick_version_of_release (const char *url)
{
  const char *tag = strstr (url, "/releases/tag/v");

  if (tag == NULL)
    return NULL;
  tag += strlen ("/releases/tag/v");
  return is_version (tag) ? g_strdup (tag) : NULL;
}

char *
flick_version_redirect (const char *headers)
{
  g_auto (GStrv) lines = g_strsplit (headers, "\n", -1);

  for (char **line = lines; *line != NULL; line++)
    if (g_ascii_strncasecmp (*line, "location:", strlen ("location:")) == 0)
      return g_strstrip (g_strdup (*line + strlen ("location:")));
  return NULL;
}

gboolean
flick_version_is_newer (const char *version, const char *than)
{
  g_auto (GStrv) a = NULL;
  g_auto (GStrv) b = NULL;

  if (!is_version (version) || !is_version (than))
    return FALSE;
  a = g_strsplit (version, ".", -1);
  b = g_strsplit (than, ".", -1);
  for (guint i = 0, more_a = TRUE, more_b = TRUE; more_a || more_b; i++)
    {
      guint64 x, y;

      more_a = more_a && a[i] != NULL;
      more_b = more_b && b[i] != NULL;
      x = more_a ? g_ascii_strtoull (a[i], NULL, 10) : 0;
      y = more_b ? g_ascii_strtoull (b[i], NULL, 10) : 0;
      if (x != y)
        return x > y;
    }
  return FALSE;
}
