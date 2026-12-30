/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Versions of Flickterm: numbers with dots between ("0.1.20"). */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* The version of the release at @url, ".../releases/tag/v0.1.20"; NULL for
 * anything else. */
char    *flick_version_of_release  (const char *url);

/* The address the server sends us on to, in the headers it answered with. */
char    *flick_version_redirect    (const char *headers);

/* Whether @version is newer than @than; no, when one is not a version. */
gboolean flick_version_is_newer    (const char *version,
                                    const char *than);

G_END_DECLS
