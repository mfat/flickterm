/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The bundled font, JetBrains Mono (SIL OFL 1.1, data/fonts/), flickterm's
 * default: added to the default font map for this process only. */
#pragma once

#include <glib.h>

G_BEGIN_DECLS

/* The default terminal font: JetBrains Mono, then the platform's own
 * monospace font should it be missing. */
#ifdef G_OS_WIN32
# define FLICK_DEFAULT_FONT "JetBrains Mono, Cascadia Mono, Consolas 11"
#elif defined(__APPLE__)
# define FLICK_DEFAULT_FONT "JetBrains Mono, Menlo 11"
#else
# define FLICK_DEFAULT_FONT "JetBrains Mono, Monospace 11"
#endif

/* Make the bundled fonts available (once). FALSE if they could not be. On
 * macOS before there are widgets, which keep the font map they were made with. */
gboolean flick_fonts_ensure (void);

G_END_DECLS
