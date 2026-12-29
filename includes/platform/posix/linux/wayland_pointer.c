// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_pointer.c: the pointers of the program on Wayland. The pointer of the user goes to the compositor as the
// cursor of wl_pointer, on the window that the mouse is on. Any other pointer is a subsurface of a window, above its
// pixels, with no region of input
#if defined(__linux__)
#include "wayland_window_internal.h"

// The own surface of a pointer on Wayland: a subsurface of the window, above it, with no input, whose buffer holds the
// picture. A subsurface can lie outside its parent's bounds, and the compositor clips it to the outputs. The record
// holds the surface and its subsurface, its viewport, its pool and buffer, and the picture's sides. It holds the window
// it is on too, and whether it shows
typedef struct
{
    WaylandId surface;
    WaylandId subsurface;
    WaylandId viewport;
    WaylandId pool;
    WaylandId buffer;
    unsigned int width;
    unsigned int height;
    int memfd;
    Color *pixels;
    const WaylandSystem *parent;
    int shown;
    int refused;
} WaylandPointer;
static WaylandPointer s_pointers[SYSTEM_POINTERS];

// every part of `pointer` let go on `display`, where it is open, and the record left empty with its refusal kept
static void wayland_pointer_release(WaylandDisplay *display, WaylandPointer *pointer)
{
    if (display != EMBED_NULL)
    {
        WaylandWire *const wire = display->wire;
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
    WaylandDisplay *const display = parent->display;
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
        wayland_pointer_release(display, pointer);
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

// The cursor of wl_pointer that shows the pointer of the user. A subsurface lies at whole units of the compositor.
// Under a scale such as 1.5 it can thus lie a pixel off, and the compositor puts a cursor at the pixel of the mouse.
//
// The record holds the last picture with its sides and its hot point, for a new scale or a new enter. It holds the
// surface with its viewport, and the pool of two buffers that take turns, as the compositor can still read the last
// one. `serial` is the enter that the cursor went to, and `scale` is the scale of its buffer
#define WAYLAND_CURSOR_PAD 8u
#define WAYLAND_CURSOR_SIDE (POINTER_PIXELS_MAX + (2u * WAYLAND_CURSOR_PAD))
#define WAYLAND_CURSOR_BYTES (WAYLAND_CURSOR_SIDE * WAYLAND_CURSOR_SIDE * 4u)
typedef struct
{
    Color picture[POINTER_PIXELS_MAX * POINTER_PIXELS_MAX];
    unsigned int width;
    unsigned int height;
    unsigned int hot_x;
    unsigned int hot_y;
    WaylandId surface;
    WaylandId viewport;
    WaylandId pool;
    WaylandId buffer[2];
    unsigned int turn;
    int memfd;
    Color *pixels;
    unsigned int scale;
    unsigned int hot_units_x;
    unsigned int hot_units_y;
    embed_u32 serial;
    int shown;
    int refused;
} WaylandCursor;
static WaylandCursor s_cursor;

// every part of the cursor let go on `display`, where it is open, with the last picture kept
static void wayland_cursor_release(WaylandDisplay *display)
{
    WaylandCursor *const cursor = &s_cursor;
    if (display != EMBED_NULL)
    {
        WaylandWire *const wire = display->wire;
        wayland_plain(wire, cursor->viewport, WP_VIEWPORT_DESTROY);
        wayland_plain(wire, cursor->surface, WL_SURFACE_DESTROY);
        wayland_plain(wire, cursor->buffer[0], WL_BUFFER_DESTROY);
        wayland_plain(wire, cursor->buffer[1], WL_BUFFER_DESTROY);
        wayland_plain(wire, cursor->pool, WL_SHM_POOL_DESTROY);
        (void)wayland_wire_flush(wire);
    }
    if (cursor->pixels != EMBED_NULL)
    {
        (void)kernel_munmap(cursor->pixels, 2ull * WAYLAND_CURSOR_BYTES);
        (void)kernel_close(cursor->memfd);
    }
    cursor->pixels = EMBED_NULL;
    cursor->surface = 0u;
    cursor->viewport = 0u;
    cursor->pool = 0u;
    cursor->buffer[0] = 0u;
    cursor->buffer[1] = 0u;
    cursor->scale = 0u;
    cursor->shown = 0;
    cursor->refused = 0;
}

// the surface of the cursor and its pool, made at the first call: 1, or 0 where the compositor or the kernel gives none
static int wayland_cursor_open(const WaylandDisplay *display)
{
    WaylandCursor *const cursor = &s_cursor;
    if ((cursor->surface != 0u) || cursor->refused || (display->viewporter == 0u))
    {
        return cursor->surface != 0u;
    }
    const int memfd = kernel_memfd_create("orior-cursor", KERNEL_MFD_CLOEXEC);
    void *mapped = KERNEL_MAP_FAILED;
    if ((memfd >= 0) && (kernel_ftruncate(memfd, (kernel_offset)(2ull * WAYLAND_CURSOR_BYTES)) == 0))
    {
        mapped = kernel_mmap(EMBED_NULL, 2ull * WAYLAND_CURSOR_BYTES, KERNEL_PROT_READ | KERNEL_PROT_WRITE,
                             KERNEL_MAP_SHARED, memfd, 0);
    }
    if (mapped == KERNEL_MAP_FAILED)
    {
        if (memfd >= 0)
        {
            (void)kernel_close(memfd);
        }
        cursor->refused = 1;
        return 0;
    }
    WaylandWire *const wire = display->wire;
    cursor->memfd = memfd;
    cursor->pixels = (Color *)mapped;
    cursor->pool = wayland_made(wire, display->shm, WL_SHM_CREATE_POOL);
    wayland_put_fd(wire, memfd);
    // two buffers of a cursor are far below 2^31 bytes
    wayland_put_i32(wire, (embed_i32)(2u * WAYLAND_CURSOR_BYTES));
    wayland_request_end(wire);
    (void)wayland_wire_flush(wire);
    cursor->surface = wayland_made(wire, display->compositor, WL_COMPOSITOR_CREATE_SURFACE);
    wayland_request_end(wire);
    cursor->viewport = wayland_made(wire, display->viewporter, WP_VIEWPORTER_GET_VIEWPORT);
    wayland_put_u32(wire, cursor->surface);
    wayland_request_end(wire);
    return 1;
}

// The pixels that make whole units of the compositor at `scale`: 3 at 1.5, which are 2 units. It is 1 where that count
// is past the pad, as at 1.01, and the compositor then scales the picture by a part of a pixel
static unsigned int wayland_cursor_step(unsigned int scale)
{
    unsigned int step = 1u;
    while ((step <= WAYLAND_CURSOR_PAD) && (((step * WAYLAND_SCALE_UNIT) % scale) != 0u))
    {
        step += 1u;
    }
    return (step <= WAYLAND_CURSOR_PAD) ? step : 1u;
}

// The last picture written to the surface of the cursor at `scale`. A clear pad puts the hot point and the sides on
// whole units. One pixel of the picture is then one pixel of the output
static void wayland_cursor_drawn(WaylandWire *wire, unsigned int scale)
{
    WaylandCursor *const cursor = &s_cursor;
    const unsigned int step = wayland_cursor_step(scale);
    const unsigned int left = (step - (cursor->hot_x % step)) % step;
    const unsigned int top = (step - (cursor->hot_y % step)) % step;
    const unsigned int width = (((left + cursor->width) + step - 1u) / step) * step;
    const unsigned int height = (((top + cursor->height) + step - 1u) / step) * step;
    cursor->turn ^= 1u;
    Color *const pixels = cursor->pixels + ((embed_word)cursor->turn * WAYLAND_CURSOR_SIDE * WAYLAND_CURSOR_SIDE);
    for (unsigned int row = 0u; row < height; row += 1u)
    {
        for (unsigned int column = 0u; column < width; column += 1u)
        {
            const int inside =
                (row >= top) && (row < (top + cursor->height)) && (column >= left) && (column < (left + cursor->width));
            pixels[((embed_word)row * width) + column] =
                inside ? cursor->picture[((embed_word)(row - top) * cursor->width) + (column - left)] : 0u;
        }
    }
    wayland_plain(wire, cursor->buffer[cursor->turn], WL_BUFFER_DESTROY);
    cursor->buffer[cursor->turn] = wayland_made(wire, cursor->pool, WL_SHM_POOL_CREATE_BUFFER);
    // the place of a buffer and its sides are far below 2^31
    wayland_put_i32(wire, (embed_i32)(cursor->turn * WAYLAND_CURSOR_BYTES));
    wayland_put_i32(wire, (embed_i32)width);
    wayland_put_i32(wire, (embed_i32)height);
    wayland_put_i32(wire, (embed_i32)(width * 4u));
    wayland_put_u32(wire, WL_SHM_FORMAT_ARGB8888);
    wayland_request_end(wire);
    if (wayland_request(wire, cursor->viewport, WP_VIEWPORT_SET_DESTINATION))
    {
        const unsigned int across = ((width * WAYLAND_SCALE_UNIT) + (scale / 2u)) / scale;
        const unsigned int down = ((height * WAYLAND_SCALE_UNIT) + (scale / 2u)) / scale;
        wayland_put_i32(wire, (embed_i32)((across > 0u) ? across : 1u));
        wayland_put_i32(wire, (embed_i32)((down > 0u) ? down : 1u));
        wayland_request_end(wire);
    }
    if (wayland_request(wire, cursor->surface, WL_SURFACE_ATTACH))
    {
        wayland_put_u32(wire, cursor->buffer[cursor->turn]);
        wayland_put_i32(wire, 0);
        wayland_put_i32(wire, 0);
        wayland_request_end(wire);
    }
    if (wayland_request(wire, cursor->surface, WL_SURFACE_DAMAGE_BUFFER))
    {
        wayland_put_i32(wire, 0);
        wayland_put_i32(wire, 0);
        wayland_put_i32(wire, (embed_i32)width);
        wayland_put_i32(wire, (embed_i32)height);
        wayland_request_end(wire);
    }
    cursor->hot_units_x = (((left + cursor->hot_x) * WAYLAND_SCALE_UNIT) + (scale / 2u)) / scale;
    cursor->hot_units_y = (((top + cursor->hot_y) * WAYLAND_SCALE_UNIT) + (scale / 2u)) / scale;
    cursor->scale = scale;
}

// the surface `shown` as the cursor of the last enter, or no cursor for 0
static void wayland_cursor_set(const WaylandDisplay *display, WaylandId shown)
{
    WaylandWire *const wire = display->wire;
    if (wayland_request(wire, display->pointer, WL_POINTER_SET_CURSOR))
    {
        wayland_put_u32(wire, display->enter_serial);
        wayland_put_u32(wire, shown);
        // a hot point is a few dozen units
        wayland_put_i32(wire, (shown != 0u) ? (embed_i32)s_cursor.hot_units_x : 0);
        wayland_put_i32(wire, (shown != 0u) ? (embed_i32)s_cursor.hot_units_y : 0);
        wayland_request_end(wire);
    }
}

// The pointer of the user put as the cursor. 1 where the cursor shows it, and 0 where a subsurface has to. The mouse
// must be on `parent`, as a compositor takes a cursor only from the window that it is on. A move alone asks for
// nothing, as the compositor moves its cursor itself
static int wayland_cursor_put(const WaylandDisplay *display, const WaylandSystem *parent, const SystemPointerCfg *args)
{
    WaylandCursor *const cursor = &s_cursor;
    WaylandWire *const wire = display->wire;
    const int pictured = (args->picture != EMBED_NULL) && (args->width > 0u) && (args->height > 0u) &&
                         (args->width <= POINTER_PIXELS_MAX) && (args->height <= POINTER_PIXELS_MAX);
    if (pictured)
    {
        const embed_word count = (embed_word)args->width * args->height;
        for (embed_word at = 0u; at < count; at += 1u)
        {
            cursor->picture[at] = args->picture[at];
        }
        cursor->width = args->width;
        cursor->height = args->height;
        cursor->hot_x = args->hot_x;
        cursor->hot_y = args->hot_y;
    }
    const int on = args->shown && ((args->hot_x | args->hot_y) != 0u) && (cursor->width > 0u) &&
                   (display->pointer != 0u) && (display->pointer_focus == parent) && wayland_cursor_open(display);
    if (!on)
    {
        if (cursor->shown && (cursor->serial == display->enter_serial) && (display->pointer_focus != EMBED_NULL))
        {
            wayland_cursor_set(display, 0u);
            (void)wayland_wire_flush(wire);
        }
        cursor->shown = 0;
        return 0;
    }
    const int drawn = pictured || (cursor->scale != parent->scale);
    if (drawn)
    {
        wayland_cursor_drawn(wire, parent->scale);
    }
    if (drawn || !cursor->shown || (cursor->serial != display->enter_serial))
    {
        // the cursor goes before the commit, and the surface then has its role when its picture comes
        wayland_cursor_set(display, cursor->surface);
        wayland_plain(wire, cursor->surface, WL_SURFACE_COMMIT);
        (void)wayland_wire_flush(wire);
        cursor->serial = display->enter_serial;
        cursor->shown = 1;
    }
    return 1;
}

// `pointer` taken off the screen, where it shows
static void wayland_pointer_hidden(WaylandWire *wire, WaylandPointer *pointer)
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
}

void wayland_system_pointer_put(const WaylandSystem *system, const SystemPointerCfg *args)
{
    WaylandDisplay *const display = wayland_display_current();
    if ((args->at >= SYSTEM_POINTERS) || (display == EMBED_NULL))
    {
        return;
    }
    // a pointer of no window goes on the first window, as Wayland gives no place on the outputs
    const WaylandSystem *const parent = (system != EMBED_NULL) ? system : wayland_window_first();
    if (parent == EMBED_NULL)
    {
        return;
    }
    WaylandPointer *const pointer = &s_pointers[args->at];
    SystemPointerCfg put = *args;
    if (args->at == 0u)
    {
        if (wayland_cursor_put(display, parent, args))
        {
            wayland_pointer_hidden(display->wire, pointer);
            return;
        }
        // the view sends a picture once, and the subsurface can need the one that the cursor has
        if (args->shown && !pointer->shown && (s_cursor.width > 0u))
        {
            put.picture = s_cursor.picture;
            put.width = s_cursor.width;
            put.height = s_cursor.height;
        }
        args = &put;
    }
    if ((pointer->surface != 0u) && (pointer->parent != parent))
    {
        wayland_pointer_release(display, pointer);
    }
    if ((pointer->surface == 0u) && !pointer->refused)
    {
        wayland_pointer_open(pointer, parent);
    }
    if (pointer->surface == 0u)
    {
        return;
    }
    WaylandWire *const wire = display->wire;
    if (!args->shown)
    {
        wayland_pointer_hidden(wire, pointer);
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
        pointer->width = args->width;
        pointer->height = args->height;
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
    }
    // The hide takes the buffer off the surface, and a show with no new picture puts the last one back. The view sends
    // a picture once, and the pool keeps its pixels
    if ((pictured || !pointer->shown) && (pointer->buffer != 0u))
    {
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
            // the picture's sides are at most POINTER_PIXELS_MAX
            wayland_put_i32(wire, (embed_i32)pointer->width);
            wayland_put_i32(wire, (embed_i32)pointer->height);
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
        wayland_pointer_release(wayland_display_current(), &s_pointers[at]);
    }
    wayland_cursor_release(wayland_display_current());
}

#endif
