// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_window_internal.h: what the files of the Wayland body share. It holds the opcodes of the protocols and
// the window's own sizes. It also holds the records of a window and of the connection. Last come the calls that one
// file makes into another. The file wayland_window.c owns the records and runs the events. The logic that the events
// and the body's calls reach lies in wayland_present.c, wayland_input.c, wayland_pointer.c and wayland_system.c
#ifndef WAYLAND_WINDOW_INTERNAL_H
#define WAYLAND_WINDOW_INTERNAL_H
// the records are of the calls of Linux, and the header has nothing for another system
#if defined(__linux__)

#include "../../../window/system.h"
#include "../../../window/window_thread/window_thread_calls.h"
#include "base/callback_cfg/callback_cfg.h"
#include "cellularum_laboro/cellularum_laboro.h"
#include "memoria_operor/memoria_operor.h"

#include "linux_system.h"
#include "platform/posix/posix_kernel.h"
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
#define XDG_SURFACE_SET_WINDOW_GEOMETRY 3u
#define XDG_SURFACE_ACK_CONFIGURE 4u
#define XDG_SURFACE_CONFIGURE 0u
#define XDG_TOPLEVEL_DESTROY 0u
#define XDG_TOPLEVEL_SET_PARENT 1u
#define XDG_TOPLEVEL_SET_TITLE 2u
#define XDG_TOPLEVEL_SET_APP_ID 3u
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
#define ZXDG_OUTPUT_DESTROY 0u
#define ZXDG_OUTPUT_LOGICAL_POSITION 0u
#define ZXDG_OUTPUT_LOGICAL_SIZE 1u

// the codes of evdev's buttons that the pointer gives, input-event-codes.h of Linux
#define WAYLAND_BTN_LEFT 0x110u
#define WAYLAND_BTN_RIGHT 0x111u
#define WAYLAND_BTN_MIDDLE 0x112u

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
// the most milliseconds that a window waits out of sight for its first picture
#define WAYLAND_GROUND_MS 2000LL
// The corners' radius of a top-level window of Windows 11, in pixels at 96 dots an inch, which the scale grows, and
// the radius at most
#define SYSTEM_CORNER_RADIUS 8u
#define SYSTEM_CORNER_MAX 64u
// the outputs that the connection keeps at most
#define WAYLAND_OUTPUTS 16u
// the programs that paste a copy of this one at once
#define WAYLAND_SERVED 8u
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
// the keys of the number pad, whose first keysym is that of no Num Lock
#define SYSTEM_XK_KP_INSERT 0xff9eu
#define SYSTEM_XK_KP_END 0xff9cu
#define SYSTEM_XK_KP_DOWN 0xff99u
#define SYSTEM_XK_KP_PAGE_DOWN 0xff9bu
#define SYSTEM_XK_KP_LEFT 0xff96u
#define SYSTEM_XK_KP_BEGIN 0xff9du
#define SYSTEM_XK_KP_RIGHT 0xff98u
#define SYSTEM_XK_KP_HOME 0xff95u
#define SYSTEM_XK_KP_UP 0xff97u
#define SYSTEM_XK_KP_PAGE_UP 0xff9au
#define SYSTEM_XK_KP_DELETE 0xff9fu
#define SYSTEM_XK_KP_DECIMAL 0xffaeu
#define SYSTEM_XK_KP_MULTIPLY 0xffaau
#define SYSTEM_XK_KP_DIVIDE 0xffafu
#define SYSTEM_XK_KP_0 0xffb0u
#define SYSTEM_XK_KP_9 0xffb9u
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
// its rate in millihertz, and the windows on it, one bit for the slot of each. Each window has outputs of its own, and
// one window's leave does not take another off. Then its zxdg_output_v1 and the place and size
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
    embed_u32 entered;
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
    // the bit of this window's slot in each output's entered
    embed_u32 slot_bit;
    WaylandDisplay *display;
    WaylandSystem *owner;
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
    // Whether the window had a picture. One with none comes in sight on its background at `ground_at`, in milliseconds
    // of the monotonic clock
    int pictured;
    long long ground_at;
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
    // the window geometry last given to the compositor, in its units: 0 until the first commit gives it
    unsigned int geometry_across;
    unsigned int geometry_down;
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
    // what the window asks for, raw motion and a locked pointer. The parts go with the seat's pointer, and these bring
    // them back when the seat takes a pointer again
    int raw_wished;
    int lock_wished;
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
    // the clipboard's manager, and its device on the seat, 0 where the compositor has none (wayland_clipboard.c)
    WaylandId data_devices;
    WaylandId data_device;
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
    // the serial of the last input of any sort, which a copy gives the compositor
    embed_u32 input_serial;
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
    // the keyboard of the core protocol that the compositor's keymap gives
    X11Keys keys;
    // the round trip that the setup waits for
    WaylandId sync;
    int synced;
};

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

// The outputs in the compositor's units: the largest's sides, and the extent of all of them from the top left of the
// compositor's space. Then the largest scale among them in 120ths, and the largest sides in pixels
typedef struct
{
    unsigned int largest_width;
    unsigned int largest_height;
    unsigned int width;
    unsigned int height;
    unsigned int scale;
    unsigned int pixel_width;
    unsigned int pixel_height;
} WaylandExtent;

// ---- wayland_window.c: the records, the connection and its events ----

long long wayland_now_ms(void);
WaylandId wayland_made(WaylandWire *wire, WaylandId object, unsigned int opcode);
void wayland_plain(WaylandWire *wire, WaylandId object, unsigned int opcode);
int wayland_same(const char *one, const char *two);
void wayland_events_given(WaylandDisplay *display);
WaylandDisplay *wayland_display_take(void);
void wayland_display_let_go(void);
// the connection where it is open, else EMBED_NULL
WaylandDisplay *wayland_display_current(void);
WaylandSystem *wayland_record_take(void);
// the window of the record `at`, from 0 to SYSTEM_WINDOWS, or EMBED_NULL where no window has it
WaylandSystem *wayland_window_at(unsigned int at);
// the first window that has a surface, or EMBED_NULL
const WaylandSystem *wayland_window_first(void);

// ---- wayland_present.c: the pixels, the sizes and the scale ----

void wayland_pool_release(WaylandSystem *system);
void wayland_commit(WaylandSystem *system);
int wayland_ground_due(const WaylandSystem *system);
int wayland_output_units(const WaylandOutput *output, WindowArea *area, unsigned int *scale);
void wayland_extent_read(const WaylandDisplay *display, WaylandExtent *extent);
unsigned int wayland_scale_found(const WaylandSystem *system, unsigned int fractional);
void wayland_sized(WaylandSystem *system, int forced);

// ---- wayland_input.c: the keys, the wheel and the buttons ----

unsigned int wayland_mods(unsigned int state);
int wayland_key_modifier(const WaylandDisplay *display, unsigned int keycode);
void wayland_key_press(const SystemWaylandCtx *args);
void wayland_key_release(const SystemWaylandCtx *args);
int wayland_repeat_due(WaylandDisplay *display);
void wayland_scroll_given(WaylandDisplay *display);
void wayland_button_press(WaylandSystem *system, embed_u32 button);
void wayland_pointer_parts_made(WaylandSystem *system);
void wayland_pointer_parts_lost(WaylandSystem *system);

// ---- wayland_clipboard.c: the clipboard ----

// the device of the clipboard made on the seat, and the clipboard of the program given to it. Nothing where the
// compositor has no manager of it
void wayland_clipboard_open(WaylandDisplay *display);
// the clipboard of the program taken off the window, with every copy and paste let go
void wayland_clipboard_close(void);
// what the other threads copied and asked for since the last turn, told to the compositor
void wayland_clipboard_turn(WaylandDisplay *display);
// one event of the clipboard's objects: 1, or 0 where the event is of another object
int wayland_clipboard_event(WaylandDisplay *display, WaylandEvent *event);
// an id that the compositor gave back: the copy that a source of it still kept, let go
void wayland_clipboard_id_free(WaylandDisplay *display, WaylandId id);
// the pipes of the programs that paste, WAYLAND_SERVED at most, for the wait of the loop: their count
unsigned int wayland_clipboard_waits(KernelWait *waits);
// the pipes of that wait that have room, written to
void wayland_clipboard_ready(const KernelWait *waits, unsigned int count);

#endif
#endif
