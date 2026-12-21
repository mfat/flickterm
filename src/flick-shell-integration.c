/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-shell-integration.h"
#include "flickterm-resources.h"

#include <gio/gio.h>

#define RESOURCE "/io/github/mfat/flickterm/shell-integration"

static const char * const scripts[] = {
  "bash/flickterm.bash",
  "zsh/.zshenv",
  "zsh/flickterm.zsh",
  "fish/vendor_conf.d/flickterm.fish",
  NULL
};

const char *
flick_shell_integration_dir (void)
{
  static char *dir;
  static gboolean tried;
  g_autoptr (GChecksum) checksum = g_checksum_new (G_CHECKSUM_SHA256);
  g_autoptr (GPtrArray) contents = g_ptr_array_new_with_free_func ((GDestroyNotify) g_bytes_unref);

  if (tried)
    return dir;
  tried = TRUE;
  flickterm_register_resource ();

  for (gsize i = 0; scripts[i] != NULL; i++)
    {
      g_autofree char *path = g_strconcat (RESOURCE "/", scripts[i], NULL);
      GBytes *bytes = g_resources_lookup_data (path, G_RESOURCE_LOOKUP_FLAGS_NONE, NULL);
      gsize size = 0;
      const guchar *data;

      if (bytes == NULL)
        return NULL;
      data = g_bytes_get_data (bytes, &size);
      g_checksum_update (checksum, (const guchar *) scripts[i], -1);
      g_checksum_update (checksum, data, (gssize) size);
      g_ptr_array_add (contents, bytes);
    }

  /* Named after the contents: a new version never meets old scripts, and
   * the usual start only checks that the directory is there. */
  g_autofree char *hash = g_strndup (g_checksum_get_string (checksum), 16);
  g_autofree char *target = g_build_filename (g_get_user_cache_dir (), "flickterm", "shell-integration",
                                              hash, NULL);
  g_autofree char *done = g_build_filename (target, ".complete", NULL);
  if (!g_file_test (done, G_FILE_TEST_EXISTS))
    {
      for (gsize i = 0; scripts[i] != NULL; i++)
        {
          g_autofree char *path = g_build_filename (target, scripts[i], NULL);
          g_autofree char *parent = g_path_get_dirname (path);
          gsize size = 0;
          const char *data = g_bytes_get_data (contents->pdata[i], &size);

          if (g_mkdir_with_parents (parent, 0700) != 0
              || !g_file_set_contents (path, data, (gssize) size, NULL))
            return NULL;
        }
      if (!g_file_set_contents (done, "", 0, NULL))
        return NULL;
    }
  dir = g_steal_pointer (&target);
  return dir;
}

gboolean
flick_shell_integration_apply (GStrv *argv,
                               GStrv *env)
{
  const char *dir = flick_shell_integration_dir ();
  g_autofree char *name = NULL;

  if (dir == NULL || *argv == NULL || (*argv)[0] == NULL)
    return FALSE;
  name = g_path_get_basename ((*argv)[0]);

  if (g_str_equal (name, "bash"))
    {
      /* POSIX mode reads $ENV, which reads the usual files, then hooks in. */
      g_autofree char *script = g_build_filename (dir, "bash", "flickterm.bash", NULL);
      g_autoptr (GStrvBuilder) builder = g_strv_builder_new ();
      g_strv_builder_add (builder, (*argv)[0]);
      g_strv_builder_add (builder, "--posix");
      g_strfreev (*argv);
      *argv = g_strv_builder_end (builder);
      *env = g_environ_setenv (*env, "ENV", script, TRUE);
      *env = g_environ_setenv (*env, "FLICKTERM_BASH_INJECT", "1", TRUE);
      return TRUE;
    }
  if (g_str_equal (name, "zsh"))
    {
      /* Our .zshenv puts the user's ZDOTDIR back ("" for none). */
      const char *zdotdir = g_environ_getenv (*env, "ZDOTDIR");
      g_autofree char *ours = g_build_filename (dir, "zsh", NULL);
      *env = g_environ_setenv (*env, "FLICKTERM_ZDOTDIR", zdotdir != NULL ? zdotdir : "", TRUE);
      *env = g_environ_setenv (*env, "ZDOTDIR", ours, TRUE);
      return TRUE;
    }
  if (g_str_equal (name, "fish"))
    {
      /* fish reads vendor_conf.d from XDG_DATA_DIRS; the script undoes it. */
      const char *data_dirs = g_environ_getenv (*env, "XDG_DATA_DIRS");
      /* fish looks in <entry>/fish/vendor_conf.d. */
      g_autofree char *value = g_strconcat (dir, ":", data_dirs != NULL && *data_dirs != '\0'
                                                       ? data_dirs : "/usr/local/share:/usr/share", NULL);
      *env = g_environ_setenv (*env, "FLICKTERM_XDG_DATA_DIRS", data_dirs != NULL ? data_dirs : "", TRUE);
      *env = g_environ_setenv (*env, "XDG_DATA_DIRS", value, TRUE);
      return TRUE;
    }
  return FALSE;
}
