/* SPDX-License-Identifier: GPL-3.0-or-later */
/* macOS: the shortcuts with a Persian keyboard layout on, with real key events
 * through GTK (mfat/sshpilot#1497). They go into this program's own queue, so
 * it needs no permission. The keyboard layout is put back at the end. */
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>

#include "flick-application.h"
#include "flick-shortcuts.h"

/* What flick-shortcuts.c wants of the application: there is none here, and so
 * no settings. */
GType
flick_application_get_type (void)
{
  return ADW_TYPE_APPLICATION;
}

GSettings *
flick_application_get_settings (FlickApplication *self)
{
  return NULL;
}

static GString *ran;

static void
on_action (GSimpleAction *action, GVariant *parameter, gpointer data)
{
  g_string_append_printf (ran, "%s ", g_action_get_name (G_ACTION (action)));
}

static gboolean
on_tick (gpointer data)
{
  return G_SOURCE_CONTINUE;
}

/* Until @done says so; FALSE after 10 seconds. */
static gboolean
wait_until (gboolean (*done) (gpointer), gpointer data)
{
  gint64 end = g_get_monotonic_time () + 10 * G_USEC_PER_SEC;
  guint tick = g_timeout_add (20, on_tick, NULL);
  gboolean good;

  while (!(good = done (data)) && g_get_monotonic_time () < end)
    g_main_context_iteration (NULL, TRUE);
  g_source_remove (tick);
  return good;
}

static gboolean
is_active (gpointer window)
{
  return gtk_widget_get_mapped (window) && [[NSApp windows] count] > 0;
}

static gboolean
is_persian (gpointer window)
{
  guint keyval = 0;
  return gdk_display_translate_key (gtk_widget_get_display (window), kVK_ANSI_V, 0, 0, &keyval, NULL, NULL, NULL)
         && gdk_keyval_to_unicode (keyval) > 0x7f;
}

static gboolean
copied (gpointer data)
{
  return strstr (ran->str, "copy ") != NULL;
}

static void
press (int key, NSEventModifierFlags flags)
{
  NSWindow *window = [NSApp keyWindow];

  for (NSWindow *each in [NSApp windows])
    if (window == nil && [each isVisible])
      window = each;
  for (int up = 0; up < 2; up++)
    [NSApp postEvent:[NSEvent keyEventWithType:up ? NSEventTypeKeyUp : NSEventTypeKeyDown
                                      location:NSZeroPoint
                                 modifierFlags:flags
                                     timestamp:[[NSProcessInfo processInfo] systemUptime]
                                  windowNumber:[window windowNumber]
                                       context:nil
                                    characters:@"\u0631"
                   charactersIgnoringModifiers:@"\u0631"
                                     isARepeat:NO
                                       keyCode:key]
             atStart:NO];
}

/* Presses the key, then Command+C: once that ran, the first was dealt with. */
static gboolean
check (const char *name, int key, NSEventModifierFlags flags, const char *expected)
{
  g_autofree char *all = g_strconcat (expected, "copy ", NULL);
  gboolean good;

  g_string_truncate (ran, 0);
  press (key, flags);
  press (kVK_ANSI_C, NSEventModifierFlagCommand);
  good = wait_until (copied, NULL) && g_str_equal (ran->str, all);
  g_print ("%s %s (ran: %s)\n", good ? "ok  " : "FAIL", name, ran->str);
  return good;
}

int
main (void)
{
  static const GActionEntry actions[] = {
    { .name = "copy", .activate = on_action },
    { .name = "paste", .activate = on_action },
    { .name = "split-down", .activate = on_action },
    { .name = "move-pane-to-tab", .activate = on_action },
  };
  g_autoptr (GSimpleActionGroup) group = g_simple_action_group_new ();
  GtkWidget *window, *button;
  TISInputSourceRef before, persian;
  Boolean was_enabled;
  gboolean good = TRUE;

  gtk_init ();
  ran = g_string_new (NULL);
  g_action_map_add_action_entries (G_ACTION_MAP (group), actions, G_N_ELEMENTS (actions), NULL);
  window = gtk_window_new ();
  gtk_widget_insert_action_group (window, "win", G_ACTION_GROUP (group));
  flick_shortcuts_add_controller (window);
  button = gtk_button_new_with_label ("keys");
  gtk_window_set_child (GTK_WINDOW (window), button);
  gtk_window_present (GTK_WINDOW (window));
  gtk_widget_grab_focus (button);
  if (!wait_until (is_active, window))
    {
      g_print ("FAIL no window\n");
      return 1;
    }

  NSDictionary *wanted = @{ (__bridge NSString *) kTISPropertyInputSourceID : @"com.apple.keylayout.Persian" };
  CFArrayRef found = TISCreateInputSourceList ((__bridge CFDictionaryRef) wanted, true);
  if (found == NULL || CFArrayGetCount (found) == 0)
    {
      g_print ("FAIL this Mac has no Persian keyboard layout\n");
      return 1;
    }
  persian = (TISInputSourceRef) CFArrayGetValueAtIndex (found, 0);
  was_enabled = CFBooleanGetValue (TISGetInputSourceProperty (persian, kTISPropertyInputSourceIsEnabled));
  before = TISCopyCurrentKeyboardInputSource ();
  if (TISEnableInputSource (persian) != noErr || TISSelectInputSource (persian) != noErr
      || !wait_until (is_persian, window))
    {
      g_print ("FAIL the keyboard layout did not change\n");
      good = FALSE;
    }
  else
    {
      good &= check ("Command+V", kVK_ANSI_V, NSEventModifierFlagCommand, "paste ");
      good &= check ("V alone is no shortcut", kVK_ANSI_V, 0, "");
      good &= check ("Command+Shift+D", kVK_ANSI_D, NSEventModifierFlagCommand | NSEventModifierFlagShift, "split-down ");
      good &= check ("Command+Option+Shift+T", kVK_ANSI_T,
                     NSEventModifierFlagCommand | NSEventModifierFlagOption | NSEventModifierFlagShift, "move-pane-to-tab ");
    }
  TISSelectInputSource (before);
  if (!was_enabled)
    TISDisableInputSource (persian);
  CFRelease (before);
  CFRelease (found);
  gtk_window_destroy (GTK_WINDOW (window));
  return good ? 0 : 1;
}
