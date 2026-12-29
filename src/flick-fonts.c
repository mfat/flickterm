/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include "flick-fonts.h"
#include "flick-resources.h"
#ifdef __APPLE__
# include "flick-macos.h"
#endif

#include <pango/pangocairo.h>

static const char * const fonts[] = { "JetBrainsMono.ttf", "JetBrainsMono-Italic.ttf", NULL };

gboolean
flick_fonts_ensure (void)
{
  static int done = -1;
  g_autofree char *dir = NULL;
  PangoFontMap *map;

  if (done >= 0)
    return done;
  done = FALSE;
  dir = flick_resources_extract ("/io/github/mfat/flickterm/fonts", fonts, "fonts");
  if (dir == NULL)
    return FALSE;
#ifdef __APPLE__
  /* Pango's CoreText font map adds no font files: CoreText itself does. It
   * lists the fonts once, when it is made: GTK gets a new one after. (Not
   * registered before GTK starts instead: flickterm then hung.) */
  for (gsize i = 0; fonts[i] != NULL; i++)
    {
      g_autofree char *path = g_build_filename (dir, fonts[i], NULL);
      if (!flick_macos_register_font (path))
        return FALSE;
    }
  pango_cairo_font_map_set_default (NULL);
  map = pango_cairo_font_map_get_default ();
#else
  map = pango_cairo_font_map_get_default ();
  for (gsize i = 0; fonts[i] != NULL; i++)
    {
      g_autofree char *path = g_build_filename (dir, fonts[i], NULL);
      /* fontconfig, DirectWrite (Pango 1.56, which every platform has). */
      g_autoptr (GError) error = NULL;
      if (!pango_font_map_add_font_file (map, path, &error))
        {
          g_warning ("%s: %s", path, error->message);
          return FALSE;
        }
    }
#endif
  done = TRUE;
  g_debug ("fonts: JetBrains Mono %s", pango_font_map_get_family (map, "JetBrains Mono") != NULL
                                       ? "available" : "missing");
  return TRUE;
}
