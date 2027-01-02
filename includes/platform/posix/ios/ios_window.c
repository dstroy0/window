// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// ios_window.c: the window on iOS and iPadOS, through UIKit. This C file reaches UIKit through the runtime of
// Objective-C, as macos_window.c reaches AppKit. A program has one window there, and the system gives it its size.
//
// The call system_open keeps the events of the window and makes no window. The call system_run gives the main thread
// to UIKit. UIKit then makes a scene and calls the delegate of the scene. The delegate makes the window and its view.
// UIKit never gives the main thread back, and thus a close ends the process.
//
// The Info.plist of the app names the delegate of the scene, IOS_SCENE_DELEGATE. The system starts no app without it.
//
// The layer of the view shows the raster as an image of Core Graphics. The first finger on the view is the pointer,
// and a keyboard gives its keys. The thread wakes through a source of the main run loop. The main thread owns the
// record of the window
#if defined(__APPLE__)
#define _DARWIN_C_SOURCE
#include "../../../window/system.h"
#include "../../../window/window_thread/window_thread_calls.h"
#include "base/callback_cfg/callback_cfg.h"
#include "base/system_calls/system_calls.h"
#include "cellularum_laboro/cellularum_laboro.h"
#include "embed_atomic.h"
#include "ios_pad.h"
#include "ios_runtime.h"
#include "memoria_operor/memoria_operor.h"
#include "platform/platform.h"
#include "text/messages/messages.h"

#include <mach/mach_time.h>

// The calls and the name of a note that UIKit exports. A C file cannot read the headers of UIKit, which are
// Objective-C
extern int UIApplicationMain(int count, char **words, id application_class, id delegate_class);
extern BOOL UIAccessibilityIsReduceMotionEnabled(void);
extern id const UIAccessibilityReduceMotionStatusDidChangeNotification;

// the classes that this file makes: the delegate of the app, the delegate of its scene, the controller and the view
#define IOS_APP_DELEGATE "WindowAppDelegate"
#define IOS_SCENE_DELEGATE "WindowSceneDelegate"
#define IOS_CONTROLLER "WindowViewController"
#define IOS_VIEW "WindowView"

// The modifier flags of a key, as UIKey.h of the SDK gives them
#define IOS_FLAG_SHIFT (1UL << 17u)
#define IOS_FLAG_CONTROL (1UL << 18u)
#define IOS_FLAG_OPTION (1UL << 19u)
#define IOS_FLAG_COMMAND (1UL << 20u)

// The codes of the keys that the window names, as page 7 of the HID numbers them
#define IOS_KEY_ENTER 0x28L
#define IOS_KEY_ESCAPE 0x29L
#define IOS_KEY_BACKSPACE 0x2aL
#define IOS_KEY_TAB 0x2bL
#define IOS_KEY_SPACE 0x2cL
#define IOS_KEY_F1 0x3aL
#define IOS_KEY_F12 0x45L
#define IOS_KEY_INSERT 0x49L
#define IOS_KEY_HOME 0x4aL
#define IOS_KEY_PAGE_UP 0x4bL
#define IOS_KEY_DELETE 0x4cL
#define IOS_KEY_END 0x4dL
#define IOS_KEY_PAGE_DOWN 0x4eL
#define IOS_KEY_RIGHT 0x4fL
#define IOS_KEY_LEFT 0x50L
#define IOS_KEY_DOWN 0x51L
#define IOS_KEY_UP 0x52L
#define IOS_KEY_KEYPAD_ENTER 0x58L
#define IOS_KEY_CONTEXT_MENU 0x65L
#define IOS_KEY_CONTROL 0xe0L
#define IOS_KEY_SHIFT 0xe1L
#define IOS_KEY_OPTION 0xe2L
#define IOS_KEY_COMMAND 0xe3L
#define IOS_KEY_CONTROL_RIGHT 0xe4L
#define IOS_KEY_SHIFT_RIGHT 0xe5L
#define IOS_KEY_OPTION_RIGHT 0xe6L
#define IOS_KEY_COMMAND_RIGHT 0xe7L

// the refreshes of the screen in a second where the screen does not say
#define IOS_RATE 60L
#define IOS_NANOSECONDS 1000000000.0
// the longest side of a screen of an iPad in pixels, for a system that does not say
#define IOS_SIDE_MOST 2752u
// the light scheme, as the traits of a view number it
#define IOS_STYLE_LIGHT 1L

struct System
{
    int taken;
    id window;
    id view;
    // the source of the main run loop that a wake signals
    CFRunLoopSourceRef source;
    const SystemEvents *events;
    void *context;
    Raster displayed;
    int closed;
    // the client's sides in pixels, and the scale in percent that the last size went with
    unsigned int width;
    unsigned int height;
    int scale;
};

// the one window of the program
static System s_system;
static CGColorSpaceRef s_color_space;
// The time of the next refresh of the screen and the time between two, in ticks of the clock of mach. Both are 0 before
// the first refresh
static embed_atomic_word s_refresh_next;
static embed_atomic_word s_refresh_period;
static int s_begun;

typedef struct
{
    System *system;
    id object;
    id key;
    int down;
    VerbaLinea *line;
    const Input *input;
} IosWindowCtx;

static CGRect ios_rect(id receiver, const char *name)
{
    return ((CGRect (*)(id, SEL))objc_msgSend)(receiver, ios_selector(name));
}

// the scale of the view: its pixels over its points
static double ios_scale(const System *system)
{
    const double scale = ios_double(system->view, "contentScaleFactor");
    return (scale > 0.0) ? scale : 1.0;
}

EMBED_INLINE void ios_input(const IosWindowCtx *args)
{
    if (!args->system->closed)
    {
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context, .input = args->input);
    }
}

// The sides of the view read again in pixels. The window hears of them where they or the scale changed
static void ios_sized(System *system)
{
    const CGRect bounds = ios_rect(system->view, "bounds");
    const double scale = ios_scale(system);
    // the pixels of a client are far inside an unsigned int, and a scale in percent is a few hundred
    const unsigned int width = (unsigned int)((bounds.size.width * scale) + 0.5);
    const unsigned int height = (unsigned int)((bounds.size.height * scale) + 0.5);
    const int percent = (int)((scale * 100.0) + 0.5);
    if (system->closed || ((width == system->width) && (height == system->height) && (percent == system->scale)))
    {
        return;
    }
    system->width = width;
    system->height = height;
    system->scale = percent;
    const long said = ios_long(ios_send(system->window, "screen"), "maximumFramesPerSecond");
    const long rate = (said > 0L) ? said : IOS_RATE;
    EMBED_CALL(system->events->sized, EachWidthHeightScaleCfg, .context = system->context, .width = width,
               .height = height, .scale = percent, .frame_ms = (unsigned int)((1000L + (rate / 2L)) / rate));
}

// The raster given to the layer of the view as an image. The image has the sides of the client, and a row of the raster
// can be wider. The pixels are 0xAARRGGBB words, a BGRA pixel each in memory. The layer keeps the image past this call,
// and the program writes its next frame into the same pages. Thus the image has a copy of the pixels
static void ios_shown(const System *system)
{
    const Raster *const raster = &system->displayed;
    const unsigned int width = (raster->width < system->width) ? raster->width : system->width;
    const unsigned int height = (raster->height < system->height) ? raster->height : system->height;
    if (system->closed || (system->view == EMBED_NULL) || (raster->pixels == EMBED_NULL) || (width == 0u) ||
        (height == 0u))
    {
        return;
    }
    const embed_word row_bytes = (embed_word)raster->width * EMBED_SIZEOF(Color);
    // the bytes of a screen are far inside a CFIndex
    const CFDataRef pixels = CFDataCreate(EMBED_NULL, (const UInt8 *)raster->pixels, (CFIndex)(row_bytes * height));
    if (pixels == EMBED_NULL)
    {
        return;
    }
    const CGDataProviderRef provider = CGDataProviderCreateWithCFData(pixels);
    CFRelease(pixels);
    const CGImageRef image = CGImageCreate(width, height, 8u, 32u, row_bytes, s_color_space,
                                           kCGBitmapByteOrder32Little | (CGBitmapInfo)kCGImageAlphaNoneSkipFirst,
                                           provider, EMBED_NULL, false, kCGRenderingIntentDefault);
    CGDataProviderRelease(provider);
    if (image == EMBED_NULL)
    {
        return;
    }
    // Explicit cast takes the image as the object that the layer keeps, as Core Animation reads its contents
    (void)ios_send_id(ios_send(system->view, "layer"), "setContents:", (id)image);
    CGImageRelease(image);
    (void)ios_send(ios_class("CATransaction"), "flush");
}

// ---- the pointer ----

// The finger of `touches` on the view `self` given to the window as the input `type`. The view takes one finger at a
// time, and thus the set holds that one
static void ios_touched(id self, id touches, unsigned int type)
{
    System *const system = &s_system;
    const id touch = ios_send(touches, "anyObject");
    if (touch == EMBED_NULL)
    {
        return;
    }
    const CGPoint at = ((CGPoint (*)(id, SEL, id))objc_msgSend)(touch, ios_selector("locationInView:"), self);
    const double scale = ios_scale(system);
    // the pixels of a client are far inside an int
    EMBED_CALL(ios_input, IosWindowCtx, .system = system,
               .input =
                   &(Input){.type = type, .x = (int)(at.x * scale), .y = (int)(at.y * scale), .button = BUTTON_LEFT});
}

// A finger lands on the view. The pointer goes there first, and then its button goes down
static void ios_view_touch_down(id self, SEL command, id touches, id event)
{
    (void)command;
    (void)event;
    ios_touched(self, touches, INPUT_MOVED);
    ios_touched(self, touches, INPUT_DOWN);
}

static void ios_view_touch_moved(id self, SEL command, id touches, id event)
{
    (void)command;
    (void)event;
    ios_touched(self, touches, INPUT_MOVED);
}

// The finger leaves the view, or the system takes the touch for itself. The button goes up, and no pointer is there
static void ios_view_touch_up(id self, SEL command, id touches, id event)
{
    (void)command;
    (void)event;
    ios_touched(self, touches, INPUT_UP);
    EMBED_CALL(ios_input, IosWindowCtx, .system = &s_system, .input = LEFT_INPUT());
}

// ---- the keyboard ----

// The modifier keys down with the key `key`, as input_event.h names them. The command key and the control key are both
// Mod
static unsigned int ios_mods(id key)
{
    const unsigned long flags = ios_unsigned(key, "modifierFlags");
    return ((flags & IOS_FLAG_SHIFT) ? MOD_SHIFT : 0u) |
           ((flags & (IOS_FLAG_COMMAND | IOS_FLAG_CONTROL)) ? MOD_CONTROL : 0u) |
           ((flags & IOS_FLAG_OPTION) ? MOD_ALT : 0u);
}

// the name of the modifier key of the code `code`, or EMBED_NULL for another key
static const char *ios_modifier(long code)
{
    if ((code == IOS_KEY_SHIFT) || (code == IOS_KEY_SHIFT_RIGHT))
    {
        return "Shift";
    }
    if ((code == IOS_KEY_OPTION) || (code == IOS_KEY_OPTION_RIGHT))
    {
        return "Alt";
    }
    const int control = (code == IOS_KEY_CONTROL) || (code == IOS_KEY_CONTROL_RIGHT) || (code == IOS_KEY_COMMAND) ||
                        (code == IOS_KEY_COMMAND_RIGHT);
    return control ? "Control" : EMBED_NULL;
}

// the one character of the text `text` of a key, or 0 where the text has none or more than one
static unsigned short ios_character(id text)
{
    return ((text != EMBED_NULL) && (ios_unsigned(text, "length") == 1UL))
               ? ((unsigned short (*)(id, SEL, unsigned long))objc_msgSend)(text, ios_selector("characterAtIndex:"),
                                                                            0UL)
               : 0u;
}

// The name of the key `key` as the editor names a key, put on `line`. A key with no name of its own goes by its
// character. The answer is 1, or 0 for a key that has no name
EMBED_INLINE int ios_key_named(const IosWindowCtx *args)
{
    static const struct
    {
        long code;
        const char *name;
    } s_named[] = {{IOS_KEY_LEFT, "Left"},
                   {IOS_KEY_RIGHT, "Right"},
                   {IOS_KEY_UP, "Up"},
                   {IOS_KEY_DOWN, "Down"},
                   {IOS_KEY_HOME, "Home"},
                   {IOS_KEY_END, "End"},
                   {IOS_KEY_PAGE_UP, "PageUp"},
                   {IOS_KEY_PAGE_DOWN, "PageDown"},
                   {IOS_KEY_BACKSPACE, "Backspace"},
                   {IOS_KEY_DELETE, "Delete"},
                   {IOS_KEY_ENTER, "Enter"},
                   {IOS_KEY_KEYPAD_ENTER, "Enter"},
                   {IOS_KEY_TAB, "Tab"},
                   {IOS_KEY_ESCAPE, "Escape"},
                   {IOS_KEY_SPACE, "Space"},
                   {IOS_KEY_INSERT, "Insert"},
                   {IOS_KEY_CONTEXT_MENU, "ContextMenu"}};
    const long code = ios_long(args->key, "keyCode");
    for (unsigned int at = 0u; at < EMBED_SIZEOF(s_named) / EMBED_SIZEOF(s_named[0]); at += 1u)
    {
        if (s_named[at].code == code)
        {
            mmgr_line_put(args->line, s_named[at].name);
            return 1;
        }
    }
    if ((code >= IOS_KEY_F1) && (code <= IOS_KEY_F12))
    {
        mmgr_line_ch(args->line, 'F');
        mmgr_line_decimal(args->line, (unsigned long long)(code - IOS_KEY_F1) + 1ULL, 1u);
        return 1;
    }
    const unsigned short first = ios_character(ios_send(args->key, "charactersIgnoringModifiers"));
    if ((first > 0x20u) && (first < 0x7fu))
    {
        // a letter goes by its capital, and a digit or a punctuation key by its own character
        mmgr_line_ch(args->line, (char)(((first >= 'a') && (first <= 'z')) ? (first - 'a' + 'A') : first));
        return 1;
    }
    return 0;
}

// The key `key` pressed, `down` 1, or let go, `down` 0, given to the window by its bare name. A press then goes with
// its modifier keys too, and as text where the key types a character and Mod is not down
EMBED_INLINE void ios_key_moved(const IosWindowCtx *args)
{
    const unsigned int mods = ios_mods(args->key);
    const char *const modifier = ios_modifier(ios_long(args->key, "keyCode"));
    char own[32];
    VerbaLinea named = mmgr_line_over(own, EMBED_SIZEOF(own));
    if (modifier != EMBED_NULL)
    {
        mmgr_line_put(&named, modifier);
    }
    else
    {
        (void)EMBED_CALL(ios_key_named, IosWindowCtx, .key = args->key, .line = &named);
    }
    const int has_name = mmgr_line_finish(&named) != 0u;
    if (has_name)
    {
        EMBED_CALL(ios_input, IosWindowCtx, .system = args->system,
                   .input = args->down ? KEY_PRESSED_INPUT(own, mods, 0u) : KEY_RELEASED_INPUT(own, mods));
    }
    if (!args->down || (modifier != EMBED_NULL))
    {
        return;
    }
    if (has_name)
    {
        char whole[48];
        VerbaLinea line = mmgr_line_over(whole, EMBED_SIZEOF(whole));
        mmgr_line_put(&line, (mods & MOD_CONTROL) ? "Mod+" : "");
        mmgr_line_put(&line, (mods & MOD_ALT) ? "Alt+" : "");
        mmgr_line_put(&line, (mods & MOD_SHIFT) ? "Shift+" : "");
        mmgr_line_put(&line, own);
        (void)mmgr_line_finish(&line);
        EMBED_CALL(ios_input, IosWindowCtx, .system = args->system, .input = KEY_INPUT(whole));
    }
    const id typed = ios_send(args->key, "characters");
    const unsigned short character = ios_character(typed);
    if (!(mods & MOD_CONTROL) && (character >= 0x20u) && (character != 0x7fu))
    {
        const char *const text = ((const char *(*)(id, SEL))objc_msgSend)(typed, ios_selector("UTF8String"));
        EMBED_CALL(ios_input, IosWindowCtx, .system = args->system,
                   .input = TEXT_INPUT(text, cellul.len(&(CatenaFinitaCfg){.src = text, .cap = 8u})));
    }
}

// each key of the set `presses` given to the window. A press of a device that is no keyboard has no key
static void ios_pressed(id presses, int down)
{
    const id all = ios_send(presses, "allObjects");
    const unsigned long count = ios_unsigned(all, "count");
    for (unsigned long at = 0UL; at < count; at += 1UL)
    {
        const id press = ios_at(all, at);
        const id key = ios_send(press, "key");
        if (key != EMBED_NULL)
        {
            EMBED_CALL(ios_key_moved, IosWindowCtx, .system = &s_system, .key = key, .down = down);
        }
    }
}

static void ios_view_key_down(id self, SEL command, id presses, id event)
{
    (void)self;
    (void)command;
    (void)event;
    ios_pressed(presses, 1);
}

static void ios_view_key_up(id self, SEL command, id presses, id event)
{
    (void)self;
    (void)command;
    (void)event;
    ios_pressed(presses, 0);
}

// ---- the view, its controller and the scene ----

static BOOL ios_yes(id self, SEL command)
{
    (void)self;
    (void)command;
    return YES;
}

// The ticks of the clock of mach in `seconds` of it. A count past the life of a device is far inside 53 bits, and a
// double holds it whole
static embed_atomic_word_value ios_ticks(double seconds)
{
    mach_timebase_info_data_t base = {0u, 0u};
    if ((mach_timebase_info(&base) != 0) || (base.numer == 0u) || (seconds <= 0.0))
    {
        return 0u;
    }
    return (embed_atomic_word_value)((seconds * IOS_NANOSECONDS * (double)base.denom) / (double)base.numer);
}

// The link of the display fires at a refresh. It stores the time of the next one and the time between two, for
// system_refresh_wait
static void ios_view_refreshed(id self, SEL command, id link)
{
    (void)self;
    (void)command;
    const double next = ios_double(link, "targetTimestamp");
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &s_refresh_period,
               .value = ios_ticks(next - ios_double(link, "timestamp")));
    EMBED_CALL(embed_atomic_word_table.store, EmbedAtomicWordStoreCfg, .word = &s_refresh_next,
               .value = ios_ticks(next));
}

// UIKit lays the view out at its first size, and at each change of its size or of its screen
static void ios_view_laid(id self, SEL command)
{
    (void)self;
    (void)command;
    ios_sized(&s_system);
}

// the wish for less motion or the scheme of the system changed
static void ios_view_motion(id self, SEL command, id about)
{
    (void)self;
    (void)command;
    (void)about;
    if (!s_system.closed)
    {
        s_system.events->motion(s_system.context);
    }
}

// The scene of the app connects: the window and its view begin. The view takes the keys
static void ios_scene_connected(id self, SEL command, id scene, id session, id options)
{
    (void)self;
    (void)command;
    (void)session;
    (void)options;
    System *const system = &s_system;
    if (system->window != EMBED_NULL)
    {
        return;
    }
    system->window = ios_send_id(ios_send(ios_class("UIWindow"), "alloc"), "initWithWindowScene:", scene);
    system->view = ios_made(IOS_VIEW);
    const id controller = ios_made(IOS_CONTROLLER);
    (void)ios_send_id(controller, "setView:", system->view);
    (void)ios_send_id(system->window, "setRootViewController:", controller);
    (void)ios_send(controller, "release");
    ((void (*)(id, SEL, id, SEL, id, id))objc_msgSend)(
        ios_send(ios_class("NSNotificationCenter"), "defaultCenter"), ios_selector("addObserver:selector:name:object:"),
        system->view, ios_selector("motionChanged:"), UIAccessibilityReduceMotionStatusDidChangeNotification,
        (id)EMBED_NULL);
    const id link = ((id (*)(id, SEL, id, SEL))objc_msgSend)(ios_class("CADisplayLink"),
                                                             ios_selector("displayLinkWithTarget:selector:"),
                                                             system->view, ios_selector("refreshed:"));
    // Explicit cast takes the mode of Core Foundation as the string of Foundation that it is
    ((void (*)(id, SEL, id, id))objc_msgSend)(link, ios_selector("addToRunLoop:forMode:"),
                                              ios_send(ios_class("NSRunLoop"), "mainRunLoop"),
                                              (id)kCFRunLoopCommonModes);
    (void)ios_send(system->window, "makeKeyAndVisible");
    (void)ios_send(system->view, "becomeFirstResponder");
}

// the window takes the focus or loses it
static void ios_focused(unsigned int type)
{
    EMBED_CALL(ios_input, IosWindowCtx, .system = &s_system, .input = &(Input){.type = type});
}

static void ios_scene_active(id self, SEL command, id scene)
{
    (void)self;
    (void)command;
    (void)scene;
    ios_focused(INPUT_FOCUS);
}

static void ios_scene_inactive(id self, SEL command, id scene)
{
    (void)self;
    (void)command;
    (void)scene;
    ios_focused(INPUT_BLUR);
}

// the window goes off the screen or comes back on it
static void ios_displayed(int displayed)
{
    if (!s_system.closed)
    {
        EMBED_CALL(s_system.events->displayed, CallbackCfgEachDisplayedCfg, .context = s_system.context,
                   .displayed = displayed);
    }
}

static void ios_scene_foreground(id self, SEL command, id scene)
{
    (void)self;
    (void)command;
    (void)scene;
    ios_displayed(1);
}

static void ios_scene_background(id self, SEL command, id scene)
{
    (void)self;
    (void)command;
    (void)scene;
    ios_displayed(0);
}

static BOOL ios_app_launched(id self, SEL command, id application, id options)
{
    (void)self;
    (void)command;
    (void)application;
    (void)options;
    return YES;
}

// The run loop's source of a wake, on the main thread. A wake after the close ends the process, as UIKit keeps the
// thread. platform_process_ended closes the platform first. A wake reads the pads before the window runs
static void ios_woken(void *info)
{
    const System *const system = info;
    if (system->closed)
    {
        platform_process_ended(0);
    }
    ios_pads_read();
    system->events->woken(system->context);
}

// a method `name` of the types `types` given to `class` as `function`
static void ios_method(Class class, const char *name, IMP function, const char *types)
{
    (void)class_addMethod(class, ios_selector(name), function, types);
}

// the color space of the rasters and the four classes, made once
static void ios_begin(void)
{
    if (s_begun)
    {
        return;
    }
    s_begun = 1;
    s_color_space = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);

    const Class app = objc_allocateClassPair((Class)objc_getClass("UIResponder"), IOS_APP_DELEGATE, 0u);
    ios_method(app, "application:didFinishLaunchingWithOptions:", (IMP)ios_app_launched, "B@:@@");
    objc_registerClassPair(app);

    const Class scene = objc_allocateClassPair((Class)objc_getClass("UIResponder"), IOS_SCENE_DELEGATE, 0u);
    ios_method(scene, "scene:willConnectToSession:options:", (IMP)ios_scene_connected, "v@:@@@");
    ios_method(scene, "sceneDidBecomeActive:", (IMP)ios_scene_active, "v@:@");
    ios_method(scene, "sceneWillResignActive:", (IMP)ios_scene_inactive, "v@:@");
    ios_method(scene, "sceneWillEnterForeground:", (IMP)ios_scene_foreground, "v@:@");
    ios_method(scene, "sceneDidEnterBackground:", (IMP)ios_scene_background, "v@:@");
    // UIKit takes a class as the delegate of a scene only where the class names the protocol
    Protocol *const window_scene = objc_getProtocol("UIWindowSceneDelegate");
    Protocol *const any_scene = objc_getProtocol("UISceneDelegate");
    if (window_scene != EMBED_NULL)
    {
        (void)class_addProtocol(scene, window_scene);
    }
    if (any_scene != EMBED_NULL)
    {
        (void)class_addProtocol(scene, any_scene);
    }
    objc_registerClassPair(scene);

    // a game takes the whole screen, with no bar of the system over it
    const Class controller = objc_allocateClassPair((Class)objc_getClass("UIViewController"), IOS_CONTROLLER, 0u);
    ios_method(controller, "prefersStatusBarHidden", (IMP)ios_yes, "B@:");
    ios_method(controller, "prefersHomeIndicatorAutoHidden", (IMP)ios_yes, "B@:");
    objc_registerClassPair(controller);

    const Class view = objc_allocateClassPair((Class)objc_getClass("UIView"), IOS_VIEW, 0u);
    ios_method(view, "canBecomeFirstResponder", (IMP)ios_yes, "B@:");
    ios_method(view, "layoutSubviews", (IMP)ios_view_laid, "v@:");
    ios_method(view, "traitCollectionDidChange:", (IMP)ios_view_motion, "v@:@");
    ios_method(view, "refreshed:", (IMP)ios_view_refreshed, "v@:@");
    ios_method(view, "motionChanged:", (IMP)ios_view_motion, "v@:@");
    ios_method(view, "touchesBegan:withEvent:", (IMP)ios_view_touch_down, "v@:@@");
    ios_method(view, "touchesMoved:withEvent:", (IMP)ios_view_touch_moved, "v@:@@");
    ios_method(view, "touchesEnded:withEvent:", (IMP)ios_view_touch_up, "v@:@@");
    ios_method(view, "touchesCancelled:withEvent:", (IMP)ios_view_touch_up, "v@:@@");
    ios_method(view, "pressesBegan:withEvent:", (IMP)ios_view_key_down, "v@:@@");
    ios_method(view, "pressesEnded:withEvent:", (IMP)ios_view_key_up, "v@:@@");
    ios_method(view, "pressesCancelled:withEvent:", (IMP)ios_view_key_up, "v@:@@");
    objc_registerClassPair(view);
}

// ---- the calls of system.h ----

// The longest side of the screen for both sides. A person turns the screen, and a window then has either direction
void system_display_max(const SystemWidthCfg *args)
{
    const CGRect bounds = ios_rect(ios_send(ios_class("UIScreen"), "mainScreen"), "nativeBounds");
    const double side = (bounds.size.width > bounds.size.height) ? bounds.size.width : bounds.size.height;
    // the pixels of a screen are far inside an unsigned int
    *args->width = (side >= 1.0) ? (unsigned int)side : IOS_SIDE_MOST;
    *args->height = *args->width;
}

unsigned int platform_system_areas(const SystemAreasCfg *args)
{
    if (args->max == 0u)
    {
        return 0u;
    }
    unsigned int width = 0u;
    unsigned int height = 0u;
    EMBED_CALL(system_display_max, SystemWidthCfg, .width = &width, .height = &height);
    args->areas[0] = (WindowArea){0, 0, width, height};
    return 1u;
}

System *system_open(const SystemPositionTitleCfg *args)
{
    System *const system = &s_system;
    if (system->taken)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
        return EMBED_NULL;
    }
    memor.set(&(MemoriaCfg){.dst = system, .val = 0, .bytes = EMBED_SIZEOF(*system)});
    system->taken = 1;
    system->events = args->events;
    system->context = args->context;
    ios_begin();
    CFRunLoopSourceContext source = {.version = 0, .info = system, .perform = ios_woken};
    system->source = CFRunLoopSourceCreate(EMBED_NULL, 0, &source);
    CFRunLoopAddSource(CFRunLoopGetMain(), system->source, kCFRunLoopCommonModes);
    return system;
}

// the system gives an app one window, and a second one is a refusal
System *system_owner_open(const SystemPositionTitleCfg *args)
{
    mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
    return EMBED_NULL;
}

// The main thread given to UIKit, which never gives it back
void system_run(const SystemCfg *args)
{
    (void)args;
    (void)UIApplicationMain(*_NSGetArgc(), *_NSGetArgv(), (id)EMBED_NULL, ios_string(IOS_APP_DELEGATE));
}

void system_pumped(const SystemCfg *args)
{
    (void)args;
    while (CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.0, true) == kCFRunLoopRunHandledSource)
    {
    }
}

void *system_native(const SystemPositionCfg *args)
{
    return (void *)args->system_read->window;
}

// the next wake ends the process, after the event that asks for the close
void system_close(const SystemCfg *args)
{
    args->system->closed = 1;
    ios_pads_off();
    system_wake(args);
}

void system_free(const SystemCfg *args)
{
    System *const system = args->system;
    if (system->source != EMBED_NULL)
    {
        CFRunLoopSourceInvalidate(system->source);
        CFRelease(system->source);
        system->source = EMBED_NULL;
    }
    system->taken = 0;
}

void system_present(const SystemRasterCfg *args)
{
    args->system->displayed = *args->raster;
    ios_shown(args->system);
}

// a layer takes its contents whole, and thus a part shows the whole raster
void system_present_part(const SystemRasterCfg *args)
{
    if (!EMBED_CALL(glass_raster_rect.rect_empty, RasterRectCfg, .rect = args->part))
    {
        system_present(args);
    }
}

void system_wake(const SystemCfg *args)
{
    // a source's signal and the run loop's wake are safe from any thread
    CFRunLoopSourceSignal(args->system->source);
    CFRunLoopWakeUp(CFRunLoopGetMain());
}

int system_refresh_wait(void)
{
    // The link of the display rests while the app is off the screen. Thus the wait is for a time that the last refresh
    // gives, and never for the link. The next refresh is a whole count of periods after the last time
    const embed_atomic_word_value last =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_refresh_next);
    const embed_atomic_word_value period =
        EMBED_CALL(embed_atomic_word_table.load, EmbedAtomicWordLoadCfg, .word = &s_refresh_period);
    if ((last == 0u) || (period == 0u))
    {
        return 0;
    }
    const embed_atomic_word_value now = mach_absolute_time();
    const embed_atomic_word_value next = (now < last) ? last : (last + ((((now - last) / period) + 1u) * period));
    // the two words can come from two rates of the screen, and one period bounds the wait
    return mach_wait_until(((next - now) < period) ? next : (now + period)) == 0;
}

// the system shows the icon of the app, which its bundle holds
void system_icon(const SystemTitleIconCfg *args)
{
    (void)args;
}

// The system alone moves and sizes the window of an app. The window takes a close and no other act
void system_act(const SystemCfg *args)
{
    if (args->act == ACT_CLOSE)
    {
        args->system->events->closing(args->system->context);
    }
}

void system_on_position(const SystemPositionCfg *args)
{
    *args->position_out = (WindowPosition){0, 0, args->system_read->width, args->system_read->height, 1};
}

int platform_system_scale(const SystemPositionCfg *args)
{
    // a scale in percent is a few hundred
    return (int)((ios_scale(args->system_read) * 100.0) + 0.5);
}

int system_motion_reduce(const SystemPositionCfg *args)
{
    (void)args;
    return UIAccessibilityIsReduceMotionEnabled() ? 1 : 0;
}

int system_scheme_light(const SystemPositionCfg *args)
{
    return ios_long(ios_send(args->system_read->view, "traitCollection"), "userInterfaceStyle") == IOS_STYLE_LIGHT;
}

// a finger shows no pointer, and thus the window has no surface for one
void system_pointer_put(const SystemPointerCfg *args)
{
    (void)args;
}

void system_pointer_close(const SystemPointerCfg *args)
{
    (void)args;
}

// an input of a pad, given to the window of `context`
static void ios_pad_input(void *context, const Input *input)
{
    EMBED_CALL(ios_input, IosWindowCtx, .system = (System *)context, .input = input);
}

int system_pads(const SystemPadsCfg *args)
{
    ios_pads_off();
    return (args->on != 0) &&
           EMBED_CALL(ios_pads_on, IosPadsCfg, .each = ios_pad_input, .context = args->system, .pads = args);
}
#endif
