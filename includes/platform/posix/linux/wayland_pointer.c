// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_pointer.c: the pointers' own surfaces on Wayland. The window hides the compositor's cursor and draws its
// own pointer above its pixels, each a subsurface of a window with no region of input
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
}

#endif
