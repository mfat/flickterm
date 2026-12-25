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

static gboolean
is_one_of (const char *name, const char * const *names)
{
  return g_strv_contains (names, name);
}

/* In single quotes, with each of @quotes (UTF-8) doubled. */
static char *
double_quotes (const char *text, const char *quotes)
{
  GString *out = g_string_new ("'");

  for (const char *c = text; *c != '\0'; c = g_utf8_next_char (c))
    {
      gunichar ch = g_utf8_get_char (c);
      g_string_append_unichar (out, ch);
      if (g_utf8_strchr (quotes, -1, ch) != NULL)
        g_string_append_unichar (out, ch);
    }
  g_string_append_c (out, '\'');
  return g_string_free (out, FALSE);
}

char *
flick_path_cd_input (const char * const *argv, const char *path)
{
  static const char * const posix[] = { "sh", "bash", "zsh", "fish", "dash", "ash", "ksh", "mksh", NULL };
  static const char * const powershell[] = { "powershell", "pwsh", NULL };
  g_autofree char *name = NULL, *quoted = NULL;
  const char *base;

  if (argv == NULL || argv[0] == NULL || path == NULL || *path == '\0' || !g_utf8_validate (path, -1, NULL))
    return NULL;
  for (const char *c = path; *c != '\0'; c++)
    if (g_ascii_iscntrl (*c))
      return NULL;   /* it would act as a key */

  /* "/bin/bash", "C:\\Windows\\System32\\cmd.exe" */
  base = argv[0];
  for (const char *c = argv[0]; *c != '\0'; c++)
    if (is_slash (*c))
      base = c + 1;
  name = g_ascii_strdown (base, -1);
  if (g_str_has_suffix (name, ".exe"))
    name[strlen (name) - 4] = '\0';

  if (is_one_of (name, posix))
    {
      /* Only options, and not -c: "bash script" and "sh -c ..." read no commands. */
      for (gsize i = 1; argv[i] != NULL; i++)
        if (argv[i][0] != '-' || (argv[i][1] != '-' && strchr (argv[i], 'c') != NULL))
          return NULL;
      quoted = g_shell_quote (path);
      /* Ctrl+E, Ctrl+U: to its end, and gone. The space, as bash rings the
       * bell when there is nothing to clear. */
      return g_strconcat ("\x05 \x15" "cd ", quoted, "\r", NULL);
    }
  if (argv[1] != NULL)
    return NULL;
  if (is_one_of (name, powershell))
    {
      quoted = double_quotes (path, "'\u2018\u2019\u201a\u201b");   /* it takes curly ones for quotes, too */
      return g_strconcat ("\x1b" "Set-Location -LiteralPath ", quoted, "\r", NULL);
    }
  /* cmd expands %NAME% in quotes as well, and has no way to write it. */
  if (g_str_equal (name, "cmd") && strpbrk (path, "%\"") == NULL)
    return g_strconcat ("\x1b" "cd /d \"", path, "\"\r", NULL);
  return NULL;
}

char *
flick_path_as_word (const char *path)
{
  if (path == NULL || *path == '\0' || !g_utf8_validate (path, -1, NULL))
    return NULL;
  for (const char *c = path; *c != '\0'; c++)
#ifdef G_OS_WIN32
    /* cmd and PowerShell quote with ", which no name there can have. */
    if (!g_ascii_isalnum (*c) && strchr ("\\/:._-", *c) == NULL)
      return g_strdup_printf ("\"%s\"", path);
#else
    if (!g_ascii_isalnum (*c) && strchr ("/._-+:@%,", *c) == NULL)
      return g_shell_quote (path);
#endif
  return g_strdup (path);
}
