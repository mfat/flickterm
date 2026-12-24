/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-resources.h"
#include "flickterm-resources.h"

#include <gtk/gtk.h>

void
flick_resources_add_icons (GdkDisplay *display)
{
  flickterm_register_resource ();
  gtk_icon_theme_add_resource_path (gtk_icon_theme_get_for_display (display), "/io/github/mfat/flickterm/icons");
}

char *
flick_resources_extract (const char         *prefix,
                         const char * const *names,
                         const char         *kind)
{
  g_autoptr (GChecksum) checksum = g_checksum_new (G_CHECKSUM_SHA256);
  g_autoptr (GPtrArray) contents = g_ptr_array_new_with_free_func ((GDestroyNotify) g_bytes_unref);

  flickterm_register_resource ();
  for (gsize i = 0; names[i] != NULL; i++)
    {
      g_autofree char *path = g_strconcat (prefix, "/", names[i], NULL);
      GBytes *bytes = g_resources_lookup_data (path, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
      gsize size = 0;
      const guchar *data;

      if (bytes == NULL)
        return NULL;
      data = g_bytes_get_data (bytes, &size);
      g_checksum_update (checksum, (const guchar *) names[i], -1);
      g_checksum_update (checksum, data, (gssize) size);
      g_ptr_array_add (contents, bytes);
    }

  /* Named after the contents: a new version never meets old files, and the
   * usual start only checks that the directory is complete. */
  g_autofree char *hash = g_strndup (g_checksum_get_string (checksum), 16);
  g_autofree char *target = g_build_filename (g_get_user_cache_dir (), "flickterm", kind, hash, NULL);
  g_autofree char *done = g_build_filename (target, ".complete", NULL);
  if (!g_file_test (done, G_FILE_TEST_EXISTS))
    {
      for (gsize i = 0; names[i] != NULL; i++)
        {
          g_autofree char *path = g_build_filename (target, names[i], NULL);
          g_autofree char *parent = g_path_get_dirname (path);
          gsize size = 0;
          const char *data = g_bytes_get_data (contents->pdata[i], &size);

          if (g_mkdir_with_parents (parent, 0700) != 0 || !g_file_set_contents (path, data, (gssize) size, NULL))
            return NULL;
        }
      if (!g_file_set_contents (done, "", 0, NULL))
        return NULL;
    }
  return g_steal_pointer (&target);
}
