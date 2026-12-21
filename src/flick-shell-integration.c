/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "flick-resources.h"
#include "flick-shell-integration.h"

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

  if (!tried)
    {
      tried = TRUE;
      dir = flick_resources_extract (RESOURCE, scripts, "shell-integration");
    }
  return dir;
}

void
flick_shell_make_login (GStrv *argv)
{
  /* Flatpak's twin of this list is in src/flick-host.c. */
  static const char * const known[] = {
    "bash", "zsh", "fish", "sh", "dash", "ksh", "mksh", "tcsh", "csh", "nu", NULL
  };

  if (*argv == NULL || (*argv)[0] == NULL)
    return;
  g_autofree char *name = g_path_get_basename ((*argv)[0]);
  if (!g_strv_contains (known, name))
    return;
  g_autoptr (GStrvBuilder) builder = g_strv_builder_new ();
  g_strv_builder_addv (builder, (const char **) *argv);
  g_strv_builder_add (builder, "-l");
  g_strfreev (*argv);
  *argv = g_strv_builder_end (builder);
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
#ifdef __APPLE__
      /* Apple's bash has no $ENV start-up: it would stay in POSIX mode and
       * read none of the user's files. */
      if (g_str_equal ((*argv)[0], "/bin/bash"))
        return FALSE;
#endif
      /* POSIX mode reads $ENV, which reads the usual files, then hooks in. */
      g_autofree char *script = g_build_filename (dir, "bash", "flickterm.bash", NULL);
      g_autoptr (GStrvBuilder) builder = g_strv_builder_new ();
      g_strv_builder_add (builder, (*argv)[0]);
      g_strv_builder_add (builder, "--posix");   /* long options go first */
      g_strv_builder_addv (builder, (const char **) *argv + 1);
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
