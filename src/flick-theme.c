/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-theme.h"
#include "flickterm-resources.h"

#include <gio/gio.h>
#include <string.h>

#define BUNDLED "/io/github/mfat/flickterm/themes.txt"

static gboolean
parse_color (const char *text, GdkRGBA *color)
{
  g_autofree char *with_hash = NULL;

  /* Ghostty takes "#rrggbb" or "rrggbb" (and names, which GDK knows too). */
  if (g_ascii_isxdigit (text[0]) && strlen (text) == 6)
    text = with_hash = g_strconcat ("#", text, NULL);
  return gdk_rgba_parse (color, text);
}

FlickTheme *
flick_theme_parse (const char *name,
                   const char *text,
                   gssize      length)
{
  FlickTheme *theme = g_new0 (FlickTheme, 1);
  g_autofree char *copy = g_strndup (text, length < 0 ? strlen (text) : (gsize) length);
  g_auto (GStrv) lines = g_strsplit (copy, "\n", -1);

  theme->name = g_strdup (name);
  for (char **line = lines; *line != NULL; line++)
    {
      char *equals = strchr (*line, '=');
      if (equals == NULL || g_str_has_prefix (g_strstrip (*line), "#"))
        continue;
      *equals = '\0';
      g_autofree char *key = g_strstrip (g_strdup (*line));
      g_autofree char *value = g_strstrip (g_strdup (equals + 1));

      if (g_str_equal (key, "foreground"))
        theme->has_foreground = parse_color (value, &theme->foreground);
      else if (g_str_equal (key, "background"))
        theme->has_background = parse_color (value, &theme->background);
      else if (g_str_equal (key, "cursor-color"))
        theme->has_cursor = parse_color (value, &theme->cursor);
      else if (g_str_equal (key, "palette"))
        {
          /* "N=#rrggbb": the split above took the first '=' only. */
          char *inner = strchr (value, '=');
          char *end = NULL;
          guint64 index;

          if (inner == NULL)
            continue;
          *inner = '\0';
          index = g_ascii_strtoull (value, &end, 10);
          if (end == value || index > 255 || !parse_color (g_strstrip (inner + 1), &theme->palette[index]))
            continue;
          theme->palette_size = MAX (theme->palette_size, index + 1);
        }
    }
  return theme;
}

void
flick_theme_free (FlickTheme *theme)
{
  if (theme == NULL)
    return;
  g_free (theme->name);
  g_free (theme);
}

gboolean
flick_theme_is_dark (const FlickTheme *theme)
{
  const GdkRGBA *bg = &theme->background;
  return theme->has_background && 0.2126 * bg->red + 0.7152 * bg->green + 0.0722 * bg->blue < 0.5;
}

static const char * const *
user_dirs (void)
{
  static char *dirs[3];

  if (dirs[0] == NULL)
    {
      dirs[0] = g_build_filename (g_get_user_config_dir (), "flickterm", "themes", NULL);
      dirs[1] = g_build_filename (g_get_user_config_dir (), "ghostty", "themes", NULL);
    }
  return (const char * const *) dirs;
}

static GBytes *
bundled (void)
{
  static GBytes *bytes;

  if (bytes == NULL)
    {
      flickterm_register_resource ();
      bytes = g_resources_lookup_data (BUNDLED, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
    }
  return bytes;
}

/* "[name]\n...": the section's text in the bundled file, or NULL. Lines may
 * end in "\r\n" (a Windows checkout): the parser strips the "\r". */
static const char *
find_section (const char *data, gsize size, const char *name, gsize *length)
{
  g_autofree char *header = g_strdup_printf ("\n[%s]", name);
  const char *found = data;
  const char *end;

  for (;;)
    {
      found = g_strstr_len (found, size - (found - data), header);
      if (found == NULL)
        return NULL;
      found += strlen (header);
      if (*found == '\r')
        found++;
      if (*found == '\n')
        break;   /* else a longer name that starts with this one */
    }
  found++;
  end = g_strstr_len (found, size - (found - data), "\n[");
  *length = (end != NULL ? end : data + size) - found;
  return found;
}

FlickTheme *
flick_theme_load (const char *name)
{
  if (name == NULL || *name == '\0' || strchr (name, '/') != NULL || g_str_equal (name, ".."))
    return NULL;

  for (const char * const *dir = user_dirs (); *dir != NULL; dir++)
    {
      g_autofree char *path = g_build_filename (*dir, name, NULL);
      g_autofree char *text = NULL;
      gsize length = 0;

      if (g_file_get_contents (path, &text, &length, NULL))
        return flick_theme_parse (name, text, (gssize) length);
    }

  GBytes *bytes = bundled ();
  gsize size = 0, length = 0;
  const char *data = bytes != NULL ? g_bytes_get_data (bytes, &size) : NULL;
  const char *section = data != NULL ? find_section (data, size, name, &length) : NULL;
  return section != NULL ? flick_theme_parse (name, section, (gssize) length) : NULL;
}

static int
compare_names (gconstpointer a, gconstpointer b)
{
  g_autofree char *x = g_utf8_casefold (*(const char * const *) a, -1);
  g_autofree char *y = g_utf8_casefold (*(const char * const *) b, -1);
  return g_utf8_collate (x, y);
}

GStrv
flick_theme_list (void)
{
  g_autoptr (GHashTable) seen = g_hash_table_new_full (g_str_hash, g_str_equal, g_free, NULL);
  GPtrArray *names = g_ptr_array_new ();
  GBytes *bytes = bundled ();

  for (const char * const *dir = user_dirs (); *dir != NULL; dir++)
    {
      g_autoptr (GDir) handle = g_dir_open (*dir, 0, NULL);
      const char *entry;
      while (handle != NULL && (entry = g_dir_read_name (handle)) != NULL)
        if (entry[0] != '.' && g_hash_table_add (seen, g_strdup (entry)))
          g_ptr_array_add (names, g_strdup (entry));
    }

  if (bytes != NULL)
    {
      gsize size = 0;
      const char *data = g_bytes_get_data (bytes, &size);
      for (const char *p = data; p != NULL && p < data + size;)
        {
          const char *line_end = memchr (p, '\n', data + size - p);
          gsize line_length = (line_end != NULL ? line_end : data + size) - p;
          if (line_length > 0 && p[line_length - 1] == '\r')
            line_length--;
          if (line_length > 2 && p[0] == '[' && p[line_length - 1] == ']')
            {
              char *name = g_strndup (p + 1, line_length - 2);
              if (g_hash_table_add (seen, g_strdup (name)))
                g_ptr_array_add (names, name);
              else
                g_free (name);
            }
          p = line_end != NULL ? line_end + 1 : NULL;
        }
    }

  g_ptr_array_sort (names, compare_names);
  g_ptr_array_add (names, NULL);
  return (GStrv) g_ptr_array_free (names, FALSE);
}
