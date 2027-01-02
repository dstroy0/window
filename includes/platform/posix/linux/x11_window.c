// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// x11_window.c: the window on X11, through the client of x11_wire.c, with no Xlib. The Motif hints take the window's
// decorations off. The window manager moves and resizes it through _NET_WM_MOVERESIZE when the pointer presses on the
// caption or a border. The raster that the window gets goes into a pixmap as a 32-bit image, and from there to the
// window in one copy.
//
// The thread wakes through a pipe
// that the loop waits on beside the display's connection. The scale comes from the screen's size in millimeters, and
// the screen is the only area. The records of the windows that are at once, and the words that carry their icon to the
// system, are this file's own
#if defined(__linux__)
#include "../../../window/system.h"
#include "../../../window/window_thread/window_thread_calls.h"
#include "base/callback_cfg/callback_cfg.h"
#include "cellularum_laboro/cellularum_laboro.h"
#include "memoria_operor/memoria_operor.h"
#include "text/messages/messages.h"

#include "../../../window/xsettings/xsettings.h"
#include "base/system_calls/system_calls.h"
#include "linux_pad.h"
#include "linux_system.h"
#include "platform/posix/posix_kernel.h"
#include "x11_wire.h"

struct X11System
{
    int taken;
    X11Wire *display;
    X11Id window;
    // the context of graphics that every image of the window goes through, made once with the window. A context for
    // each image would use one id of the server's range a frame. Without XC-MISC, the ids of the range run out
    X11Id gc;
    const SystemEvents *events;
    void *context;
    // Two pixmaps of the server behind the window, at the raster's sides and the window's depth. The frame holds the
    // raster as the view drew it, and the back holds the frame with the border on it. Each change goes into the back,
    // and one CopyArea takes it to the window. Thus the screen never shows a part of a raster or a row without its
    // border. The view draws its next raster into the same memory after the present, and an Expose copies from the
    // back. Each pixmap keeps its id at new sides, and their sides are 0 before the first present
    X11Id frame;
    X11Id back;
    unsigned int frame_width;
    unsigned int frame_height;
    // the color of the border on the back, 0 where the back has none, and the sides of the window that it goes round
    Color border_drawn;
    unsigned int border_width;
    unsigned int border_height;
    // RENDER on the connection, for the hands of other users on a window with no compositor: its opcode, and its
    // formats. The picture of the back takes them. It is X11_NONE where the back has none
    unsigned int render_opcode;
    X11RenderFormats formats;
    X11Id back_picture;
    // The window's depth: 32 on the screen's visual of 32 bits where a compositing manager runs, else the root's. A
    // compositor shows the window's pixels outside SHAPE's outline, as XWayland does. On a window of 32 bits those
    // pixels have alpha 0, and SHAPE's outline only stops the input there. The colormap of that visual, and the
    // context that ORs alpha 0xff into each frame
    unsigned int depth;
    X11Id colormap;
    X11Id opaque_gc;
    int wake_pipe[2];
    int closed;
    unsigned int width;
    unsigned int height;
    X11Id delete_window;
    X11Id protocols;
    X11Id moveresize;
    X11Id state;
    X11Id state_maximized_horizontal;
    X11Id state_maximized_vertical;
    X11Id settings_owner;
    X11Id settings;
    X11System *owner;
    // where the top left of the client is on the root, for the surfaces of the pointers. The window reads it from the
    // server when the server maps or moves the window. It keeps it from the root and client places of each pointer
    // event, with no request to the server
    int root_x;
    int root_y;
    // whether the window reads the raw input of the mouse, and the opcode of the X input extension for its events.
    // Also whether the window has the focus, and whether the window locks the pointer in its middle
    int raw;
    // the part of a count that the last raw motion left on each axis, in 32.32
    embed_i64 raw_rest[2];
    unsigned int input_opcode;
    int focused;
    int locked;
    // The keycode down now, 0 for none. Then the keycode of the last key up and the server's time of it. A server
    // repeats a key that stays down as a key up and a key down at one time. Another server repeats it as a key down
    // alone
    unsigned int key_held;
    unsigned int key_released;
    embed_u32 key_released_time;
    // 1 while a shift key is down with no other key or button since it came down, as a tap of the shift key starts
    int shift_alone;
    // The window's outline and its border, as Windows 11 gives a window its own. The opcode of SHAPE on the
    // connection, 0 where the server has none. Whether the window manager keeps the window maximized. The corners'
    // radius in pixels that the outline has now, and the sides that it has it for. Last, the theme's colors of the
    // border with the focus and without it, 0 for no border
    unsigned int shape_opcode;
    int maximized;
    // 1 where the window manager decorates the window, View's System Title Bar. Its title bar then holds the controls
    // and its frame the border, and the window has no outline and no border of its own
    int decorated;
    // the least sides that a drag gives the window
    unsigned int least_width;
    unsigned int least_height;
    unsigned int corner_radius;
    unsigned int shaped_width;
    unsigned int shaped_height;
    Color border_active;
    Color border_inactive;
};
// A drag of the window by its caption or by a border, from the press of the left button to its release. The window
// makes the drag itself, as the window manager puts its own cursor over the window through a drag that it makes. The
// record holds the window that drags, EMBED_NULL for none, and the direction as the window manager numbers it. Then
// come the place of the pointer on the root at the press, and the place and the sides of the window then. Then comes
// the place of the surface of the pointer at the press, and the way that the pointer went since. `restored` is 1 where
// the drag took the window out of its maximized state
typedef struct
{
    X11System *system;
    int direction;
    int from_x;
    int from_y;
    int x;
    int y;
    int width;
    int height;
    int pointer_x;
    int pointer_y;
    int across;
    int down;
    int restored;
    // The motion of the mouse, which XWayland gives on a device of its own. XWayland makes the place of the pointer
    // from the place of the window and the place of the pointer on it. In a drag the two change at different times, and
    // the sum is wrong until the next motion. `mouse` is the id of the device, 0 for none, and `place` is the pointer
    // on the root by the motions in 32.32, inside `sides`. `measured` is 1 from the first motion, and `moved` is 1
    // where the window did not follow the last one yet. `sequence` is that of the request that read the first place
    unsigned int mouse;
    unsigned int input_opcode;
    unsigned int sequence;
    embed_i64 place[2];
    unsigned int sides[2];
    int measured;
    int moved;
} SystemDrag;
static SystemDrag s_drag;
// the pixels that the pointer goes on the caption of a maximized window before the drag takes the window out of it
#define SYSTEM_DRAG_SLACK 4
// The version of the X input extension that the window asks for, 2.2. From 2.1 a client has the raw events while a
// button is down too. The server refuses a client that asks for a lower version after a higher one
#define SYSTEM_XI_MAJOR 2u
#define SYSTEM_XI_MINOR 2u

// The rows that one notch of the wheel scrolls. Then the Motif hints' flag that makes their decorations word count.
// Then the decorations word that asks for all of them (MwmUtil.h of Motif). Last, the move and resize directions
// of the window manager, as the specification numbers them, and its request to move
#define WHEEL_ROWS 3
#define MOTIF_HINTS_DECORATIONS 2u
#define MOTIF_DECOR_ALL 1u
#define MOVERESIZE_MOVE 8
// the milliseconds of one refresh of the screen, taken as 60 a second: the core protocol carries no rate
#define FRAME_MS 17u
// the windows that are at once: the main one, Preferences' and the dialog's
#define SYSTEM_WINDOWS 3u
// the buttons of the core protocol, and the state of an iconified window in ICCCM 4.1.4. Also the flag of
// WM_SIZE_HINTS for a least size, and the 18 words of the property, as Xatomtype.h of Xlib lays them
#define SYSTEM_BUTTON_1 1u
#define SYSTEM_BUTTON_2 2u
#define SYSTEM_BUTTON_3 3u
#define SYSTEM_BUTTON_4 4u
#define SYSTEM_BUTTON_5 5u
#define SYSTEM_ICONIC_STATE 3u
#define SYSTEM_HINT_POSITION 4u
#define SYSTEM_HINT_MIN_SIZE 16u
#define SYSTEM_HINT_GRAVITY 512u
#define SYSTEM_GRAVITY_STATIC 10u
#define SYSTEM_SIZE_HINTS_WORDS 18u
// The corners' radius of a top-level window of Windows 11, in pixels at 96 dots an inch, which the screen's scale
// grows. Windows rounds no corner of a snapped or maximized window ("Geometry in Windows 11", Microsoft
// Learn). The radius at most, 8 times a scale of 800 percent, bounds the outline's rows
#define SYSTEM_CORNER_RADIUS 8u
#define SYSTEM_CORNER_MAX 64u
// the bytes of the settings of the desktop that the window reads at most. A list longer than these reads as none
#define SYSTEM_SETTINGS_BYTES (1u << 20u)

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
#define SYSTEM_XK_META_L 0xffe7u
#define SYSTEM_XK_META_R 0xffe8u
#define SYSTEM_XK_ALT_L 0xffe9u
#define SYSTEM_XK_ALT_R 0xffeau
#define SYSTEM_XK_DELETE 0xffffu

static X11System s_systems[SYSTEM_WINDOWS];

// The hand of another user on a window with no compositor. The server blends its picture into the back, over the frame
// and under the border. A surface of its own needs a compositor for its alpha, and shows a black block with none.
//
// The record holds the window, EMBED_NULL for none, and the pixmap of the picture with its context and its picture of
// RENDER. Then come the sides of the picture, its place on the window, and whether it shows
typedef struct
{
    const X11System *system;
    X11Id pixmap;
    X11Id context;
    X11Id picture;
    X11Rectangle part;
    int shown;
} SystemHand;
static SystemHand s_hands[SYSTEM_POINTERS];
// the icon property's words: each icon's width and height and then its pixels
static embed_u32 s_icon_words[4u + (THREAD_ICON_SMALL * THREAD_ICON_SMALL) + (ICON_LARGE * ICON_LARGE)];
// the settings of the desktop as the last read gave them
static unsigned char s_settings[SYSTEM_SETTINGS_BYTES];

typedef struct
{
    X11Wire *display;
    X11System *system;
    const X11System *system_read;
    unsigned int width;
    unsigned int height;
    unsigned int from;
    unsigned int rows;
    unsigned int left;
    unsigned int columns;
    int root_x;
    int root_y;
    int direction;
    unsigned int state;
    unsigned int hit;
    X11Id src;
    X11Id dst;
    embed_u32 key;
    VerbaLinea *line;
    int repeat;
    const X11Event *event;
    const WindowPosition *place;
    const char *title;
    embed_u32 *data;
    const Raster *raster;
} SystemX11Ctx;
// the first record no window is on, cleared and taken: EMBED_NULL where every one is
static X11System *system_record_take(void)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (!s_systems[at].taken)
        {
            memor.set(&(MemoriaCfg){.dst = &s_systems[at], .val = 0, .bytes = EMBED_SIZEOF(s_systems[at])});
            s_systems[at].taken = 1;
            return &s_systems[at];
        }
    }
    return EMBED_NULL;
}

// the scale of the screen: its pixels an inch over 96
EMBED_INLINE int system_scale_get(const SystemX11Ctx *args)
{
    const X11Screen *const screen = x11_wire_screen(args->display);
    if ((screen->width == 0u) || (screen->width_mm == 0u))
    {
        return 100;
    }
    // pixels over millimeters times 25.4 millimeters an inch, over 96, as a percent
    const int scale = (int)(((long long)screen->width * 2540LL) / ((long long)screen->width_mm * 96LL));
    // a scale a sliver off one is one, as a screen reports its size roughly
    return ((scale > 90) && (scale < 110)) ? 100 : scale;
}

// whether the window manager keeps the window maximized: _NET_WM_STATE holds MAXIMIZED_VERT among its atoms
EMBED_INLINE int system_maximized_read(const SystemX11Ctx *args)
{
    // the states of the window, at max 32 of them
    embed_u32 states[32];
    X11Property property = {.out = states, .capacity = EMBED_SIZEOF(states)};
    int maximized = 0;
    if (x11_get_property(args->system_read->display, args->system_read->window, args->system_read->state, X11_ATOM_ATOM,
                         &property) &&
        (property.format == 32u))
    {
        for (unsigned long long at = 0ULL; at < (property.bytes / 4ULL); at += 1ULL)
        {
            maximized = maximized || (states[at] == args->system_read->state_maximized_vertical);
        }
    }
    return maximized;
}

// The left inset of each row of a corner of `radius` pixels, into `insets`. That is the first column whose pixel's
// middle lies inside the corner's circle. The row 0 is the outermost. The outline and the border take the same rows,
// and thus the border lies on the outline's edge
static void system_corner_insets(unsigned int radius, unsigned int *insets)
{
    // in halves of a pixel, the circle's middle at radius, radius, and a pixel's middle at 2 column + 1, 2 row + 1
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

// the corners' radius of the window now: 0 for a maximized window, else Windows 11's at the screen's scale, at most
// half of each side
EMBED_INLINE unsigned int system_radius_get(const SystemX11Ctx *args)
{
    if (args->system_read->maximized || args->system_read->decorated)
    {
        return 0u;
    }
    // Explicit cast takes a scale in percent, which is positive
    const unsigned int scale =
        (unsigned int)EMBED_CALL(system_scale_get, SystemX11Ctx, .display = args->system_read->display);
    unsigned int radius = ((SYSTEM_CORNER_RADIUS * scale) + 50u) / 100u;
    radius = (radius < SYSTEM_CORNER_MAX) ? radius : SYSTEM_CORNER_MAX;
    radius = (radius <= (args->system_read->width / 2u)) ? radius : (args->system_read->width / 2u);
    return (radius <= (args->system_read->height / 2u)) ? radius : (args->system_read->height / 2u);
}

// The window's outline set by SHAPE to its rounded rectangle, or taken away from a maximized window. The call
// sends nothing where the outline holds already, or where the server has no SHAPE. On a window of 32 bits the
// corners' alpha shows the outline, and the outline is the input's alone. An outline of the window's bounds would keep
// each copy off the corners. A compositor would then show the pixels that the corners had before the outline
EMBED_INLINE void system_outline_set(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    const unsigned int radius = EMBED_CALL(system_radius_get, SystemX11Ctx, .system_read = system);
    if ((system->shape_opcode == 0u) || ((radius == system->corner_radius) && (system->width == system->shaped_width) &&
                                         (system->height == system->shaped_height)))
    {
        return;
    }
    const unsigned int kind = (system->depth == 32u) ? X11_SHAPE_INPUT : X11_SHAPE_BOUNDING;
    if (radius == 0u)
    {
        x11_shape_removed(system->display, system->shape_opcode, system->window, kind);
    }
    else
    {
        // One rectangle for each row of the top corners, and one for the rows between them. Then one for each row of
        // the bottom corners. They go from the top down, in YX bands
        unsigned int insets[SYSTEM_CORNER_MAX];
        system_corner_insets(radius, insets);
        X11Rectangle rows[(2u * SYSTEM_CORNER_MAX) + 1u];
        unsigned int count = 0u;
        for (unsigned int row = 0u; row < radius; row += 1u)
        {
            rows[count] = (X11Rectangle){(int)insets[row], (int)row, system->width - (2u * insets[row]), 1u};
            count += 1u;
        }
        if (system->height > (2u * radius))
        {
            rows[count] = (X11Rectangle){0, (int)radius, system->width, system->height - (2u * radius)};
            count += 1u;
        }
        for (unsigned int row = radius; row > 0u; row -= 1u)
        {
            rows[count] = (X11Rectangle){(int)insets[row - 1u], (int)(system->height - row),
                                         system->width - (2u * insets[row - 1u]), 1u};
            count += 1u;
        }
        x11_shape_rectangles(system->display, system->shape_opcode, system->window, kind, X11_SHAPE_YX_BANDED, rows,
                             count);
    }
    system->corner_radius = radius;
    system->shaped_width = system->width;
    system->shaped_height = system->height;
}

// The border of `border_drawn` put on the back, one pixel along the outline of the window. A row of a corner covers the
// columns from its inset to the row above's, and thus the border runs unbroken round each corner. The border lies on
// the window's sides, which can be larger than the back's while the window changes size. The server clips the part off
// the back
EMBED_INLINE void system_border_put(const SystemX11Ctx *args)
{
    const X11System *const system = args->system_read;
    const Color color = system->border_drawn;
    if (color == 0u)
    {
        return;
    }
    const unsigned int radius = EMBED_CALL(system_radius_get, SystemX11Ctx, .system_read = system);
    unsigned int insets[SYSTEM_CORNER_MAX + 1u];
    system_corner_insets(radius, insets);
    X11Rectangle edges[(4u * SYSTEM_CORNER_MAX) + 4u];
    unsigned int count = 0u;
    const unsigned int width = system->border_width;
    const unsigned int height = system->border_height;
    // the top and bottom rows between the corners, and the left and right columns between them
    const unsigned int top_inset = (radius > 0u) ? insets[0] : 0u;
    edges[count] = (X11Rectangle){(int)top_inset, 0, width - (2u * top_inset), 1u};
    edges[count + 1u] = (X11Rectangle){(int)top_inset, (int)(height - 1u), width - (2u * top_inset), 1u};
    count += 2u;
    if (height > (2u * ((radius > 0u) ? radius : 1u)))
    {
        const unsigned int from = (radius > 0u) ? radius : 1u;
        edges[count] = (X11Rectangle){0, (int)from, 1u, height - (2u * from)};
        edges[count + 1u] = (X11Rectangle){(int)(width - 1u), (int)from, 1u, height - (2u * from)};
        count += 2u;
    }
    // each row of each corner below the outermost: from its inset to the column before the row above's inset
    for (unsigned int row = 1u; row < radius; row += 1u)
    {
        const unsigned int across = (insets[row - 1u] > insets[row]) ? (insets[row - 1u] - insets[row]) : 1u;
        edges[count] = (X11Rectangle){(int)insets[row], (int)row, across, 1u};
        edges[count + 1u] = (X11Rectangle){(int)(width - insets[row] - across), (int)row, across, 1u};
        edges[count + 2u] = (X11Rectangle){(int)insets[row], (int)(height - 1u - row), across, 1u};
        edges[count + 3u] = (X11Rectangle){(int)(width - insets[row] - across), (int)(height - 1u - row), across, 1u};
        count += 4u;
    }
    // the theme's color as a pixel of the window's visual, its red, green and blue, as the raster's pixels go. On a
    // window of 32 bits the border is opaque
    const embed_u32 pixel = (system->depth == 32u) ? (color | 0xff000000u) : (color & 0x00ffffffu);
    x11_change_gc_foreground(system->display, system->gc, pixel);
    x11_poly_fill_rectangle(system->display, system->back, system->gc, edges, count);
}

// The border on the back in the theme's color for whether the window has the focus. A maximized window has none, as on
// Windows 11, and a decorated one has the window manager's
EMBED_INLINE void system_border_draw(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    const int none = (system->frame_width == 0u) || system->maximized || system->decorated || (system->width < 2u) ||
                     (system->height < 2u);
    const Color color = system->focused ? system->border_active : system->border_inactive;
    system->border_drawn = none ? 0u : color;
    system->border_width = system->width;
    system->border_height = system->height;
    EMBED_CALL(system_border_put, SystemX11Ctx, .system_read = system);
}

// The pixels outside the rounded corners on the back cleared to alpha 0, on a window of 32 bits. Each row of a corner
// clears the columns before its inset at the two sides. The corners lie on the window's sides, as the outline's do
EMBED_INLINE void system_corners_cleared(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    const unsigned int radius = EMBED_CALL(system_radius_get, SystemX11Ctx, .system_read = system);
    if ((system->depth != 32u) || (system->frame_width == 0u) || (radius == 0u))
    {
        return;
    }
    unsigned int insets[SYSTEM_CORNER_MAX];
    system_corner_insets(radius, insets);
    X11Rectangle cut[4u * SYSTEM_CORNER_MAX];
    unsigned int count = 0u;
    const unsigned int width = system->width;
    const unsigned int height = system->height;
    for (unsigned int row = 0u; row < radius; row += 1u)
    {
        const unsigned int inset = insets[row];
        if (inset == 0u)
        {
            continue;
        }
        cut[count] = (X11Rectangle){0, (int)row, inset, 1u};
        cut[count + 1u] = (X11Rectangle){(int)(width - inset), (int)row, inset, 1u};
        cut[count + 2u] = (X11Rectangle){0, (int)(height - 1u - row), inset, 1u};
        cut[count + 3u] = (X11Rectangle){(int)(width - inset), (int)(height - 1u - row), inset, 1u};
        count += 4u;
    }
    x11_change_gc_foreground(system->display, system->gc, 0u);
    x11_poly_fill_rectangle(system->display, system->back, system->gc, cut, count);
}

// The area of `rows` rows from the row `from` and `columns` columns from the column `left`, copied from `src` to the
// same place on `dst` through the window's context of graphics
EMBED_INLINE void system_area_copy(const SystemX11Ctx *args)
{
    // the area is inside the raster, whose sides are far inside what an INT16 represents
    const X11AreaCfg area = {.src = args->src,
                             .dst = args->dst,
                             .gc = args->system_read->gc,
                             .src_x = (int)args->left,
                             .src_y = (int)args->from,
                             .dst_x = (int)args->left,
                             .dst_y = (int)args->from,
                             .width = args->columns,
                             .height = args->rows};
    x11_copy_area(args->system_read->display, &area);
}

// The part of each hand in the area of `rows` rows from the row `from` and `columns` columns from the column `left`,
// blended over the back. The caller copies the area from the frame first, as a second blend on the same pixels would
// make the hand darker
EMBED_INLINE void system_hands_blend(const SystemX11Ctx *args)
{
    const X11System *const system = args->system_read;
    if (system->back_picture == X11_NONE)
    {
        return;
    }
    // the sides of the window and of a hand are far inside what an int represents
    const int area_right = (int)(args->left + args->columns);
    const int area_bottom = (int)(args->from + args->rows);
    for (unsigned int at = 1u; at < SYSTEM_POINTERS; at += 1u)
    {
        const SystemHand *const hand = &s_hands[at];
        if ((hand->system != system) || !hand->shown)
        {
            continue;
        }
        const int hand_right = hand->part.x + (int)hand->part.width;
        const int hand_bottom = hand->part.y + (int)hand->part.height;
        const int left = (hand->part.x > (int)args->left) ? hand->part.x : (int)args->left;
        const int top = (hand->part.y > (int)args->from) ? hand->part.y : (int)args->from;
        const int right = (hand_right < area_right) ? hand_right : area_right;
        const int bottom = (hand_bottom < area_bottom) ? hand_bottom : area_bottom;
        if ((right <= left) || (bottom <= top))
        {
            continue;
        }
        const X11AreaCfg blend = {.src = hand->picture,
                                  .dst = system->back_picture,
                                  .gc = X11_NONE,
                                  .src_x = left - hand->part.x,
                                  .src_y = top - hand->part.y,
                                  .dst_x = left,
                                  .dst_y = top,
                                  .width = (unsigned int)(right - left),
                                  .height = (unsigned int)(bottom - top)};
        x11_render_over(system->display, system->render_opcode, &blend);
    }
}

// The window's sides taken as `width` by `height`, where they changed. The outline follows them, the view hears of
// them, and the next raster brings the border
EMBED_INLINE void system_sized(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    if ((args->width == system->width) && (args->height == system->height))
    {
        return;
    }
    system->width = args->width;
    system->height = args->height;
    EMBED_CALL(system_outline_set, SystemX11Ctx, .system = system);
    EMBED_CALL(system->events->sized, EachWidthHeightScaleCfg, .context = system->context, .width = system->width,
               .height = system->height,
               .scale = EMBED_CALL(system_scale_get, SystemX11Ctx, .display = system->display), .frame_ms = FRAME_MS);
}

// The whole back copied to the window in one request, and sent. The call sends nothing before the first present
EMBED_INLINE void system_back_shown(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    if (system->frame_width == 0u)
    {
        return;
    }
    EMBED_CALL(system_area_copy, SystemX11Ctx, .system_read = system, .src = system->back, .dst = system->window,
               .from = 0u, .rows = system->frame_height, .left = 0u, .columns = system->frame_width);
    (void)x11_wire_flush(system->display);
}

// The frame and the back made again at `width` by `height`, with the ids that they had. The server frees an id with
// its pixmap, and the same id then names the new pixmap. The pixels of a new pixmap have no defined value
EMBED_INLINE void system_frame_sized(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    if (system->frame_width != 0u)
    {
        if (system->back_picture != X11_NONE)
        {
            x11_render_picture_free(system->display, system->render_opcode, system->back_picture);
        }
        x11_free_pixmap(system->display, system->frame);
        x11_free_pixmap(system->display, system->back);
    }
    x11_create_pixmap(system->display, system->frame, system->window, system->depth, args->width, args->height);
    x11_create_pixmap(system->display, system->back, system->window, system->depth, args->width, args->height);
    if (system->back_picture != X11_NONE)
    {
        x11_render_picture(system->display, system->render_opcode, system->back_picture, system->back,
                           system->formats.rgb);
    }
    system->frame_width = args->width;
    system->frame_height = args->height;
    system->border_drawn = 0u;
}

// 1 where the back has a border that goes round other sides than the window has now. A window can change its sides and
// change them back before the view sends a raster of the first ones. The border of those sides would then stay
EMBED_INLINE int system_border_moved(const SystemX11Ctx *args)
{
    const X11System *const system = args->system_read;
    return (system->border_drawn != 0u) &&
           ((system->border_width != system->width) || (system->border_height != system->height));
}

// The whole back made again from the frame, with the hands, the border and the cleared corners
EMBED_INLINE void system_back_made(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    EMBED_CALL(system_area_copy, SystemX11Ctx, .system_read = system, .src = system->frame, .dst = system->back,
               .from = 0u, .rows = system->frame_height, .left = 0u, .columns = system->frame_width);
    EMBED_CALL(system_hands_blend, SystemX11Ctx, .system_read = system, .from = 0u, .rows = system->frame_height,
               .left = 0u, .columns = system->frame_width);
    EMBED_CALL(system_border_draw, SystemX11Ctx, .system = system);
    EMBED_CALL(system_corners_cleared, SystemX11Ctx, .system = system);
}

// The raster's `rows` rows from the row `from`, and in them its `columns` columns from the column `left`, put into the
// frame. A `columns` of 0 puts the whole width. The area then goes into the back, the border goes over the back, and
// the window gets the area in one copy. A raster of new sides makes the two pixmaps again and puts the whole raster,
// because the new pixmaps hold no defined pixels. A border of a new color goes to the window with the whole back
EMBED_INLINE void system_append(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    const Raster *const raster = args->raster;
    // a window that closed has no pixmaps
    if (system->closed || (raster->pixels == EMBED_NULL) || (raster->width == 0u) || (raster->height == 0u))
    {
        return;
    }
    unsigned int from = args->from;
    unsigned int rows = args->rows;
    unsigned int left = args->left;
    unsigned int columns = args->columns;
    const int sized = (raster->width != system->frame_width) || (raster->height != system->frame_height);
    if (sized)
    {
        EMBED_CALL(system_frame_sized, SystemX11Ctx, .system = system, .width = raster->width,
                   .height = raster->height);
        from = 0u;
        rows = raster->height;
        left = 0u;
        columns = 0u;
    }
    if ((left >= raster->width) || (from >= raster->height))
    {
        return;
    }
    const unsigned int room = raster->width - left;
    const unsigned int across = ((columns != 0u) && (columns < room)) ? columns : room;
    const unsigned int down = (rows < (raster->height - from)) ? rows : (raster->height - from);
    // the rows and the columns are inside the raster, whose sides are far inside what an INT16 represents
    const X11ImageCfg image = {.drawable = system->frame,
                               .gc = system->gc,
                               .depth = system->depth,
                               .pixels = raster->pixels,
                               .row_pixels = raster->width,
                               .left = left,
                               .top = from,
                               .width = across,
                               .height = down,
                               .x = (int)left,
                               .y = (int)from};
    (void)x11_put_image(system->display, &image);
    if (system->depth == 32u)
    {
        // The raster's alpha is the view's own, and a frame on the window is opaque. The server ORs 0xff into the
        // alpha of the area
        const X11Rectangle area = {(int)left, (int)from, across, down};
        x11_poly_fill_rectangle(system->display, system->frame, system->opaque_gc, &area, 1u);
    }
    if (EMBED_CALL(system_border_moved, SystemX11Ctx, .system_read = system))
    {
        EMBED_CALL(system_back_made, SystemX11Ctx, .system = system);
        EMBED_CALL(system_back_shown, SystemX11Ctx, .system = system);
        return;
    }
    EMBED_CALL(system_area_copy, SystemX11Ctx, .system_read = system, .src = system->frame, .dst = system->back,
               .from = from, .rows = down, .left = left, .columns = across);
    EMBED_CALL(system_hands_blend, SystemX11Ctx, .system_read = system, .from = from, .rows = down, .left = left,
               .columns = across);
    const Color border_before = system->border_drawn;
    EMBED_CALL(system_border_draw, SystemX11Ctx, .system = system);
    EMBED_CALL(system_corners_cleared, SystemX11Ctx, .system = system);
    if (sized || (border_before != system->border_drawn))
    {
        EMBED_CALL(system_back_shown, SystemX11Ctx, .system = system);
        return;
    }
    EMBED_CALL(system_area_copy, SystemX11Ctx, .system_read = system, .src = system->back, .dst = system->window,
               .from = from, .rows = down, .left = left, .columns = across);
    (void)x11_wire_flush(system->display);
}

// The border drawn on the back again in the color for the window's focus, and the back shown where the color changed
EMBED_INLINE void system_border_shown(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    const Color border_before = system->border_drawn;
    const int moved = EMBED_CALL(system_border_moved, SystemX11Ctx, .system_read = system);
    if (moved)
    {
        EMBED_CALL(system_back_made, SystemX11Ctx, .system = system);
    }
    else
    {
        EMBED_CALL(system_border_draw, SystemX11Ctx, .system = system);
    }
    if (moved || (border_before != system->border_drawn))
    {
        EMBED_CALL(system_back_shown, SystemX11Ctx, .system = system);
    }
}

// The window's outline set again, and its edges drawn again on the back where `state` is 1. A maximized or a decorated
// window has no border and no round corners. Thus a change of either state copies the whole frame over the back. The
// copy takes the border and the cleared corners off, and they go on again where the window has them
EMBED_INLINE void system_edges_set(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    EMBED_CALL(system_outline_set, SystemX11Ctx, .system = system);
    if ((args->state != 0u) && (system->frame_width != 0u))
    {
        EMBED_CALL(system_back_made, SystemX11Ctx, .system = system);
        EMBED_CALL(system_back_shown, SystemX11Ctx, .system = system);
        return;
    }
    EMBED_CALL(system_border_shown, SystemX11Ctx, .system = system);
    (void)x11_wire_flush(system->display);
}

// the window's state of maximized read again from the window manager, and its edges set to it
EMBED_INLINE void system_edge_read(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    const int maximized = EMBED_CALL(system_maximized_read, SystemX11Ctx, .system_read = system);
    const int changed = maximized != system->maximized;
    system->maximized = maximized;
    EMBED_CALL(system_edges_set, SystemX11Ctx, .system = system, .state = changed ? 1u : 0u);
}

// The Motif hints of the window written for `decorated`: the decorations word asks for all of them, or for none. The
// window manager reads the property again as it changes
EMBED_INLINE void system_hints_written(const SystemX11Ctx *args)
{
    X11Wire *const display = args->system->display;
    const X11Id motif_hints = x11_intern_atom(display, "_MOTIF_WM_HINTS", 0);
    const embed_u32 hints[5] = {MOTIF_HINTS_DECORATIONS, 0u, args->system->decorated ? MOTIF_DECOR_ALL : 0u, 0u, 0u};
    x11_change_property(display, args->system->window, motif_hints, motif_hints, 32u, hints, 5u);
}

// the call asks the window manager to move or resize the window from the pointer at x, y of the root. `direction` is
// a border as the specification numbers the borders, or the move
EMBED_INLINE void system_moveresize(const SystemX11Ctx *args)
{
    // Explicit casts write each signed word as the CARD32 of its two's complement, as Xlib writes a long of format 32
    const embed_u32 data[5] = {(embed_u32)args->root_x, (embed_u32)args->root_y, (embed_u32)args->direction,
                               SYSTEM_BUTTON_1, 1u};
    x11_ungrab_pointer(args->system->display);
    x11_client_message(args->system->display, x11_wire_screen(args->system->display)->root,
                       X11_SUBSTRUCTURE_REDIRECT_MASK | X11_SUBSTRUCTURE_NOTIFY_MASK, args->system->window,
                       args->system->moveresize, data);
    (void)x11_wire_flush(args->system->display);
}

// the modifier keys down in an event's state, as system.h names them
EMBED_INLINE unsigned int system_mods(const SystemX11Ctx *args)
{
    return ((args->state & X11_SHIFT_MASK) ? MOD_SHIFT : 0u) | ((args->state & X11_CONTROL_MASK) ? MOD_CONTROL : 0u) |
           ((args->state & X11_MOD1_MASK) ? MOD_ALT : 0u);
}

// The name of the keysym `key` as the editor of the page names a key, put on `line`. The answer is 1, or 0 for a key
// that has no name
EMBED_INLINE int system_key_named(const SystemX11Ctx *args)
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

// The key of `event` pressed, `repeat` as given, or let go, given to the window by its bare name. The name comes from
// the keysym of the key with no modifier down. Thus a press and its release have one name. A modifier key goes as
// `Shift`, `Control` or `Alt`. A key that has no name goes nowhere
EMBED_INLINE void system_key_moved(const SystemX11Ctx *args)
{
    char text[32];
    embed_u32 key = X11_NO_SYMBOL;
    (void)x11_key_lookup(args->system->display, args->event->detail, 0u, &key, text, EMBED_SIZEOF(text) - 1u);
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
        has_name = EMBED_CALL(system_key_named, SystemX11Ctx, .key = key, .line = &named);
    }
    if (!has_name || (mmgr_line_finish(&named) == 0ULL))
    {
        return;
    }
    const unsigned int mods = EMBED_CALL(system_mods, SystemX11Ctx, .state = args->event->state);
    // Explicit cast reads the flag of the repeat, 0 or 1, as the count of the input
    const Input *const input = (args->event->code == X11_KEY_PRESS)
                                   ? KEY_PRESSED_INPUT(own, mods, (unsigned int)args->repeat)
                                   : KEY_RELEASED_INPUT(own, mods);
    EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context, .input = input);
}

// A key press given to the window, first by its bare name. A key that has a name in the editor of the page then goes
// as that key, after the modifier keys down. A typed character goes as text where the key maps to one and the control
// key is not down
EMBED_INLINE void system_key_press(const SystemX11Ctx *args)
{
    EMBED_CALL(system_key_moved, SystemX11Ctx, .system = args->system, .event = args->event, .repeat = args->repeat);
    char text[32];
    embed_u32 key = X11_NO_SYMBOL;
    const unsigned int wrote = x11_key_lookup(args->system->display, args->event->detail, args->event->state, &key,
                                              text, EMBED_SIZEOF(text) - 1u);
    const unsigned int mods = EMBED_CALL(system_mods, SystemX11Ctx, .state = args->event->state);
    // the key that is down still, or that came up at the time that it comes down again, comes again as the reader holds
    // it
    const int repeated =
        (args->event->detail == args->system->key_held) ||
        ((args->event->detail == args->system->key_released) && (args->event->time == args->system->key_released_time));
    args->system->key_held = args->event->detail;
    // a shift key down with no modifier down starts a tap, and every other key ends one
    const int shift = (key == SYSTEM_XK_SHIFT_L) || (key == SYSTEM_XK_SHIFT_R);
    args->system->shift_alone = shift && (repeated ? args->system->shift_alone : (mods == 0u));
    char own[32];
    VerbaLinea named = {own, EMBED_SIZEOF(own), 0ULL};
    const int has_name = EMBED_CALL(system_key_named, SystemX11Ctx, .key = key, .line = &named);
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

// A key up given to the window. It keeps the key and its time, and a key down at that time reads as the server's
// repeat of the key. A shift key up that ends a tap goes to the window as the key `Shift`, as Shift Shift names two
// taps
EMBED_INLINE void system_key_release(const SystemX11Ctx *args)
{
    char text[8];
    embed_u32 key = X11_NO_SYMBOL;
    (void)x11_key_lookup(args->system->display, args->event->detail, args->event->state, &key, text,
                         EMBED_SIZEOF(text) - 1u);
    const int tapped = args->system->shift_alone && ((key == SYSTEM_XK_SHIFT_L) || (key == SYSTEM_XK_SHIFT_R));
    args->system->shift_alone = 0;
    args->system->key_held = 0u;
    args->system->key_released = args->event->detail;
    args->system->key_released_time = args->event->time;
    if (tapped)
    {
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = KEY_INPUT("Shift"));
    }
}

// the move or resize direction a hit is for, or -1 for none
EMBED_INLINE int system_direction(const SystemX11Ctx *args)
{
    static const int s_directions[13] = {-1, MOVERESIZE_MOVE, 7, 3, 1, 5, 0, 2, 6, 4, -1, -1, -1};
    return (args->hit < 13u) ? s_directions[args->hit] : -1;
}

int x11_system_motion_reduce(const X11System *system)
{
    if (system->settings_owner == X11_NONE)
    {
        return 0;
    }
    // the read fails alone where the window of the settings went, and the connection goes on
    X11Property property = {.out = s_settings, .capacity = EMBED_SIZEOF(s_settings)};
    const int requested =
        x11_get_property(system->display, system->settings_owner, system->settings, X11_NONE, &property);
    int enabled = 1;
    const int read =
        requested && (property.format == 8u) && (property.after == 0ULL) &&
        EMBED_CALL(xsettings.animations, XsettingsCfg, .data = s_settings, .size = property.bytes, .enabled = &enabled);
    return read && !enabled;
}

int x11_system_scheme_light(const X11System *system)
{
    if (system->settings_owner == X11_NONE)
    {
        return 0;
    }
    // A desktop that names its theme gives a light scheme where the name does not hold "dark". A desktop that names
    // none gives no light scheme
    X11Property property = {.out = s_settings, .capacity = EMBED_SIZEOF(s_settings)};
    const int requested =
        x11_get_property(system->display, system->settings_owner, system->settings, X11_NONE, &property);
    int dark = 1;
    const int read =
        requested && (property.format == 8u) && (property.after == 0ULL) &&
        EMBED_CALL(xsettings.theme_dark, XsettingsCfg, .data = s_settings, .size = property.bytes, .enabled = &dark);
    return read && !dark;
}

// the window that holds the settings of the desktop, found, and its changes watched, where the desktop runs one
EMBED_INLINE void system_settings_watch(const SystemX11Ctx *args)
{
    char name[32];
    VerbaLinea named = {name, EMBED_SIZEOF(name), 0ULL};
    mmgr_line_put(&named, "_XSETTINGS_S");
    mmgr_line_decimal(&named, x11_wire_screen(args->system->display)->number, 1u);
    (void)mmgr_line_finish(&named);
    args->system->settings = x11_intern_atom(args->system->display, "_XSETTINGS_SETTINGS", 0);
    args->system->settings_owner =
        x11_get_selection_owner(args->system->display, x11_intern_atom(args->system->display, name, 0));
    if (args->system->settings_owner != X11_NONE)
    {
        const X11Attributes watched = {.value_mask = X11_CW_EVENT_MASK,
                                       .event_mask = X11_PROPERTY_CHANGE_MASK | X11_STRUCTURE_NOTIFY_MASK};
        x11_change_attributes(args->system->display, args->system->settings_owner, &watched);
    }
}

// where the top left of the client is on the root, asked of the server. It is one request, made when the server maps
// or moves the window
EMBED_INLINE void system_root_read(const SystemX11Ctx *args)
{
    (void)x11_translate(args->system->display, args->system->window, x11_wire_screen(args->system->display)->root, 0, 0,
                        &args->system->root_x, &args->system->root_y);
}

// One raw motion of the mouse, read from the X input extension while the window reads raw input and has the focus.
// The call gives its motion on as a relative input in the counts of the mouse. The first two axes of the event are
// the motion across and down, each where the mask of the event sets its bit. A part of a count stays for the next one
EMBED_INLINE void system_raw_read(const SystemX11Ctx *args)
{
    if (!args->system->raw || (args->event->extension != args->system->input_opcode) ||
        (args->event->evtype != X11_XI_RAW_MOTION) || !args->system->focused)
    {
        return;
    }
    int moved[2] = {0, 0};
    for (unsigned int at = 0u; at < 2u; at += 1u)
    {
        embed_i64 value = 0;
        moved[at] =
            x11_xi_raw_axis(args->event, at, 0, &value) ? x11_fp3232_whole(&args->system->raw_rest[at], value) : 0;
    }
    if ((moved[0] != 0) || (moved[1] != 0))
    {
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = &(Input){.type = INPUT_RELATIVE, .x = moved[0], .y = moved[1]});
    }
}

// the place of the surface of the pointer of the window on the root, into the drag
static void system_drag_pointer_read(void);
// the surface of the pointer of the window put where the drag has the pointer
static void system_drag_pointer_put(void);

// The motion of the mouse asked of XWayland for the drag. A server that makes no device of that name knows the place of
// the pointer itself. The drag then reads the place from the events of the window
EMBED_INLINE void system_drag_mouse(const SystemX11Ctx *args)
{
    X11Wire *const display = args->system->display;
    const X11Id root = x11_wire_screen(display)->root;
    unsigned int event_base = 0u;
    unsigned int error_base = 0u;
    unsigned int major = 0u;
    unsigned int minor = 0u;
    if (!x11_query_extension(display, "XInputExtension", &s_drag.input_opcode, &event_base, &error_base) ||
        !x11_xi_query_version(display, s_drag.input_opcode, SYSTEM_XI_MAJOR, SYSTEM_XI_MINOR, &major, &minor))
    {
        return;
    }
    const unsigned int mouse = x11_xi_device(display, s_drag.input_opcode, "xwayland-relative-pointer");
    if ((mouse == 0u) || !x11_get_geometry(display, root, &s_drag.sides[0], &s_drag.sides[1]))
    {
        return;
    }
    x11_xi_select_events(display, s_drag.input_opcode, root, mouse, 1u << X11_XI_RAW_MOTION);
    s_drag.mouse = mouse;
    // the window did not move yet, and thus the server knows the place of the pointer
    int x = 0;
    int y = 0;
    if (x11_query_pointer(display, root, &x, &y, &s_drag.sequence))
    {
        s_drag.place[0] = (embed_i64)x * X11_FP3232_ONE;
        s_drag.place[1] = (embed_i64)y * X11_FP3232_ONE;
    }
}

// The drag ended. The motion of the mouse goes to a client that asks for it, over its window or not. Thus the window
// asks for it in a drag alone
static void system_drag_ended(void)
{
    if ((s_drag.system != EMBED_NULL) && (s_drag.mouse != 0u))
    {
        X11Wire *const display = s_drag.system->display;
        x11_xi_select_events(display, s_drag.input_opcode, x11_wire_screen(display)->root, s_drag.mouse, 0u);
        (void)x11_wire_flush(display);
    }
    s_drag.system = EMBED_NULL;
}

// One motion of the mouse of a drag added to the place of the pointer. The desktop keeps the pointer on the root
EMBED_INLINE void system_drag_moved(const SystemX11Ctx *args)
{
    // the two are 16 bits that wrap, and an event of a lower sequence is in the first place already
    const unsigned int after = (args->event->sequence - s_drag.sequence) & 0xffffu;
    if ((args->event->evtype != X11_XI_RAW_MOTION) || (after >= 0x8000u))
    {
        return;
    }
    for (unsigned int at = 0u; at < 2u; at += 1u)
    {
        embed_i64 value = 0;
        (void)x11_xi_raw_axis(args->event, at, 1, &value);
        // the sides of a root are 16 bits. A motion past a side stops there before the sum, and thus the sum fits
        const embed_i64 side = ((embed_i64)s_drag.sides[at] - 1) * X11_FP3232_ONE;
        const embed_i64 place = s_drag.place[at];
        s_drag.place[at] = (value < -place) ? 0 : ((value > (side - place)) ? side : (place + value));
    }
    s_drag.measured = 1;
    s_drag.moved = 1;
}

// The drag begun from the press `event` in `direction`. 1, or 0 where the window manager has to make it, as the frame
// of a decorated window is not the window's own
EMBED_INLINE int system_drag_begun(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    if (system->decorated || (system->maximized && (args->direction != MOVERESIZE_MOVE)))
    {
        return 0;
    }
    // a window's sides are far inside an int
    s_drag = (SystemDrag){.system = system,
                          .direction = args->direction,
                          .from_x = args->event->root_x,
                          .from_y = args->event->root_y,
                          .x = args->event->root_x - args->event->x,
                          .y = args->event->root_y - args->event->y,
                          .width = (int)system->width,
                          .height = (int)system->height};
    system_drag_pointer_read();
    EMBED_CALL(system_drag_mouse, SystemX11Ctx, .system = system);
    return 1;
}

// The window put where the pointer drags it. The place of the pointer is that of `event`, or of the motion of the mouse
// where the drag has it. The place and the sides come from those at the press, and thus
// a move that comes late adds no error. A side stops at the least size of the window, and the side across from it stays
EMBED_INLINE void system_dragged(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    // with the motion of the mouse there is no event
    const int measured = s_drag.measured;
    if (!measured && (args->event == EMBED_NULL))
    {
        return;
    }
    // Explicit cast takes the whole pixel of a place inside the root
    s_drag.across = (measured ? (int)(s_drag.place[0] / X11_FP3232_ONE) : args->event->root_x) - s_drag.from_x;
    s_drag.down = (measured ? (int)(s_drag.place[1] / X11_FP3232_ONE) : args->event->root_y) - s_drag.from_y;
    s_drag.moved = 0;
    const int gone = (s_drag.across > SYSTEM_DRAG_SLACK) || (s_drag.across < -SYSTEM_DRAG_SLACK) ||
                     (s_drag.down > SYSTEM_DRAG_SLACK) || (s_drag.down < -SYSTEM_DRAG_SLACK);
    if (system->maximized)
    {
        // a click on the caption with a small move keeps the window maximized
        if (gone && !s_drag.restored)
        {
            // _NET_WM_STATE's remove is 0, for the two atoms of the maximized state
            const embed_u32 removed[5] = {0u, system->state_maximized_horizontal, system->state_maximized_vertical, 1u,
                                          0u};
            x11_client_message(system->display, x11_wire_screen(system->display)->root,
                               X11_SUBSTRUCTURE_REDIRECT_MASK | X11_SUBSTRUCTURE_NOTIFY_MASK, system->window,
                               system->state, removed);
            s_drag.restored = 1;
        }
    }
    else if (s_drag.direction == MOVERESIZE_MOVE)
    {
        // A window that comes out of its maximized state is narrower. The pointer stays at the same part of the length
        // of the caption, as on Windows. Each move reads the width, as the window manager gives the new one late
        const int held = s_drag.from_x - s_drag.x;
        const int part = (s_drag.restored && (s_drag.width > 0))
                             ? (held - (int)(((long long)held * (long long)system->width) / s_drag.width))
                             : 0;
        system->root_x = s_drag.x + s_drag.across + part;
        system->root_y = s_drag.y + s_drag.down;
        x11_configure_window(system->display, system->window, X11_CONFIG_X | X11_CONFIG_Y, system->root_x,
                             system->root_y, 0u, 0u);
    }
    else
    {
        // the borders go round the window from its top left: 0 to 2 at the top, 3 right, 4 to 6 at the bottom, 7 left
        const int top = s_drag.direction <= 2;
        const int right = (s_drag.direction >= 2) && (s_drag.direction <= 4);
        const int bottom = (s_drag.direction >= 4) && (s_drag.direction <= 6);
        const int left = (s_drag.direction >= 6) || (s_drag.direction == 0);
        const int wide = s_drag.width + (right ? s_drag.across : 0) - (left ? s_drag.across : 0);
        const int high = s_drag.height + (bottom ? s_drag.down : 0) - (top ? s_drag.down : 0);
        const int least_width = (int)system->least_width;
        const int least_height = (int)system->least_height;
        const int width = (wide < least_width) ? least_width : wide;
        const int height = (high < least_height) ? least_height : high;
        x11_configure_window(
            system->display, system->window, X11_CONFIG_X | X11_CONFIG_Y | X11_CONFIG_WIDTH | X11_CONFIG_HEIGHT,
            left ? (s_drag.x + s_drag.width - width) : s_drag.x, top ? (s_drag.y + s_drag.height - height) : s_drag.y,
            (unsigned int)width, (unsigned int)height);
    }
    (void)x11_wire_flush(system->display);
    system_drag_pointer_put();
}

// a press of a button given to the window. The left one moves or resizes the window on its caption and its borders.
// The middle one and the right one go as presses, the right one with a menu, and the wheels go as notches
EMBED_INLINE void system_button_press(const SystemX11Ctx *args)
{
    const X11Event *const event = args->event;
    const unsigned int mods = EMBED_CALL(system_mods, SystemX11Ctx, .state = event->state);
    if (event->detail == SYSTEM_BUTTON_1)
    {
        const int direction =
            EMBED_CALL(system_direction, SystemX11Ctx,
                       .hit = EMBED_CALL(args->system->events->hit, EachInputCfg, .context = args->system->context,
                                         .input = MOVED_INPUT(event->x, event->y)));
        if ((direction >= 0) &&
            EMBED_CALL(system_drag_begun, SystemX11Ctx, .system = args->system, .event = event, .direction = direction))
        {
            // the grab of the server on the press brings each move and the release to the window, inside it or not
            return;
        }
        if (direction >= 0)
        {
            EMBED_CALL(system_moveresize, SystemX11Ctx, .system = args->system, .root_x = event->root_x,
                       .root_y = event->root_y, .direction = direction);
        }
        else
        {
            EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                       .input = DOWN_INPUT(event->x, event->y, mods));
        }
    }
    else if (event->detail == SYSTEM_BUTTON_2)
    {
        EMBED_CALL(
            args->system->events->input, EachInputCfg, .context = args->system->context,
            .input = &(Input){.type = INPUT_DOWN, .x = event->x, .y = event->y, .button = BUTTON_MIDDLE, .mods = mods});
    }
    else if (event->detail == SYSTEM_BUTTON_3)
    {
        // the press of the right button, and a browser on X11 opens a menu when the user presses it
        EMBED_CALL(
            args->system->events->input, EachInputCfg, .context = args->system->context,
            .input = &(Input){.type = INPUT_DOWN, .x = event->x, .y = event->y, .button = BUTTON_RIGHT, .mods = mods});
        EMBED_CALL(
            args->system->events->input, EachInputCfg, .context = args->system->context,
            .input = &(Input){.type = INPUT_MENU, .x = event->x, .y = event->y, .button = BUTTON_RIGHT, .mods = mods});
    }
    else if ((event->detail == SYSTEM_BUTTON_4) || (event->detail == SYSTEM_BUTTON_5))
    {
        // a press of a wheel button is one whole notch, down on button 5
        const int sign = (event->detail == SYSTEM_BUTTON_5) ? 1 : -1;
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = WHEEL_INPUT(event->x, event->y, sign * WHEEL_ROWS, sign * WHEEL_UNITS, 0));
    }
    else if ((event->detail == 6u) || (event->detail == 7u))
    {
        // buttons 6 and 7 are the sideways wheel, one whole notch, to the right on 7
        const int sign = (event->detail == 7u) ? 1 : -1;
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = WHEEL_INPUT(event->x, event->y, 0, 0, sign * WHEEL_UNITS));
    }
}

// one motion of the pointer given to the window. A locked pointer goes back to the window's middle at each move
EMBED_INLINE void system_motion(const SystemX11Ctx *args)
{
    const X11Event *const event = args->event;
    if (s_drag.system == args->system)
    {
        if ((event->state & X11_BUTTON1_MASK) != 0u)
        {
            if (!s_drag.measured)
            {
                EMBED_CALL(system_dragged, SystemX11Ctx, .system = args->system, .event = event);
            }
            return;
        }
        // the button came up and no release came, as another program took the pointer
        system_drag_ended();
    }
    args->system->root_x = event->root_x - event->x;
    args->system->root_y = event->root_y - event->y;
    // The move of a locked pointer is no input: the motion of the mouse comes as raw input alone
    if (args->system->locked)
    {
        // a window's sides are far inside an int
        const int middle_x = (int)(args->system->width / 2u);
        const int middle_y = (int)(args->system->height / 2u);
        if ((event->x != middle_x) || (event->y != middle_y))
        {
            x11_warp_pointer(args->system->display, args->system->window, middle_x, middle_y);
        }
        return;
    }
    EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
               .input = &(Input){.type = INPUT_MOVED,
                                 .x = event->x,
                                 .y = event->y,
                                 .mods = EMBED_CALL(system_mods, SystemX11Ctx, .state = event->state)});
}

// one event of the window `args->system` taken
static void system_window_event(const SystemX11Ctx *args)
{
    const X11Event *const event = args->event;
    switch (event->code)
    {
    case X11_EXPOSE:
        // the back holds the last frame whole, with its border. The raster can hold a frame in part
        if (event->count == 0u)
        {
            EMBED_CALL(system_back_shown, SystemX11Ctx, .system = args->system);
        }
        break;
    case X11_CONFIGURE_NOTIFY:
        EMBED_CALL(system_root_read, SystemX11Ctx, .system = args->system);
        EMBED_CALL(system_sized, SystemX11Ctx, .system = args->system, .width = event->width, .height = event->height);
        break;
    case X11_MAP_NOTIFY:
        EMBED_CALL(system_root_read, SystemX11Ctx, .system = args->system);
        // A window manager sends a ConfigureNotify of the window's sides as it maps it. With no window manager, none
        // comes, and the window reads its sides from the server, once, as it maps
        if (args->system->width == 0u)
        {
            unsigned int width = 0u;
            unsigned int height = 0u;
            if (x11_get_geometry(args->system->display, args->system->window, &width, &height))
            {
                EMBED_CALL(system_sized, SystemX11Ctx, .system = args->system, .width = width, .height = height);
            }
        }
        EMBED_CALL(system_edge_read, SystemX11Ctx, .system = args->system);
        EMBED_CALL(args->system->events->displayed, CallbackCfgEachDisplayedCfg, .context = args->system->context,
                   .displayed = 1);
        break;
    case X11_PROPERTY_NOTIFY:
        // the window manager maximized the window or restored it: its corners and its border follow, as on Windows
        if (event->atom == args->system->state)
        {
            EMBED_CALL(system_edge_read, SystemX11Ctx, .system = args->system);
        }
        break;
    case X11_UNMAP_NOTIFY:
        if (s_drag.system == args->system)
        {
            system_drag_ended();
        }
        EMBED_CALL(args->system->events->displayed, CallbackCfgEachDisplayedCfg, .context = args->system->context,
                   .displayed = 0);
        break;
    case X11_MOTION_NOTIFY:
    // The place of an enter is a move. No motion follows a pointer that comes to rest over the window. The window draws
    // no pointer until it has a place. An enter of every mode gives a true place
    case X11_ENTER_NOTIFY:
        EMBED_CALL(system_motion, SystemX11Ctx, .system = args->system, .event = event);
        break;
    case X11_LEAVE_NOTIFY:
        // A grab's crossing is no leave: the pointer has not gone. In a drag the pointer can go off the window before
        // the window follows it
        if ((event->mode == X11_NOTIFY_NORMAL) && (s_drag.system != args->system))
        {
            EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                       .input = LEFT_INPUT());
        }
        break;
    case X11_KEY_PRESS:
        EMBED_CALL(system_key_press, SystemX11Ctx, .system = args->system, .event = event, .repeat = args->repeat);
        break;
    case X11_KEY_RELEASE:
        EMBED_CALL(system_key_moved, SystemX11Ctx, .system = args->system, .event = event);
        EMBED_CALL(system_key_release, SystemX11Ctx, .system = args->system, .event = event);
        break;
    case X11_FOCUS_OUT:
        args->system->shift_alone = 0;
        args->system->focused = 0;
        // the border takes the color of a window without the focus
        EMBED_CALL(system_border_shown, SystemX11Ctx, .system = args->system);
        (void)x11_wire_flush(args->system->display);
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = &(Input){.type = INPUT_BLUR});
        break;
    case X11_FOCUS_IN:
        args->system->focused = 1;
        EMBED_CALL(system_border_shown, SystemX11Ctx, .system = args->system);
        (void)x11_wire_flush(args->system->display);
        EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                   .input = &(Input){.type = INPUT_FOCUS});
        break;
    case X11_BUTTON_PRESS:
        // a press of a button or a turn of the wheel with the shift key down is no tap of the shift key
        args->system->shift_alone = 0;
        EMBED_CALL(system_button_press, SystemX11Ctx, .system = args->system, .event = event);
        break;
    case X11_BUTTON_RELEASE:
        if ((s_drag.system == args->system) && (event->detail == SYSTEM_BUTTON_1))
        {
            // the last place of the drag, and then the pointer is on the window again
            EMBED_CALL(system_dragged, SystemX11Ctx, .system = args->system, .event = event);
            system_drag_ended();
            EMBED_CALL(system_motion, SystemX11Ctx, .system = args->system, .event = event);
            break;
        }
        // the server's grab on a press brings the release in from outside the window
        if ((event->detail == SYSTEM_BUTTON_1) || (event->detail == SYSTEM_BUTTON_2) ||
            (event->detail == SYSTEM_BUTTON_3))
        {
            const unsigned int other = (event->detail == SYSTEM_BUTTON_3) ? BUTTON_RIGHT : BUTTON_LEFT;
            EMBED_CALL(args->system->events->input, EachInputCfg, .context = args->system->context,
                       .input = &(Input){.type = INPUT_UP,
                                         .x = event->x,
                                         .y = event->y,
                                         .button = (event->detail == SYSTEM_BUTTON_2) ? BUTTON_MIDDLE : other,
                                         .mods = EMBED_CALL(system_mods, SystemX11Ctx, .state = event->state)});
        }
        break;
    case X11_CLIENT_MESSAGE:
        if ((event->atom == args->system->protocols) && (event->data[0] == args->system->delete_window))
        {
            args->system->events->closing(args->system->context);
        }
        break;
    default:
        break;
    }
}

// The open window of `display` whose id is `window`, or EMBED_NULL. The server can still send events of a window that
// closed, and they are for no window
static X11System *system_window_of(const X11Wire *display, X11Id window)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        X11System *const system = &s_systems[at];
        if (system->taken && !system->closed && (system->display == display) && (system->window == window))
        {
            return system;
        }
    }
    return EMBED_NULL;
}

// One event of the display taken. A window and those that it owns share a connection, and the loop of the owner takes
// the events of each
static void system_event(const SystemX11Ctx *args)
{
    const X11Event *const event = args->event;
    // the X input extension's events name no window: they are the mouse's raw motion
    if (event->code == X11_GENERIC_EVENT)
    {
        // the window of the drag can be the one that this window owns, on the same connection
        if ((s_drag.system != EMBED_NULL) && (s_drag.system->display == args->system->display) &&
            (s_drag.mouse != 0u) && (event->extension == s_drag.input_opcode) &&
            (x11_xi_raw_device(event) == s_drag.mouse))
        {
            EMBED_CALL(system_drag_moved, SystemX11Ctx, .event = event);
            return;
        }
        EMBED_CALL(system_raw_read, SystemX11Ctx, .system = args->system, .event = event);
        return;
    }
    if ((args->system->settings_owner != X11_NONE) && (event->window == args->system->settings_owner))
    {
        if (event->code == X11_DESTROY_NOTIFY)
        {
            args->system->settings_owner = X11_NONE;
            args->system->events->motion(args->system->context);
        }
        else if ((event->code == X11_PROPERTY_NOTIFY) && (event->atom == args->system->settings))
        {
            args->system->events->motion(args->system->context);
        }
        return;
    }
    X11System *const system = system_window_of(args->system->display, event->window);
    if (system != EMBED_NULL)
    {
        EMBED_CALL(system_window_event, SystemX11Ctx, .system = system, .event = event, .repeat = args->repeat);
    }
}

// The connection that the questions before the first window share, and the first window takes. An X server with no
// other client resets as its last connection closes, and it drops a client that connects at that moment. Thus the
// connection stays open from the first question on
static X11Wire *s_first_display;

static X11Wire *system_question_open(void)
{
    if (s_first_display == EMBED_NULL)
    {
        s_first_display = x11_wire_open();
    }
    return s_first_display;
}

// the end of a question: a window that is open has a connection of its own, and the shared one closes
static void system_question_close(void)
{
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        if (s_systems[at].taken)
        {
            x11_system_ready_end();
            return;
        }
    }
}

void x11_system_ready_end(void)
{
    if (s_first_display != EMBED_NULL)
    {
        x11_wire_close(s_first_display);
        s_first_display = EMBED_NULL;
    }
}

void x11_system_display_max(const SystemWidthCfg *args)
{
    *args->width = 0u;
    *args->height = 0u;
    X11Wire *const display = system_question_open();
    if (display == EMBED_NULL)
    {
        return;
    }
    *args->width = x11_wire_screen(display)->width;
    *args->height = x11_wire_screen(display)->height;
    system_question_close();
}

// The monitors of the screen into `monitors`, as many as MONITORS, the primary first: their count. RandR's list
// gives them where the server has RandR 1.5. Else the whole screen is a single monitor
static unsigned int system_monitors_read(X11Wire *display, X11Rectangle *monitors)
{
    unsigned int opcode = 0u;
    unsigned int first_event = 0u;
    unsigned int first_error = 0u;
    const X11Screen *const screen = x11_wire_screen(display);
    const unsigned int count = x11_query_extension(display, "RANDR", &opcode, &first_event, &first_error)
                                   ? x11_randr_monitors(display, opcode, screen->root, monitors, MONITORS)
                                   : 0u;
    if (count > 0u)
    {
        return count;
    }
    monitors[0] = (X11Rectangle){0, 0, screen->width, screen->height};
    return 1u;
}

unsigned int x11_system_areas(const SystemAreasCfg *args)
{
    if (args->max == 0u)
    {
        return 0u;
    }
    X11Wire *const display = system_question_open();
    if (display == EMBED_NULL)
    {
        return 0u;
    }
    X11Rectangle monitors[MONITORS];
    const unsigned int listed = system_monitors_read(display, monitors);
    system_question_close();
    const unsigned int count = (listed < args->max) ? listed : args->max;
    for (unsigned int at = 0u; at < count; at += 1u)
    {
        args->areas[at] = (WindowArea){monitors[at].x, monitors[at].y, monitors[at].width, monitors[at].height};
    }
    return count;
}

// The window moved to the monitor after the one that holds its middle, the first after the last. It keeps its offset in
// the monitor and its size, each cut to the next monitor. A maximized window leaves that state for the move, and the
// window manager maximizes it again on the next monitor
static void system_display_next(const SystemX11Ctx *args)
{
    X11System *const system = args->system;
    X11Wire *const display = system->display;
    X11Rectangle monitors[MONITORS];
    const unsigned int count = system_monitors_read(display, monitors);
    unsigned int width = 0u;
    unsigned int height = 0u;
    int x = 0;
    int y = 0;
    if ((count < 2u) || !x11_get_geometry(display, system->window, &width, &height) ||
        !x11_translate(display, system->window, x11_wire_screen(display)->root, 0, 0, &x, &y))
    {
        return;
    }
    // a window's sides are far inside an int
    const int middle_x = x + (int)(width / 2u);
    const int middle_y = y + (int)(height / 2u);
    unsigned int at = 0u;
    while ((at < count) && !((middle_x >= monitors[at].x) && (middle_x < (monitors[at].x + (int)monitors[at].width)) &&
                             (middle_y >= monitors[at].y) && (middle_y < (monitors[at].y + (int)monitors[at].height))))
    {
        at += 1u;
    }
    // a window whose middle is on no monitor goes to the first
    const X11Rectangle from = (at < count) ? monitors[at] : monitors[count - 1u];
    const X11Rectangle to = monitors[(at < count) ? ((at + 1u) % count) : 0u];
    const unsigned int moved_width = (width < to.width) ? width : to.width;
    const unsigned int moved_height = (height < to.height) ? height : to.height;
    int left = to.x + (x - from.x);
    int top = to.y + (y - from.y);
    left = (left < to.x) ? to.x : left;
    top = (top < to.y) ? to.y : top;
    left = ((left + (int)moved_width) > (to.x + (int)to.width)) ? (to.x + (int)(to.width - moved_width)) : left;
    top = ((top + (int)moved_height) > (to.y + (int)to.height)) ? (to.y + (int)(to.height - moved_height)) : top;
    const int maximized = EMBED_CALL(system_maximized_read, SystemX11Ctx, .system_read = system);
    const X11Id root = x11_wire_screen(display)->root;
    // _NET_WM_STATE's remove is 0 and its add is 1, each for the two atoms of the maximized state
    const embed_u32 removed[5] = {0u, system->state_maximized_horizontal, system->state_maximized_vertical, 1u, 0u};
    const embed_u32 added[5] = {1u, system->state_maximized_horizontal, system->state_maximized_vertical, 1u, 0u};
    if (maximized)
    {
        x11_client_message(display, root, X11_SUBSTRUCTURE_REDIRECT_MASK | X11_SUBSTRUCTURE_NOTIFY_MASK, system->window,
                           system->state, removed);
    }
    x11_configure_window(display, system->window, X11_CONFIG_X | X11_CONFIG_Y | X11_CONFIG_WIDTH | X11_CONFIG_HEIGHT,
                         left, top, moved_width, moved_height);
    if (maximized)
    {
        x11_client_message(display, root, X11_SUBSTRUCTURE_REDIRECT_MASK | X11_SUBSTRUCTURE_NOTIFY_MASK, system->window,
                           system->state, added);
    }
}

// The cursor `none` with no pixels, from a clear one-pixel map, as XCreateBitmapFromData and XCreatePixmapCursor make
// it. `window` names the screen of the map
static void system_cursor_clear(X11Wire *display, X11Id window, X11Id none)
{
    const X11Id clear = x11_wire_id(display);
    x11_create_pixmap(display, clear, window, 1u, 1u, 1u);
    const X11Id clear_gc = x11_wire_id(display);
    x11_create_gc(display, clear_gc, clear);
    x11_put_bitmap_cleared(display, clear, clear_gc, 1u, 1u);
    x11_free_gc(display, clear_gc);
    x11_create_cursor(display, none, clear, clear);
    x11_free_pixmap(display, clear);
}

// A window made at `place` on the record's connection, with the record's decorations, and not yet mapped. It has its
// protocols, its least size, its contexts of graphics and its cursor of no pixels. Its depth is 32 where the screen has
// a visual of 32 bits and a compositing manager runs
EMBED_INLINE void system_window_init(const SystemX11Ctx *args)
{
    X11Wire *const display = args->system->display;
    const X11Screen *const screen = x11_wire_screen(display);
    // A compositing manager owns the selection _NET_WM_CM_S of the screen's number (EWMH 8.1, "_NET_WM_CM_Sn Manager
    // Selection"). Without one, the server shows no alpha, and SHAPE's outline rounds the corners
    char name[32];
    VerbaLinea named = {name, EMBED_SIZEOF(name), 0ULL};
    mmgr_line_put(&named, "_NET_WM_CM_S");
    mmgr_line_decimal(&named, screen->number, 1u);
    (void)mmgr_line_finish(&named);
    const int argb = (screen->visual_32 != X11_NONE) &&
                     (x11_get_selection_owner(display, x11_intern_atom(display, name, 0)) != X11_NONE);
    args->system->depth = argb ? 32u : screen->root_depth;
    args->system->colormap = X11_NONE;
    if (argb)
    {
        args->system->colormap = x11_wire_id(display);
        x11_create_colormap(display, args->system->colormap, screen->root, screen->visual_32);
    }
    args->system->window = x11_wire_id(display);
    X11WindowCfg cfg = {.window = args->system->window,
                        .parent = screen->root,
                        .x = args->place->x,
                        .y = args->place->y,
                        .width = args->place->width,
                        .height = args->place->height,
                        .border = 0u,
                        .depth = argb ? 32u : X11_COPY_FROM_PARENT,
                        .window_class = X11_INPUT_OUTPUT,
                        .visual = argb ? screen->visual_32 : X11_COPY_FROM_PARENT};
    // A window of a depth other than its parent's names its own colormap and its border's pixel, or the server
    // refuses it with a BadMatch
    cfg.attributes.value_mask =
        X11_CW_BACK_PIXEL | X11_CW_EVENT_MASK | (argb ? (X11_CW_BORDER_PIXEL | X11_CW_COLORMAP) : 0u);
    cfg.attributes.background_pixel = argb ? 0xff131331u : 0x131331u;
    cfg.attributes.border_pixel = 0u;
    cfg.attributes.colormap = args->system->colormap;
    // the changes of the window's properties come too, for the window manager's state of it: maximized or not
    cfg.attributes.event_mask = X11_EXPOSURE_MASK | X11_STRUCTURE_NOTIFY_MASK | X11_BUTTON_PRESS_MASK |
                                X11_BUTTON_RELEASE_MASK | X11_POINTER_MOTION_MASK | X11_ENTER_WINDOW_MASK |
                                X11_LEAVE_WINDOW_MASK | X11_KEY_PRESS_MASK | X11_KEY_RELEASE_MASK |
                                X11_FOCUS_CHANGE_MASK | X11_PROPERTY_CHANGE_MASK;
    x11_create_window(display, &cfg);
    // SHAPE gives the window its rounded outline. A server with no SHAPE shows the window square, with its border
    unsigned int shape_event = 0u;
    unsigned int shape_error = 0u;
    if (!x11_query_extension(display, "SHAPE", &args->system->shape_opcode, &shape_event, &shape_error))
    {
        args->system->shape_opcode = 0u;
    }
    args->system->gc = x11_wire_id(display);
    x11_create_gc(display, args->system->gc, args->system->window);
    // A copy from a pixmap through a context with graphics exposures sends a NoExposure event. The window copies at
    // each present and reads no such event
    x11_change_gc_graphics_exposures(display, args->system->gc, 0u);
    args->system->frame = x11_wire_id(display);
    args->system->back = x11_wire_id(display);
    // with no compositor the hands of other users blend into the back, in the format of a screen of 24 bits
    args->system->back_picture = X11_NONE;
    unsigned int render_event = 0u;
    unsigned int render_error = 0u;
    if (!argb && (screen->root_depth == 24u) &&
        x11_query_extension(display, "RENDER", &args->system->render_opcode, &render_event, &render_error))
    {
        args->system->formats = x11_render_formats(display, args->system->render_opcode);
        if ((args->system->formats.argb != X11_NONE) && (args->system->formats.rgb != X11_NONE))
        {
            args->system->back_picture = x11_wire_id(display);
        }
    }
    if (argb)
    {
        args->system->opaque_gc = x11_wire_id(display);
        x11_create_gc(display, args->system->opaque_gc, args->system->window);
        x11_change_gc_function(display, args->system->opaque_gc, X11_GX_OR);
        x11_change_gc_foreground(display, args->system->opaque_gc, 0xff000000u);
    }
    // The decorations asked or taken off before the map. A window manager places a window with its frame from the
    // hints that it reads at the map. XWayland under labwc adds a later frame around the window's place, off the top
    EMBED_CALL(system_hints_written, SystemX11Ctx, .system = args->system);
    args->system->protocols = x11_intern_atom(display, "WM_PROTOCOLS", 0);
    args->system->delete_window = x11_intern_atom(display, "WM_DELETE_WINDOW", 0);
    args->system->moveresize = x11_intern_atom(display, "_NET_WM_MOVERESIZE", 0);
    args->system->state = x11_intern_atom(display, "_NET_WM_STATE", 0);
    args->system->state_maximized_horizontal = x11_intern_atom(display, "_NET_WM_STATE_MAXIMIZED_HORZ", 0);
    args->system->state_maximized_vertical = x11_intern_atom(display, "_NET_WM_STATE_MAXIMIZED_VERT", 0);
    // WM_PROTOCOLS of ATOM, as XSetWMProtocols writes it, and WM_NAME of STRING, as XStoreName writes it. XStoreName
    // writes no name of 65535 bytes or more
    x11_change_property(display, args->system->window, args->system->protocols, X11_ATOM_ATOM, 32u,
                        &args->system->delete_window, 1u);
    const embed_word title_length = cellul.len(&(CatenaFinitaCfg){.src = args->title, .cap = 0xffffu});
    if (title_length < 0xffffu)
    {
        x11_change_property(display, args->system->window, X11_ATOM_WM_NAME, X11_ATOM_STRING, 8u, args->title,
                            title_length);
    }
    // WM_CLASS holds the name of the window and then its class, each with its end. Both are the name of the program
    char both[2u * LINUX_PROGRAM_NAME_BYTES];
    const embed_word name_length = linux_program_name(both);
    if (name_length != 0u)
    {
        memor.cpy(&(MemoriaCfg){.dst = &both[name_length + 1u], .src = both, .bytes = name_length + 1u});
        x11_change_property(display, args->system->window, X11_ATOM_WM_CLASS, X11_ATOM_STRING, 8u, both,
                            2u * (name_length + 1u));
    }
    // The hints of the place and the least size, as XSetWMNormalHints writes them. That is the flags, four words of the
    // old place and size, then the least width and height, and the gravity last. A window owned goes no smaller than it
    // opened, as on Windows.
    //
    // A window manager reads the place of the window only where PPosition says that the program chose it. Without that
    // flag, labwc puts each window in the middle. The place is that of the client. Under the gravity that a window has
    // by default, the corner of the frame goes there. StaticGravity keeps the client there, and the frame goes outside
    // it (ICCCM 4.1.2.3)
    const int owned = args->system->owner != EMBED_NULL;
    args->system->least_width = owned ? args->place->width : POSITION_MIN_WIDTH;
    args->system->least_height = owned ? args->place->height : POSITION_MIN_HEIGHT;
    embed_u32 size_hints[SYSTEM_SIZE_HINTS_WORDS];
    memor.set(&(MemoriaCfg){.dst = size_hints, .val = 0, .bytes = EMBED_SIZEOF(size_hints)});
    size_hints[0] = SYSTEM_HINT_POSITION | SYSTEM_HINT_MIN_SIZE | SYSTEM_HINT_GRAVITY;
    size_hints[5] = args->system->least_width;
    size_hints[6] = args->system->least_height;
    size_hints[SYSTEM_SIZE_HINTS_WORDS - 1u] = SYSTEM_GRAVITY_STATIC;
    x11_change_property(display, args->system->window, X11_ATOM_WM_NORMAL_HINTS, X11_ATOM_WM_SIZE_HINTS, 32u,
                        size_hints, SYSTEM_SIZE_HINTS_WORDS);
    // The window shows its own pointer over all of its pixels, and its cursor has no pixels until the first put of that
    // pointer. The window keeps its reference to the cursor after it defines the cursor on it. Thus the call frees the
    // cursor at once
    const X11Id none = x11_wire_id(display);
    system_cursor_clear(display, args->system->window, none);
    const X11Attributes cursor = {.value_mask = X11_CW_CURSOR, .cursor = none};
    x11_change_attributes(display, args->system->window, &cursor);
    x11_free_cursor(display, none);
}

int x11_system_ready(void)
{
    if (system_question_open() == EMBED_NULL)
    {
        return 0;
    }
    system_question_close();
    return 1;
}

X11System *x11_system_open(const SystemPositionTitleCfg *args)
{
    X11System *const system = system_record_take();
    if (system == EMBED_NULL)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
        return EMBED_NULL;
    }
    system->events = args->events;
    system->context = args->context;
    system->display = system_question_open();
    s_first_display = EMBED_NULL;
    if (system->display == EMBED_NULL)
    {
        system->taken = 0;
        mmgr_line_put(args->err_msg, command_line_message("window.no-display"));
        return EMBED_NULL;
    }
    if (kernel_pipe2(system->wake_pipe, KERNEL_O_CLOEXEC) != 0)
    {
        x11_wire_close(system->display);
        system->taken = 0;
        mmgr_line_put(args->err_msg, command_line_message("window.wake-pipe-failed"));
        return EMBED_NULL;
    }
    system->decorated = args->decorated;
    EMBED_CALL(system_window_init, SystemX11Ctx, .system = system, .place = args->place, .title = args->title);
    EMBED_CALL(system_settings_watch, SystemX11Ctx, .system = system);
    x11_map_window(system->display, system->window);
    if (args->place->maximized)
    {
        x11_system_act(system, ACT_MAXIMIZE);
    }
    (void)x11_wire_flush(system->display);
    return system;
}

X11System *x11_system_owner_open(const SystemPositionTitleCfg *args, X11System *owner)
{
    X11System *const system = system_record_take();
    if (system == EMBED_NULL)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
        return EMBED_NULL;
    }
    system->events = args->events;
    system->context = args->context;
    system->display = owner->display;
    system->owner = owner;
    system->decorated = args->decorated;
    EMBED_CALL(system_window_init, SystemX11Ctx, .system = system, .place = args->place, .title = args->title);
    // the window manager saves a transient window in front of the one it is for, from WM_TRANSIENT_FOR of WINDOW as
    // XSetTransientForHint writes it
    x11_change_property(system->display, system->window, X11_ATOM_WM_TRANSIENT_FOR, X11_ATOM_WINDOW, 32u,
                        &owner->window, 1u);
    x11_map_window(system->display, system->window);
    (void)x11_wire_flush(system->display);
    return system;
}

// The events that wait on the display, each given to the window. X11 sends a key that it repeats as a release and a
// press at one time. Thus a release waits for the event after it. Where that event is a press of the same key at the
// same time, the two are one press with its repeat. Else the release goes first, and the event after it.
//
// A release that waits at the end goes last. The wait keeps the fields of the release, and no key event reads its
// record.
//
// A mouse gives moves faster than a window draws, and each move draws a frame. The window thus takes the last one of
// the moves that wait, as Windows gives a program one WM_MOUSEMOVE for them. A move waits for the event after it, and
// a move with the same buttons and keys down takes its place. Any other event goes after the move
static void system_events_taken(const SystemX11Ctx *args)
{
    X11Event held = {0u};
    int holding = 0;
    X11Event moved = {0u};
    int moving = 0;
    while (!args->system->closed && (x11_wire_pending(args->system->display) > 0u))
    {
        X11Event event;
        if (!x11_wire_next(args->system->display, &event))
        {
            break;
        }
        const int repeat = holding && (event.code == X11_KEY_PRESS) && (event.detail == held.detail) &&
                           (event.time == held.time) && (event.window == held.window);
        if (holding && !repeat)
        {
            EMBED_CALL(system_event, SystemX11Ctx, .system = args->system, .event = &held);
        }
        const int motion = event.code == X11_MOTION_NOTIFY;
        if (moving && !(motion && (event.window == moved.window) && (event.state == moved.state)))
        {
            EMBED_CALL(system_event, SystemX11Ctx, .system = args->system, .event = &moved);
        }
        moving = motion;
        holding = (event.code == X11_KEY_RELEASE);
        if (moving)
        {
            moved = event;
        }
        else if (holding)
        {
            held = event;
        }
        else if (!args->system->closed)
        {
            EMBED_CALL(system_event, SystemX11Ctx, .system = args->system, .event = &event, .repeat = repeat);
        }
    }
    if (holding && !args->system->closed)
    {
        EMBED_CALL(system_event, SystemX11Ctx, .system = args->system, .event = &held);
    }
    if (moving && !args->system->closed)
    {
        EMBED_CALL(system_event, SystemX11Ctx, .system = args->system, .event = &moved);
    }
    // the window goes once for all the motions of the mouse that waited
    if ((s_drag.system != EMBED_NULL) && (s_drag.system->display == args->system->display) && s_drag.moved &&
        !s_drag.system->closed)
    {
        EMBED_CALL(system_dragged, SystemX11Ctx, .system = s_drag.system);
    }
}

void x11_system_run(X11System *system)
{
    // the connection to the server, the pipe that wakes the thread, then the descriptors of the pads
    KernelWait waited[2u + LINUX_PADS_WAITS];
    while (!system->closed)
    {
        EMBED_CALL(system_events_taken, SystemX11Ctx, .system = system);
        // A server gone leaves its descriptor readable at its end, and a broken wire reads no further bytes. The wait
        // would then return at once on each pass. The loop ends instead, as the Wayland body's does
        if (system->closed || x11_wire_broken(system->display))
        {
            break;
        }
        waited[0] = (KernelWait){x11_wire_descriptor(system->display), KERNEL_POLLIN, 0};
        waited[1] = (KernelWait){system->wake_pipe[0], KERNEL_POLLIN, 0};
        const unsigned int pads = EMBED_CALL(linux_pads_waits, LinuxPadsCfg, .waits = waited + 2);
        if (kernel_poll(waited, 2u + pads, -1) < 0)
        {
            continue;
        }
        EMBED_CALL(linux_pads_ready, LinuxPadsCfg, .waits_read = waited + 2, .count = pads);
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

void x11_system_pumped(X11System *system)
{
    EMBED_CALL(system_events_taken, SystemX11Ctx, .system = system);
}

void *x11_system_native(const X11System *system)
{
    return (void *)(unsigned long)system->window;
}

// an input of a pad given to the window `context` as its other inputs go
static void system_pad_input(void *context, const Input *input)
{
    const X11System *const system = (const X11System *)context;
    EMBED_CALL(system->events->input, EachInputCfg, .context = system->context, .input = input);
}

int x11_system_pads(X11System *system, const SystemPadsCfg *args)
{
    if (!args->on)
    {
        EMBED_CALL(linux_pads_off, LinuxPadsCfg, .context = system);
        return 0;
    }
    return EMBED_CALL(linux_pads_on, LinuxPadsCfg, .each = system_pad_input, .context = system, .pads = args);
}

// every part of `hand` let go, and the record empty
static void system_hand_release(SystemHand *hand)
{
    if (hand->system != EMBED_NULL)
    {
        X11Wire *const display = hand->system->display;
        x11_render_picture_free(display, hand->system->render_opcode, hand->picture);
        x11_free_gc(display, hand->context);
        x11_free_pixmap(display, hand->pixmap);
    }
    memor.set(&(MemoriaCfg){.dst = hand, .val = 0, .bytes = EMBED_SIZEOF(*hand)});
}

void x11_system_close(X11System *system)
{
    if (system->closed)
    {
        return;
    }
    system->closed = 1;
    EMBED_CALL(linux_pads_off, LinuxPadsCfg, .context = system);
    for (unsigned int at = 0u; at < SYSTEM_POINTERS; at += 1u)
    {
        if (s_hands[at].system == system)
        {
            system_hand_release(&s_hands[at]);
        }
    }
    x11_free_gc(system->display, system->gc);
    if (system->frame_width != 0u)
    {
        if (system->back_picture != X11_NONE)
        {
            x11_render_picture_free(system->display, system->render_opcode, system->back_picture);
        }
        x11_free_pixmap(system->display, system->frame);
        x11_free_pixmap(system->display, system->back);
    }
    x11_destroy_window(system->display, system->window);
    if (system->depth == 32u)
    {
        x11_free_gc(system->display, system->opaque_gc);
        x11_free_colormap(system->display, system->colormap);
    }
    (void)x11_wire_flush(system->display);
    // The connection stays open until the free. An input can close the window, and the program that gave the close goes
    // on with its frame and its calls on the window
}

void x11_system_free(X11System *system)
{
    if (system->owner == EMBED_NULL)
    {
        (void)kernel_close(system->wake_pipe[0]);
        (void)kernel_close(system->wake_pipe[1]);
    }
    if (s_drag.system == system)
    {
        system_drag_ended();
    }
    if (system->owner == EMBED_NULL)
    {
        x11_wire_close(system->display);
    }
    system->display = EMBED_NULL;
    system->taken = 0;
}

void x11_system_present(X11System *system, const SystemRasterCfg *args)
{
    system->border_active = args->border_active;
    system->border_inactive = args->border_inactive;
    EMBED_CALL(system_append, SystemX11Ctx, .system = system, .raster = args->raster, .from = 0,
               .rows = args->raster->height);
}

void x11_system_present_part(X11System *system, const SystemRasterCfg *args)
{
    system->border_active = args->border_active;
    system->border_inactive = args->border_inactive;
    if (!EMBED_CALL(glass_raster_rect.rect_empty, RasterRectCfg, .rect = args->part) && (args->part.y >= 0) &&
        (args->part.y < (int)args->raster->height))
    {
        // The damage puts alone: its rows, and in them its columns. Its rows are inside the raster, and far inside what
        // an unsigned int counts. A damage that starts left of the raster puts its rows whole
        const unsigned int from = (unsigned int)args->part.y;
        const unsigned int rows = ((unsigned int)args->part.height < args->raster->height - from)
                                      ? (unsigned int)args->part.height
                                      : args->raster->height - from;
        const int inside = args->part.x >= 0;
        EMBED_CALL(system_append, SystemX11Ctx, .system = system, .raster = args->raster, .from = from, .rows = rows,
                   .left = inside ? (unsigned int)args->part.x : 0u,
                   .columns = inside ? (unsigned int)args->part.width : 0u);
    }
}

void x11_system_wake(X11System *system)
{
    const char one = 1;
    (void)kernel_write(system->wake_pipe[1], &one, 1u);
}

int x11_system_refresh_wait(void)
{
    // X11 gives no wait for the display's refresh to a window that draws through its own calls
    return 0;
}

// `raster`'s pixels put at `data` as the icon property lays them, the width, the height and then each pixel as a
// word: the words put
EMBED_INLINE unsigned long system_icon_append(const SystemX11Ctx *args)
{
    args->data[0] = args->raster->width;
    args->data[1] = args->raster->height;
    const unsigned long pixels = (unsigned long)args->raster->width * args->raster->height;
    for (unsigned long at = 0UL; at < pixels; at += 1UL)
    {
        args->data[2UL + at] = args->raster->pixels[at];
    }
    return 2UL + pixels;
}

void x11_system_icon(X11System *system, const SystemTitleIconCfg *args)
{
    const unsigned long words = 4UL + ((unsigned long)args->title_icon->width * args->title_icon->height) +
                                ((unsigned long)args->taskbar_icon->width * args->taskbar_icon->height);
    if (words > (EMBED_SIZEOF(s_icon_words) / EMBED_SIZEOF(s_icon_words[0])))
    {
        return;
    }
    const unsigned long put =
        EMBED_CALL(system_icon_append, SystemX11Ctx, .data = s_icon_words, .raster = args->title_icon);
    (void)EMBED_CALL(system_icon_append, SystemX11Ctx, .data = s_icon_words + put, .raster = args->taskbar_icon);
    const X11Id icon = x11_intern_atom(system->display, "_NET_WM_ICON", 0);
    x11_change_property(system->display, system->window, icon, X11_ATOM_CARDINAL, 32u, s_icon_words, words);
    (void)x11_wire_flush(system->display);
}

void x11_system_act(X11System *system, unsigned int act)
{
    X11Wire *const display = system->display;
    const X11Id root = x11_wire_screen(display)->root;
    if (act == ACT_MINIMIZE)
    {
        // WM_CHANGE_STATE of IconicState to the root, as XIconifyWindow sends it
        const embed_u32 iconic[5] = {SYSTEM_ICONIC_STATE, 0u, 0u, 0u, 0u};
        x11_client_message(display, root, X11_SUBSTRUCTURE_REDIRECT_MASK | X11_SUBSTRUCTURE_NOTIFY_MASK, system->window,
                           x11_intern_atom(display, "WM_CHANGE_STATE", 0), iconic);
    }
    else if (act == ACT_MAXIMIZE)
    {
        // the maximized state toggled, the two atoms the window manager reads as both
        const embed_u32 toggled[5] = {2u, system->state_maximized_horizontal, system->state_maximized_vertical, 1u, 0u};
        x11_client_message(display, root, X11_SUBSTRUCTURE_REDIRECT_MASK | X11_SUBSTRUCTURE_NOTIFY_MASK, system->window,
                           system->state, toggled);
    }
    else if ((act == ACT_RAW_ON) || (act == ACT_RAW_OFF))
    {
        // The X input extension's raw motion selected on the root, or the selection taken off. A server with no
        // extension of version 2 leaves the window with no raw input
        const int on = act == ACT_RAW_ON;
        unsigned int event_base = 0u;
        unsigned int error_base = 0u;
        unsigned int major = 0u;
        unsigned int minor = 0u;
        const int ready =
            x11_query_extension(display, "XInputExtension", &system->input_opcode, &event_base, &error_base) &&
            x11_xi_query_version(display, system->input_opcode, SYSTEM_XI_MAJOR, SYSTEM_XI_MINOR, &major, &minor);
        if (ready)
        {
            x11_xi_select_events(display, system->input_opcode, root, X11_XI_ALL_MASTER_DEVICES,
                                 on ? (1u << X11_XI_RAW_MOTION) : 0u);
        }
        system->raw = on && ready;
        system->raw_rest[0] = 0;
        system->raw_rest[1] = 0;
    }
    else if (act == ACT_LOCK_ON)
    {
        // the pointer grabbed to the window and put in its middle; the window's own cursor of no pixels stays on it
        system->locked = x11_grab_pointer(display, system->window, 1,
                                          X11_BUTTON_PRESS_MASK | X11_BUTTON_RELEASE_MASK | X11_POINTER_MOTION_MASK,
                                          system->window) == (int)X11_GRAB_SUCCESS;
        if (system->locked)
        {
            // a window's sides are far inside an int
            x11_warp_pointer(display, system->window, (int)(system->width / 2u), (int)(system->height / 2u));
        }
    }
    else if (act == ACT_LOCK_OFF)
    {
        system->locked = 0;
        x11_ungrab_pointer(display);
    }
    else if (act == ACT_DISPLAY_NEXT)
    {
        EMBED_CALL(system_display_next, SystemX11Ctx, .system = system);
    }
    else if ((act == ACT_DECORATED) || (act == ACT_UNDECORATED))
    {
        const int decorated = act == ACT_DECORATED;
        const int changed = decorated != system->decorated;
        system->decorated = decorated;
        EMBED_CALL(system_hints_written, SystemX11Ctx, .system = system);
        EMBED_CALL(system_edges_set, SystemX11Ctx, .system = system, .state = changed ? 1u : 0u);
    }
    else
    {
        system->events->closing(system->context);
    }
    if (system->display != EMBED_NULL)
    {
        (void)x11_wire_flush(system->display);
    }
}

void x11_system_on_position(const X11System *system, WindowPosition *position)
{
    X11Wire *const display = system->display;
    unsigned int width = 0u;
    unsigned int height = 0u;
    (void)x11_get_geometry(display, system->window, &width, &height);
    int x = 0;
    int y = 0;
    (void)x11_translate(display, system->window, x11_wire_screen(display)->root, 0, 0, &x, &y);
    position->x = x;
    position->y = y;
    position->width = width;
    position->height = height;
    position->maximized = EMBED_CALL(system_maximized_read, SystemX11Ctx, .system_read = system);
}

int x11_system_scale(const X11System *system)
{
    return EMBED_CALL(system_scale_get, SystemX11Ctx, .display = system->display);
}

// The own surface of a pointer on X11: an override-redirect window of 32-bit color with alpha over every window. Its
// input shape is empty, and thus a press goes to the window under it. Its picture is the background of the window,
// a pixmap that the server keeps and repaints the window from. Thus a picture crosses the connection only when it
// changes, and a move is one request. The surfaces share one connection of their own.
//
// The record holds the window, its colormap, the pixmap and its context. Then come the size of the picture and its
// place on the root, and whether it shows or failed to open
typedef struct
{
    X11Id window;
    X11Id colormap;
    X11Id picture;
    X11Id context;
    unsigned int width;
    unsigned int height;
    int x;
    int y;
    int shown;
    int refused;
} SystemPointer;
static SystemPointer s_pointers[SYSTEM_POINTERS];
// the connection of the surfaces, and the opcode of SHAPE on it. Also whether the server refused the connection, the
// extension or a visual of 32 bits
static X11Wire *s_pointer_display;
static unsigned int s_pointer_shape;
static int s_pointer_refused;

// The cursor that shows the pointer of the user, `at` of 0, on the window under it. The server blends a cursor with
// alpha on its own. A window of 32 bits needs a compositor for that, and shows a black block with none. The record
// holds the opcode of RENDER and its format with alpha. It also holds the pixmap, its context, its picture and the two
// cursors, each id kept for the next picture. Last, the window that shows the cursor
typedef struct
{
    int tried;
    unsigned int opcode;
    X11Id format;
    X11Id pixmap;
    X11Id context;
    X11Id picture;
    X11Id cursor;
    X11Id clear;
    int made;
    X11Id window;
} SystemCursor;
static SystemCursor s_cursor;

// the connection of the surfaces, opened at the first call: 1 where it is open
static int system_pointer_connected(void)
{
    static int s_tried;
    if ((s_pointer_display == EMBED_NULL) && !s_tried)
    {
        s_tried = 1;
        s_pointer_display = x11_wire_open();
    }
    return s_pointer_display != EMBED_NULL;
}

// whether the server can show a picture as a cursor. The first call asks the server, and makes the ids and the cursor
// of no pixels
static int system_cursor_ready(void)
{
    SystemCursor *const cursor = &s_cursor;
    if (!cursor->tried && system_pointer_connected())
    {
        X11Wire *const display = s_pointer_display;
        unsigned int event_base = 0u;
        unsigned int error_base = 0u;
        cursor->format = x11_query_extension(display, "RENDER", &cursor->opcode, &event_base, &error_base)
                             ? x11_render_formats(display, cursor->opcode).argb
                             : X11_NONE;
        if (cursor->format != X11_NONE)
        {
            cursor->pixmap = x11_wire_id(display);
            cursor->context = x11_wire_id(display);
            cursor->picture = x11_wire_id(display);
            cursor->cursor = x11_wire_id(display);
            cursor->clear = x11_wire_id(display);
            system_cursor_clear(display, x11_wire_screen(display)->root, cursor->clear);
        }
    }
    cursor->tried = 1;
    return (s_pointer_display != EMBED_NULL) && (cursor->format != X11_NONE);
}

// the cursor `shown` put on `window`
static void system_cursor_on(X11Id window, X11Id shown)
{
    const X11Attributes attributes = {.value_mask = X11_CW_CURSOR, .cursor = shown};
    x11_change_attributes(s_pointer_display, window, &attributes);
}

// the cursor taken off the window that shows it
static void system_cursor_off(void)
{
    if (s_cursor.window != X11_NONE)
    {
        system_cursor_on(s_cursor.window, s_cursor.clear);
        s_cursor.window = X11_NONE;
        (void)x11_wire_flush(s_pointer_display);
    }
}

// The picture of `args` as the cursor of `window`. The server moves a cursor itself, and thus a put of a place alone
// asks nothing of it. The window keeps its reference to the last cursor until the next one is on it
static void system_cursor_put(X11Id window, const SystemPointerCfg *args)
{
    X11Wire *const display = s_pointer_display;
    SystemCursor *const cursor = &s_cursor;
    const int pictured = (args->picture != EMBED_NULL) && (args->width > 0u) && (args->height > 0u) &&
                         (args->width <= POINTER_PIXELS_MAX) && (args->height <= POINTER_PIXELS_MAX);
    if (pictured)
    {
        // a cursor takes the sides of its picture, and thus each picture has a pixmap of its own sides
        x11_create_pixmap(display, cursor->pixmap, x11_wire_screen(display)->root, 32u, args->width, args->height);
        x11_create_gc(display, cursor->context, cursor->pixmap);
        const X11ImageCfg image = {.drawable = cursor->pixmap,
                                   .gc = cursor->context,
                                   .depth = 32u,
                                   .pixels = args->picture,
                                   .row_pixels = args->width,
                                   .left = 0u,
                                   .top = 0u,
                                   .width = args->width,
                                   .height = args->height,
                                   .x = 0,
                                   .y = 0};
        (void)x11_put_image(display, &image);
        x11_render_picture(display, cursor->opcode, cursor->picture, cursor->pixmap, cursor->format);
        if (cursor->made)
        {
            x11_free_cursor(display, cursor->cursor);
        }
        x11_render_cursor(display, cursor->opcode, cursor->cursor, cursor->picture, args->hot_x, args->hot_y);
        x11_render_picture_free(display, cursor->opcode, cursor->picture);
        x11_free_gc(display, cursor->context);
        x11_free_pixmap(display, cursor->pixmap);
        cursor->made = 1;
    }
    if (cursor->made && (pictured || (cursor->window != window)))
    {
        if (cursor->window != window)
        {
            system_cursor_off();
        }
        system_cursor_on(window, cursor->cursor);
        cursor->window = window;
        (void)x11_wire_flush(display);
    }
}

// Every part of the surface `pointer` let go, and the record left empty with its refusal kept
static void system_pointer_release(SystemPointer *pointer)
{
    if (s_pointer_display != EMBED_NULL)
    {
        if (pointer->context != X11_NONE)
        {
            x11_free_gc(s_pointer_display, pointer->context);
        }
        if (pointer->picture != X11_NONE)
        {
            x11_free_pixmap(s_pointer_display, pointer->picture);
        }
        if (pointer->window != X11_NONE)
        {
            x11_destroy_window(s_pointer_display, pointer->window);
        }
        if (pointer->colormap != X11_NONE)
        {
            x11_free_colormap(s_pointer_display, pointer->colormap);
        }
    }
    const int refused = pointer->refused;
    memor.set(&(MemoriaCfg){.dst = pointer, .val = 0, .bytes = EMBED_SIZEOF(*pointer)});
    pointer->refused = refused;
}

// The surface `pointer` opened on the connection of the surfaces. The call first opens the connection where it is not
// open. The surface has its window, with no input shape, its pixmap and the context that writes it. A part that the
// connection cannot make lets every part go, and the call does not open the surface again
static void system_pointer_open(SystemPointer *pointer)
{
    if ((s_pointer_shape == 0u) && !s_pointer_refused)
    {
        unsigned int event_base = 0u;
        unsigned int error_base = 0u;
        s_pointer_refused =
            !system_pointer_connected() ||
            !x11_query_extension(s_pointer_display, "SHAPE", &s_pointer_shape, &event_base, &error_base) ||
            (x11_wire_screen(s_pointer_display)->visual_32 == X11_NONE);
    }
    if (s_pointer_refused)
    {
        pointer->refused = 1;
        return;
    }
    const X11Screen *const screen = x11_wire_screen(s_pointer_display);
    pointer->colormap = x11_wire_id(s_pointer_display);
    pointer->window = x11_wire_id(s_pointer_display);
    pointer->picture = x11_wire_id(s_pointer_display);
    pointer->context = x11_wire_id(s_pointer_display);
    if ((pointer->colormap == X11_NONE) || (pointer->window == X11_NONE) || (pointer->picture == X11_NONE) ||
        (pointer->context == X11_NONE))
    {
        pointer->colormap = X11_NONE;
        pointer->window = X11_NONE;
        pointer->picture = X11_NONE;
        pointer->context = X11_NONE;
        pointer->refused = 1;
        return;
    }
    x11_create_colormap(s_pointer_display, pointer->colormap, screen->root, screen->visual_32);
    X11WindowCfg cfg = {.window = pointer->window,
                        .parent = screen->root,
                        .x = 0,
                        .y = 0,
                        .width = POINTER_PIXELS_MAX,
                        .height = POINTER_PIXELS_MAX,
                        .border = 0u,
                        .depth = 32u,
                        .window_class = X11_INPUT_OUTPUT,
                        .visual = screen->visual_32};
    cfg.attributes.value_mask = X11_CW_BACK_PIXEL | X11_CW_BORDER_PIXEL | X11_CW_OVERRIDE_REDIRECT | X11_CW_COLORMAP;
    cfg.attributes.override_redirect = 1u;
    cfg.attributes.colormap = pointer->colormap;
    x11_create_window(s_pointer_display, &cfg);
    x11_create_pixmap(s_pointer_display, pointer->picture, pointer->window, 32u, POINTER_PIXELS_MAX,
                      POINTER_PIXELS_MAX);
    x11_create_gc(s_pointer_display, pointer->context, pointer->picture);
    // no rectangle of input: every press and move goes through to the window under the surface
    x11_shape_cleared(s_pointer_display, s_pointer_shape, pointer->window, X11_SHAPE_INPUT);
}

static void system_drag_pointer_read(void)
{
    s_drag.pointer_x = s_pointers[0].x;
    s_drag.pointer_y = s_pointers[0].y;
}

static void system_drag_pointer_put(void)
{
    SystemPointer *const pointer = &s_pointers[0];
    if (!pointer->shown)
    {
        return;
    }
    pointer->x = s_drag.pointer_x + s_drag.across;
    pointer->y = s_drag.pointer_y + s_drag.down;
    x11_configure_window(s_pointer_display, pointer->window, X11_CONFIG_X | X11_CONFIG_Y, pointer->x, pointer->y, 0u,
                         0u);
    (void)x11_wire_flush(s_pointer_display);
}

// the area `part` of the window made again from the frame, with the hands and the border, and shown
static void system_part_shown(const X11System *system, const X11Rectangle *part)
{
    const int left = (part->x > 0) ? part->x : 0;
    const int top = (part->y > 0) ? part->y : 0;
    const int part_right = part->x + (int)part->width;
    const int part_bottom = part->y + (int)part->height;
    const int right = (part_right < (int)system->frame_width) ? part_right : (int)system->frame_width;
    const int bottom = (part_bottom < (int)system->frame_height) ? part_bottom : (int)system->frame_height;
    if ((right <= left) || (bottom <= top))
    {
        return;
    }
    const SystemX11Ctx back = {.system_read = system,
                               .src = system->frame,
                               .dst = system->back,
                               .from = (unsigned int)top,
                               .rows = (unsigned int)(bottom - top),
                               .left = (unsigned int)left,
                               .columns = (unsigned int)(right - left)};
    system_area_copy(&back);
    system_hands_blend(&back);
    system_border_put(&back);
    EMBED_CALL(system_area_copy, SystemX11Ctx, .system_read = system, .src = system->back, .dst = system->window,
               .from = back.from, .rows = back.rows, .left = back.left, .columns = back.columns);
}

// The hand of `args` put on the window with no compositor. Its last place goes back to the frame, and the new place
// takes the picture
static void system_hand_put(const X11System *system, const SystemPointerCfg *args)
{
    SystemHand *const hand = &s_hands[args->at];
    X11Wire *const display = system->display;
    if (hand->system != system)
    {
        system_hand_release(hand);
        hand->pixmap = x11_wire_id(display);
        hand->context = x11_wire_id(display);
        hand->picture = x11_wire_id(display);
        if ((hand->pixmap == X11_NONE) || (hand->context == X11_NONE) || (hand->picture == X11_NONE))
        {
            return;
        }
        hand->system = system;
        x11_create_pixmap(display, hand->pixmap, system->window, 32u, POINTER_PIXELS_MAX, POINTER_PIXELS_MAX);
        x11_create_gc(display, hand->context, hand->pixmap);
        x11_render_picture(display, system->render_opcode, hand->picture, hand->pixmap, system->formats.argb);
    }
    const X11Rectangle before = hand->part;
    const int shown_before = hand->shown;
    if ((args->picture != EMBED_NULL) && (args->width > 0u) && (args->height > 0u) &&
        (args->width <= POINTER_PIXELS_MAX) && (args->height <= POINTER_PIXELS_MAX))
    {
        const X11ImageCfg image = {.drawable = hand->pixmap,
                                   .gc = hand->context,
                                   .depth = 32u,
                                   .pixels = args->picture,
                                   .row_pixels = args->width,
                                   .left = 0u,
                                   .top = 0u,
                                   .width = args->width,
                                   .height = args->height,
                                   .x = 0,
                                   .y = 0};
        (void)x11_put_image(display, &image);
        hand->part.width = args->width;
        hand->part.height = args->height;
    }
    hand->part.x = args->x;
    hand->part.y = args->y;
    hand->shown = args->shown && (hand->part.width > 0u);
    if (shown_before)
    {
        system_part_shown(system, &before);
    }
    if (hand->shown)
    {
        system_part_shown(system, &hand->part);
    }
    (void)x11_wire_flush(display);
}

void x11_system_pointer_put(const X11System *system, const SystemPointerCfg *args)
{
    if (args->at >= SYSTEM_POINTERS)
    {
        return;
    }
    if ((args->at > 0u) && (system != EMBED_NULL) && (system->back_picture != X11_NONE))
    {
        if (!system->closed)
        {
            system_hand_put(system, args);
        }
        return;
    }
    // With no compositor, the pointer of the user is the cursor of the window under it. A window with no 32 bits says
    // that no compositor runs. With one, the surface blends, and XWayland shows a new cursor only after a motion. A put
    // with no hot point or with no window keeps the surface, as a pointer driven through the door has no window
    if ((args->at == 0u) && !args->shown)
    {
        system_cursor_off();
    }
    if ((args->at == 0u) && args->shown && (system != EMBED_NULL) && (system->depth != 32u) &&
        ((args->hot_x | args->hot_y) != 0u) && system_cursor_ready())
    {
        system_cursor_put(system->window, args);
        return;
    }
    SystemPointer *const pointer = &s_pointers[args->at];
    if ((pointer->window == X11_NONE) && !pointer->refused)
    {
        system_pointer_open(pointer);
    }
    if (pointer->window == X11_NONE)
    {
        return;
    }
    if (!args->shown)
    {
        if (pointer->shown)
        {
            x11_unmap_window(s_pointer_display, pointer->window);
            (void)x11_wire_flush(s_pointer_display);
            pointer->shown = 0;
        }
        return;
    }
    const int pictured = (args->picture != EMBED_NULL) && (args->width > 0u) && (args->height > 0u) &&
                         (args->width <= POINTER_PIXELS_MAX) && (args->height <= POINTER_PIXELS_MAX);
    // The window keeps the place of its top left on the root, with no request to the server. A frame in a drag puts the
    // pointer again at its place before the drag. The drag has the true place
    const int drags = (args->at == 0u) && (s_drag.system != EMBED_NULL);
    const int x =
        drags ? (s_drag.pointer_x + s_drag.across) : (args->x + ((system != EMBED_NULL) ? system->root_x : 0));
    const int y = drags ? (s_drag.pointer_y + s_drag.down) : (args->y + ((system != EMBED_NULL) ? system->root_y : 0));
    pointer->x = x;
    pointer->y = y;
    if (pictured)
    {
        // the picture's pixels go to the pixmap as the visual's own words of color and alpha
        const X11ImageCfg image = {.drawable = pointer->picture,
                                   .gc = pointer->context,
                                   .depth = 32u,
                                   .pixels = args->picture,
                                   .row_pixels = args->width,
                                   .left = 0u,
                                   .top = 0u,
                                   .width = args->width,
                                   .height = args->height,
                                   .x = 0,
                                   .y = 0};
        (void)x11_put_image(s_pointer_display, &image);
        const X11Attributes background = {.value_mask = X11_CW_BACK_PIXMAP, .background_pixmap = pointer->picture};
        x11_change_attributes(s_pointer_display, pointer->window, &background);
        pointer->width = args->width;
        pointer->height = args->height;
        x11_configure_window(s_pointer_display, pointer->window,
                             X11_CONFIG_X | X11_CONFIG_Y | X11_CONFIG_WIDTH | X11_CONFIG_HEIGHT, x, y, pointer->width,
                             pointer->height);
        // the whole window repainted from its background, as XClearWindow clears it
        x11_clear_area(s_pointer_display, pointer->window, 0, 0, 0u, 0u);
    }
    else
    {
        x11_configure_window(s_pointer_display, pointer->window, X11_CONFIG_X | X11_CONFIG_Y, x, y, 0u, 0u);
    }
    if (!pointer->shown)
    {
        // raised above every window and mapped, as XMapRaised does it
        x11_configure_window(s_pointer_display, pointer->window, X11_CONFIG_STACK_MODE, 0, 0, 0u, 0u);
        x11_map_window(s_pointer_display, pointer->window);
        pointer->shown = 1;
    }
    (void)x11_wire_flush(s_pointer_display);
}

void x11_system_pointer_close(void)
{
    for (unsigned int at = 0u; at < SYSTEM_POINTERS; at += 1u)
    {
        system_pointer_release(&s_pointers[at]);
        system_hand_release(&s_hands[at]);
    }
    if (s_pointer_display != EMBED_NULL)
    {
        // the server frees the cursors with the connection
        x11_wire_close(s_pointer_display);
        s_pointer_display = EMBED_NULL;
        s_cursor.format = X11_NONE;
    }
}

#endif
