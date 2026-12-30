/* SPDX-License-Identifier: GPL-3.0-or-later */
#import <Cocoa/Cocoa.h>
#import <Carbon/Carbon.h>
#import <CoreText/CoreText.h>

#include <gdk/macos/gdkmacos.h>

#include "flick-macos.h"

/* ---------------------------------------------- the hotkey */

static EventHotKeyRef hotkey;
static EventHandlerRef handler;
static void (*on_fire) (void);

/* GTK key names to the Mac's virtual key codes (HIToolbox/Events.h). */
static int
mac_keycode (guint keyval)
{
  static const struct { guint keyval; int code; } keys[] = {
    { GDK_KEY_F1, kVK_F1 }, { GDK_KEY_F2, kVK_F2 }, { GDK_KEY_F3, kVK_F3 }, { GDK_KEY_F4, kVK_F4 },
    { GDK_KEY_F5, kVK_F5 }, { GDK_KEY_F6, kVK_F6 }, { GDK_KEY_F7, kVK_F7 }, { GDK_KEY_F8, kVK_F8 },
    { GDK_KEY_F9, kVK_F9 }, { GDK_KEY_F10, kVK_F10 }, { GDK_KEY_F11, kVK_F11 }, { GDK_KEY_F12, kVK_F12 },
    { GDK_KEY_F13, kVK_F13 }, { GDK_KEY_F14, kVK_F14 }, { GDK_KEY_F15, kVK_F15 }, { GDK_KEY_F16, kVK_F16 },
    { GDK_KEY_F17, kVK_F17 }, { GDK_KEY_F18, kVK_F18 }, { GDK_KEY_F19, kVK_F19 }, { GDK_KEY_F20, kVK_F20 },
    { GDK_KEY_a, kVK_ANSI_A }, { GDK_KEY_b, kVK_ANSI_B }, { GDK_KEY_c, kVK_ANSI_C }, { GDK_KEY_d, kVK_ANSI_D },
    { GDK_KEY_e, kVK_ANSI_E }, { GDK_KEY_f, kVK_ANSI_F }, { GDK_KEY_g, kVK_ANSI_G }, { GDK_KEY_h, kVK_ANSI_H },
    { GDK_KEY_i, kVK_ANSI_I }, { GDK_KEY_j, kVK_ANSI_J }, { GDK_KEY_k, kVK_ANSI_K }, { GDK_KEY_l, kVK_ANSI_L },
    { GDK_KEY_m, kVK_ANSI_M }, { GDK_KEY_n, kVK_ANSI_N }, { GDK_KEY_o, kVK_ANSI_O }, { GDK_KEY_p, kVK_ANSI_P },
    { GDK_KEY_q, kVK_ANSI_Q }, { GDK_KEY_r, kVK_ANSI_R }, { GDK_KEY_s, kVK_ANSI_S }, { GDK_KEY_t, kVK_ANSI_T },
    { GDK_KEY_u, kVK_ANSI_U }, { GDK_KEY_v, kVK_ANSI_V }, { GDK_KEY_w, kVK_ANSI_W }, { GDK_KEY_x, kVK_ANSI_X },
    { GDK_KEY_y, kVK_ANSI_Y }, { GDK_KEY_z, kVK_ANSI_Z },
    { GDK_KEY_0, kVK_ANSI_0 }, { GDK_KEY_1, kVK_ANSI_1 }, { GDK_KEY_2, kVK_ANSI_2 }, { GDK_KEY_3, kVK_ANSI_3 },
    { GDK_KEY_4, kVK_ANSI_4 }, { GDK_KEY_5, kVK_ANSI_5 }, { GDK_KEY_6, kVK_ANSI_6 }, { GDK_KEY_7, kVK_ANSI_7 },
    { GDK_KEY_8, kVK_ANSI_8 }, { GDK_KEY_9, kVK_ANSI_9 },
    { GDK_KEY_grave, kVK_ANSI_Grave }, { GDK_KEY_space, kVK_Space }, { GDK_KEY_minus, kVK_ANSI_Minus },
    { GDK_KEY_equal, kVK_ANSI_Equal }, { GDK_KEY_bracketleft, kVK_ANSI_LeftBracket },
    { GDK_KEY_bracketright, kVK_ANSI_RightBracket }, { GDK_KEY_semicolon, kVK_ANSI_Semicolon },
    { GDK_KEY_apostrophe, kVK_ANSI_Quote }, { GDK_KEY_comma, kVK_ANSI_Comma }, { GDK_KEY_period, kVK_ANSI_Period },
    { GDK_KEY_slash, kVK_ANSI_Slash }, { GDK_KEY_backslash, kVK_ANSI_Backslash },
  };
  guint lower = gdk_keyval_to_lower (keyval);

  for (gsize i = 0; i < G_N_ELEMENTS (keys); i++)
    if (keys[i].keyval == lower)
      return keys[i].code;
  return -1;
}

static OSStatus
on_hotkey (EventHandlerCallRef call, EventRef event, void *data)
{
  if (on_fire != NULL)
    dispatch_async (dispatch_get_main_queue (), ^{ on_fire (); });
  return noErr;
}

gboolean
flick_macos_hotkey_start (guint keyval, GdkModifierType mods, void (*fire) (void))
{
  EventTypeSpec type = { kEventClassKeyboard, kEventHotKeyPressed };
  EventHotKeyID id = { 'flkt', 1 };
  UInt32 modifiers = 0;
  int code = mac_keycode (keyval);

  flick_macos_hotkey_stop ();
  if (code < 0)
    {
      g_warning ("dropdown hotkey: %s has no Mac key code here", gdk_keyval_name (keyval));
      return FALSE;
    }
  /* GTK's names: Control is the Control key, Alt is Option, Super/Meta is Command. */
  if (mods & GDK_CONTROL_MASK) modifiers |= controlKey;
  if (mods & GDK_ALT_MASK)     modifiers |= optionKey;
  if (mods & GDK_SHIFT_MASK)   modifiers |= shiftKey;
  if (mods & (GDK_SUPER_MASK | GDK_META_MASK)) modifiers |= cmdKey;
  on_fire = fire;
  if (InstallApplicationEventHandler (NewEventHandlerUPP (on_hotkey), 1, &type, NULL, &handler) != noErr
      || RegisterEventHotKey (code, modifiers, id, GetApplicationEventTarget (), 0, &hotkey) != noErr)
    {
      g_warning ("dropdown hotkey: macOS would not register %s (another app may have it)", gdk_keyval_name (keyval));
      flick_macos_hotkey_stop ();
      return FALSE;
    }
  g_debug ("hotkey: registered on macOS (key %d, modifiers %u)", code, (unsigned) modifiers);
  return TRUE;
}

void
flick_macos_hotkey_stop (void)
{
  if (hotkey != NULL)
    UnregisterEventHotKey (hotkey);
  if (handler != NULL)
    RemoveEventHandler (handler);
  hotkey = NULL;
  handler = NULL;
  on_fire = NULL;
}

/* ---------------------------------------------- Latin letters of keys */

guint
flick_macos_latin_keyval (guint keycode)
{
  TISInputSourceRef source;
  CFDataRef data;
  UInt32 dead_keys = 0;
  UniChar text[4];
  UniCharCount length = 0;
  OSStatus status = paramErr;

  if (keycode > 127)
    return 0;
  source = TISCopyCurrentASCIICapableKeyboardLayoutInputSource ();
  if (source == NULL)
    return 0;
  data = TISGetInputSourceProperty (source, kTISPropertyUnicodeKeyLayoutData);   /* the source's own */
  if (data != NULL)
    status = UCKeyTranslate ((const UCKeyboardLayout *) CFDataGetBytePtr (data), keycode, kUCKeyActionDisplay, 0,
                             LMGetKbdType (), kUCKeyTranslateNoDeadKeysMask, &dead_keys,
                             G_N_ELEMENTS (text), &length, text);
  CFRelease (source);
  if (status != noErr || length != 1 || text[0] <= 0x20 || text[0] >= 0x7f)
    return 0;
  return gdk_unicode_to_keyval (text[0]);
}

/* ---------------------------------------------- placement */

void
flick_macos_place_dropdown (GdkSurface *surface, int height_percent)
{
  NSWindow *window;
  NSScreen *screen;
  NSRect area, frame;

  if (surface == NULL || !GDK_IS_MACOS_SURFACE (surface))
    return;
  window = (__bridge NSWindow *) gdk_macos_surface_get_native_window (GDK_MACOS_SURFACE (surface));
  if (window == nil)
    return;
  /* The screen with the pointer, below the menu bar. */
  screen = [NSScreen mainScreen];
  for (NSScreen *each in [NSScreen screens])
    if (NSPointInRect ([NSEvent mouseLocation], [each frame]))
      screen = each;
  area = [screen visibleFrame];
  frame = NSMakeRect (area.origin.x, NSMaxY (area) - area.size.height * height_percent / 100.0,
                      area.size.width, area.size.height * height_percent / 100.0);
  [window setLevel:NSFloatingWindowLevel];
  [window setCollectionBehavior:NSWindowCollectionBehaviorCanJoinAllSpaces
                                | NSWindowCollectionBehaviorFullScreenAuxiliary];
  [window setFrame:frame display:YES];
  if (@available (macOS 14.0, *))
    [NSApp activate];
  else
    {
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
      [NSApp activateIgnoringOtherApps:YES];
#pragma clang diagnostic pop
    }
  g_debug ("dropdown: placed on macOS at %.0f,%.0f %.0fx%.0f", frame.origin.x, frame.origin.y,
           frame.size.width, frame.size.height);
}

/* ---------------------------------------------- fonts */

gboolean
flick_macos_register_font (const char *path)
{
  CFErrorRef error = NULL;
  NSURL *url = [NSURL fileURLWithPath:[NSString stringWithUTF8String:path]];
  gboolean done = CTFontManagerRegisterFontsForURL ((__bridge CFURLRef) url, kCTFontManagerScopeProcess, &error);

  if (!done && error != NULL)
    {
      /* Already registered (a second call) is fine. */
      done = CFErrorGetCode (error) == kCTFontManagerErrorAlreadyRegistered;
      if (!done)
        g_warning ("%s: CoreText would not register it (error %ld)", path, (long) CFErrorGetCode (error));
      CFRelease (error);
    }
  return done;
}
