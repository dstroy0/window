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
#if defined(__linux__)
#include "../../../window/system.h"
#include "../../../window/window_thread/window_thread_calls.h"
#include "base/callback_cfg/callback_cfg.h"
#include "cellularum_laboro/cellularum_laboro.h"
#include "memoria_operor/memoria_operor.h"
#include "text/messages/messages.h"

#include "base/system_calls/system_calls.h"
#include "linux_pad.h"
#include "linux_system.h"
#include "platform/posix/posix_kernel.h"
#include "wayland_keymap.h"
#include "wayland_wire.h"
#include "x11_wire.h"

// ---- the opcodes and the values of the protocols, as their XML numbers them ----

// wl_registry
#define WL_REGISTRY_BIND 0u
#define WL_REGISTRY_GLOBAL 0u
#define WL_REGISTRY_GLOBAL_REMOVE 1u
// wl_callback
#define WL_CALLBACK_DONE 0u
// wl_compositor
#define WL_COMPOSITOR_CREATE_SURFACE 0u
#define WL_COMPOSITOR_CREATE_REGION 1u
// wl_shm and wl_shm_pool, and the format of a pixel of 32 bits with alpha in the host's order: ARGB8888 is 0
#define WL_SHM_CREATE_POOL 0u
#define WL_SHM_POOL_CREATE_BUFFER 0u
#define WL_SHM_POOL_DESTROY 1u
#define WL_SHM_FORMAT_ARGB8888 0u
// wl_buffer
#define WL_BUFFER_DESTROY 0u
#define WL_BUFFER_RELEASE 0u
// wl_surface
#define WL_SURFACE_DESTROY 0u
#define WL_SURFACE_ATTACH 1u
#define WL_SURFACE_SET_INPUT_REGION 5u
#define WL_SURFACE_COMMIT 6u
#define WL_SURFACE_SET_BUFFER_SCALE 8u
#define WL_SURFACE_DAMAGE_BUFFER 9u
#define WL_SURFACE_ENTER 0u
#define WL_SURFACE_LEAVE 1u
#define WL_SURFACE_PREFERRED_BUFFER_SCALE 2u
// wl_region
#define WL_REGION_DESTROY 0u
// wl_seat and its capabilities
#define WL_SEAT_GET_POINTER 0u
#define WL_SEAT_GET_KEYBOARD 1u
#define WL_SEAT_CAPABILITIES 0u
#define WL_SEAT_POINTER 1u
#define WL_SEAT_KEYBOARD 2u
// wl_pointer
#define WL_POINTER_SET_CURSOR 0u
#define WL_POINTER_RELEASE 1u
#define WL_POINTER_ENTER 0u
#define WL_POINTER_LEAVE 1u
#define WL_POINTER_MOTION 2u
#define WL_POINTER_BUTTON 3u
#define WL_POINTER_AXIS 4u
#define WL_POINTER_FRAME 5u
#define WL_POINTER_AXIS_DISCRETE 8u
#define WL_POINTER_AXIS_VALUE120 9u
// wl_keyboard
#define WL_KEYBOARD_RELEASE 0u
#define WL_KEYBOARD_KEYMAP 0u
#define WL_KEYBOARD_ENTER 1u
#define WL_KEYBOARD_LEAVE 2u
#define WL_KEYBOARD_KEY 3u
#define WL_KEYBOARD_MODIFIERS 4u
#define WL_KEYBOARD_REPEAT_INFO 5u
#define WL_KEYBOARD_KEYMAP_XKB_V1 1u
// wl_output
#define WL_OUTPUT_GEOMETRY 0u
#define WL_OUTPUT_MODE 1u
#define WL_OUTPUT_DONE 2u
#define WL_OUTPUT_SCALE 3u
#define WL_OUTPUT_MODE_CURRENT 1u
// wl_subcompositor and wl_subsurface
#define WL_SUBCOMPOSITOR_GET_SUBSURFACE 1u
#define WL_SUBSURFACE_DESTROY 0u
#define WL_SUBSURFACE_SET_POSITION 1u
#define WL_SUBSURFACE_SET_DESYNC 5u
// xdg_wm_base, xdg_surface and xdg_toplevel
#define XDG_WM_BASE_GET_XDG_SURFACE 2u
#define XDG_WM_BASE_PONG 3u
#define XDG_WM_BASE_PING 0u
#define XDG_SURFACE_DESTROY 0u
#define XDG_SURFACE_GET_TOPLEVEL 1u
#define XDG_SURFACE_ACK_CONFIGURE 4u
#define XDG_SURFACE_CONFIGURE 0u
#define XDG_TOPLEVEL_DESTROY 0u
#define XDG_TOPLEVEL_SET_PARENT 1u
#define XDG_TOPLEVEL_SET_TITLE 2u
#define XDG_TOPLEVEL_MOVE 5u
#define XDG_TOPLEVEL_RESIZE 6u
#define XDG_TOPLEVEL_SET_MIN_SIZE 8u
#define XDG_TOPLEVEL_SET_MAXIMIZED 9u
#define XDG_TOPLEVEL_UNSET_MAXIMIZED 10u
#define XDG_TOPLEVEL_SET_MINIMIZED 13u
#define XDG_TOPLEVEL_CONFIGURE 0u
#define XDG_TOPLEVEL_CLOSE 1u
#define XDG_TOPLEVEL_STATE_MAXIMIZED 1u
#define XDG_TOPLEVEL_STATE_FULLSCREEN 2u
#define XDG_TOPLEVEL_STATE_ACTIVATED 4u
#define XDG_TOPLEVEL_STATE_TILED_LEFT 5u
#define XDG_TOPLEVEL_STATE_TILED_BOTTOM 8u
// zxdg_decoration_manager_v1 and its toplevel's decoration, and the two modes
#define ZXDG_DECORATION_MANAGER_GET_TOPLEVEL_DECORATION 1u
#define ZXDG_TOPLEVEL_DECORATION_DESTROY 0u
#define ZXDG_TOPLEVEL_DECORATION_SET_MODE 1u
#define ZXDG_TOPLEVEL_DECORATION_CONFIGURE 0u
#define ZXDG_DECORATION_CLIENT_SIDE 1u
#define ZXDG_DECORATION_SERVER_SIDE 2u
// wp_viewporter and wp_viewport
#define WP_VIEWPORTER_GET_VIEWPORT 1u
#define WP_VIEWPORT_DESTROY 0u
#define WP_VIEWPORT_SET_DESTINATION 2u
// wp_fractional_scale_manager_v1 and wp_fractional_scale_v1
#define WP_FRACTIONAL_SCALE_MANAGER_GET_FRACTIONAL_SCALE 1u
#define WP_FRACTIONAL_SCALE_DESTROY 0u
#define WP_FRACTIONAL_SCALE_PREFERRED_SCALE 0u
// zwp_relative_pointer_manager_v1 and zwp_relative_pointer_v1
#define ZWP_RELATIVE_POINTER_MANAGER_GET_RELATIVE_POINTER 1u
#define ZWP_RELATIVE_POINTER_DESTROY 0u
#define ZWP_RELATIVE_POINTER_RELATIVE_MOTION 0u
// zwp_pointer_constraints_v1 and zwp_locked_pointer_v1, and the lifetime of a lock that holds until the client destroys
// it
#define ZWP_POINTER_CONSTRAINTS_LOCK_POINTER 1u
#define ZWP_LOCKED_POINTER_DESTROY 0u
#define ZWP_LOCKED_POINTER_SET_CURSOR_POSITION_HINT 1u
#define ZWP_POINTER_CONSTRAINTS_PERSISTENT 2u
// xdg_toplevel_icon_manager_v1 and xdg_toplevel_icon_v1
#define XDG_TOPLEVEL_ICON_MANAGER_CREATE_ICON 1u
#define XDG_TOPLEVEL_ICON_MANAGER_SET_ICON 2u
#define XDG_TOPLEVEL_ICON_DESTROY 0u
#define XDG_TOPLEVEL_ICON_ADD_BUFFER 2u
// xdg_wm_dialog_v1 and xdg_dialog_v1
#define XDG_WM_DIALOG_GET_XDG_DIALOG 1u
#define XDG_DIALOG_DESTROY 0u
#define XDG_DIALOG_SET_MODAL 1u
// zxdg_output_manager_v1 and zxdg_output_v1
#define ZXDG_OUTPUT_MANAGER_GET_XDG_OUTPUT 1u
#define ZXDG_OUTPUT_LOGICAL_POSITION 0u
#define ZXDG_OUTPUT_LOGICAL_SIZE 1u

// the codes of evdev's buttons that the pointer gives, input-event-codes.h of Linux
#define WAYLAND_BTN_LEFT 0x110u
#define WAYLAND_BTN_RIGHT 0x111u
#define WAYLAND_BTN_MIDDLE 0x112u
// the edges of xdg_toplevel.resize, by the directions of _NET_WM_MOVERESIZE 0 to 7, which the hit of the view gives
static const unsigned int s_edges[8] = {5u, 1u, 9u, 8u, 10u, 2u, 6u, 4u};

// ---- the window's own sizes and times, as the X11 body has them ----

// the rows that one notch of the wheel scrolls, and the units of a notch of value120
#define WHEEL_ROWS 3
#define WAYLAND_NOTCH 120
// The scroll in the compositor's units that makes one notch, for a pointer with no notches. The library libinput gives
// 15 for one click of a wheel through the old axis event, and a touchpad goes by the same scale
#define WAYLAND_SCROLL_NOTCH 15
// the milliseconds of one refresh where no output gives its rate
#define FRAME_MS 17u
// the windows that are at once: the main one, Preferences' and the dialog's
#define SYSTEM_WINDOWS 3u
// the opaque color of a window where the raster does not reach, as the body of X11 makes its window
#define WAYLAND_BACKGROUND 0xff131331u
// The corners' radius of a top-level window of Windows 11, in pixels at 96 dots an inch, which the scale grows, and
// the radius at most
#define SYSTEM_CORNER_RADIUS 8u
#define SYSTEM_CORNER_MAX 64u
// the outputs that the connection keeps at most
#define WAYLAND_OUTPUTS 16u
// the buffers that a window's pool holds beside its frame
#define WAYLAND_BUFFERS 3u
// the scale of fractional-scale-v1, whose unit is a 120th
#define WAYLAND_SCALE_UNIT 120u
// the keysyms that the window names, as keysymdef.h of xorgproto defines them
#define SYSTEM_XK_SPACE 0x0020u
#define SYSTEM_XK_0 0x0030u
#define SYSTEM_XK_9 0x0039u
#define SYSTEM_XK_UPPER_A 0x0041u
#define SYSTEM_XK_UPPER_Z 0x005au
#define SYSTEM_XK_A 0x0061u
#define SYSTEM_XK_Z 0x007au
#define SYSTEM_XK_ISO_LEFT_TAB 0xfe20u
#define SYSTEM_XK_BACKSPACE 0xff08u
#define SYSTEM_XK_TAB 0xff09u
#define SYSTEM_XK_RETURN 0xff0du
#define SYSTEM_XK_ESCAPE 0xff1bu
#define SYSTEM_XK_HOME 0xff50u
#define SYSTEM_XK_LEFT 0xff51u
#define SYSTEM_XK_UP 0xff52u
#define SYSTEM_XK_RIGHT 0xff53u
#define SYSTEM_XK_DOWN 0xff54u
#define SYSTEM_XK_PAGE_UP 0xff55u
#define SYSTEM_XK_PAGE_DOWN 0xff56u
#define SYSTEM_XK_END 0xff57u
#define SYSTEM_XK_INSERT 0xff63u
#define SYSTEM_XK_MENU 0xff67u
#define SYSTEM_XK_KP_ENTER 0xff8du
#define SYSTEM_XK_KP_ADD 0xffabu
#define SYSTEM_XK_KP_SUBTRACT 0xffadu
#define SYSTEM_XK_F1 0xffbeu
#define SYSTEM_XK_F12 0xffc9u
#define SYSTEM_XK_SHIFT_L 0xffe1u
#define SYSTEM_XK_SHIFT_R 0xffe2u
#define SYSTEM_XK_CONTROL_L 0xffe3u
#define SYSTEM_XK_CONTROL_R 0xffe4u
#define SYSTEM_XK_CAPS_LOCK 0xffe5u
#define SYSTEM_XK_META_L 0xffe7u
#define SYSTEM_XK_META_R 0xffe8u
#define SYSTEM_XK_ALT_L 0xffe9u
#define SYSTEM_XK_ALT_R 0xffeau
#define SYSTEM_XK_SUPER_L 0xffebu
#define SYSTEM_XK_HYPER_R 0xffeeu
#define SYSTEM_XK_NUM_LOCK 0xff7fu
#define SYSTEM_XK_ISO_LEVEL3_SHIFT 0xfe03u
#define SYSTEM_XK_DELETE 0xffffu

// One output: its global's name and its id, its place, and the pixels of its current mode. Then its integer scale,
// its rate in millihertz, and whether the window's surface is on it. Then its zxdg_output_v1 and the place and size
// that it gives in the compositor's units, 0 wide where none came. The integer scale of wl_output rounds a fraction up,
// and only xdg-output tells an output's true size in units under a fractional scale
typedef struct
{
    embed_u32 name;
    WaylandId id;
    int x;
    int y;
    int width;
    int height;
    int scale;
    int refresh;
    int entered;
    WaylandId described;
    int logical_x;
    int logical_y;
    int logical_width;
    int logical_height;
} WaylandOutput;

// One buffer of a window's pool: its object, its place in the pool, and whether the compositor reads it. Last, the
// part of the frame that it does not yet hold, as a rectangle of the frame's pixels
typedef struct
{
    WaylandId id;
    embed_word offset;
    int busy;
    int behind_x;
    int behind_y;
    int behind_right;
    int behind_bottom;
} WaylandBuffer;

typedef struct WaylandDisplay WaylandDisplay;

struct WaylandSystem
{
    int taken;
    WaylandDisplay *display;
    WaylandSystem *owner;
    WaylandSystem *owned;
    const SystemEvents *events;
    void *context;
    WaylandId surface;
    WaylandId xdg_surface;
    WaylandId toplevel;
    WaylandId decoration;
    WaylandId viewport;
    WaylandId fractional;
    WaylandId dialog;
    WaylandId relative;
    WaylandId locked;
    // the state of the last configure of the toplevel, which the configure of the xdg_surface applies
    int pending_width;
    int pending_height;
    int pending_maximized;
    int pending_activated;
    int pending_tiled;
    int configured;
    // the window's size in the compositor's units and its scale in 120ths: its size in pixels is their product
    unsigned int logical_width;
    unsigned int logical_height;
    unsigned int scale;
    unsigned int width;
    unsigned int height;
    // the pool: its memfd, its mapping and size, its object, the frame's size, and the buffers after the frame
    int pool_fd;
    unsigned char *pool_map;
    embed_word pool_bytes;
    WaylandId pool;
    unsigned int frame_width;
    unsigned int frame_height;
    WaylandBuffer buffers[WAYLAND_BUFFERS];
    // a present that found no free buffer, which the next release commits
    int present_waiting;
    Color border_active;
    Color border_inactive;
    // the window's states: decorated by the compositor, maximized, tiled to an edge, with the keyboard's focus
    int decorated;
    int maximized;
    int tiled;
    int focused;
    int closed;
    int displayed;
    int raw;
    // the pipe that wakes the thread
    int wake_pipe[2];
    // the motion of the raw mouse not yet given, in 256ths of a count
    int raw_rest_x;
    int raw_rest_y;
};

struct WaylandDisplay
{
    WaylandWire *wire;
    WaylandId registry;
    WaylandId compositor;
    WaylandId subcompositor;
    WaylandId shm;
    WaylandId wm_base;
    WaylandId seat;
    WaylandId decorations;
    WaylandId viewporter;
    WaylandId fractional;
    WaylandId relative;
    WaylandId constraints;
    WaylandId icons;
    WaylandId dialogs;
    WaylandId outputs_described;
    unsigned int compositor_version;
    unsigned int seat_version;
    WaylandOutput outputs[WAYLAND_OUTPUTS];
    unsigned int output_count;
    WaylandId pointer;
    WaylandId keyboard;
    // the windows that hold the pointer and the keyboard, the serial of the pointer's entry and of its last press
    WaylandSystem *pointer_focus;
    WaylandSystem *keyboard_focus;
    embed_u32 enter_serial;
    embed_u32 press_serial;
    // the pointer's place in the window's pixels, and the scroll of the frame not yet given
    int pointer_x;
    int pointer_y;
    int scroll_value120[2];
    int scroll_discrete[2];
    int scroll_fixed[2];
    int scroll_rest[2];
    // The state of the core protocol that the modifiers give, and the rate and the delay of the repeat. Then the key
    // that the client repeats, its next time in milliseconds of the monotonic clock, and whether one repeats
    unsigned int state;
    int repeat_rate;
    int repeat_delay;
    unsigned int repeat_key;
    long long repeat_at;
    int repeating;
    // the key down now, 0 for none, and whether a shift key is down with no other key or button since
    unsigned int key_held;
    int shift_alone;
    // the round trip that the setup waits for
    WaylandId sync;
    int synced;
};

static WaylandSystem s_systems[SYSTEM_WINDOWS];
static WaylandDisplay s_display;
static int s_display_open;
// the keyboard of the core protocol that the compositor's keymap gives
static X11Keys s_keys;

typedef struct
{
    WaylandSystem *system;
    const WaylandSystem *system_read;
    WaylandEvent *event;
    unsigned int keycode;
    int pressed;
    int repeat;
    embed_u32 key;
    VerbaLinea *line;
    unsigned int from;
    unsigned int rows;
    unsigned int left;
    unsigned int columns;
    const Raster *raster;
    WaylandBuffer *buffer;
    unsigned int width;
    unsigned int height;
} SystemWaylandCtx;

// ---- small helpers ----

// the milliseconds of the monotonic clock
static long long wayland_now_ms(void)
{
    KernelTime now = {0, 0L};
    (void)kernel_clock_gettime(KERNEL_CLOCK_MONOTONIC, &now);
    return ((long long)now.tv_sec * 1000LL) + ((long long)now.tv_nsec / 1000000LL);
}

// a new object made by the request `opcode` of `object`, whose first argument is the new id. 0 where the wire has no id
// left
static WaylandId wayland_made(WaylandWire *wire, WaylandId object, unsigned int opcode)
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
static void wayland_plain(WaylandWire *wire, WaylandId object, unsigned int opcode)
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

static int wayland_same(const char *one, const char *two)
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

// One output's place and size in the compositor's units, and its scale in 120ths. They are xdg-output's where it
// came, else the mode over the integer scale of wl_output. 1, or 0 for an output with no mode yet
static int wayland_output_units(const WaylandOutput *output, WindowArea *area, unsigned int *scale)
{
    if ((output->width <= 0) || (output->height <= 0))
    {
        return 0;
    }
    // a mode's sides and an output's scale are above 0, as are the sides that xdg-output gives
    if ((output->logical_width > 0) && (output->logical_height > 0))
    {
        *area = (WindowArea){output->logical_x, output->logical_y, (unsigned int)output->logical_width,
                             (unsigned int)output->logical_height};
    }
    else
    {
        *area = (WindowArea){output->x, output->y, (unsigned int)output->width / (unsigned int)output->scale,
                             (unsigned int)output->height / (unsigned int)output->scale};
    }
    // the pixels across over the units across, in 120ths, as fractional-scale-v1 counts a scale
    *scale = (((unsigned int)output->width * WAYLAND_SCALE_UNIT) + (area->width / 2u)) / area->width;
    return 1;
}

// The outputs in the compositor's units: the largest's sides, and the extent of all of them from the top left of the
// compositor's space. Last, the largest scale among them in 120ths
typedef struct
{
    unsigned int largest_width;
    unsigned int largest_height;
    unsigned int width;
    unsigned int height;
    unsigned int scale;
} WaylandExtent;

static void wayland_extent_read(const WaylandDisplay *display, WaylandExtent *extent)
{
    EMBED_CALL(memor.set, MemoriaCfg, .dst = extent, .val = 0, .bytes = EMBED_SIZEOF(*extent));
    extent->scale = WAYLAND_SCALE_UNIT;
    for (unsigned int at = 0u; at < display->output_count; at += 1u)
    {
        WindowArea area;
        unsigned int scale = WAYLAND_SCALE_UNIT;
        if (!wayland_output_units(&display->outputs[at], &area, &scale))
        {
            continue;
        }
        // a place on the desktop is far inside an int
        const int right = area.x + (int)area.width;
        const int bottom = area.y + (int)area.height;
        extent->largest_width = (area.width > extent->largest_width) ? area.width : extent->largest_width;
        extent->largest_height = (area.height > extent->largest_height) ? area.height : extent->largest_height;
        extent->width = ((right > 0) && ((unsigned int)right > extent->width)) ? (unsigned int)right : extent->width;
        extent->height =
            ((bottom > 0) && ((unsigned int)bottom > extent->height)) ? (unsigned int)bottom : extent->height;
        extent->scale = (scale > extent->scale) ? scale : extent->scale;
    }
}

// The connection opened and its globals bound, with two round trips. The first lists the globals. The second
// brings the first state of the outputs and of the seat. 1, or 0 where the compositor lacks wl_compositor, wl_shm or
// xdg_wm_base
static int wayland_display_setup(WaylandDisplay *display);

// ---- the pool and the buffers ----

// the buffers and the pool let go, with the memfd and its mapping
static void wayland_pool_release(WaylandSystem *system)
{
    WaylandWire *const wire = system->display->wire;
    for (unsigned int at = 0u; at < WAYLAND_BUFFERS; at += 1u)
    {
        wayland_plain(wire, system->buffers[at].id, WL_BUFFER_DESTROY);
        system->buffers[at].id = 0u;
        system->buffers[at].busy = 0;
    }
    wayland_plain(wire, system->pool, WL_SHM_POOL_DESTROY);
    system->pool = 0u;
    if (system->pool_map != EMBED_NULL)
    {
        (void)kernel_munmap(system->pool_map, system->pool_bytes);
        system->pool_map = EMBED_NULL;
    }
    if (system->pool_fd >= 0)
    {
        (void)kernel_close(system->pool_fd);
        system->pool_fd = -1;
    }
    system->pool_bytes = 0u;
    system->frame_width = 0u;
    system->frame_height = 0u;
}

// the pixels of the frame, the first part of the pool
static Color *wayland_frame_pixels(const WaylandSystem *system)
{
    // Explicit cast reads the start of the pool, which the mapping aligns to a page, as its pixels
    return (Color *)(void *)system->pool_map;
}

// the pixels of `buffer`
static Color *wayland_buffer_pixels(const WaylandSystem *system, const WaylandBuffer *buffer)
{
    // Explicit cast reads the buffer's part of the pool, at an offset of whole pixels, as its pixels
    return (Color *)(void *)(system->pool_map + buffer->offset);
}

// The pool made again for a frame of `width` by `height` pixels: the frame, then the buffers, each of the frame's
// bytes. Every buffer starts behind the whole frame. 1, or 0 where the memfd, its size or its mapping fails
static int wayland_pool_sized(const SystemWaylandCtx *args)
{
    WaylandSystem *const system = args->system;
    WaylandWire *const wire = system->display->wire;
    wayland_pool_release(system);
    const embed_word stride = (embed_word)args->width * 4u;
    const embed_word frame_bytes = stride * args->height;
    const embed_word bytes = frame_bytes * (1u + WAYLAND_BUFFERS);
    // the pool's size goes to the compositor as an int
    if ((frame_bytes == 0u) || (bytes > 0x7fffffffu))
    {
        return 0;
    }
    system->pool_fd = kernel_memfd_create("orior-window", KERNEL_MFD_CLOEXEC);
    if ((system->pool_fd < 0) || (kernel_ftruncate(system->pool_fd, (kernel_offset)bytes) != 0))
    {
        wayland_pool_release(system);
        return 0;
    }
    void *const mapped =
        kernel_mmap(EMBED_NULL, bytes, KERNEL_PROT_READ | KERNEL_PROT_WRITE, KERNEL_MAP_SHARED, system->pool_fd, 0);
    if (mapped == KERNEL_MAP_FAILED)
    {
        wayland_pool_release(system);
        return 0;
    }
    system->pool_map = (unsigned char *)mapped;
    system->pool_bytes = bytes;
    // the frame starts in the window's background, the color that the body of X11 gives its window
    Color *const frame = wayland_frame_pixels(system);
    for (embed_word at = 0u; at < (frame_bytes / 4u); at += 1u)
    {
        frame[at] = WAYLAND_BACKGROUND;
    }
    system->pool = wayland_made(wire, system->display->shm, WL_SHM_CREATE_POOL);
    wayland_put_fd(wire, system->pool_fd);
    // Explicit cast gives the pool's size, which is below 2^31, as the int that the request carries
    wayland_put_i32(wire, (embed_i32)bytes);
    wayland_request_end(wire);
    // the descriptor goes with the request at the flush, and the memfd stays open for the window's own mapping
    (void)wayland_wire_flush(wire);
    for (unsigned int at = 0u; at < WAYLAND_BUFFERS; at += 1u)
    {
        WaylandBuffer *const buffer = &system->buffers[at];
        buffer->offset = frame_bytes * (1u + at);
        buffer->id = wayland_made(wire, system->pool, WL_SHM_POOL_CREATE_BUFFER);
        // the offset, the sides and the stride are below 2^31, as the pool's size is
        wayland_put_i32(wire, (embed_i32)buffer->offset);
        wayland_put_i32(wire, (embed_i32)args->width);
        wayland_put_i32(wire, (embed_i32)args->height);
        wayland_put_i32(wire, (embed_i32)stride);
        wayland_put_u32(wire, WL_SHM_FORMAT_ARGB8888);
        wayland_request_end(wire);
        buffer->busy = 0;
        buffer->behind_x = 0;
        buffer->behind_y = 0;
        buffer->behind_right = (int)args->width;
        buffer->behind_bottom = (int)args->height;
    }
    system->frame_width = args->width;
    system->frame_height = args->height;
    return 1;
}

// the part of the frame from `left`, `top` to `right`, `bottom` added to what each buffer is behind by
static void wayland_behind_grown(WaylandSystem *system, int left, int top, int right, int bottom)
{
    for (unsigned int at = 0u; at < WAYLAND_BUFFERS; at += 1u)
    {
        WaylandBuffer *const buffer = &system->buffers[at];
        if (buffer->behind_right <= buffer->behind_x)
        {
            buffer->behind_x = left;
            buffer->behind_y = top;
            buffer->behind_right = right;
            buffer->behind_bottom = bottom;
            continue;
        }
        buffer->behind_x = (left < buffer->behind_x) ? left : buffer->behind_x;
        buffer->behind_y = (top < buffer->behind_y) ? top : buffer->behind_y;
        buffer->behind_right = (right > buffer->behind_right) ? right : buffer->behind_right;
        buffer->behind_bottom = (bottom > buffer->behind_bottom) ? bottom : buffer->behind_bottom;
    }
}

// The left inset of each row of a corner of `radius` pixels, into `insets`. That is the first column whose pixel's
// middle lies inside the corner's circle, as the X11 body takes it. The row 0 is the outermost
static void wayland_corner_insets(unsigned int radius, unsigned int *insets)
{
    const long long reach = 2LL * radius;
    for (unsigned int row = 0u; row < radius; row += 1u)
    {
        const long long down = (2LL * row) + 1LL - reach;
        unsigned int column = 0u;
        while ((column < radius) &&
               ((((2LL * column) + 1LL - reach) * ((2LL * column) + 1LL - reach)) + (down * down) > reach * reach))
        {
            column += 1u;
        }
        insets[row] = column;
    }
}

// The corners' radius of the window now. It is 0 for a window maximized, tiled or decorated. Else it is Windows 11's
// at the window's scale, at most half of each side
static unsigned int wayland_radius_get(const WaylandSystem *system)
{
    if (system->maximized || system->tiled || system->decorated)
    {
        return 0u;
    }
    unsigned int radius = ((SYSTEM_CORNER_RADIUS * system->scale) + (WAYLAND_SCALE_UNIT / 2u)) / WAYLAND_SCALE_UNIT;
    radius = (radius < SYSTEM_CORNER_MAX) ? radius : SYSTEM_CORNER_MAX;
    radius = (radius <= (system->frame_width / 2u)) ? radius : (system->frame_width / 2u);
    return (radius <= (system->frame_height / 2u)) ? radius : (system->frame_height / 2u);
}

// The rows of `buffer` from `top` to `bottom`, the columns from `left` to `right`, copied from the frame
static void wayland_rows_copied(const WaylandSystem *system, WaylandBuffer *buffer, int left, int top, int right,
                                int bottom)
{
    const Color *const frame = wayland_frame_pixels(system);
    Color *const pixels = wayland_buffer_pixels(system, buffer);
    const unsigned int width = system->frame_width;
    // the rectangle lies in the frame, whose sides are far inside an int
    for (int row = top; row < bottom; row += 1)
    {
        const embed_word at = ((embed_word)row * width) + (embed_word)left;
        EMBED_CALL(memor.cpy, MemoriaCfg, .dst = pixels + at, .src = frame + at,
                   .bytes = (embed_word)(right - left) * 4u);
    }
}

// The pixels of `buffer`'s edges, as far in as its corners reach, copied from the frame. Thus a border or a corner
// that changed leaves none of its old pixels
static void wayland_edges_copied(const WaylandSystem *system, WaylandBuffer *buffer)
{
    const int width = (int)system->frame_width;
    const int height = (int)system->frame_height;
    const int reach = (int)SYSTEM_CORNER_MAX;
    const int band = (reach < height) ? reach : height;
    const int side = (reach < width) ? reach : width;
    wayland_rows_copied(system, buffer, 0, 0, width, band);
    wayland_rows_copied(system, buffer, 0, height - band, width, height);
    wayland_rows_copied(system, buffer, 0, band, side, height - band);
    wayland_rows_copied(system, buffer, width - side, band, width, height - band);
}

// One pixel of `buffer` at `x`, `y` set to `color`, where it lies in the frame
static void wayland_dot(const WaylandSystem *system, WaylandBuffer *buffer, int x, int y, Color color)
{
    if ((x < 0) || (y < 0) || (x >= (int)system->frame_width) || (y >= (int)system->frame_height))
    {
        return;
    }
    wayland_buffer_pixels(system, buffer)[((embed_word)y * system->frame_width) + (embed_word)x] = color;
}

// The pixels outside the rounded corners of `buffer` cleared to alpha 0. Then the border of one pixel drawn along
// the outline in the theme's color for the window's focus, as the X11 body draws them. A window maximized, tiled or
// decorated has neither
static void wayland_edges_drawn(const WaylandSystem *system, WaylandBuffer *buffer)
{
    const Color color = system->focused ? system->border_active : system->border_inactive;
    const unsigned int radius = wayland_radius_get(system);
    const int width = (int)system->frame_width;
    const int height = (int)system->frame_height;
    unsigned int insets[SYSTEM_CORNER_MAX + 1u];
    wayland_corner_insets(radius, insets);
    for (unsigned int row = 0u; row < radius; row += 1u)
    {
        for (unsigned int column = 0u; column < insets[row]; column += 1u)
        {
            // the corners lie in the frame, whose sides are far inside an int
            wayland_dot(system, buffer, (int)column, (int)row, 0u);
            wayland_dot(system, buffer, width - 1 - (int)column, (int)row, 0u);
            wayland_dot(system, buffer, (int)column, height - 1 - (int)row, 0u);
            wayland_dot(system, buffer, width - 1 - (int)column, height - 1 - (int)row, 0u);
        }
    }
    if ((color == 0u) || system->maximized || system->tiled || system->decorated || (width < 2) || (height < 2))
    {
        return;
    }
    const Color pixel = color | 0xff000000u;
    const int top_inset = (radius > 0u) ? (int)insets[0] : 0;
    for (int x = top_inset; x < (width - top_inset); x += 1)
    {
        wayland_dot(system, buffer, x, 0, pixel);
        wayland_dot(system, buffer, x, height - 1, pixel);
    }
    const int from = (radius > 0u) ? (int)radius : 1;
    for (int y = from; y < (height - from); y += 1)
    {
        wayland_dot(system, buffer, 0, y, pixel);
        wayland_dot(system, buffer, width - 1, y, pixel);
    }
    // each row of each corner below the outermost: from its inset to the column before the row above's inset
    for (unsigned int row = 1u; row < radius; row += 1u)
    {
        const unsigned int across = (insets[row - 1u] > insets[row]) ? (insets[row - 1u] - insets[row]) : 1u;
        for (unsigned int step = 0u; step < across; step += 1u)
        {
            const int left = (int)(insets[row] + step);
            wayland_dot(system, buffer, left, (int)row, pixel);
            wayland_dot(system, buffer, width - 1 - left, (int)row, pixel);
            wayland_dot(system, buffer, left, height - 1 - (int)row, pixel);
            wayland_dot(system, buffer, width - 1 - left, height - 1 - (int)row, pixel);
        }
    }
}

// The size of the viewport's destination for the frame: its pixels over the scale, in the compositor's units. A
// compositor with no viewporter takes the integer scale of the buffer in its place
static void wayland_frame_placed(WaylandSystem *system)
{
    WaylandWire *const wire = system->display->wire;
    if (system->viewport != 0u)
    {
        const unsigned int across = ((system->frame_width * WAYLAND_SCALE_UNIT) + (system->scale / 2u)) / system->scale;
        const unsigned int down = ((system->frame_height * WAYLAND_SCALE_UNIT) + (system->scale / 2u)) / system->scale;
        if (wayland_request(wire, system->viewport, WP_VIEWPORT_SET_DESTINATION))
        {
            // the sides are far inside an int
            wayland_put_i32(wire, (embed_i32)((across > 0u) ? across : 1u));
            wayland_put_i32(wire, (embed_i32)((down > 0u) ? down : 1u));
            wayland_request_end(wire);
        }
    }
    else if (system->display->compositor_version >= 3u)
    {
        if (wayland_request(wire, system->surface, WL_SURFACE_SET_BUFFER_SCALE))
        {
            // the scale in 120ths is a whole multiple where no viewporter takes a fraction
            wayland_put_i32(wire, (embed_i32)(system->scale / WAYLAND_SCALE_UNIT));
            wayland_request_end(wire);
        }
    }
}

// A free buffer brought up to the frame, its edges drawn, and committed to the surface with the part that changed.
// Where every buffer is busy, the commit waits for the next release. Nothing goes before the first configure
static void wayland_commit(WaylandSystem *system)
{
    if (!system->configured || (system->pool_map == EMBED_NULL) || system->closed)
    {
        system->present_waiting = 1;
        return;
    }
    WaylandBuffer *buffer = EMBED_NULL;
    for (unsigned int at = 0u; (buffer == EMBED_NULL) && (at < WAYLAND_BUFFERS); at += 1u)
    {
        buffer = system->buffers[at].busy ? EMBED_NULL : &system->buffers[at];
    }
    if (buffer == EMBED_NULL)
    {
        system->present_waiting = 1;
        return;
    }
    system->present_waiting = 0;
    WaylandWire *const wire = system->display->wire;
    int left = buffer->behind_x;
    int top = buffer->behind_y;
    int right = buffer->behind_right;
    int bottom = buffer->behind_bottom;
    if (right > left)
    {
        wayland_rows_copied(system, buffer, left, top, right, bottom);
    }
    // the edges come again from the frame, then take the corners and the border
    wayland_edges_copied(system, buffer);
    wayland_edges_drawn(system, buffer);
    buffer->behind_x = 0;
    buffer->behind_y = 0;
    buffer->behind_right = 0;
    buffer->behind_bottom = 0;
    wayland_frame_placed(system);
    if (wayland_request(wire, system->surface, WL_SURFACE_ATTACH))
    {
        wayland_put_u32(wire, buffer->id);
        wayland_put_i32(wire, 0);
        wayland_put_i32(wire, 0);
        wayland_request_end(wire);
    }
    // The damage is the part that changed and the edges, in the buffer's pixels. A compositor before version 4 of
    // wl_compositor has no damage in pixels, and the whole buffer goes as damaged in its units
    const int width = (int)system->frame_width;
    const int height = (int)system->frame_height;
    const int band = ((int)SYSTEM_CORNER_MAX < height) ? (int)SYSTEM_CORNER_MAX : height;
    const int side = ((int)SYSTEM_CORNER_MAX < width) ? (int)SYSTEM_CORNER_MAX : width;
    const int rectangles[5][4] = {{left, top, right - left, bottom - top},
                                  {0, 0, width, band},
                                  {0, height - band, width, band},
                                  {0, 0, side, height},
                                  {width - side, 0, side, height}};
    for (unsigned int at = 0u; at < 5u; at += 1u)
    {
        if ((rectangles[at][2] <= 0) || (rectangles[at][3] <= 0))
        {
            continue;
        }
        if (wayland_request(wire, system->surface,
                            (system->display->compositor_version >= 4u) ? WL_SURFACE_DAMAGE_BUFFER : 2u))
        {
            wayland_put_i32(wire, (system->display->compositor_version >= 4u) ? rectangles[at][0] : 0);
            wayland_put_i32(wire, (system->display->compositor_version >= 4u) ? rectangles[at][1] : 0);
            wayland_put_i32(wire, (system->display->compositor_version >= 4u) ? rectangles[at][2] : 0x7fffffff);
            wayland_put_i32(wire, (system->display->compositor_version >= 4u) ? rectangles[at][3] : 0x7fffffff);
            wayland_request_end(wire);
        }
    }
    wayland_plain(wire, system->surface, WL_SURFACE_COMMIT);
    buffer->busy = 1;
    (void)wayland_wire_flush(wire);
}

// The raster's `rows` rows from the row `from`, and in them its `columns` columns from the column `left`, put into the
// frame, opaque, and committed. A `columns` of 0 puts the whole width. A raster of new sides makes the pool again and
// puts the whole raster
static void wayland_append(const SystemWaylandCtx *args)
{
    WaylandSystem *const system = args->system;
    const Raster *const raster = args->raster;
    if ((raster->pixels == EMBED_NULL) || (raster->width == 0u) || (raster->height == 0u))
    {
        return;
    }
    if ((system->width == 0u) || (system->height == 0u))
    {
        return;
    }
    unsigned int from = args->from;
    unsigned int rows = args->rows;
    unsigned int left = args->left;
    unsigned int columns = args->columns;
    // The frame has the window's sides in pixels, which the raster's need not match. The view can draw wider than
    // the window, and a resize can come before the raster at the new sides. The frame takes the part where both lie,
    // as a server of X11 clips a copy to its window. The rest keeps the window's background
    if ((system->width != system->frame_width) || (system->height != system->frame_height) ||
        (system->pool_map == EMBED_NULL))
    {
        if (!EMBED_CALL(wayland_pool_sized, SystemWaylandCtx, .system = system, .width = system->width,
                        .height = system->height))
        {
            return;
        }
        from = 0u;
        rows = raster->height;
        left = 0u;
        columns = 0u;
    }
    const unsigned int wide = (raster->width < system->frame_width) ? raster->width : system->frame_width;
    const unsigned int tall = (raster->height < system->frame_height) ? raster->height : system->frame_height;
    if ((left >= wide) || (from >= tall))
    {
        return;
    }
    const unsigned int room = wide - left;
    const unsigned int across = ((columns != 0u) && (columns < room)) ? columns : room;
    const unsigned int down = (rows < (tall - from)) ? rows : (tall - from);
    Color *const frame = wayland_frame_pixels(system);
    for (unsigned int row = from; row < (from + down); row += 1u)
    {
        const embed_word source = ((embed_word)row * raster->width) + left;
        const embed_word target = ((embed_word)row * system->frame_width) + left;
        // the raster's alpha is the view's own, and a frame on the window is opaque
        for (unsigned int column = 0u; column < across; column += 1u)
        {
            frame[target + column] = raster->pixels[source + column] | 0xff000000u;
        }
    }
    // the part lies in the raster, whose sides are far inside an int
    wayland_behind_grown(system, (int)left, (int)from, (int)(left + across), (int)(from + down));
    wayland_commit(system);
}

// ---- the toplevel's states ----

// The window's scale in 120ths. That is the fractional scale where the compositor gives one. Else it is the largest
// integer scale of the outputs that the surface is on, else 1
static unsigned int wayland_scale_found(const WaylandSystem *system, unsigned int fractional)
{
    if (fractional > 0u)
    {
        return fractional;
    }
    int largest = 1;
    for (unsigned int at = 0u; at < system->display->output_count; at += 1u)
    {
        const WaylandOutput *const output = &system->display->outputs[at];
        largest = (output->entered && (output->scale > largest)) ? output->scale : largest;
    }
    // Explicit cast takes a scale that is 1 at least
    return (unsigned int)largest * WAYLAND_SCALE_UNIT;
}

// the milliseconds of one refresh of the output that the surface is on, from its rate in millihertz
static unsigned int wayland_frame_ms(const WaylandSystem *system)
{
    for (unsigned int at = 0u; at < system->display->output_count; at += 1u)
    {
        const WaylandOutput *const output = &system->display->outputs[at];
        if (output->entered && (output->refresh > 0))
        {
            // Explicit cast takes a rate above 0
            return (1000000u + ((unsigned int)output->refresh / 2u)) / (unsigned int)output->refresh;
        }
    }
    return FRAME_MS;
}

// the window's size in pixels taken from its size in units and its scale, and given to the view where it changed
static void wayland_sized(WaylandSystem *system, int forced)
{
    const unsigned int width =
        ((system->logical_width * system->scale) + (WAYLAND_SCALE_UNIT / 2u)) / WAYLAND_SCALE_UNIT;
    const unsigned int height =
        ((system->logical_height * system->scale) + (WAYLAND_SCALE_UNIT / 2u)) / WAYLAND_SCALE_UNIT;
    if (!forced && (width == system->width) && (height == system->height))
    {
        return;
    }
    system->width = width;
    system->height = height;
    // the scale goes to the view in percent
    EMBED_CALL(system->events->sized, EachWidthHeightScaleCfg, .context = system->context, .width = width,
               .height = height, .scale = (int)((system->scale * 100u) / WAYLAND_SCALE_UNIT),
               .frame_ms = wayland_frame_ms(system));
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

// ---- the keyboard ----

// the modifiers of the window's input from the state of the core protocol
static unsigned int wayland_mods(unsigned int state)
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
    } s_named[] = {{SYSTEM_XK_LEFT, "Left"},      {SYSTEM_XK_RIGHT, "Right"},        {SYSTEM_XK_UP, "Up"},
                   {SYSTEM_XK_DOWN, "Down"},      {SYSTEM_XK_HOME, "Home"},          {SYSTEM_XK_END, "End"},
                   {SYSTEM_XK_PAGE_UP, "PageUp"}, {SYSTEM_XK_PAGE_DOWN, "PageDown"}, {SYSTEM_XK_BACKSPACE, "Backspace"},
                   {SYSTEM_XK_DELETE, "Delete"},  {SYSTEM_XK_RETURN, "Enter"},       {SYSTEM_XK_KP_ENTER, "Enter"},
                   {SYSTEM_XK_TAB, "Tab"},        {SYSTEM_XK_ISO_LEFT_TAB, "Tab"},   {SYSTEM_XK_ESCAPE, "Escape"},
                   {SYSTEM_XK_SPACE, "Space"},    {SYSTEM_XK_INSERT, "Insert"},      {SYSTEM_XK_MENU, "ContextMenu"},
                   {SYSTEM_XK_KP_ADD, "+"},       {SYSTEM_XK_KP_SUBTRACT, "-"}};
    const embed_u32 key = args->key;
    for (unsigned int at = 0u; at < EMBED_SIZEOF(s_named) / EMBED_SIZEOF(s_named[0]); at += 1u)
    {
        if (s_named[at].key == key)
        {
            mmgr_line_put(args->line, s_named[at].name);
            return 1;
        }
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
    (void)x11_keys_lookup(&s_keys, args->keycode, 0u, &key, text, EMBED_SIZEOF(text) - 1u);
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
static int wayland_key_modifier(unsigned int keycode)
{
    char text[8];
    embed_u32 key = X11_NO_SYMBOL;
    (void)x11_keys_lookup(&s_keys, keycode, 0u, &key, text, EMBED_SIZEOF(text) - 1u);
    return ((key >= SYSTEM_XK_SHIFT_L) && (key <= SYSTEM_XK_HYPER_R)) || (key == SYSTEM_XK_NUM_LOCK) ||
           (key == SYSTEM_XK_ISO_LEVEL3_SHIFT) || (key == SYSTEM_XK_CAPS_LOCK);
}

// A key press given to the window, as the X11 body gives it. It goes by its bare name, then as the editor's key
// after the modifiers down. Last it goes as text, where the key maps to a character and the control key is up
static void wayland_key_press(const SystemWaylandCtx *args)
{
    WaylandDisplay *const display = args->system->display;
    const int repeated = args->repeat || (args->keycode == display->key_held);
    EMBED_CALL(wayland_key_moved, SystemWaylandCtx, .system = args->system, .keycode = args->keycode, .pressed = 1,
               .repeat = repeated);
    char text[32];
    embed_u32 key = X11_NO_SYMBOL;
    const unsigned int wrote =
        x11_keys_lookup(&s_keys, args->keycode, display->state, &key, text, EMBED_SIZEOF(text) - 1u);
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
static void wayland_key_release(const SystemWaylandCtx *args)
{
    WaylandDisplay *const display = args->system->display;
    EMBED_CALL(wayland_key_moved, SystemWaylandCtx, .system = args->system, .keycode = args->keycode, .pressed = 0);
    char text[8];
    embed_u32 key = X11_NO_SYMBOL;
    (void)x11_keys_lookup(&s_keys, args->keycode, display->state, &key, text, EMBED_SIZEOF(text) - 1u);
    const int tapped = display->shift_alone && ((key == SYSTEM_XK_SHIFT_L) || (key == SYSTEM_XK_SHIFT_R));
    display->shift_alone = 0;
    display->key_held = 0u;
    if (tapped)
    {
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = KEY_INPUT("Shift"));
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
            (void)wayland_keymap_read(&s_keys, (const char *)mapped, size - 1u);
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
        (void)wayland_take_u32(event);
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
    (void)wayland_take_u32(event);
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
        if ((display->repeat_rate > 0) && !wayland_key_modifier(keycode))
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

// The key that the client repeats given again where its time came, and its next time set. The answer is the
// milliseconds to its next time, or -1 where no key repeats
static int wayland_repeat_due(WaylandDisplay *display)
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

// the scroll of the frame given to the window: each axis by value120, else by its notches, else by its units
static void wayland_scroll_given(WaylandDisplay *display)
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
static void wayland_button_press(WaylandSystem *system, embed_u32 button)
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
            EMBED_CALL(system->events->input, EachInputCfg, .context = system->context,
                       .input = &(Input){.type = INPUT_MOVED,
                                         .x = display->pointer_x,
                                         .y = display->pointer_y,
                                         .mods = wayland_mods(display->state)});
        }
        return;
    }
    if (event->opcode == WL_POINTER_BUTTON)
    {
        const embed_u32 serial = wayland_take_u32(event);
        (void)wayland_take_u32(event);
        const embed_u32 button = wayland_take_u32(event);
        const embed_u32 state = wayland_take_u32(event);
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

// the seat's capabilities: the pointer and the keyboard taken where the seat has them, and let go where it lost them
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
    }
    else if (!(capabilities & WL_SEAT_POINTER) && (display->pointer != 0u))
    {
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
                if (system->display->outputs[at].id == output)
                {
                    system->display->outputs[at].entered = event->opcode == WL_SURFACE_ENTER;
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

// one event of the connection given to the part that it is for
static void wayland_event(WaylandDisplay *display, WaylandEvent *event)
{
    WaylandWire *const wire = display->wire;
    if (event->object == display->registry)
    {
        if (event->opcode == WL_REGISTRY_GLOBAL)
        {
            wayland_global(display, event);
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
    if (wayland_output_event(display, event) || wayland_buffer_event(event))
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
static void wayland_events_given(WaylandDisplay *display)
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
static WaylandDisplay *wayland_display_take(void)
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
    return &s_display;
}

// the connection closed where it holds no window
static void wayland_display_let_go(void)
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
static WaylandSystem *wayland_record_take(void)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (!s_systems[at].taken)
        {
            EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_systems[at], .val = 0, .bytes = EMBED_SIZEOF(s_systems[at]));
            s_systems[at].taken = 1;
            s_systems[at].pool_fd = -1;
            s_systems[at].wake_pipe[0] = -1;
            s_systems[at].wake_pipe[1] = -1;
            return &s_systems[at];
        }
    }
    return EMBED_NULL;
}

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
    if (wayland_request(wire, system->toplevel, XDG_TOPLEVEL_SET_MIN_SIZE))
    {
        // the least size that the compositor drags the window to, as the X11 body asks it, in units
        wayland_put_i32(wire, (embed_i32)POSITION_MIN_WIDTH);
        wayland_put_i32(wire, (embed_i32)POSITION_MIN_HEIGHT);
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
        // the window draws its own title bar and border until View's System Title Bar asks for the compositor's
        system->decoration = wayland_made(wire, display->decorations, ZXDG_DECORATION_MANAGER_GET_TOPLEVEL_DECORATION);
        wayland_put_u32(wire, system->toplevel);
        wayland_request_end(wire);
        if (wayland_request(wire, system->decoration, ZXDG_TOPLEVEL_DECORATION_SET_MODE))
        {
            wayland_put_u32(wire, ZXDG_DECORATION_CLIENT_SIDE);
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
    (void)wayland_wire_flush(display->wire);
}

void wayland_system_run(WaylandSystem *system)
{
    WaylandDisplay *const display = system->display;
    // the connection, the pipe that wakes the thread, then the descriptors of the pads
    KernelWait waited[2u + LINUX_PADS_WAITS];
    while (!system->closed)
    {
        wayland_events_taken(system);
        if (system->closed || wayland_wire_broken(display->wire))
        {
            break;
        }
        const int repeat_wait = wayland_repeat_due(display);
        waited[0] = (KernelWait){wayland_wire_descriptor(display->wire), KERNEL_POLLIN, 0};
        waited[1] = (KernelWait){system->wake_pipe[0], KERNEL_POLLIN, 0};
        const unsigned int pads = EMBED_CALL(linux_pads_waits, LinuxPadsCfg, .waits = waited + 2);
        const int ready = kernel_poll(waited, 2u + pads, repeat_wait);
        if (ready < 0)
        {
            continue;
        }
        if (ready == 0)
        {
            continue;
        }
        EMBED_CALL(linux_pads_ready, LinuxPadsCfg, .waits_read = waited + 2, .count = pads);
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

void wayland_system_present(WaylandSystem *system, const SystemRasterCfg *args)
{
    system->border_active = args->border_active;
    system->border_inactive = args->border_inactive;
    EMBED_CALL(wayland_append, SystemWaylandCtx, .system = system, .raster = args->raster, .from = 0u,
               .rows = args->raster->height);
}

void wayland_system_present_part(WaylandSystem *system, const SystemRasterCfg *args)
{
    system->border_active = args->border_active;
    system->border_inactive = args->border_inactive;
    const Rect part = args->part;
    if (!EMBED_CALL(glass_raster_rect.rect_empty, RasterRectCfg, .rect = part) && (part.y >= 0) &&
        (part.y < (int)args->raster->height))
    {
        // the damage puts alone: its rows, and in them its columns. A damage that starts left of the raster puts its
        // rows whole
        const unsigned int from = (unsigned int)part.y;
        const unsigned int rows = ((unsigned int)part.height < args->raster->height - from)
                                      ? (unsigned int)part.height
                                      : args->raster->height - from;
        const int inside = part.x >= 0;
        EMBED_CALL(wayland_append, SystemWaylandCtx, .system = system, .raster = args->raster, .from = from,
                   .rows = rows, .left = inside ? (unsigned int)part.x : 0u,
                   .columns = inside ? (unsigned int)part.width : 0u);
    }
}

int wayland_system_refresh_wait(void)
{
    // the window paints at the view's pace, as on X11
    return 0;
}

// An icon's pixels put into a pool of their own and given to the toplevel through xdg-toplevel-icon-v1, each size a
// square buffer. The icon object, its buffers and its pool go after the commit that applies it. The protocol lets the
// client destroy the icon once the toplevel has it
void wayland_system_icon(WaylandSystem *system, const SystemTitleIconCfg *args)
{
    WaylandDisplay *const display = system->display;
    WaylandWire *const wire = display->wire;
    const Raster *const rasters[2] = {args->title_icon, args->taskbar_icon};
    embed_word bytes = 0u;
    for (unsigned int at = 0u; at < 2u; at += 1u)
    {
        if ((rasters[at] == EMBED_NULL) || (rasters[at]->width != rasters[at]->height) || (rasters[at]->width == 0u))
        {
            return;
        }
        bytes += (embed_word)rasters[at]->width * rasters[at]->height * 4u;
    }
    if (display->icons == 0u)
    {
        return;
    }
    const int memfd = kernel_memfd_create("orior-icon", KERNEL_MFD_CLOEXEC);
    if ((memfd < 0) || (kernel_ftruncate(memfd, (kernel_offset)bytes) != 0))
    {
        if (memfd >= 0)
        {
            (void)kernel_close(memfd);
        }
        return;
    }
    void *const mapped =
        kernel_mmap(EMBED_NULL, bytes, KERNEL_PROT_READ | KERNEL_PROT_WRITE, KERNEL_MAP_SHARED, memfd, 0);
    if (mapped == KERNEL_MAP_FAILED)
    {
        (void)kernel_close(memfd);
        return;
    }
    const WaylandId pool = wayland_made(wire, display->shm, WL_SHM_CREATE_POOL);
    wayland_put_fd(wire, memfd);
    // the icons' bytes are far below 2^31
    wayland_put_i32(wire, (embed_i32)bytes);
    wayland_request_end(wire);
    (void)wayland_wire_flush(wire);
    const WaylandId icon = wayland_made(wire, display->icons, XDG_TOPLEVEL_ICON_MANAGER_CREATE_ICON);
    wayland_request_end(wire);
    WaylandId buffers[2] = {0u, 0u};
    embed_word offset = 0u;
    for (unsigned int at = 0u; at < 2u; at += 1u)
    {
        const Raster *const raster = rasters[at];
        const embed_word pixels = (embed_word)raster->width * raster->height;
        // Explicit cast reads the icon's part of the mapping, at an offset of whole pixels, as its pixels
        Color *const into = (Color *)(void *)((unsigned char *)mapped + offset);
        for (embed_word one = 0u; one < pixels; one += 1u)
        {
            into[one] = raster->pixels[one];
        }
        buffers[at] = wayland_made(wire, pool, WL_SHM_POOL_CREATE_BUFFER);
        // the offset, the sides and the stride are far below 2^31
        wayland_put_i32(wire, (embed_i32)offset);
        wayland_put_i32(wire, (embed_i32)raster->width);
        wayland_put_i32(wire, (embed_i32)raster->height);
        wayland_put_i32(wire, (embed_i32)(raster->width * 4u));
        wayland_put_u32(wire, WL_SHM_FORMAT_ARGB8888);
        wayland_request_end(wire);
        if (wayland_request(wire, icon, XDG_TOPLEVEL_ICON_ADD_BUFFER))
        {
            wayland_put_u32(wire, buffers[at]);
            wayland_put_i32(wire, 1);
            wayland_request_end(wire);
        }
        offset += pixels * 4u;
    }
    if (wayland_request(wire, display->icons, XDG_TOPLEVEL_ICON_MANAGER_SET_ICON))
    {
        wayland_put_u32(wire, system->toplevel);
        wayland_put_u32(wire, icon);
        wayland_request_end(wire);
    }
    wayland_plain(wire, system->surface, WL_SURFACE_COMMIT);
    wayland_plain(wire, icon, XDG_TOPLEVEL_ICON_DESTROY);
    wayland_plain(wire, buffers[0], WL_BUFFER_DESTROY);
    wayland_plain(wire, buffers[1], WL_BUFFER_DESTROY);
    wayland_plain(wire, pool, WL_SHM_POOL_DESTROY);
    (void)wayland_wire_flush(wire);
    (void)kernel_munmap(mapped, bytes);
    (void)kernel_close(memfd);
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
        // the raw motion of the mouse through zwp_relative_pointer_v1, where the compositor has it and the seat has a
        // pointer. Else the window has no raw input, as on an X server with no input extension
        const int on = act == ACT_RAW_ON;
        if (on && (system->relative == 0u) && (display->relative != 0u) && (display->pointer != 0u))
        {
            system->relative = wayland_made(wire, display->relative, ZWP_RELATIVE_POINTER_MANAGER_GET_RELATIVE_POINTER);
            wayland_put_u32(wire, display->pointer);
            wayland_request_end(wire);
        }
        else if (!on && (system->relative != 0u))
        {
            wayland_plain(wire, system->relative, ZWP_RELATIVE_POINTER_DESTROY);
            system->relative = 0u;
        }
        system->raw = on && (system->relative != 0u);
        system->raw_rest_x = 0;
        system->raw_rest_y = 0;
    }
    else if (act == ACT_LOCK_ON)
    {
        // the pointer locked where it is, through zwp_pointer_constraints_v1, until the lock goes
        if ((system->locked == 0u) && (display->constraints != 0u) && (display->pointer != 0u))
        {
            system->locked = wayland_made(wire, display->constraints, ZWP_POINTER_CONSTRAINTS_LOCK_POINTER);
            wayland_put_u32(wire, system->surface);
            wayland_put_u32(wire, display->pointer);
            wayland_put_u32(wire, 0u);
            wayland_put_u32(wire, ZWP_POINTER_CONSTRAINTS_PERSISTENT);
            wayland_request_end(wire);
        }
    }
    else if (act == ACT_LOCK_OFF)
    {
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

// ---- the pointers' own surfaces ----

// The own surface of a pointer on Wayland: a subsurface of the window, above it, with no input, whose buffer holds the
// picture. A subsurface can lie outside its parent's bounds, and the compositor clips it to the outputs. The record
// holds the surface and its subsurface, its viewport, its pool and buffer, the window it is on, and whether it shows
typedef struct
{
    WaylandId surface;
    WaylandId subsurface;
    WaylandId viewport;
    WaylandId pool;
    WaylandId buffer;
    int memfd;
    Color *pixels;
    const WaylandSystem *parent;
    int shown;
    int refused;
} WaylandPointer;
static WaylandPointer s_pointers[SYSTEM_POINTERS];

// every part of `pointer` let go, and the record left empty with its refusal kept
static void wayland_pointer_release(WaylandPointer *pointer)
{
    if (s_display_open)
    {
        WaylandWire *const wire = s_display.wire;
        wayland_plain(wire, pointer->viewport, WP_VIEWPORT_DESTROY);
        wayland_plain(wire, pointer->subsurface, WL_SUBSURFACE_DESTROY);
        wayland_plain(wire, pointer->surface, WL_SURFACE_DESTROY);
        wayland_plain(wire, pointer->buffer, WL_BUFFER_DESTROY);
        wayland_plain(wire, pointer->pool, WL_SHM_POOL_DESTROY);
        (void)wayland_wire_flush(wire);
    }
    if (pointer->pixels != EMBED_NULL)
    {
        (void)kernel_munmap(pointer->pixels, (embed_word)POINTER_PIXELS_MAX * POINTER_PIXELS_MAX * 4u);
    }
    if (pointer->memfd > 0)
    {
        (void)kernel_close(pointer->memfd);
    }
    const int refused = pointer->refused;
    EMBED_CALL(memor.set, MemoriaCfg, .dst = pointer, .val = 0, .bytes = EMBED_SIZEOF(*pointer));
    pointer->refused = refused;
}

// The surface of `pointer` made as a subsurface of `parent`, in desync: each commit of its own shows at once. It
// has an empty region of input and a pool of the largest picture. A part that fails lets every part go, and the
// call does not try again
static void wayland_pointer_open(WaylandPointer *pointer, const WaylandSystem *parent)
{
    WaylandDisplay *const display = &s_display;
    WaylandWire *const wire = display->wire;
    const embed_word bytes = (embed_word)POINTER_PIXELS_MAX * POINTER_PIXELS_MAX * 4u;
    if ((display->subcompositor == 0u) || (parent->surface == 0u))
    {
        pointer->refused = 1;
        return;
    }
    pointer->memfd = kernel_memfd_create("orior-pointer", KERNEL_MFD_CLOEXEC);
    void *mapped = KERNEL_MAP_FAILED;
    if ((pointer->memfd >= 0) && (kernel_ftruncate(pointer->memfd, (kernel_offset)bytes) == 0))
    {
        mapped =
            kernel_mmap(EMBED_NULL, bytes, KERNEL_PROT_READ | KERNEL_PROT_WRITE, KERNEL_MAP_SHARED, pointer->memfd, 0);
    }
    if (mapped == KERNEL_MAP_FAILED)
    {
        wayland_pointer_release(pointer);
        pointer->refused = 1;
        return;
    }
    pointer->pixels = (Color *)mapped;
    pointer->parent = parent;
    pointer->pool = wayland_made(wire, display->shm, WL_SHM_CREATE_POOL);
    wayland_put_fd(wire, pointer->memfd);
    // the largest picture's bytes are far below 2^31
    wayland_put_i32(wire, (embed_i32)bytes);
    wayland_request_end(wire);
    (void)wayland_wire_flush(wire);
    pointer->surface = wayland_made(wire, display->compositor, WL_COMPOSITOR_CREATE_SURFACE);
    wayland_request_end(wire);
    pointer->subsurface = wayland_made(wire, display->subcompositor, WL_SUBCOMPOSITOR_GET_SUBSURFACE);
    wayland_put_u32(wire, pointer->surface);
    wayland_put_u32(wire, parent->surface);
    wayland_request_end(wire);
    wayland_plain(wire, pointer->subsurface, WL_SUBSURFACE_SET_DESYNC);
    // no region of input: every press and move goes through to the window under the surface
    const WaylandId region = wayland_made(wire, display->compositor, WL_COMPOSITOR_CREATE_REGION);
    wayland_request_end(wire);
    if (wayland_request(wire, pointer->surface, WL_SURFACE_SET_INPUT_REGION))
    {
        wayland_put_u32(wire, region);
        wayland_request_end(wire);
    }
    wayland_plain(wire, region, WL_REGION_DESTROY);
    if (display->viewporter != 0u)
    {
        pointer->viewport = wayland_made(wire, display->viewporter, WP_VIEWPORTER_GET_VIEWPORT);
        wayland_put_u32(wire, pointer->surface);
        wayland_request_end(wire);
    }
}

void wayland_system_pointer_put(const WaylandSystem *system, const SystemPointerCfg *args)
{
    if ((args->at >= SYSTEM_POINTERS) || !s_display_open)
    {
        return;
    }
    // a pointer of no window goes on the first window, as Wayland gives no place on the outputs
    const WaylandSystem *parent = system;
    for (unsigned int at = 0u; (parent == EMBED_NULL) && (at < SYSTEM_WINDOWS); at += 1u)
    {
        parent = (s_systems[at].taken && (s_systems[at].surface != 0u)) ? &s_systems[at] : EMBED_NULL;
    }
    if (parent == EMBED_NULL)
    {
        return;
    }
    WaylandPointer *const pointer = &s_pointers[args->at];
    if ((pointer->surface != 0u) && (pointer->parent != parent))
    {
        wayland_pointer_release(pointer);
    }
    if ((pointer->surface == 0u) && !pointer->refused)
    {
        wayland_pointer_open(pointer, parent);
    }
    if (pointer->surface == 0u)
    {
        return;
    }
    WaylandWire *const wire = s_display.wire;
    if (!args->shown)
    {
        if (pointer->shown && wayland_request(wire, pointer->surface, WL_SURFACE_ATTACH))
        {
            wayland_put_u32(wire, 0u);
            wayland_put_i32(wire, 0);
            wayland_put_i32(wire, 0);
            wayland_request_end(wire);
            wayland_plain(wire, pointer->surface, WL_SURFACE_COMMIT);
            (void)wayland_wire_flush(wire);
        }
        pointer->shown = 0;
        return;
    }
    // the place goes in the parent's units: the picture's place is in the window's pixels
    if (wayland_request(wire, pointer->subsurface, WL_SUBSURFACE_SET_POSITION))
    {
        wayland_put_i32(wire, (embed_i32)((args->x * (int)WAYLAND_SCALE_UNIT) / (int)parent->scale));
        wayland_put_i32(wire, (embed_i32)((args->y * (int)WAYLAND_SCALE_UNIT) / (int)parent->scale));
        wayland_request_end(wire);
    }
    const int pictured = (args->picture != EMBED_NULL) && (args->width > 0u) && (args->height > 0u) &&
                         (args->width <= POINTER_PIXELS_MAX) && (args->height <= POINTER_PIXELS_MAX);
    if (pictured)
    {
        const embed_word pixels = (embed_word)args->width * args->height;
        for (embed_word at = 0u; at < pixels; at += 1u)
        {
            pointer->pixels[at] = args->picture[at];
        }
        wayland_plain(wire, pointer->buffer, WL_BUFFER_DESTROY);
        pointer->buffer = wayland_made(wire, pointer->pool, WL_SHM_POOL_CREATE_BUFFER);
        wayland_put_i32(wire, 0);
        // the picture's sides are at most POINTER_PIXELS_MAX
        wayland_put_i32(wire, (embed_i32)args->width);
        wayland_put_i32(wire, (embed_i32)args->height);
        wayland_put_i32(wire, (embed_i32)(args->width * 4u));
        wayland_put_u32(wire, WL_SHM_FORMAT_ARGB8888);
        wayland_request_end(wire);
        if ((pointer->viewport != 0u) && wayland_request(wire, pointer->viewport, WP_VIEWPORT_SET_DESTINATION))
        {
            const unsigned int across = ((args->width * WAYLAND_SCALE_UNIT) + (parent->scale / 2u)) / parent->scale;
            const unsigned int down = ((args->height * WAYLAND_SCALE_UNIT) + (parent->scale / 2u)) / parent->scale;
            wayland_put_i32(wire, (embed_i32)((across > 0u) ? across : 1u));
            wayland_put_i32(wire, (embed_i32)((down > 0u) ? down : 1u));
            wayland_request_end(wire);
        }
        if (wayland_request(wire, pointer->surface, WL_SURFACE_ATTACH))
        {
            wayland_put_u32(wire, pointer->buffer);
            wayland_put_i32(wire, 0);
            wayland_put_i32(wire, 0);
            wayland_request_end(wire);
        }
        if (wayland_request(wire, pointer->surface, WL_SURFACE_DAMAGE_BUFFER))
        {
            wayland_put_i32(wire, 0);
            wayland_put_i32(wire, 0);
            wayland_put_i32(wire, (embed_i32)args->width);
            wayland_put_i32(wire, (embed_i32)args->height);
            wayland_request_end(wire);
        }
        pointer->shown = 1;
    }
    // A subsurface's place applies with its parent's next commit, and its picture with its own
    wayland_plain(wire, pointer->surface, WL_SURFACE_COMMIT);
    wayland_plain(wire, parent->surface, WL_SURFACE_COMMIT);
    (void)wayland_wire_flush(wire);
}

void wayland_system_pointer_close(void)
{
    for (unsigned int at = 0u; at < SYSTEM_POINTERS; at += 1u)
    {
        wayland_pointer_release(&s_pointers[at]);
    }
}

#endif
