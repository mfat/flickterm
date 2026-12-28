/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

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
