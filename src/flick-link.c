/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
# define _DEFAULT_SOURCE 1   /* realpath() */
# define _DARWIN_C_SOURCE 1
#endif

#include "config.h"

#include <stdlib.h>
#include <string.h>

#include "flick-link.h"

/* Those with "//" may start anywhere; "tel:" is not the end of "hotel:". */
#define URL \
  "(?:(?:https?|ftp|file|ssh|git|ipfs|ipns|gemini|gopher)://|(?<!\\w)(?:mailto|tel|magnet|news):)" \
  "(?:\\[[:0-9a-fA-F]+\\](?::[0-9]+)?|(?!\\[)[^\\s<>\"'`])" \
  "[^\\s<>\"'`]*"

/* File paths, after Ghostty's src/config/url.zig (MIT, Copyright (c) 2024
 * Mitchell Hashimoto, Ghostty contributors). */
#define CHARS "[\\w\\-.~:/?#@!$&*+;=%]"
#define PLAIN_END "(?:(?<![:.;!?])|(?<=/\\.)(?!\\.)|(?<=/\\.\\.)(?!\\.))"
#define NEXT_WORD "(?<![:;!?]) (?!\\w+://)(?!\\.{0,2}/)(?!~/)"
#define ROOTED \
  "(?:\\.\\./|\\./|(?<!\\w)~/|(?:\\w[\\w\\-.]*/)*(?<!\\w)\\$[A-Za-z_]\\w*/|\\.\\w[\\w\\-.]*/|(?<![\\w~/])/(?!/))" \
  "(?:(?=" CHARS "*\\.)" CHARS "+(?:" NEXT_WORD CHARS "*[/.])*" PLAIN_END \
  "|(?!" CHARS "*\\.)" CHARS "+(?:" NEXT_WORD CHARS "+)*" PLAIN_END ")"
/* Without a leading / or ./ only with a dot in it: "and/or" is no file. */
#define BARE \
  "(?<![\\w$])(?=" CHARS "*\\." CHARS ")\\w[\\w\\-.]*/" CHARS "+" PLAIN_END
#define PATH "(?:" ROOTED "|" BARE ")"

static GRegex *
compile (const char *pattern)
{
  g_autoptr (GError) error = NULL;
  GRegex *regex = g_regex_new (pattern, G_REGEX_OPTIMIZE, 0, &error);
  if (regex == NULL)
    g_error ("links: %s", error->message);
  return regex;
}

static gboolean
next_match (GRegex *regex, const char *text, gsize from, gsize *start, gsize *end)
{
  g_autoptr (GMatchInfo) match = NULL;
  int first, last;

  if (!g_regex_match_full (regex, text, -1, (gssize) from, 0, &match, NULL)
      || !g_match_info_fetch_pos (match, 0, &first, &last))
    return FALSE;
  *start = (gsize) first;
  *end = (gsize) last;
  return TRUE;
}

/* Punctuation after a URL is the sentence's, a closing bracket too unless
 * the URL opened it (Wikipedia's "Foo_(bar)"). */
static gsize
trim_url (const char *url, gsize length)
{
  static const char pairs[] = "()[]{}";
  int open[3] = { 0 };

  for (gsize i = 0; i < length; i++)
    {
      const char *bracket = strchr (pairs, url[i]);
      if (bracket != NULL)
        open[(bracket - pairs) / 2] += (bracket - pairs) % 2 == 0 ? 1 : -1;
    }
  while (length > 0)
    {
      const char *bracket = strchr (pairs, url[length - 1]);
      if (bracket != NULL && (bracket - pairs) % 2 == 1 && open[(bracket - pairs) / 2] < 0)
        open[(bracket - pairs) / 2]++;
      else if (strchr (".,;:!?", url[length - 1]) == NULL)
        break;
      length--;
    }
  return length;
}

FlickLinkKind
flick_link_find (const char *text, gsize from, gsize *start, gsize *end)
{
  static GRegex *urls, *paths;
  gsize url_start, url_end, path_start, path_end;
  gboolean url, path;

  if (urls == NULL)
    {
      urls = compile (URL);
      paths = compile (PATH);
    }
  url = next_match (urls, text, from, &url_start, &url_end);
  path = next_match (paths, text, from, &path_start, &path_end);
  if (path && (!url || path_start < url_start))
    {
      *start = path_start;
      *end = path_end;
      return FLICK_LINK_PATH;
    }
  if (!url)
    return FLICK_LINK_NONE;
  *start = url_start;
  *end = url_start + trim_url (text + url_start, url_end - url_start);
  return FLICK_LINK_URL;
}

/* @path in full, if a file is there. */
static char *
existing (const char *path, const char *directory)
{
  g_autofree char *full = NULL;

  if (g_str_has_prefix (path, "~/"))
    full = g_build_filename (g_get_home_dir (), path + 2, NULL);
  else if (g_str_has_prefix (path, "$HOME/"))
    full = g_build_filename (g_get_home_dir (), path + 6, NULL);
  else if (g_str_has_prefix (path, "$PWD/"))
    full = directory != NULL ? g_build_filename (directory, path + 5, NULL) : NULL;
  else if (g_path_is_absolute (path))
    full = g_strdup (path);
  else if (directory != NULL)
    full = g_build_filename (directory, path, NULL);
  if (full == NULL || !g_file_test (full, G_FILE_TEST_EXISTS))
    return NULL;
  return g_canonicalize_filename (full, NULL);
}

char *
flick_link_find_file (const char *text, const char *directory, gsize *skipped, gsize *used)
{
  g_autofree char *path = g_strdup (text);

  for (;;)
    {
      gsize length = strlen (path);
      /* The name as it is, then without up to two numbers: file.c:12:5. */
      for (int numbers = 0; numbers < 3; numbers++)
        {
          char *file, *colon;
          gsize digits;

          *skipped = 0;
          *used = strlen (path);
          file = existing (path, directory);
          if (file != NULL)
            return file;
          if (g_str_has_prefix (path, "a/") || g_str_has_prefix (path, "b/"))
            {
              file = existing (path + 2, directory);
              if (file != NULL)
                {
                  *skipped = 2;
                  *used -= 2;
                  return file;
                }
            }
          colon = strrchr (path, ':');
          digits = colon != NULL ? strspn (colon + 1, "0123456789") : 0;
          if (colon == NULL || colon == path || colon[1 + digits] != '\0')
            break;
          *colon = '\0';
        }
      /* Then one word less: "./notes and more". */
      memcpy (path, text, length);
      path[length] = '\0';
      char *space = strrchr (path, ' ');
      if (space == NULL)
        return NULL;
      *space = '\0';
    }
}

static gboolean
turns_direction (gunichar c)
{
  return (c >= 0x202A && c <= 0x202E) || (c >= 0x2066 && c <= 0x2069);
}

char *
flick_text_shown (const char *text, guint max)
{
  g_autofree char *valid = g_utf8_make_valid (text, -1);
  GString *shown = g_string_new (NULL);
  guint n = 0;

  for (const char *p = valid; *p != '\0'; p = g_utf8_next_char (p))
    {
      gunichar c = g_utf8_get_char (p);
      if (turns_direction (c))
        continue;
      if (n++ == max)
        {
          g_string_append (shown, "…");
          break;
        }
      if (g_unichar_iscntrl (c) || c == 0x2028 || c == 0x2029)
        c = ' ';
      g_string_append_unichar (shown, c);
    }
  return g_string_free (shown, FALSE);
}

char *
flick_text_revealed (const char *text)
{
  g_autofree char *valid = g_utf8_make_valid (text, -1);
  GString *shown = g_string_new (NULL);

  for (const char *p = valid; *p != '\0'; p = g_utf8_next_char (p))
    {
      gunichar c = g_utf8_get_char (p);
      if (turns_direction (c) || c == 0x061C || c == 0x200E || c == 0x200F || c == 0x2028 || c == 0x2029
          || (g_unichar_iscntrl (c) && c != '\n' && c != '\r' && c != '\t'))
        g_string_append_printf (shown, "\\u%04x", c);
      else
        g_string_append_unichar (shown, c);
    }
  return g_string_free (shown, FALSE);
}

/* The path of a file: URI on this machine. The host is taken off here:
 * g_filename_from_uri() refuses names that machines do have ("my_pc"). */
static char *
path_here (const char *after_scheme)
{
  const char *path = after_scheme;
  g_autofree char *local = NULL;
  char *file, *end;

  if (g_str_has_prefix (path, "//"))
    {
      path = strchr (path + 2, '/');
      if (path == NULL)
        return NULL;
      g_autofree char *host = g_strndup (after_scheme + 2, path - after_scheme - 2);
      if (*host != '\0' && g_ascii_strcasecmp (host, "localhost") != 0
          && g_ascii_strcasecmp (host, g_get_host_name ()) != 0)
        return NULL;
    }
  if (*path != '/')
    return NULL;
  local = g_strconcat ("file://", path, NULL);
  end = strchr (local, '#');   /* a line, in some programs' links */
  if (end != NULL)
    *end = '\0';
  file = g_filename_from_uri (local, NULL, NULL);
  /* On Windows this names another machine, which would be sent the user's
   * name and password hash. */
  if (file != NULL && ((file[0] == '/' || file[0] == '\\') && (file[1] == '/' || file[1] == '\\')))
    g_clear_pointer (&file, g_free);
  return file;
}

FlickLinkVerdict
flick_link_judge (const char *uri, char **path)
{
  static const char * const known[] = {
    "http", "https", "ftp", "sftp", "ssh", "git", "mailto", "tel", "magnet", "news",
    "ipfs", "ipns", "gemini", "gopher", NULL };
  gsize length = strlen (uri);
  g_autofree char *scheme = NULL;
  const char *rest;

  *path = NULL;
  if (length > 8192 || !g_utf8_validate (uri, -1, NULL))
    return FLICK_LINK_REFUSE;
  for (const char *p = uri; *p != '\0'; p = g_utf8_next_char (p))
    {
      gunichar c = g_utf8_get_char (p);
      if (g_unichar_iscntrl (c) || g_unichar_isspace (c) || turns_direction (c))
        return FLICK_LINK_REFUSE;
    }
  scheme = g_uri_parse_scheme (uri);
  if (scheme == NULL)
    return FLICK_LINK_REFUSE;
  rest = uri + strlen (scheme) + 1;
  if (g_ascii_strcasecmp (scheme, "file") == 0)
    {
      *path = path_here (rest);
      return *path != NULL ? FLICK_LINK_FILE : FLICK_LINK_REFUSE;
    }
  /* "ssh://-oProxyCommand=...": an option to the program that gets it. */
  if (*rest == '\0' || *rest == '-' || g_str_has_prefix (rest, "//-"))
    return FLICK_LINK_REFUSE;
  for (guint i = 0; known[i] != NULL; i++)
    if (g_ascii_strcasecmp (scheme, known[i]) == 0)
      return FLICK_LINK_OPEN;
  return FLICK_LINK_ASK;
}

gboolean
flick_link_can_run (const char *path)
{
  static const char * const kinds[] = {
    ".desktop", ".jar", ".exe", ".com", ".scr", ".msi", ".lnk", ".url", ".bat", ".cmd", ".appimage",
#ifdef G_OS_WIN32
    ".ps1", ".psm1", ".vbs", ".vbe", ".js", ".jse", ".wsf", ".wsh", ".hta", ".cpl", ".msc", ".pif", ".reg", ".chm",
    ".py", ".pyw", ".application", ".appref-ms", ".msix", ".appx", ".settingcontent-ms", ".search-ms", ".library-ms",
#endif
#ifdef __APPLE__
    ".app", ".command", ".tool", ".terminal", ".workflow", ".action", ".scpt", ".applescript", ".pkg", ".mpkg",
    ".prefpane", ".fileloc", ".inetloc", ".webloc",
#endif
    NULL };
  g_autofree char *lower = NULL, *target = NULL;

#ifndef G_OS_WIN32
  char *real = realpath (path, NULL);   /* what a symbolic link leads to */
  target = g_strdup (real != NULL ? real : path);
  free (real);
#else
  target = g_strdup (path);
  /* Windows ignores dots and spaces at the end: "x.exe." is x.exe. */
  g_strchomp (target);
  while (g_str_has_suffix (target, ".") || g_str_has_suffix (target, " "))
    target[strlen (target) - 1] = '\0';
#endif
  lower = g_ascii_strdown (target, -1);
  for (guint i = 0; kinds[i] != NULL; i++)
    if (g_str_has_suffix (lower, kinds[i]))
      return TRUE;
  return !g_file_test (target, G_FILE_TEST_IS_DIR) && g_file_test (target, G_FILE_TEST_IS_EXECUTABLE);
}
