/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

typedef enum
{
  FLICK_LINK_NONE,
  FLICK_LINK_URL,
  FLICK_LINK_PATH,   /* looks like a file's; whether there is one is not known */
} FlickLinkKind;

/* The first web address (or mailto:, ssh:// ...) or file path in @text at or
 * after byte @from: its first byte and the one after its last. */
FlickLinkKind flick_link_find (const char *text, gsize from, gsize *start, gsize *end);

/* What to do with an address a program gave, which may be hostile. */
typedef enum
{
  FLICK_LINK_REFUSE,   /* not a link: malformed, or a file on another machine */
  FLICK_LINK_OPEN,
  FLICK_LINK_ASK,      /* for an app we know nothing of: only if the user says so */
  FLICK_LINK_FILE,     /* *@path: a file here, for flick_link_can_run() to judge */
} FlickLinkVerdict;

FlickLinkVerdict flick_link_judge (const char *uri, char **path);

/* Opening @path could start a program, by its permissions or its kind. */
gboolean      flick_link_can_run (const char *path);

/* @text from a program on one line of at most @max characters, for labels:
 * without line breaks, control characters and those that turn the direction
 * of what follows. */
char         *flick_text_shown (const char *text, guint max);

/* @text with the characters that hide or reorder others written out, as
 * "\u202e": for showing what is about to be pasted. */
char         *flick_text_revealed (const char *text);

/* The file that @text, a path as flick_link_find() found it, names in
 * @directory (NULL: unknown, so only absolute paths). It has to exist. What
 * follows the name is left out: a line number, more words, the a/ and b/ of
 * a diff. *@used: how many bytes of @text name it, from *@skipped on. */
char         *flick_link_find_file (const char *text, const char *directory, gsize *skipped, gsize *used);

G_END_DECLS
