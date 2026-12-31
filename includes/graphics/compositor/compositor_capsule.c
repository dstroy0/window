// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// compositor_capsule.c: the line with round ends, as the round pen draws one. The share of a pixel is the distance
// from its middle to the edge of the capsule, from 0 to 1. Thus the edge is smooth at each place in 16.16.
//
// The math is in whole numbers, and no step rounds. A place is a whole number of units of 1/65536 of a pixel. A share
// of 256 has 256 thresholds, each a whole number of units. The share of a pixel is the greatest one whose threshold
// holds the distance. A distance stays as its square, and the squares decide.
//
// A row of a tile goes over the columns that the capsule can reach on that row alone. From one pixel to the next, the
// products of the row change by one sum each. The shares of those columns go into a row of colors, and the blend row
// puts that row over the target
#include "base/arith/arith.h"
#include "compositor_internal.h"

// a square of a distance times a squared length takes 127 bits
__extension__ typedef __int128 CapsuleWide;
__extension__ typedef unsigned __int128 CapsuleSquare;

// a pixel and its half in units, and the units between the thresholds of two shares
#define CAPSULE_PIXEL 65536LL
#define CAPSULE_HALF 32768LL
#define CAPSULE_STEP_BITS 8u
#define CAPSULE_SHARES 256u
// the bits of the fixed point of the first guess of a share
#define CAPSULE_RATE_BITS 62u

// A capsule: its first end, and the way to its second end with its squared length. `reach` is the radius plus half a
// pixel. `far` and `near` are the thresholds of the shares 1 and 256, and `near` is below 0 for a thin capsule.
//
// `none` is the greatest cross product within `far` of the line, and `whole` that within `near`. `rate` is the shares
// for each unit of the cross product
typedef struct
{
    embed_i64 from_x;
    embed_i64 from_y;
    embed_i64 way_x;
    embed_i64 way_y;
    embed_i64 reach;
    embed_i64 far;
    embed_i64 near;
    CapsuleWide length;
    CapsuleWide none;
    CapsuleWide whole;
    embed_u64 rate;
} CapsuleLine;

// a row of a capsule: the middle of its first pixel, the count of its pixels, and their color
typedef struct
{
    const CapsuleLine *line;
    embed_i64 x;
    embed_i64 y;
    embed_u32 count;
    embed_u32 color;
    embed_u32 *pixels;
} CapsuleRow;

// the greatest whole number whose square is at most `square`, one bit at a time from the top
static embed_u64 capsule_root(CapsuleSquare square)
{
    embed_u64 root = 0ULL;
    for (embed_u32 bit = 64u; bit > 0u; bit -= 1u)
    {
        const embed_u64 tried = root | (1ULL << (bit - 1u));
        root = (((CapsuleSquare)tried * tried) <= square) ? tried : root;
    }
    return root;
}

// `value` squared, for a value of 63 bits or less
EMBED_INLINE CapsuleSquare capsule_squared(embed_i64 value)
{
    // the magnitude of the value fits the unsigned word
    const embed_u64 size = (embed_u64)((value < 0) ? -value : value);
    return (CapsuleSquare)size * size;
}

// the greatest cross product at a distance of `most` from a line of the squared length `length`, or -1 below 0
static CapsuleWide capsule_cross_most(embed_i64 most, CapsuleWide length)
{
    return (most < 0) ? (CapsuleWide)-1 : (CapsuleWide)capsule_root(capsule_squared(most) * (CapsuleSquare)length);
}

// the capsule from `from` to `to`, each a place across and down, with the radius `radius`, all in units
static CapsuleLine capsule_line(const embed_i64 from[2], const embed_i64 to[2], embed_i64 radius)
{
    CapsuleLine line = {.from_x = from[0], .from_y = from[1], .way_x = to[0] - from[0], .way_y = to[1] - from[1]};
    line.reach = radius + CAPSULE_HALF;
    // the threshold of the share s is the reach less (2 s - 1) / 512 of a pixel
    line.far = line.reach - (1LL << (CAPSULE_STEP_BITS - 1u));
    line.near = line.reach - (((2LL * (embed_i64)CAPSULE_SHARES) - 1LL) << (CAPSULE_STEP_BITS - 1u));
    line.length = (CapsuleWide)(capsule_squared(line.way_x) + capsule_squared(line.way_y));
    line.none = capsule_cross_most(line.far, line.length);
    line.whole = capsule_cross_most(line.near, line.length);
    // a side of the box is below 2^31 units, and thus the length and its steps fit 40 bits
    const embed_u64 length = capsule_root((CapsuleSquare)line.length);
    line.rate = (length != 0ULL) ? ((1ULL << CAPSULE_RATE_BITS) / (length << CAPSULE_STEP_BITS)) : 0ULL;
    return line;
}

// 1 where the squared cross product `square` lies within the threshold of the share `share`
EMBED_INLINE int capsule_holds(const CapsuleLine *line, CapsuleSquare square, embed_u32 share)
{
    const embed_i64 most = line->far - ((embed_i64)(share - 1u) << CAPSULE_STEP_BITS);
    return (most >= 0) && (square <= (capsule_squared(most) * (CapsuleSquare)line->length));
}

// The share of a pixel beside the line, whose cross product has the size `size`. A first share comes from the even
// spread of the thresholds, and the compares of the squares decide
EMBED_INLINE embed_u32 capsule_share_beside(const CapsuleLine *line, CapsuleWide size)
{
    if (size > line->none)
    {
        return 0u;
    }
    if (size <= line->whole)
    {
        return CAPSULE_SHARES;
    }
    const CapsuleSquare square = (CapsuleSquare)size * (CapsuleSquare)size;
    const embed_u64 steps = (embed_u64)(((CapsuleSquare)(line->none - size) * line->rate) >> CAPSULE_RATE_BITS);
    // the share is below that of a whole pixel here, and one share at least holds
    embed_u32 share = (steps < (CAPSULE_SHARES - 2u)) ? ((embed_u32)steps + 1u) : (CAPSULE_SHARES - 1u);
    while ((share < (CAPSULE_SHARES - 1u)) && capsule_holds(line, square, share + 1u))
    {
        share += 1u;
    }
    while (!capsule_holds(line, square, share))
    {
        share -= 1u;
    }
    return share;
}

// the share of a pixel at `x`, `y` from the end that is nearest to it
EMBED_INLINE embed_u32 capsule_share_end(const CapsuleLine *line, embed_i64 x, embed_i64 y)
{
    const CapsuleSquare square = capsule_squared(x) + capsule_squared(y);
    if (square > capsule_squared(line->far))
    {
        return 0u;
    }
    if ((line->near >= 0) && (square <= capsule_squared(line->near)))
    {
        return CAPSULE_SHARES;
    }
    // the square is at most that of `far`, and thus fits 62 bits
    const embed_u64 small = (embed_u64)square;
    const embed_u64 root = arith_root_whole(small);
    // each threshold is whole, and thus the distance rounded up compares as the distance does
    const embed_i64 distance = (embed_i64)root + (((root * root) != small) ? 1 : 0);
    return (embed_u32)((line->far - distance) >> CAPSULE_STEP_BITS) + 1u;
}

// the pixels of the row, each the color times its share
static void capsule_row_made(const CapsuleRow *row)
{
    const CapsuleLine *const line = row->line;
    embed_i64 x = row->x - line->from_x;
    const embed_i64 y = row->y - line->from_y;
    // how far along the line the pixel is, and how far from it, each times the length of the line
    CapsuleWide along = ((CapsuleWide)x * line->way_x) + ((CapsuleWide)y * line->way_y);
    CapsuleWide cross = ((CapsuleWide)x * line->way_y) - ((CapsuleWide)y * line->way_x);
    const embed_i64 along_step = CAPSULE_PIXEL * line->way_x;
    const embed_i64 cross_step = CAPSULE_PIXEL * line->way_y;
    for (embed_u32 at = 0u; at < row->count; at += 1u)
    {
        embed_u32 share;
        if (along <= 0)
        {
            share = capsule_share_end(line, x, y);
        }
        else if (along >= line->length)
        {
            share = capsule_share_end(line, x - line->way_x, y - line->way_y);
        }
        else
        {
            share = capsule_share_beside(line, (cross < 0) ? -cross : cross);
        }
        row->pixels[at] = compositor_covered(row->color, share);
        x += CAPSULE_PIXEL;
        along += along_step;
        cross += cross_step;
    }
}

// a place of a row in pixels as units
EMBED_INLINE embed_i64 capsule_units(float place)
{
    return (embed_i64)arith_round_whole((double)place * (double)CAPSULE_PIXEL);
}

void compositor_capsule_row_scalar(const CompositorCapsuleRowCfg *args)
{
    const embed_i64 from[2] = {capsule_units(args->from_x), capsule_units(args->from_y)};
    const embed_i64 to[2] = {capsule_units(args->to_x), capsule_units(args->to_y)};
    const CapsuleLine line = capsule_line(from, to, capsule_units(args->radius));
    capsule_row_made(&(CapsuleRow){.line = &line,
                                   .x = capsule_units(args->x),
                                   .y = capsule_units(args->y),
                                   .count = args->count,
                                   .color = args->color,
                                   .pixels = args->pixels});
}

void compositor_capsule_row(const CompositorCapsuleRowCfg *args)
{
    compositor_capsule_row_scalar(args);
}

// The first and the last column that the capsule can reach on the row whose middle is `y`, into `span`. The reach of a
// row is the part of the line within the reach of `y`, widened by that much across. The answer is 0 where the row has
// no such part
static int capsule_span(const CapsuleLine *line, embed_i64 y, embed_i32 span[2])
{
    const embed_i64 low = (y - line->reach) - line->from_y;
    const embed_i64 high = (y + line->reach) - line->from_y;
    const embed_i64 down = (line->way_y < 0) ? -line->way_y : line->way_y;
    const embed_i64 across = (line->way_x < 0) ? -line->way_x : line->way_x;
    // the part of the way down that the row reaches, from the first end
    embed_i64 start = (line->way_y < 0) ? -high : low;
    embed_i64 end = (line->way_y < 0) ? -low : high;
    start = (start > 0) ? start : 0;
    end = (end < down) ? end : down;
    if (start > end)
    {
        return 0;
    }
    // Each factor is below 2^31. The part across goes out to whole units
    const embed_i64 first = (down != 0) ? ((start * across) / down) : 0;
    const embed_i64 last = (down != 0) ? (((end * across) + down - 1) / down) : across;
    const embed_i64 left = line->from_x + ((line->way_x < 0) ? -last : first) - line->reach;
    const embed_i64 right = line->from_x + ((line->way_x < 0) ? -first : last) + line->reach;
    // A shift of a number below 0 goes toward the lower one. The columns are the pixels whose middles lie in the part,
    // and a place of a capsule lies inside 32767 pixels
    span[0] = (embed_i32)((left - CAPSULE_HALF + CAPSULE_PIXEL - 1) >> 16u);
    span[1] = (embed_i32)((right - CAPSULE_HALF) >> 16u);
    return 1;
}

void compositor_capsule_draw(const CompositorDrawCfg *args)
{
    const CompositorCommand *const command = args->command;
    const embed_i64 radius = (embed_i64)command->count;
    const embed_i64 inset = radius + CAPSULE_HALF;
    const int turned = (command->flip & COMPOSITOR_FLIP_ACROSS) != 0u;
    const embed_i64 left = (embed_i64)command->x + inset;
    const embed_i64 right = (embed_i64)command->x + command->width - inset;
    // the ends of the line, from the box and the radius
    const embed_i64 from[2] = {turned ? right : left, (embed_i64)command->y + inset};
    const embed_i64 to[2] = {turned ? left : right, (embed_i64)command->y + command->height - inset};
    const CapsuleLine line = capsule_line(from, to, radius);
    embed_u32 colors[COMPOSITOR_TILE];
    for (embed_i32 row = args->top; row <= args->bottom; row += 1)
    {
        const embed_i64 y = ((embed_i64)row * CAPSULE_PIXEL) + CAPSULE_HALF;
        embed_i32 span[2];
        if (!capsule_span(&line, y, span))
        {
            continue;
        }
        const embed_i32 first = (span[0] > args->left) ? span[0] : args->left;
        const embed_i32 last = (span[1] < args->right) ? span[1] : args->right;
        if (last < first)
        {
            continue;
        }
        // the part lies inside the tile: its row is a tile's at most, and no place here is negative
        const embed_u32 count = (embed_u32)(last - first + 1);
        capsule_row_made(&(CapsuleRow){.line = &line,
                                       .x = ((embed_i64)first * CAPSULE_PIXEL) + CAPSULE_HALF,
                                       .y = y,
                                       .count = count,
                                       .color = command->color,
                                       .pixels = colors});
        embed_u32 *const target = args->target + ((embed_u64)(embed_u32)(row - args->rect.y) * args->stride) +
                                  (embed_u32)(first - args->rect.x);
        EMBED_CALL(compositor_blend_row, CompositorBlendCfg, .target = target, .source = colors, .count = count,
                   .light = COMPOSITOR_LIGHT_NONE, .dark = COMPOSITOR_DARK_NONE, .mode = COMPOSITOR_NORMAL);
    }
}
