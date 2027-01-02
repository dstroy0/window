// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_present.c: the window's pixels on Wayland. A window's pool of wl_shm holds its frame and three buffers. A
// present puts the raster into the frame and commits a free buffer, with the corners and the border drawn on it.
// The file also takes the outputs' sizes in units and the window's scale, which set the frame's pixels
#if defined(__linux__)
#include "wayland_window_internal.h"

// One output's place and size in the compositor's units, and its scale in 120ths. They are xdg-output's where it
// came, else the mode over the integer scale of wl_output. 1, or 0 for an output with no mode yet
int wayland_output_units(const WaylandOutput *output, WindowArea *area, unsigned int *scale)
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

void wayland_extent_read(const WaylandDisplay *display, WaylandExtent *extent)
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
        // rounded up, as wayland_system_display_max rounds the most pixels of a raster
        const unsigned int pixel_width = ((area.width * scale) + WAYLAND_SCALE_UNIT - 1u) / WAYLAND_SCALE_UNIT;
        const unsigned int pixel_height = ((area.height * scale) + WAYLAND_SCALE_UNIT - 1u) / WAYLAND_SCALE_UNIT;
        extent->pixel_width = (pixel_width > extent->pixel_width) ? pixel_width : extent->pixel_width;
        extent->pixel_height = (pixel_height > extent->pixel_height) ? pixel_height : extent->pixel_height;
    }
}

// ---- the pool and the buffers ----

// the buffers and the pool let go, with the memfd and its mapping
void wayland_pool_release(WaylandSystem *system)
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
// compositor with no viewporter takes the integer scale of the buffer in its place.
// The window geometry takes the same size at each change. Unset, it spans every subsurface. While a button is down,
// the pointer's subsurface follows the pointer outside the window. The compositor then keeps the box's corner in place
// and moves the window, each motion further
static void wayland_frame_placed(WaylandSystem *system)
{
    WaylandWire *const wire = system->display->wire;
    const unsigned int across = ((system->frame_width * WAYLAND_SCALE_UNIT) + (system->scale / 2u)) / system->scale;
    const unsigned int down = ((system->frame_height * WAYLAND_SCALE_UNIT) + (system->scale / 2u)) / system->scale;
    // a size of zero is a protocol error, and a frame always holds a pixel
    const unsigned int wide = (across > 0u) ? across : 1u;
    const unsigned int tall = (down > 0u) ? down : 1u;
    if (((wide != system->geometry_across) || (tall != system->geometry_down)) &&
        wayland_request(wire, system->xdg_surface, XDG_SURFACE_SET_WINDOW_GEOMETRY))
    {
        wayland_put_i32(wire, 0);
        wayland_put_i32(wire, 0);
        // the sides are far inside an int
        wayland_put_i32(wire, (embed_i32)wide);
        wayland_put_i32(wire, (embed_i32)tall);
        wayland_request_end(wire);
        system->geometry_across = wide;
        system->geometry_down = tall;
    }
    if (system->viewport != 0u)
    {
        if (wayland_request(wire, system->viewport, WP_VIEWPORT_SET_DESTINATION))
        {
            wayland_put_i32(wire, (embed_i32)wide);
            wayland_put_i32(wire, (embed_i32)tall);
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
void wayland_commit(WaylandSystem *system)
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
    const int first = !system->pictured;
    system->pictured = 1;
    // The frame has the window's sides in pixels, which the raster's need not match. The view can draw wider than
    // the window, and a resize can come before the raster at the new sides. The frame takes the part where both lie,
    // as a server of X11 clips a copy to its window. The rest keeps the window's background
    if (first || (system->width != system->frame_width) || (system->height != system->frame_height) ||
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

// The background of each window on the connection of `system`, committed where no picture came in time. The compositor
// shows a surface only from its first buffer, and a program that runs thus always shows its window. The answer is the
// milliseconds to the next one, or -1 where no window waits
int wayland_ground_due(const WaylandSystem *system)
{
    int next = -1;
    for (unsigned int at = 0u; at < SYSTEM_WINDOWS; at += 1u)
    {
        WaylandSystem *const one = wayland_window_at(at);
        if ((one == EMBED_NULL) || (one->display != system->display) || !one->configured || one->pictured ||
            one->closed || (one->width == 0u) || (one->height == 0u))
        {
            continue;
        }
        const long long left = one->ground_at - wayland_now_ms();
        if (left > 0LL)
        {
            // the wait is WAYLAND_GROUND_MS at most, which an int counts
            next = ((next < 0) || (left < (long long)next)) ? (int)left : next;
        }
        else if (((one->width != one->frame_width) || (one->height != one->frame_height)) &&
                 EMBED_CALL(wayland_pool_sized, SystemWaylandCtx, .system = one, .width = one->width,
                            .height = one->height))
        {
            wayland_commit(one);
        }
    }
    return next;
}

// ---- the sizes and the scale ----

// The window's scale in 120ths. That is the fractional scale where the compositor gives one. Else it is the largest
// integer scale of the outputs that the surface is on, else 1
unsigned int wayland_scale_found(const WaylandSystem *system, unsigned int fractional)
{
    if (fractional > 0u)
    {
        return fractional;
    }
    int largest = 1;
    for (unsigned int at = 0u; at < system->display->output_count; at += 1u)
    {
        const WaylandOutput *const output = &system->display->outputs[at];
        largest = (((output->entered & system->slot_bit) != 0u) && (output->scale > largest)) ? output->scale : largest;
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
        if (((output->entered & system->slot_bit) != 0u) && (output->refresh > 0))
        {
            // Explicit cast takes a rate above 0
            return (1000000u + ((unsigned int)output->refresh / 2u)) / (unsigned int)output->refresh;
        }
    }
    return FRAME_MS;
}

// The size in units of a floating window made to fit the pixels of the largest output at the window's scale. The view's
// rasters hold no more pixels, and the view draws no frame at a larger size. The open fits the size to the output in
// units alone, before the scale comes. GNOME gives the size of an output in pixels there, and thus the open lets
// twice the output through at a scale of 2
static void wayland_units_fit(WaylandSystem *system)
{
    if (system->maximized || (system->tiled != 0))
    {
        return;
    }
    WaylandExtent extent;
    wayland_extent_read(system->display, &extent);
    const unsigned int width = (extent.pixel_width * WAYLAND_SCALE_UNIT) / system->scale;
    const unsigned int height = (extent.pixel_height * WAYLAND_SCALE_UNIT) / system->scale;
    system->logical_width = ((width > 0u) && (system->logical_width > width)) ? width : system->logical_width;
    system->logical_height = ((height > 0u) && (system->logical_height > height)) ? height : system->logical_height;
}

// the window's size in pixels taken from its size in units and its scale, and given to the view where it changed
void wayland_sized(WaylandSystem *system, int forced)
{
    wayland_units_fit(system);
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

#endif
