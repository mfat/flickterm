/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "config.h"

#include "flick-fonts.h"
#include "flick-resources.h"
#ifdef __APPLE__
# include "flick-macos.h"
#endif

#include <pango/pangocairo.h>
#if !PANGO_VERSION_CHECK (1, 56, 0) && defined(HAVE_FONTCONFIG)
# include <fontconfig/fontconfig.h>
# include <pango/pangofc-fontmap.h>
#endif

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
  map = pango_cairo_font_map_get_default ();
  for (gsize i = 0; fonts[i] != NULL; i++)
    {
      g_autofree char *path = g_build_filename (dir, fonts[i], NULL);
#if defined(__APPLE__)
      /* Pango's CoreText font map adds no font files: CoreText itself does. */
      (void) map;
      if (!flick_macos_register_font (path))
        return FALSE;
#elif PANGO_VERSION_CHECK (1, 56, 0)
      /* fontconfig, DirectWrite. */
      g_autoptr (GError) error = NULL;
      if (!pango_font_map_add_font_file (map, path, &error))
        {
          g_warning ("%s: %s", path, error->message);
          return FALSE;
        }
#elif defined(HAVE_FONTCONFIG)
      /* Older Pango (Ubuntu 24.04): fontconfig's application fonts. */
      if (!FcConfigAppFontAddFile (NULL, (const FcChar8 *) path))
        return FALSE;
      if (PANGO_IS_FC_FONT_MAP (map))
        pango_fc_font_map_config_changed (PANGO_FC_FONT_MAP (map));
#else
      (void) map;
      return FALSE;
#endif
    }
  done = TRUE;
  g_debug ("fonts: JetBrains Mono %s", pango_font_map_get_family (map, "JetBrains Mono") != NULL
                                       ? "available" : "missing");
  return TRUE;
}
