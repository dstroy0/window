// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_system.c: the calls of system.h on Wayland, which linux_system.c gives here. A window opens on the one
// connection, runs its events, acts on the compositor's toplevel, and reads the outputs
#if defined(__linux__)
#include "text/messages/messages.h"

#include "linux_pad.h"
#include "wayland_window_internal.h"

// The surface of the record made with its xdg_surface and toplevel, its title, its least size and its parent. Then
// its decoration, its viewport and its fractional scale. Last, a commit with no buffer asks for the first configure
static void wayland_window_init(WaylandSystem *system, const SystemPositionTitleCfg *args)
{
    WaylandDisplay *const display = system->display;
    WaylandWire *const wire = display->wire;
    // A compositor leaves a floating window's first size to the client, where a window manager of X11 fits it to the
    // screen. The window keeps inside the largest output, as the view's rasters hold the desktop at most
    WaylandExtent extent;
    wayland_extent_read(display, &extent);
    const unsigned int asked_width = (args->place->width > 0u) ? args->place->width : POSITION_MIN_WIDTH;
    const unsigned int asked_height = (args->place->height > 0u) ? args->place->height : POSITION_MIN_HEIGHT;
    system->logical_width =
        ((extent.largest_width > 0u) && (asked_width > extent.largest_width)) ? extent.largest_width : asked_width;
    system->logical_height =
        ((extent.largest_height > 0u) && (asked_height > extent.largest_height)) ? extent.largest_height : asked_height;
    system->scale = WAYLAND_SCALE_UNIT;
    system->surface = wayland_made(wire, display->compositor, WL_COMPOSITOR_CREATE_SURFACE);
    wayland_request_end(wire);
    system->xdg_surface = wayland_made(wire, display->wm_base, XDG_WM_BASE_GET_XDG_SURFACE);
    wayland_put_u32(wire, system->surface);
    wayland_request_end(wire);
    system->toplevel = wayland_made(wire, system->xdg_surface, XDG_SURFACE_GET_TOPLEVEL);
    wayland_request_end(wire);
    if (wayland_request(wire, system->toplevel, XDG_TOPLEVEL_SET_TITLE))
    {
        wayland_put_string(wire, args->title);
        wayland_request_end(wire);
    }
    char name[LINUX_PROGRAM_NAME_BYTES];
    if ((linux_program_name(name) != 0u) && wayland_request(wire, system->toplevel, XDG_TOPLEVEL_SET_APP_ID))
    {
        wayland_put_string(wire, name);
        wayland_request_end(wire);
    }
    if (wayland_request(wire, system->toplevel, XDG_TOPLEVEL_SET_MIN_SIZE))
    {
        // The least size that the compositor drags the window to, as the X11 body asks it, in units. A window owned
        // goes no smaller than it opened, as on Windows
        const int owned = system->owner != EMBED_NULL;
        wayland_put_i32(wire, (embed_i32)(owned ? system->logical_width : POSITION_MIN_WIDTH));
        wayland_put_i32(wire, (embed_i32)(owned ? system->logical_height : POSITION_MIN_HEIGHT));
        wayland_request_end(wire);
    }
    if ((system->owner != EMBED_NULL) && wayland_request(wire, system->toplevel, XDG_TOPLEVEL_SET_PARENT))
    {
        // the compositor keeps a window with a parent in front of it, as WM_TRANSIENT_FOR does on X11
        wayland_put_u32(wire, system->owner->toplevel);
        wayland_request_end(wire);
        if (args->modal && (display->dialogs != 0u))
        {
            system->dialog = wayland_made(wire, display->dialogs, XDG_WM_DIALOG_GET_XDG_DIALOG);
            wayland_put_u32(wire, system->toplevel);
            wayland_request_end(wire);
            wayland_plain(wire, system->dialog, XDG_DIALOG_SET_MODAL);
        }
    }
    if (display->decorations != 0u)
    {
        // The mode goes before the first commit, as the open asks. The compositor's configure of the decoration then
        // says which it gives
        system->decoration = wayland_made(wire, display->decorations, ZXDG_DECORATION_MANAGER_GET_TOPLEVEL_DECORATION);
        wayland_put_u32(wire, system->toplevel);
        wayland_request_end(wire);
        if (wayland_request(wire, system->decoration, ZXDG_TOPLEVEL_DECORATION_SET_MODE))
        {
            wayland_put_u32(wire, args->decorated ? ZXDG_DECORATION_SERVER_SIDE : ZXDG_DECORATION_CLIENT_SIDE);
            wayland_request_end(wire);
        }
    }
    if (display->viewporter != 0u)
    {
        system->viewport = wayland_made(wire, display->viewporter, WP_VIEWPORTER_GET_VIEWPORT);
        wayland_put_u32(wire, system->surface);
        wayland_request_end(wire);
    }
    if ((display->fractional != 0u) && (system->viewport != 0u))
    {
        // a fraction of a scale needs the viewport to show the pixels at the size in units
        system->fractional = wayland_made(wire, display->fractional, WP_FRACTIONAL_SCALE_MANAGER_GET_FRACTIONAL_SCALE);
        wayland_put_u32(wire, system->surface);
        wayland_request_end(wire);
    }
    if (args->place->maximized)
    {
        wayland_plain(wire, system->toplevel, XDG_TOPLEVEL_SET_MAXIMIZED);
    }
    wayland_plain(wire, system->surface, WL_SURFACE_COMMIT);
    (void)wayland_wire_flush(wire);
}

WaylandSystem *wayland_system_open(const SystemPositionTitleCfg *args)
{
    WaylandDisplay *const display = wayland_display_take();
    if (display == EMBED_NULL)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.no-display"));
        return EMBED_NULL;
    }
    WaylandSystem *const system = wayland_record_take();
    if (system == EMBED_NULL)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
        return EMBED_NULL;
    }
    system->display = display;
    system->events = args->events;
    system->context = args->context;
    if (kernel_pipe2(system->wake_pipe, KERNEL_O_CLOEXEC) != 0)
    {
        system->taken = 0;
        wayland_display_let_go();
        mmgr_line_put(args->err_msg, command_line_message("window.wake-pipe-failed"));
        return EMBED_NULL;
    }
    wayland_window_init(system, args);
    return system;
}

WaylandSystem *wayland_system_owner_open(const SystemPositionTitleCfg *args, WaylandSystem *owner)
{
    WaylandSystem *const system = wayland_record_take();
    if (system == EMBED_NULL)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
        return EMBED_NULL;
    }
    system->display = owner->display;
    system->events = args->events;
    system->context = args->context;
    system->owner = owner;
    owner->owned = system;
    wayland_window_init(system, args);
    return system;
}

// The events that wait on the connection read and given out
static void wayland_events_taken(WaylandSystem *system)
{
    WaylandDisplay *const display = system->display;
    wayland_events_given(display);
    wayland_clipboard_turn(display);
    (void)wayland_wire_flush(display->wire);
}

void wayland_system_run(WaylandSystem *system)
{
    WaylandDisplay *const display = system->display;
    // the connection, the pipe that wakes the thread, the descriptors of the pads, then the programs that paste
    KernelWait waited[2u + LINUX_PADS_WAITS + WAYLAND_SERVED];
    while (!system->closed)
    {
        wayland_events_taken(system);
        if (system->closed || wayland_wire_broken(display->wire))
        {
            break;
        }
        const int repeat_wait = wayland_repeat_due(display);
        if (system->closed)
        {
            // the key that repeats closed the window, and no event has to come after that to end a wait
            break;
        }
        const int ground_wait = wayland_ground_due(system);
        // -1 is a wait with no end, and else the shorter of the two ends the wait
        const int wait =
            ((ground_wait >= 0) && ((repeat_wait < 0) || (ground_wait < repeat_wait))) ? ground_wait : repeat_wait;
        waited[0] = (KernelWait){wayland_wire_descriptor(display->wire), KERNEL_POLLIN, 0};
        waited[1] = (KernelWait){system->wake_pipe[0], KERNEL_POLLIN, 0};
        const unsigned int pads = EMBED_CALL(linux_pads_waits, LinuxPadsCfg, .waits = waited + 2);
        const unsigned int pastes = wayland_clipboard_waits(waited + 2u + pads);
        const int ready = kernel_poll(waited, 2u + pads + pastes, wait);
        if (ready < 0)
        {
            continue;
        }
        if (ready == 0)
        {
            continue;
        }
        EMBED_CALL(linux_pads_ready, LinuxPadsCfg, .waits_read = waited + 2, .count = pads);
        wayland_clipboard_ready(waited + 2u + pads, pastes);
        if (waited[0].revents & KERNEL_POLLIN)
        {
            if (!wayland_wire_read(display->wire))
            {
                // the compositor went: the window closes as a close of its own asks
                system->events->closing(system->context);
                break;
            }
        }
        if (waited[1].revents & KERNEL_POLLIN)
        {
            char drained[64];
            while (kernel_read(system->wake_pipe[0], drained, EMBED_SIZEOF(drained)) ==
                   (kernel_ssize)EMBED_SIZEOF(drained))
            {
                // each pass empties the pipe of as much as it reads
            }
            system->events->woken(system->context);
        }
    }
}

void wayland_system_pumped(WaylandSystem *system)
{
    wayland_events_taken(system);
}

void wayland_system_close(WaylandSystem *system)
{
    system->closed = 1;
    EMBED_CALL(linux_pads_off, LinuxPadsCfg, .context = system);
    WaylandDisplay *const display = system->display;
    if ((display == EMBED_NULL) || (system->surface == 0u))
    {
        return;
    }
    WaylandWire *const wire = display->wire;
    if (display->pointer_focus == system)
    {
        display->pointer_focus = EMBED_NULL;
    }
    if (display->keyboard_focus == system)
    {
        display->keyboard_focus = EMBED_NULL;
        display->repeating = 0;
    }
    wayland_plain(wire, system->locked, ZWP_LOCKED_POINTER_DESTROY);
    wayland_plain(wire, system->relative, ZWP_RELATIVE_POINTER_DESTROY);
    wayland_plain(wire, system->fractional, WP_FRACTIONAL_SCALE_DESTROY);
    wayland_plain(wire, system->viewport, WP_VIEWPORT_DESTROY);
    wayland_plain(wire, system->decoration, ZXDG_TOPLEVEL_DECORATION_DESTROY);
    wayland_plain(wire, system->dialog, XDG_DIALOG_DESTROY);
    wayland_plain(wire, system->toplevel, XDG_TOPLEVEL_DESTROY);
    wayland_plain(wire, system->xdg_surface, XDG_SURFACE_DESTROY);
    wayland_plain(wire, system->surface, WL_SURFACE_DESTROY);
    wayland_pool_release(system);
    (void)wayland_wire_flush(wire);
    system->surface = 0u;
    if (system->owner != EMBED_NULL)
    {
        system->owner->owned = EMBED_NULL;
    }
}

void wayland_system_free(WaylandSystem *system)
{
    if (system->owner == EMBED_NULL)
    {
        (void)kernel_close(system->wake_pipe[0]);
        (void)kernel_close(system->wake_pipe[1]);
    }
    system->taken = 0;
    wayland_display_let_go();
}

void wayland_system_wake(WaylandSystem *system)
{
    const char one = 1;
    // a window owned wakes its owner's loop, which runs its events
    WaylandSystem *const running = (system->owner != EMBED_NULL) ? system->owner : system;
    (void)kernel_write(running->wake_pipe[1], &one, 1u);
}

int wayland_system_refresh_wait(void)
{
    // the window paints at the view's pace, as on X11
    return 0;
}

// The relative pointer and the lock that the window asks for, made on the seat's pointer where the compositor has them.
// Else the window has no raw input, as on an X server with no input extension
void wayland_pointer_parts_made(WaylandSystem *system)
{
    WaylandDisplay *const display = system->display;
    WaylandWire *const wire = display->wire;
    if (system->raw_wished && (system->relative == 0u) && (display->relative != 0u) && (display->pointer != 0u))
    {
        system->relative = wayland_made(wire, display->relative, ZWP_RELATIVE_POINTER_MANAGER_GET_RELATIVE_POINTER);
        wayland_put_u32(wire, display->pointer);
        wayland_request_end(wire);
    }
    system->raw = system->raw_wished && (system->relative != 0u);
    // the pointer locked where it is until the lock goes
    if (system->lock_wished && (system->locked == 0u) && (display->constraints != 0u) && (display->pointer != 0u))
    {
        system->locked = wayland_made(wire, display->constraints, ZWP_POINTER_CONSTRAINTS_LOCK_POINTER);
        wayland_put_u32(wire, system->surface);
        wayland_put_u32(wire, display->pointer);
        wayland_put_u32(wire, 0u);
        wayland_put_u32(wire, ZWP_POINTER_CONSTRAINTS_PERSISTENT);
        wayland_request_end(wire);
    }
}

// The relative pointer and the lock let go with the seat's pointer. A relative pointer of a released wl_pointer gives
// no motion. The lock goes too, as a second lock on the surface is a protocol error. The wishes stay
void wayland_pointer_parts_lost(WaylandSystem *system)
{
    WaylandWire *const wire = system->display->wire;
    wayland_plain(wire, system->locked, ZWP_LOCKED_POINTER_DESTROY);
    system->locked = 0u;
    wayland_plain(wire, system->relative, ZWP_RELATIVE_POINTER_DESTROY);
    system->relative = 0u;
    system->raw = 0;
}

void wayland_system_act(WaylandSystem *system, unsigned int act)
{
    WaylandDisplay *const display = system->display;
    WaylandWire *const wire = display->wire;
    if (act == ACT_MINIMIZE)
    {
        wayland_plain(wire, system->toplevel, XDG_TOPLEVEL_SET_MINIMIZED);
    }
    else if (act == ACT_MAXIMIZE)
    {
        wayland_plain(wire, system->toplevel,
                      system->maximized ? XDG_TOPLEVEL_UNSET_MAXIMIZED : XDG_TOPLEVEL_SET_MAXIMIZED);
    }
    else if ((act == ACT_RAW_ON) || (act == ACT_RAW_OFF))
    {
        // the raw motion of the mouse through zwp_relative_pointer_v1
        system->raw_wished = act == ACT_RAW_ON;
        if (!system->raw_wished)
        {
            wayland_plain(wire, system->relative, ZWP_RELATIVE_POINTER_DESTROY);
            system->relative = 0u;
        }
        wayland_pointer_parts_made(system);
        system->raw_rest_x = 0;
        system->raw_rest_y = 0;
    }
    else if (act == ACT_LOCK_ON)
    {
        // the pointer locked through zwp_pointer_constraints_v1
        system->lock_wished = 1;
        wayland_pointer_parts_made(system);
    }
    else if (act == ACT_LOCK_OFF)
    {
        system->lock_wished = 0;
        wayland_plain(wire, system->locked, ZWP_LOCKED_POINTER_DESTROY);
        system->locked = 0u;
    }
    else if (act == ACT_DISPLAY_NEXT)
    {
        // A client of xdg-shell places no window: the compositor alone moves a window between its outputs. The act
        // does nothing here, and the keys of the compositor move the window
    }
    else if ((act == ACT_DECORATED) || (act == ACT_UNDECORATED))
    {
        // the compositor's decorations asked or taken off: its configure of the decoration says which it gives
        if ((system->decoration != 0u) && wayland_request(wire, system->decoration, ZXDG_TOPLEVEL_DECORATION_SET_MODE))
        {
            wayland_put_u32(wire, (act == ACT_DECORATED) ? ZXDG_DECORATION_SERVER_SIDE : ZXDG_DECORATION_CLIENT_SIDE);
            wayland_request_end(wire);
        }
    }
    else
    {
        system->events->closing(system->context);
    }
    (void)wayland_wire_flush(wire);
}

void wayland_system_on_position(const WaylandSystem *system, WindowPosition *position)
{
    // A client of xdg-shell has no place on the outputs: the compositor keeps it. The size is the window's in pixels
    position->x = 0;
    position->y = 0;
    position->width = system->width;
    position->height = system->height;
    position->maximized = system->maximized;
}

int wayland_system_scale(const WaylandSystem *system)
{
    return (int)((system->scale * 100u) / WAYLAND_SCALE_UNIT);
}

int wayland_system_motion_reduce(const WaylandSystem *system)
{
    // the settings of the desktop come through XSETTINGS on X11, and Wayland carries none of its own
    (void)system;
    return 0;
}

int wayland_system_scheme_light(const WaylandSystem *system)
{
    (void)system;
    return 0;
}

void *wayland_system_native(const WaylandSystem *system)
{
    return (void *)(unsigned long)system->surface;
}

// an input of a pad given to the window `context` as its other inputs go
static void wayland_pad_input(void *context, const Input *input)
{
    const WaylandSystem *const system = (const WaylandSystem *)context;
    EMBED_CALL(system->events->input, EachInputCfg, .context = system->context, .input = input);
}

int wayland_system_pads(WaylandSystem *system, const SystemPadsCfg *args)
{
    if (!args->on)
    {
        EMBED_CALL(linux_pads_off, LinuxPadsCfg, .context = system);
        return 0;
    }
    return EMBED_CALL(linux_pads_on, LinuxPadsCfg, .each = wayland_pad_input, .context = system, .pads = args);
}

// ---- the outputs, from a connection of their own ----

void wayland_system_display_max(const SystemWidthCfg *args)
{
    *args->width = 0u;
    *args->height = 0u;
    WaylandDisplay *const display = wayland_display_take();
    if (display == EMBED_NULL)
    {
        return;
    }
    WaylandExtent extent;
    wayland_extent_read(display, &extent);
    // A window's raster is at most the desktop's extent at the largest scale of its outputs. A window spans no more
    // than the desktop, and its pixels are its units times its scale
    *args->width = ((extent.width * extent.scale) + WAYLAND_SCALE_UNIT - 1u) / WAYLAND_SCALE_UNIT;
    *args->height = ((extent.height * extent.scale) + WAYLAND_SCALE_UNIT - 1u) / WAYLAND_SCALE_UNIT;
    wayland_display_let_go();
}

int wayland_system_scaled(void)
{
    if (!wayland_system_ready())
    {
        return 0;
    }
    // wl_output rounds a scale such as 1.25 up to 2, and thus 1 says that nothing stretches a window
    const WaylandDisplay *const display = wayland_display_take();
    for (unsigned int at = 0u; at < display->output_count; at += 1u)
    {
        if (display->outputs[at].scale > 1)
        {
            return 1;
        }
    }
    wayland_display_let_go();
    return 0;
}

unsigned int wayland_system_areas(const SystemAreasCfg *args)
{
    if (args->max == 0u)
    {
        return 0u;
    }
    WaylandDisplay *const display = wayland_display_take();
    if (display == EMBED_NULL)
    {
        return 0u;
    }
    unsigned int count = 0u;
    for (unsigned int at = 0u; (at < display->output_count) && (count < args->max); at += 1u)
    {
        // an area is in the compositor's units, as a window's place and size are on Wayland
        unsigned int scale = WAYLAND_SCALE_UNIT;
        count += (unsigned int)wayland_output_units(&display->outputs[at], &args->areas[count], &scale);
    }
    wayland_display_let_go();
    return count;
}

#endif
