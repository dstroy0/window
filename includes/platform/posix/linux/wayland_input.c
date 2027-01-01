// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_input.c: the keys, the wheel and the buttons of Wayland given to the window, as the X11 body gives them.
// A key reads through the connection's core keyboard, from the compositor's keymap. The events of wayland_window.c
// call in here
#if defined(__linux__)
#include "wayland_window_internal.h"

// the edges of xdg_toplevel.resize, by the directions of _NET_WM_MOVERESIZE 0 to 7, which the hit of the view gives
static const unsigned int s_edges[8] = {5u, 1u, 9u, 8u, 10u, 2u, 6u, 4u};

// ---- the keyboard ----

// the modifiers of the window's input from the state of the core protocol
unsigned int wayland_mods(unsigned int state)
{
    return ((state & X11_SHIFT_MASK) ? MOD_SHIFT : 0u) | ((state & X11_CONTROL_MASK) ? MOD_CONTROL : 0u) |
           ((state & X11_MOD1_MASK) ? MOD_ALT : 0u);
}

// The name of the keysym `key` as the editor of the page names a key, put on `line`. 1, or 0 for a key that has no
// name. The names are the X11 body's, key for key
static int wayland_key_named(const SystemWaylandCtx *args)
{
    static const struct
    {
        embed_u32 key;
        const char *name;
    } s_named[] = {{SYSTEM_XK_LEFT, "Left"},
                   {SYSTEM_XK_RIGHT, "Right"},
                   {SYSTEM_XK_UP, "Up"},
                   {SYSTEM_XK_DOWN, "Down"},
                   {SYSTEM_XK_HOME, "Home"},
                   {SYSTEM_XK_END, "End"},
                   {SYSTEM_XK_PAGE_UP, "PageUp"},
                   {SYSTEM_XK_PAGE_DOWN, "PageDown"},
                   {SYSTEM_XK_BACKSPACE, "Backspace"},
                   {SYSTEM_XK_DELETE, "Delete"},
                   {SYSTEM_XK_RETURN, "Enter"},
                   {SYSTEM_XK_KP_ENTER, "Enter"},
                   {SYSTEM_XK_TAB, "Tab"},
                   {SYSTEM_XK_ISO_LEFT_TAB, "Tab"},
                   {SYSTEM_XK_ESCAPE, "Escape"},
                   {SYSTEM_XK_SPACE, "Space"},
                   {SYSTEM_XK_INSERT, "Insert"},
                   {SYSTEM_XK_MENU, "ContextMenu"},
                   {SYSTEM_XK_KP_ADD, "+"},
                   {SYSTEM_XK_KP_SUBTRACT, "-"},
                   {SYSTEM_XK_KP_INSERT, "Numpad0"},
                   {SYSTEM_XK_KP_END, "Numpad1"},
                   {SYSTEM_XK_KP_DOWN, "Numpad2"},
                   {SYSTEM_XK_KP_PAGE_DOWN, "Numpad3"},
                   {SYSTEM_XK_KP_LEFT, "Numpad4"},
                   {SYSTEM_XK_KP_BEGIN, "Numpad5"},
                   {SYSTEM_XK_KP_RIGHT, "Numpad6"},
                   {SYSTEM_XK_KP_HOME, "Numpad7"},
                   {SYSTEM_XK_KP_UP, "Numpad8"},
                   {SYSTEM_XK_KP_PAGE_UP, "Numpad9"},
                   {SYSTEM_XK_KP_DELETE, "NumpadDecimal"},
                   {SYSTEM_XK_KP_DECIMAL, "NumpadDecimal"},
                   {SYSTEM_XK_KP_MULTIPLY, "NumpadMultiply"},
                   {SYSTEM_XK_KP_DIVIDE, "NumpadDivide"}};
    const embed_u32 key = args->key;
    for (unsigned int at = 0u; at < EMBED_SIZEOF(s_named) / EMBED_SIZEOF(s_named[0]); at += 1u)
    {
        if (s_named[at].key == key)
        {
            mmgr_line_put(args->line, s_named[at].name);
            return 1;
        }
    }
    if ((key >= SYSTEM_XK_KP_0) && (key <= SYSTEM_XK_KP_9))
    {
        mmgr_line_put(args->line, "Numpad");
        mmgr_line_ch(args->line, (char)((key - SYSTEM_XK_KP_0) + '0'));
        return 1;
    }
    if ((key >= SYSTEM_XK_F1) && (key <= SYSTEM_XK_F12))
    {
        mmgr_line_ch(args->line, 'F');
        mmgr_line_decimal(args->line, (unsigned long long)(key - SYSTEM_XK_F1) + 1ULL, 1u);
        return 1;
    }
    if (((key >= SYSTEM_XK_A) && (key <= SYSTEM_XK_Z)) || ((key >= SYSTEM_XK_UPPER_A) && (key <= SYSTEM_XK_UPPER_Z)))
    {
        // a character's key goes by its capital
        mmgr_line_ch(args->line,
                     (char)(((key >= SYSTEM_XK_A) ? (key - SYSTEM_XK_A) : (key - SYSTEM_XK_UPPER_A)) + 'A'));
        return 1;
    }
    if ((key >= SYSTEM_XK_0) && (key <= SYSTEM_XK_9))
    {
        mmgr_line_ch(args->line, (char)((key - SYSTEM_XK_0) + '0'));
        return 1;
    }
    if ((key < 0x80u) && (key > SYSTEM_XK_SPACE))
    {
        // a punctuation key goes by its own character
        mmgr_line_ch(args->line, (char)key);
        return 1;
    }
    return 0;
}

// The key `keycode` pressed, `repeat` as given, or let go, given to the window by its bare name. The X11 body gives
// it the same way: from the keysym with no modifier down, a modifier key as Shift, Control or Alt
static void wayland_key_moved(const SystemWaylandCtx *args)
{
    char text[32];
    embed_u32 key = X11_NO_SYMBOL;
    (void)x11_keys_lookup(&args->system->display->keys, args->keycode, 0u, &key, text, EMBED_SIZEOF(text) - 1u);
    char own[32];
    VerbaLinea named = {own, EMBED_SIZEOF(own), 0ULL};
    int has_name = 1;
    if ((key == SYSTEM_XK_SHIFT_L) || (key == SYSTEM_XK_SHIFT_R))
    {
        mmgr_line_put(&named, "Shift");
    }
    else if ((key == SYSTEM_XK_CONTROL_L) || (key == SYSTEM_XK_CONTROL_R))
    {
        mmgr_line_put(&named, "Control");
    }
    else if ((key == SYSTEM_XK_ALT_L) || (key == SYSTEM_XK_ALT_R) || (key == SYSTEM_XK_META_L) ||
             (key == SYSTEM_XK_META_R))
    {
        mmgr_line_put(&named, "Alt");
    }
    else
    {
        has_name = EMBED_CALL(wayland_key_named, SystemWaylandCtx, .key = key, .line = &named);
    }
    if (!has_name || (mmgr_line_finish(&named) == 0ULL))
    {
        return;
    }
    const unsigned int mods = wayland_mods(args->system->display->state);
    // Explicit cast reads the flag of the repeat, 0 or 1, as the count of the input
    const Input *const input =
        args->pressed ? KEY_PRESSED_INPUT(own, mods, (unsigned int)args->repeat) : KEY_RELEASED_INPUT(own, mods);
    EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context, .input = input);
}

// whether the keysym of `keycode` is a modifier's or a lock's, which the client does not repeat
int wayland_key_modifier(const WaylandDisplay *display, unsigned int keycode)
{
    char text[8];
    embed_u32 key = X11_NO_SYMBOL;
    (void)x11_keys_lookup(&display->keys, keycode, 0u, &key, text, EMBED_SIZEOF(text) - 1u);
    return ((key >= SYSTEM_XK_SHIFT_L) && (key <= SYSTEM_XK_HYPER_R)) || (key == SYSTEM_XK_NUM_LOCK) ||
           (key == SYSTEM_XK_ISO_LEVEL3_SHIFT) || (key == SYSTEM_XK_CAPS_LOCK);
}

// A key press given to the window, as the X11 body gives it. It goes by its bare name, then as the editor's key
// after the modifiers down. Last it goes as text, where the key maps to a character and the control key is up
void wayland_key_press(const SystemWaylandCtx *args)
{
    WaylandDisplay *const display = args->system->display;
    const int repeated = args->repeat || (args->keycode == display->key_held);
    EMBED_CALL(wayland_key_moved, SystemWaylandCtx, .system = args->system, .keycode = args->keycode, .pressed = 1,
               .repeat = repeated);
    char text[32];
    embed_u32 key = X11_NO_SYMBOL;
    const unsigned int wrote =
        x11_keys_lookup(&display->keys, args->keycode, display->state, &key, text, EMBED_SIZEOF(text) - 1u);
    const unsigned int mods = wayland_mods(display->state);
    display->key_held = args->keycode;
    // a shift key down with no modifier down starts a tap, and every other key ends one
    const int shift = (key == SYSTEM_XK_SHIFT_L) || (key == SYSTEM_XK_SHIFT_R);
    display->shift_alone = shift && (repeated ? display->shift_alone : (mods == 0u));
    char own[32];
    VerbaLinea named = {own, EMBED_SIZEOF(own), 0ULL};
    const int has_name = EMBED_CALL(wayland_key_named, SystemWaylandCtx, .key = key, .line = &named);
    if (has_name && (mmgr_line_finish(&named) != 0ULL))
    {
        char whole[48];
        VerbaLinea line = {whole, EMBED_SIZEOF(whole), 0ULL};
        mmgr_line_put(&line, (mods & MOD_CONTROL) ? "Mod+" : "");
        mmgr_line_put(&line, (mods & MOD_ALT) ? "Alt+" : "");
        mmgr_line_put(&line, (mods & MOD_SHIFT) ? "Shift+" : "");
        mmgr_line_put(&line, own);
        (void)mmgr_line_finish(&line);
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   // a repeat is 0 or 1
                   .input = &(Input){.type = INPUT_KEY, .name = whole, .repeat = (unsigned int)repeated});
    }
    if ((wrote > 0u) && !(mods & MOD_CONTROL) && ((unsigned char)text[0] >= 0x20u) && ((unsigned char)text[0] != 0x7fu))
    {
        // the text as Latin-1, each byte a character, written as UTF-8
        char utf8[128];
        VerbaLinea line = {utf8, EMBED_SIZEOF(utf8), 0ULL};
        for (unsigned int at = 0u; at < wrote; at += 1u)
        {
            EMBED_CALL(line_character_internal.utf8_append, LineLetterCtx, .line = &line,
                       .character = (unsigned char)text[at]);
        }
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = TEXT_INPUT(utf8, line.at));
    }
}

// A key up given to the window. A shift key up that ends a tap goes to the window as the key Shift
void wayland_key_release(const SystemWaylandCtx *args)
{
    WaylandDisplay *const display = args->system->display;
    EMBED_CALL(wayland_key_moved, SystemWaylandCtx, .system = args->system, .keycode = args->keycode, .pressed = 0);
    char text[8];
    embed_u32 key = X11_NO_SYMBOL;
    (void)x11_keys_lookup(&display->keys, args->keycode, display->state, &key, text, EMBED_SIZEOF(text) - 1u);
    const int tapped = display->shift_alone && ((key == SYSTEM_XK_SHIFT_L) || (key == SYSTEM_XK_SHIFT_R));
    display->shift_alone = 0;
    display->key_held = 0u;
    if (tapped)
    {
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = KEY_INPUT("Shift"));
    }
}

// The key that the client repeats given again where its time came, and its next time set. The answer is the
// milliseconds to its next time, or -1 where no key repeats
int wayland_repeat_due(WaylandDisplay *display)
{
    if (!display->repeating || (display->keyboard_focus == EMBED_NULL))
    {
        display->repeating = 0;
        return -1;
    }
    const long long now = wayland_now_ms();
    if (now >= display->repeat_at)
    {
        EMBED_CALL(wayland_key_press, SystemWaylandCtx, .system = display->keyboard_focus,
                   .keycode = display->repeat_key, .repeat = 1);
        display->repeat_at = now + (1000LL / display->repeat_rate);
    }
    if (!display->repeating)
    {
        return -1;
    }
    const long long left = display->repeat_at - wayland_now_ms();
    return (left > 0LL) ? (int)left : 0;
}

// the scroll of the frame given to the window: each axis by value120, else by its notches, else by its units
void wayland_scroll_given(WaylandDisplay *display)
{
    WaylandSystem *const system = display->pointer_focus;
    for (unsigned int axis = 0u; axis < 2u; axis += 1u)
    {
        int value120 = display->scroll_value120[axis];
        if ((value120 == 0) && (display->scroll_discrete[axis] != 0))
        {
            value120 = display->scroll_discrete[axis] * WAYLAND_NOTCH;
        }
        if ((value120 == 0) && (display->scroll_fixed[axis] != 0))
        {
            // units with no notch: WAYLAND_SCROLL_NOTCH of them make a notch, and the rest waits for the next
            const int total = display->scroll_rest[axis] + ((display->scroll_fixed[axis] * WAYLAND_NOTCH) / 256);
            value120 = total / WAYLAND_SCROLL_NOTCH;
            display->scroll_rest[axis] = total - (value120 * WAYLAND_SCROLL_NOTCH);
        }
        display->scroll_value120[axis] = 0;
        display->scroll_discrete[axis] = 0;
        display->scroll_fixed[axis] = 0;
        if ((value120 == 0) || (system == EMBED_NULL))
        {
            continue;
        }
        if (axis == 0u)
        {
            EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                       .input = WHEEL_INPUT(display->pointer_x, display->pointer_y,
                                            (value120 * WHEEL_ROWS) / WAYLAND_NOTCH, value120, 0));
        }
        else
        {
            EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                       .input = WHEEL_INPUT(display->pointer_x, display->pointer_y, 0, 0, value120));
        }
    }
}

// A press of a button given to the window, as the X11 body gives it. The left one moves or resizes the window on
// its caption and its borders. The right one goes with a menu
void wayland_button_press(WaylandSystem *system, embed_u32 button)
{
    WaylandDisplay *const display = system->display;
    WaylandWire *const wire = display->wire;
    const unsigned int mods = wayland_mods(display->state);
    const int x = display->pointer_x;
    const int y = display->pointer_y;
    if (button == WAYLAND_BTN_LEFT)
    {
        static const int s_directions[13] = {-1, 8, 7, 3, 1, 5, 0, 2, 6, 4, -1, -1, -1};
        const unsigned int hit =
            EMBED_CALL(system->events->hit, EachInputCfg, .context = system->context, .input = MOVED_INPUT(x, y));
        const int direction = (hit < 13u) ? s_directions[hit] : -1;
        if ((direction == 8) && wayland_request(wire, system->toplevel, XDG_TOPLEVEL_MOVE))
        {
            wayland_put_u32(wire, display->seat);
            wayland_put_u32(wire, display->press_serial);
            wayland_request_end(wire);
            (void)wayland_wire_flush(wire);
        }
        else if ((direction >= 0) && (direction < 8) && wayland_request(wire, system->toplevel, XDG_TOPLEVEL_RESIZE))
        {
            wayland_put_u32(wire, display->seat);
            wayland_put_u32(wire, display->press_serial);
            wayland_put_u32(wire, s_edges[direction]);
            wayland_request_end(wire);
            (void)wayland_wire_flush(wire);
        }
        else
        {
            EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                       .input = DOWN_INPUT(x, y, mods));
        }
    }
    else if (button == WAYLAND_BTN_MIDDLE)
    {
        EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                   .input = &(Input){.type = INPUT_DOWN, .x = x, .y = y, .button = BUTTON_MIDDLE, .mods = mods});
    }
    else if (button == WAYLAND_BTN_RIGHT)
    {
        EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                   .input = &(Input){.type = INPUT_DOWN, .x = x, .y = y, .button = BUTTON_RIGHT, .mods = mods});
        EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                   .input = &(Input){.type = INPUT_MENU, .x = x, .y = y, .button = BUTTON_RIGHT, .mods = mods});
    }
}

#endif
