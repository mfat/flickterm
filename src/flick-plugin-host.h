/* SPDX-License-Identifier: GPL-3.0-or-later */
/* What plugins can do (flickterm-plugin-host.h), done with flickterm's
 * windows and panes, and what each addin has added, to take it back. */
#pragma once

#include "flick-window.h"

G_BEGIN_DECLS

void flick_plugin_host_install (void);

/* @addin of the plugin @module begins and ends in @window. After the end,
 * everything it added is gone. */
void flick_plugin_host_begin   (FlicktermWindowAddin *addin,
                                FlickWindow          *window,
                                const char           *module,
                                const char           *name);
void flick_plugin_host_end     (FlicktermWindowAddin *addin);

/* While a method of @addin runs: panels and tabs added without saying whose
 * are its own. Returns the one before, to put back. */
FlicktermWindowAddin *flick_plugin_host_enter (FlicktermWindowAddin *addin);

/* The addin that added @widget, or NULL; it is no longer its. */
FlicktermWindowAddin *flick_plugin_host_forget (GtkWidget *widget);

/* What closing @widget would stop, in its addin's words, or NULL. */
const char *flick_plugin_host_get_busy (GtkWidget *widget);

G_END_DECLS
