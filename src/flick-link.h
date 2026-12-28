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

/* The file that @text, a path as flick_link_find() found it, names in
 * @directory (NULL: unknown, so only absolute paths). It has to exist. What
 * follows the name is left out: a line number, more words, the a/ and b/ of
 * a diff. *@used: how many bytes of @text name it, from *@skipped on. */
char         *flick_link_find_file (const char *text, const char *directory, gsize *skipped, gsize *used);

G_END_DECLS
