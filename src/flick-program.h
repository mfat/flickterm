/* SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

#include "flick-window.h"

void flick_program_watch (FlicktermWindowAddin *addin, const char * const *names, const char *title,
                          FlicktermProgramCallback callback, gpointer data, GDestroyNotify destroy);
GSimpleAction *flick_program_add_command (FlicktermWindowAddin *addin, guint session, const char *label,
                                         const char *icon, gboolean quick, gboolean toggle,
                                         FlicktermActionCallback callback, gpointer data, GDestroyNotify destroy);
void flick_program_set_command_keys (FlicktermWindowAddin *addin, GSimpleAction *action, const char *keys);
void flick_program_remove (FlickWindow *window, FlicktermWindowAddin *addin);
void flick_program_refresh (FlickWindow *window);
