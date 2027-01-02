// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_window.c: the window on Wayland, through the client of wayland_wire.c, with no libwayland. The window is an
// xdg_toplevel of xdg-shell with its own decorations, as on X11. The view draws the title bar and its controls. The
// window draws a border of one pixel and rounds its corners, as Windows 11 gives a window its own. A press on the
// caption or a border asks the compositor to move or resize the window, which the compositor does from its own seat.
//
// The pixels go through shared memory of wl_shm. One memfd holds the frame, the last whole picture that the view gave,
// and three buffers that the compositor reads. A present puts its part of the raster into the frame. It then brings a
// free buffer up to the frame where the buffer is behind, draws the border on it, and commits it. The window writes no
// buffer that the compositor still reads, and a present with no free buffer waits for the next release.
//
// The view draws in the pixels of the buffer. The compositor gives a scale through wp_fractional_scale_v1 or the
// integer scale of the outputs. The window's size in the compositor's units times the scale is the raster's size. A
// viewport of wp_viewporter shows the raster at the size in units. The pointer's places come in units and go to the
// view in pixels.
//
// A compositor repeats no key: the client does, from the rate and the delay of wl_keyboard.repeat_info. The loop's wait
// ends at the next repeat. The keymap comes as XKB's text, and wayland_keymap.c reads it into the keyboard of the core
// protocol. Thus a key reads as it reads through XWayland, through x11_keys_lookup.
//
// The records of the windows, the connection's state and the keyboard are this file's own. Every window of the
// program shares the one connection, as the X11 body shares its display
//
// This file is the state machine: the setup of the connection and every event of it, given to the part that it
// is for. The logic that the events reach lives beside it. The pixels are in wayland_present.c, and the keys and
// the buttons in wayland_input.c. The calls of system.h are in wayland_system.c
#if defined(__linux__)
#include "text/messages/messages.h"

#include "wayland_keymap.h"
#include "wayland_window_internal.h"

static WaylandSystem s_systems[SYSTEM_WINDOWS];
static WaylandDisplay s_display;
static int s_display_open;

// ---- small helpers ----

// the milliseconds of the monotonic clock
long long wayland_now_ms(void)
{
    KernelTime now = {0, 0L};
    (void)kernel_clock_gettime(KERNEL_CLOCK_MONOTONIC, &now);
    return ((long long)now.tv_sec * 1000LL) + ((long long)now.tv_nsec / 1000000LL);
}

// a new object made by the request `opcode` of `object`, whose first argument is the new id. 0 where the wire has no id
// left
WaylandId wayland_made(WaylandWire *wire, WaylandId object, unsigned int opcode)
{
    const WaylandId made = wayland_wire_id(wire);
    if ((made == 0u) || !wayland_request(wire, object, opcode))
    {
        return 0u;
    }
    wayland_put_u32(wire, made);
    return made;
}

// a request of no arguments on `object`, where the object is
void wayland_plain(WaylandWire *wire, WaylandId object, unsigned int opcode)
{
    if ((object != 0u) && wayland_request(wire, object, opcode))
    {
        wayland_request_end(wire);
    }
}

// the pixel of the compositor's units `units`, a fixed number of 24.8 or a whole number times 256, at the window's
// scale
static int wayland_pixel(const WaylandSystem *system, embed_i32 units)
{
    const long long scaled = (long long)units * (long long)system->scale;
    return (int)(scaled / (256LL * (long long)WAYLAND_SCALE_UNIT));
}

// ---- the registry and the setup of the connection ----

// a global of the registry bound, at the version the client asks or the compositor's, the lower: the new id
static WaylandId wayland_bind(WaylandDisplay *display, embed_u32 name, const char *interface, embed_u32 offered,
                              embed_u32 wanted)
{
    WaylandWire *const wire = display->wire;
    const WaylandId made = wayland_wire_id(wire);
    if ((made == 0u) || !wayland_request(wire, display->registry, WL_REGISTRY_BIND))
    {
        return 0u;
    }
    wayland_put_u32(wire, name);
    wayland_put_string(wire, interface);
    wayland_put_u32(wire, (offered < wanted) ? offered : wanted);
    wayland_put_u32(wire, made);
    wayland_request_end(wire);
    return made;
}

int wayland_same(const char *one, const char *two)
{
    unsigned int at = 0u;
    while ((one[at] != '\0') && (one[at] == two[at]))
    {
        at += 1u;
    }
    return one[at] == two[at];
}

// Each output that has no description asked for one, where the compositor has xdg-output. The manager and an output
// can come in either order. Thus each global asks again
static void wayland_outputs_described(WaylandDisplay *display)
{
    for (unsigned int at = 0u; (display->outputs_described != 0u) && (at < display->output_count); at += 1u)
    {
        WaylandOutput *const output = &display->outputs[at];
        if (output->described == 0u)
        {
            output->described =
                wayland_made(display->wire, display->outputs_described, ZXDG_OUTPUT_MANAGER_GET_XDG_OUTPUT);
            wayland_put_u32(display->wire, output->id);
            wayland_request_end(display->wire);
        }
    }
}

// one global of the registry, bound where the window uses its interface
static void wayland_global(WaylandDisplay *display, WaylandEvent *event)
{
    const embed_u32 name = wayland_take_u32(event);
    unsigned int length = 0u;
    const char *const interface = wayland_take_string(event, &length);
    const embed_u32 version = wayland_take_u32(event);
    if (interface == EMBED_NULL)
    {
        return;
    }
    if (wayland_same(interface, "wl_compositor"))
    {
        // version 4 gives damage_buffer, and 6 gives the preferred scale of a buffer
        display->compositor_version = (version < 6u) ? version : 6u;
        display->compositor = wayland_bind(display, name, interface, version, 6u);
    }
    else if (wayland_same(interface, "wl_subcompositor"))
    {
        display->subcompositor = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "wl_shm"))
    {
        display->shm = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "xdg_wm_base"))
    {
        display->wm_base = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "wl_seat") && (display->seat == 0u))
    {
        // version 8 gives the wheel's value120, and the frames of the pointer come from version 5
        display->seat_version = (version < 8u) ? version : 8u;
        display->seat = wayland_bind(display, name, interface, version, 8u);
    }
    else if (wayland_same(interface, "zxdg_decoration_manager_v1"))
    {
        display->decorations = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "wp_viewporter"))
    {
        display->viewporter = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "wp_fractional_scale_manager_v1"))
    {
        display->fractional = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "zwp_relative_pointer_manager_v1"))
    {
        display->relative = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "zwp_pointer_constraints_v1"))
    {
        display->constraints = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "xdg_toplevel_icon_manager_v1"))
    {
        display->icons = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "xdg_wm_dialog_v1"))
    {
        display->dialogs = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "wl_data_device_manager"))
    {
        // version 1 has all that the selection needs
        display->data_devices = wayland_bind(display, name, interface, version, 1u);
    }
    else if (wayland_same(interface, "zxdg_output_manager_v1"))
    {
        display->outputs_described = wayland_bind(display, name, interface, version, 2u);
    }
    else if (wayland_same(interface, "wl_output") && (display->output_count < WAYLAND_OUTPUTS))
    {
        WaylandOutput *const output = &display->outputs[display->output_count];
        EMBED_CALL(memor.set, MemoriaCfg, .dst = output, .val = 0, .bytes = EMBED_SIZEOF(*output));
        output->name = name;
        output->scale = 1;
        // version 2 gives the scale and done
        output->id = wayland_bind(display, name, interface, version, 2u);
        display->output_count += 1u;
    }
    wayland_outputs_described(display);
}

// one event of an output: its place, its current mode, or its scale. Or one of its description: its place or its size
// in the compositor's units
static int wayland_output_event(WaylandDisplay *display, WaylandEvent *event)
{
    for (unsigned int at = 0u; at < display->output_count; at += 1u)
    {
        WaylandOutput *const output = &display->outputs[at];
        if ((output->described != 0u) && (output->described == event->object))
        {
            if (event->opcode == ZXDG_OUTPUT_LOGICAL_POSITION)
            {
                output->logical_x = wayland_take_i32(event);
                output->logical_y = wayland_take_i32(event);
            }
            else if (event->opcode == ZXDG_OUTPUT_LOGICAL_SIZE)
            {
                output->logical_width = wayland_take_i32(event);
                output->logical_height = wayland_take_i32(event);
            }
            return 1;
        }
        if (output->id != event->object)
        {
            continue;
        }
        if (event->opcode == WL_OUTPUT_GEOMETRY)
        {
            output->x = wayland_take_i32(event);
            output->y = wayland_take_i32(event);
        }
        else if (event->opcode == WL_OUTPUT_MODE)
        {
            const embed_u32 flags = wayland_take_u32(event);
            const embed_i32 width = wayland_take_i32(event);
            const embed_i32 height = wayland_take_i32(event);
            const embed_i32 refresh = wayland_take_i32(event);
            if (flags & WL_OUTPUT_MODE_CURRENT)
            {
                output->width = width;
                output->height = height;
                output->refresh = refresh;
            }
        }
        else if (event->opcode == WL_OUTPUT_SCALE)
        {
            const embed_i32 scale = wayland_take_i32(event);
            output->scale = (scale > 0) ? scale : 1;
        }
        return 1;
    }
    return 0;
}

// The configure of the xdg_surface: the toplevel's last configure applied and acknowledged. A size of 0 leaves the
// window's own. The first configure shows the window to the view
static void wayland_configured(WaylandSystem *system, embed_u32 serial)
{
    WaylandWire *const wire = system->display->wire;
    if (system->pending_width > 0)
    {
        // Explicit casts take sides above 0
        system->logical_width = (unsigned int)system->pending_width;
    }
    if (system->pending_height > 0)
    {
        system->logical_height = (unsigned int)system->pending_height;
    }
    const int edges_changed =
        (system->maximized != system->pending_maximized) || (system->tiled != system->pending_tiled);
    const int focus_changed = system->focused != system->pending_activated;
    system->maximized = system->pending_maximized;
    system->tiled = system->pending_tiled;
    system->focused = system->pending_activated;
    if (wayland_request(wire, system->xdg_surface, XDG_SURFACE_ACK_CONFIGURE))
    {
        wayland_put_u32(wire, serial);
        wayland_request_end(wire);
    }
    const int first = !system->configured;
    system->configured = 1;
    wayland_sized(system, first);
    if (first)
    {
        system->ground_at = wayland_now_ms() + WAYLAND_GROUND_MS;
        system->displayed = 1;
        EMBED_CALL(system->events->displayed, CallbackCfgEachDisplayedCfg, .context = system->context, .displayed = 1);
    }
    if (focus_changed)
    {
        EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                   .input = &(Input){.type = system->focused ? INPUT_FOCUS : INPUT_BLUR});
    }
    // A change of the edges or of the focus redraws them. A configure must have a commit after its ack, and the
    // commit of the frame carries it
    if (edges_changed || focus_changed || first || system->present_waiting)
    {
        wayland_commit(system);
    }
    else
    {
        wayland_plain(wire, system->surface, WL_SURFACE_COMMIT);
    }
    (void)wayland_wire_flush(wire);
}

// the toplevel's configure: its size in units and its states, kept for the configure of the xdg_surface
static void wayland_toplevel_configure(WaylandSystem *system, WaylandEvent *event)
{
    system->pending_width = wayland_take_i32(event);
    system->pending_height = wayland_take_i32(event);
    unsigned int length = 0u;
    const unsigned char *const states = wayland_take_array(event, &length);
    system->pending_maximized = 0;
    system->pending_activated = 0;
    system->pending_tiled = 0;
    for (unsigned int at = 0u; (states != EMBED_NULL) && ((at + 4u) <= length); at += 4u)
    {
        embed_u32 state = 0u;
        EMBED_CALL(memor.cpy, MemoriaCfg, .dst = &state, .src = states + at, .bytes = 4u);
        system->pending_maximized = system->pending_maximized || (state == XDG_TOPLEVEL_STATE_MAXIMIZED) ||
                                    (state == XDG_TOPLEVEL_STATE_FULLSCREEN);
        system->pending_activated = system->pending_activated || (state == XDG_TOPLEVEL_STATE_ACTIVATED);
        system->pending_tiled = system->pending_tiled || ((state >= XDG_TOPLEVEL_STATE_TILED_LEFT) &&
                                                          (state <= XDG_TOPLEVEL_STATE_TILED_BOTTOM));
    }
}

// the keymap of the compositor read from its descriptor into the core keyboard, and the descriptor closed
static void wayland_keymap_taken(WaylandDisplay *display, WaylandEvent *event)
{
    const embed_u32 format = wayland_take_u32(event);
    const embed_u32 size = wayland_take_u32(event);
    const int descriptor = wayland_wire_fd(display->wire);
    if (descriptor < 0)
    {
        return;
    }
    if ((format == WL_KEYBOARD_KEYMAP_XKB_V1) && (size > 1u))
    {
        // a mapping of MAP_PRIVATE, as version 7 of wl_keyboard asks of its client
        void *const mapped = kernel_mmap(EMBED_NULL, size, KERNEL_PROT_READ, KERNEL_MAP_PRIVATE, descriptor, 0);
        if (mapped != KERNEL_MAP_FAILED)
        {
            // the size counts the text's end, which the reader does not read
            (void)wayland_keymap_read(&display->keys, (const char *)mapped, size - 1u);
            (void)kernel_munmap(mapped, size);
        }
    }
    (void)kernel_close(descriptor);
}

// one event of the keyboard
static void wayland_keyboard_event(WaylandDisplay *display, WaylandEvent *event)
{
    if (event->opcode == WL_KEYBOARD_KEYMAP)
    {
        wayland_keymap_taken(display, event);
        return;
    }
    if (event->opcode == WL_KEYBOARD_REPEAT_INFO)
    {
        display->repeat_rate = wayland_take_i32(event);
        display->repeat_delay = wayland_take_i32(event);
        return;
    }
    if (event->opcode == WL_KEYBOARD_MODIFIERS)
    {
        (void)wayland_take_u32(event);
        const embed_u32 depressed = wayland_take_u32(event);
        const embed_u32 latched = wayland_take_u32(event);
        const embed_u32 locked = wayland_take_u32(event);
        const embed_u32 group = wayland_take_u32(event);
        display->state = wayland_keymap_state(depressed, latched, locked, group);
        return;
    }
    if (event->opcode == WL_KEYBOARD_ENTER)
    {
        display->input_serial = wayland_take_u32(event);
        const WaylandId surface = wayland_take_u32(event);
        display->keyboard_focus = EMBED_NULL;
        for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
        {
            display->keyboard_focus =
                (s_systems[at].taken && (s_systems[at].surface == surface)) ? &s_systems[at] : display->keyboard_focus;
        }
        return;
    }
    if (event->opcode == WL_KEYBOARD_LEAVE)
    {
        display->keyboard_focus = EMBED_NULL;
        display->repeating = 0;
        display->shift_alone = 0;
        display->key_held = 0u;
        return;
    }
    if ((event->opcode != WL_KEYBOARD_KEY) || (display->keyboard_focus == EMBED_NULL))
    {
        return;
    }
    display->input_serial = wayland_take_u32(event);
    (void)wayland_take_u32(event);
    // the compositor's keycode is evdev's, and the keymap's is 8 more, as XKB numbers the keys
    const unsigned int keycode = wayland_take_u32(event) + 8u;
    const embed_u32 state = wayland_take_u32(event);
    WaylandSystem *const system = display->keyboard_focus;
    if (state != 0u)
    {
        EMBED_CALL(wayland_key_press, SystemWaylandCtx, .system = system, .keycode = keycode, .repeat = (state == 2u));
        // the client repeats the key after the delay, at the rate, where the compositor repeats and the key is no
        // modifier
        if ((display->repeat_rate > 0) && !wayland_key_modifier(display, keycode))
        {
            display->repeating = 1;
            display->repeat_key = keycode;
            display->repeat_at = wayland_now_ms() + display->repeat_delay;
        }
    }
    else
    {
        if (display->repeating && (display->repeat_key == keycode))
        {
            display->repeating = 0;
        }
        EMBED_CALL(wayland_key_release, SystemWaylandCtx, .system = system, .keycode = keycode);
    }
}

WaylandSystem *wayland_window_at(unsigned int at)
{
    return s_systems[at].taken ? &s_systems[at] : EMBED_NULL;
}

// ---- the pointer ----

// the window whose surface is `surface`, or EMBED_NULL
static WaylandSystem *wayland_system_of(WaylandId surface)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (s_systems[at].taken && (s_systems[at].surface == surface))
        {
            return &s_systems[at];
        }
    }
    return EMBED_NULL;
}

// the pointer's place given to the window as a move
static void wayland_pointer_given(const WaylandDisplay *display, WaylandSystem *system)
{
    EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
               .input = &(Input){.type = INPUT_MOVED,
                                 .x = display->pointer_x,
                                 .y = display->pointer_y,
                                 .mods = wayland_mods(display->state)});
}

// one event of the pointer
static void wayland_pointer_event(WaylandDisplay *display, WaylandEvent *event)
{
    WaylandWire *const wire = display->wire;
    if (event->opcode == WL_POINTER_ENTER)
    {
        display->enter_serial = wayland_take_u32(event);
        display->pointer_focus = wayland_system_of(wayland_take_u32(event));
        const embed_i32 x = wayland_take_i32(event);
        const embed_i32 y = wayland_take_i32(event);
        // the window draws its own pointer over its pixels, and the compositor's cursor goes from it
        if (wayland_request(wire, display->pointer, WL_POINTER_SET_CURSOR))
        {
            wayland_put_u32(wire, display->enter_serial);
            wayland_put_u32(wire, 0u);
            wayland_put_i32(wire, 0);
            wayland_put_i32(wire, 0);
            wayland_request_end(wire);
            (void)wayland_wire_flush(wire);
        }
        if (display->pointer_focus != EMBED_NULL)
        {
            display->pointer_x = wayland_pixel(display->pointer_focus, x);
            display->pointer_y = wayland_pixel(display->pointer_focus, y);
            // The place of the enter is a move. No motion follows a pointer that comes to rest over the window. The
            // window draws no pointer until it has a place. A locked pointer enters at the lock's place, which the
            // window shows once the lock goes
            wayland_pointer_given(display, display->pointer_focus);
        }
        return;
    }
    WaylandSystem *const system = display->pointer_focus;
    if (event->opcode == WL_POINTER_LEAVE)
    {
        if (system != EMBED_NULL)
        {
            EMBED_CALL(system->events->input, EachInputCfg, .context = system->context, .input = LEFT_INPUT());
        }
        display->pointer_focus = EMBED_NULL;
        return;
    }
    if (event->opcode == WL_POINTER_FRAME)
    {
        wayland_scroll_given(display);
        return;
    }
    if (event->opcode == WL_POINTER_AXIS_DISCRETE)
    {
        const embed_u32 axis = wayland_take_u32(event);
        display->scroll_discrete[axis & 1u] += wayland_take_i32(event);
        return;
    }
    if (event->opcode == WL_POINTER_AXIS_VALUE120)
    {
        const embed_u32 axis = wayland_take_u32(event);
        display->scroll_value120[axis & 1u] += wayland_take_i32(event);
        return;
    }
    if (event->opcode == WL_POINTER_AXIS)
    {
        (void)wayland_take_u32(event);
        const embed_u32 axis = wayland_take_u32(event);
        display->scroll_fixed[axis & 1u] += wayland_take_i32(event);
        // a seat before version 5 sends no frame, and each axis event is its own
        if (display->seat_version < 5u)
        {
            wayland_scroll_given(display);
        }
        return;
    }
    if (system == EMBED_NULL)
    {
        return;
    }
    if (event->opcode == WL_POINTER_MOTION)
    {
        (void)wayland_take_u32(event);
        display->pointer_x = wayland_pixel(system, wayland_take_i32(event));
        display->pointer_y = wayland_pixel(system, wayland_take_i32(event));
        // the move of a locked pointer is no input: the motion of the mouse comes as raw input alone
        if (system->locked == 0u)
        {
            wayland_pointer_given(display, system);
        }
        return;
    }
    if (event->opcode == WL_POINTER_BUTTON)
    {
        const embed_u32 serial = wayland_take_u32(event);
        (void)wayland_take_u32(event);
        const embed_u32 button = wayland_take_u32(event);
        const embed_u32 state = wayland_take_u32(event);
        display->input_serial = serial;
        if (state != 0u)
        {
            display->press_serial = serial;
            // a press of a button with the shift key down is no tap of the shift key
            display->shift_alone = 0;
            wayland_button_press(system, button);
        }
        else if ((button == WAYLAND_BTN_LEFT) || (button == WAYLAND_BTN_MIDDLE) || (button == WAYLAND_BTN_RIGHT))
        {
            const unsigned int other = (button == WAYLAND_BTN_RIGHT) ? BUTTON_RIGHT : BUTTON_LEFT;
            EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                       .input = &(Input){.type = INPUT_UP,
                                         .x = display->pointer_x,
                                         .y = display->pointer_y,
                                         .button = (button == WAYLAND_BTN_MIDDLE) ? BUTTON_MIDDLE : other,
                                         .mods = wayland_mods(display->state)});
        }
    }
}

// one raw motion of the mouse, given as a relative input in its counts while the window reads raw input and has the
// focus. The counts come as fixed numbers, and their fractions wait for the next motion
static void wayland_relative_event(WaylandSystem *system, WaylandEvent *event)
{
    (void)wayland_take_u32(event);
    (void)wayland_take_u32(event);
    (void)wayland_take_i32(event);
    (void)wayland_take_i32(event);
    const embed_i32 dx = wayland_take_i32(event);
    const embed_i32 dy = wayland_take_i32(event);
    if (!system->raw || !system->focused)
    {
        return;
    }
    system->raw_rest_x += dx;
    system->raw_rest_y += dy;
    const int x = system->raw_rest_x / 256;
    const int y = system->raw_rest_y / 256;
    system->raw_rest_x -= x * 256;
    system->raw_rest_y -= y * 256;
    if ((x != 0) || (y != 0))
    {
        EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                   .input = &(Input){.type = INPUT_RELATIVE, .x = x, .y = y});
    }
}

// the seat's capabilities: the pointer and the keyboard taken where the seat has them, and let go where it lost them.
// Each window's relative pointer and lock go with the pointer and come back with the next one
static void wayland_seat_event(WaylandDisplay *display, WaylandEvent *event)
{
    if (event->opcode != WL_SEAT_CAPABILITIES)
    {
        return;
    }
    WaylandWire *const wire = display->wire;
    const embed_u32 capabilities = wayland_take_u32(event);
    if ((capabilities & WL_SEAT_POINTER) && (display->pointer == 0u))
    {
        display->pointer = wayland_made(wire, display->seat, WL_SEAT_GET_POINTER);
        wayland_request_end(wire);
        for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
        {
            if (s_systems[at].taken && (s_systems[at].surface != 0u))
            {
                wayland_pointer_parts_made(&s_systems[at]);
            }
        }
    }
    else if (!(capabilities & WL_SEAT_POINTER) && (display->pointer != 0u))
    {
        for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
        {
            if (s_systems[at].taken && (s_systems[at].surface != 0u))
            {
                wayland_pointer_parts_lost(&s_systems[at]);
            }
        }
        if (display->seat_version >= 3u)
        {
            wayland_plain(wire, display->pointer, WL_POINTER_RELEASE);
        }
        display->pointer = 0u;
        display->pointer_focus = EMBED_NULL;
    }
    if ((capabilities & WL_SEAT_KEYBOARD) && (display->keyboard == 0u))
    {
        display->keyboard = wayland_made(wire, display->seat, WL_SEAT_GET_KEYBOARD);
        wayland_request_end(wire);
    }
    else if (!(capabilities & WL_SEAT_KEYBOARD) && (display->keyboard != 0u))
    {
        if (display->seat_version >= 3u)
        {
            wayland_plain(wire, display->keyboard, WL_KEYBOARD_RELEASE);
        }
        display->keyboard = 0u;
        display->keyboard_focus = EMBED_NULL;
        display->repeating = 0;
    }
    (void)wayland_wire_flush(wire);
}

// ---- the events of a window's own objects ----

// a buffer that the compositor released, freed, and a present that waits for one committed
static int wayland_buffer_event(WaylandEvent *event)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        WaylandSystem *const system = &s_systems[at];
        for (unsigned int one = 0u; system->taken && (one < WAYLAND_BUFFERS); one += 1u)
        {
            if ((system->buffers[one].id == event->object) && (event->opcode == WL_BUFFER_RELEASE))
            {
                system->buffers[one].busy = 0;
                if (system->present_waiting)
                {
                    wayland_commit(system);
                }
                return 1;
            }
        }
    }
    return 0;
}

// the scale of the window found again, and the view told where it changed
static void wayland_rescaled(WaylandSystem *system, unsigned int fractional)
{
    const unsigned int scale = wayland_scale_found(system, (system->fractional != 0u) ? fractional : 0u);
    if ((scale == system->scale) || (fractional == 0u && system->fractional != 0u))
    {
        return;
    }
    system->scale = scale;
    if (system->configured)
    {
        wayland_sized(system, 0);
    }
}

// one event of a window's surface, xdg_surface, toplevel, decoration, fractional scale or relative pointer
static int wayland_window_event(WaylandSystem *system, WaylandEvent *event)
{
    if (event->object == system->xdg_surface)
    {
        if (event->opcode == XDG_SURFACE_CONFIGURE)
        {
            wayland_configured(system, wayland_take_u32(event));
        }
        return 1;
    }
    if (event->object == system->toplevel)
    {
        if (event->opcode == XDG_TOPLEVEL_CONFIGURE)
        {
            wayland_toplevel_configure(system, event);
        }
        else if (event->opcode == XDG_TOPLEVEL_CLOSE)
        {
            system->events->closing(system->context);
        }
        return 1;
    }
    if (event->object == system->decoration)
    {
        if (event->opcode == ZXDG_TOPLEVEL_DECORATION_CONFIGURE)
        {
            const int decorated = wayland_take_u32(event) == ZXDG_DECORATION_SERVER_SIDE;
            const int changed = decorated != system->decorated;
            system->decorated = decorated;
            if (changed && system->configured)
            {
                wayland_commit(system);
            }
        }
        return 1;
    }
    if (event->object == system->surface)
    {
        if ((event->opcode == WL_SURFACE_ENTER) || (event->opcode == WL_SURFACE_LEAVE))
        {
            const WaylandId output = wayland_take_u32(event);
            for (unsigned int at = 0u; at < system->display->output_count; at += 1u)
            {
                WaylandOutput *const on = &system->display->outputs[at];
                if (on->id == output)
                {
                    on->entered = (event->opcode == WL_SURFACE_ENTER) ? (on->entered | system->slot_bit)
                                                                      : (on->entered & ~system->slot_bit);
                }
            }
            if (system->fractional == 0u)
            {
                wayland_rescaled(system, 0u);
            }
        }
        return 1;
    }
    if (event->object == system->fractional)
    {
        if (event->opcode == WP_FRACTIONAL_SCALE_PREFERRED_SCALE)
        {
            const embed_u32 scale = wayland_take_u32(event);
            wayland_rescaled(system, (scale > 0u) ? scale : WAYLAND_SCALE_UNIT);
        }
        return 1;
    }
    if (event->object == system->relative)
    {
        if (event->opcode == ZWP_RELATIVE_POINTER_RELATIVE_MOTION)
        {
            wayland_relative_event(system, event);
        }
        return 1;
    }
    return event->object == system->locked;
}

// A global gone from the registry. A compositor need not send a surface's leave before its output goes, and labwc
// sends none. Thus the removal is the leave of each window on it. Its slot goes too. The outputs after it move down
// in their order, and the main one stays first. An output plugged in again finds a slot. wl_output of version 2 has
// no release, but its xdg-output has one
static void wayland_global_removed(WaylandDisplay *display, WaylandEvent *event)
{
    const embed_u32 name = wayland_take_u32(event);
    for (unsigned int at = 0u; at < display->output_count; at += 1u)
    {
        const WaylandOutput *const output = &display->outputs[at];
        if (output->name != name)
        {
            continue;
        }
        if ((output->described != 0u) && wayland_request(display->wire, output->described, ZXDG_OUTPUT_DESTROY))
        {
            wayland_request_end(display->wire);
        }
        const unsigned int after = display->output_count - at - 1u;
        if (after > 0u)
        {
            EMBED_CALL(memor.move_down, MemoriaCfg, .dst = &display->outputs[at], .src = &display->outputs[at + 1u],
                       .bytes = after * EMBED_SIZEOF(display->outputs[0]));
        }
        display->output_count -= 1u;
        // a window that takes its scale from its outputs finds it again without the one gone
        for (unsigned int each = 0u; each < SYSTEM_WINDOWS; each += 1u)
        {
            if (s_systems[each].taken && (s_systems[each].surface != 0u) && (s_systems[each].fractional == 0u))
            {
                wayland_rescaled(&s_systems[each], 0u);
            }
        }
        return;
    }
}

// one event of the connection given to the part that it is for
static void wayland_event(WaylandDisplay *display, WaylandEvent *event)
{
    WaylandWire *const wire = display->wire;
    if (event->object == WAYLAND_DISPLAY_ID)
    {
        // the wire handled the event, and a delete_id comes here too
        wayland_clipboard_id_free(display, wayland_take_u32(event));
        return;
    }
    if (event->object == display->registry)
    {
        if (event->opcode == WL_REGISTRY_GLOBAL)
        {
            wayland_global(display, event);
        }
        else if (event->opcode == WL_REGISTRY_GLOBAL_REMOVE)
        {
            wayland_global_removed(display, event);
        }
        return;
    }
    if (event->object == display->sync)
    {
        display->synced = 1;
        return;
    }
    if (event->object == display->wm_base)
    {
        if ((event->opcode == XDG_WM_BASE_PING) && wayland_request(wire, display->wm_base, XDG_WM_BASE_PONG))
        {
            wayland_put_u32(wire, wayland_take_u32(event));
            wayland_request_end(wire);
            (void)wayland_wire_flush(wire);
        }
        return;
    }
    if (event->object == display->seat)
    {
        wayland_seat_event(display, event);
        return;
    }
    if ((event->object == display->pointer) && (display->pointer != 0u))
    {
        wayland_pointer_event(display, event);
        return;
    }
    if ((event->object == display->keyboard) && (display->keyboard != 0u))
    {
        wayland_keyboard_event(display, event);
        return;
    }
    if (wayland_output_event(display, event) || wayland_buffer_event(event) || wayland_clipboard_event(display, event))
    {
        return;
    }
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (s_systems[at].taken && wayland_window_event(&s_systems[at], event))
        {
            return;
        }
    }
}

// every whole event of the buffer given out, while no window closed
void wayland_events_given(WaylandDisplay *display)
{
    WaylandEvent event;
    while (wayland_wire_next(display->wire, &event))
    {
        wayland_event(display, &event);
    }
}

// A round trip: the sync sent, and the events read and given out until its callback comes. 1, or 0 where the
// connection broke
static int wayland_round_trip(WaylandDisplay *display)
{
    WaylandWire *const wire = display->wire;
    display->synced = 0;
    display->sync = wayland_made(wire, WAYLAND_DISPLAY_ID, WL_DISPLAY_SYNC);
    wayland_request_end(wire);
    if (!wayland_wire_flush(wire))
    {
        return 0;
    }
    while (!display->synced)
    {
        KernelWait waited = {wayland_wire_descriptor(wire), KERNEL_POLLIN, 0};
        if ((kernel_poll(&waited, 1u, 5000) <= 0) || !wayland_wire_read(wire))
        {
            return 0;
        }
        wayland_events_given(display);
    }
    display->sync = 0u;
    return 1;
}

// The connection opened and its globals bound, with two round trips. The first lists the globals. The second
// brings the first state of the outputs and of the seat. 1, or 0 where the compositor lacks wl_compositor, wl_shm or
// xdg_wm_base
static int wayland_display_setup(WaylandDisplay *display)
{
    WaylandWire *const wire = display->wire;
    display->registry = wayland_made(wire, WAYLAND_DISPLAY_ID, WL_DISPLAY_GET_REGISTRY);
    wayland_request_end(wire);
    if (!wayland_round_trip(display) || !wayland_round_trip(display))
    {
        return 0;
    }
    return (display->compositor != 0u) && (display->shm != 0u) && (display->wm_base != 0u);
}

// The connection of the program's windows, opened with the first window and set up. EMBED_NULL where no compositor
// answers or it lacks what the window needs
WaylandDisplay *wayland_display_take(void)
{
    if (s_display_open)
    {
        return &s_display;
    }
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_display, .val = 0, .bytes = EMBED_SIZEOF(s_display));
    s_display.wire = wayland_wire_open();
    if (s_display.wire == EMBED_NULL)
    {
        return EMBED_NULL;
    }
    if (!wayland_display_setup(&s_display))
    {
        wayland_wire_close(s_display.wire);
        s_display.wire = EMBED_NULL;
        return EMBED_NULL;
    }
    s_display_open = 1;
    wayland_clipboard_open(&s_display);
    return &s_display;
}

// the connection closed where it holds no window
void wayland_display_let_go(void)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (s_systems[at].taken && (s_systems[at].surface != 0u))
        {
            return;
        }
    }
    if (s_display_open)
    {
        wayland_system_pointer_close();
        wayland_clipboard_close();
        wayland_wire_close(s_display.wire);
        s_display.wire = EMBED_NULL;
        s_display_open = 0;
    }
}

// ---- the calls of the body ----

int wayland_system_ready(void)
{
    if (s_display_open)
    {
        return 1;
    }
    const char *const named = kernel_getenv("WAYLAND_DISPLAY");
    const char *const given = kernel_getenv("WAYLAND_SOCKET");
    if (((named == EMBED_NULL) || (named[0] == '\0')) && ((given == EMBED_NULL) || (given[0] == '\0')))
    {
        return 0;
    }
    return wayland_display_take() != EMBED_NULL;
}

// the first record no window is on, cleared and taken: EMBED_NULL where every one is
WaylandSystem *wayland_record_take(void)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (!s_systems[at].taken)
        {
            EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_systems[at], .val = 0, .bytes = EMBED_SIZEOF(s_systems[at]));
            s_systems[at].taken = 1;
            s_systems[at].slot_bit = 1u << at;
            // a slot taken again starts on no output, whatever its last window was on
            for (unsigned int out = 0u; out < s_display.output_count; out += 1u)
            {
                s_display.outputs[out].entered &= ~s_systems[at].slot_bit;
            }
            s_systems[at].pool_fd = -1;
            s_systems[at].wake_pipe[0] = -1;
            s_systems[at].wake_pipe[1] = -1;
            return &s_systems[at];
        }
    }
    return EMBED_NULL;
}

WaylandDisplay *wayland_display_current(void)
{
    return s_display_open ? &s_display : EMBED_NULL;
}

const WaylandSystem *wayland_window_first(void)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (s_systems[at].taken && (s_systems[at].surface != 0u))
        {
            return &s_systems[at];
        }
    }
    return EMBED_NULL;
}

#endif
