// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// compositor_capsule.c: the line with round ends, as the round pen draws one. The share of a pixel is the distance
// from its middle to the edge of the capsule, from 0 to 1. Thus the edge is smooth at each place in 16.16.
//
// The distance of a pixel has two parts: how far it is beside the line, and how far it is past an end. Along a row each
// part changes by one step a pixel. Float lanes work the share of four pixels out from them at once.
//
// A share is right where its float lies away from the edge of the next share. The float of a pixel near an edge can
// fall on the wrong side of it. The compares of whole squares then decide that pixel, and no step of them rounds. Thus
// each share is the greatest one whose threshold holds the distance, whatever the lanes are
//
// A row of a tile goes over the columns that the capsule can reach on that row alone. The shares of those columns go
// into a row of colors, and the blend row puts that row over the target.
//
// A capsule is convex, and so is the part of it where the share is 256. Thus the whole pixels of a row lie side by
// side. The row makes its shares from the left until four of them are whole, and then from the right. Each pixel
// between the two is whole, and it takes no root. A color with no alpha to blend goes straight over those pixels
#include "base/arith/arith.h"
#include "compositor_internal.h"

#if defined(__clang__)
#pragma STDC FP_CONTRACT OFF
#endif

#define CAPSULE_VECTOR (COMPOSITOR_VECTOR && COMPOSITOR_ELEMENTWISE)

// a square of a distance times a squared length takes 127 bits
__extension__ typedef __int128 CapsuleWide;
__extension__ typedef unsigned __int128 CapsuleSquare;

// a pixel and its half in units of 1/65536 of a pixel, and the units between the thresholds of two shares
#define CAPSULE_PIXEL 65536LL
#define CAPSULE_HALF 32768LL
#define CAPSULE_STEP_BITS 8u
#define CAPSULE_SHARES 256u
// The pixels that a run of the lanes has at most. A run starts anew from its first pixel. Thus the parts of a distance
// that counts stay below a run and a reach
#define CAPSULE_RUN 64u
// The most that the float of a share is off, for each pixel of a run and of a reach. Each part of a distance takes four
// steps that round to 24 bits, and their root and the share take four more. The sum is below 2^-24 * 256 * 8
#define CAPSULE_OFF 0x1p-13f

// A capsule: its first end, and the way to its second end with its squared length, in units. `reach` is the radius plus
// half a pixel. `far` is the threshold of the share 1.
//
// Then come the way as a unit and its length in pixels, for the lanes. A capsule of no length has the way across.
// `slope` is the way across for each unit of the way down, 0 for a capsule that lies flat. `edge` is how near to the
// edge of a share a float has to lie for the check
typedef struct
{
    embed_i64 from_x;
    embed_i64 from_y;
    embed_i64 way_x;
    embed_i64 way_y;
    embed_i64 reach;
    embed_i64 far;
    CapsuleSquare length;
    double unit_x;
    double unit_y;
    double pixels;
    double slope;
    float reach_pixels;
    float edge;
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

// The parts of the distance at the first pixel of a run, and the step of each to the next pixel. They are the place
// beside the line, the place before the first end, and the place past the second end, in pixels
typedef struct
{
    float beside;
    float before;
    float past;
    float beside_step;
    float along_step;
} CapsuleRun;

// `value` squared, for a value of 63 bits or less
EMBED_INLINE CapsuleSquare capsule_squared(embed_i64 value)
{
    // the magnitude of the value fits the unsigned word
    const embed_u64 size = (embed_u64)((value < 0) ? -value : value);
    return (CapsuleSquare)size * size;
}

// the capsule from `from` to `to`, each a place across and down, with the radius `radius`, all in units
static CapsuleLine capsule_line(const embed_i64 from[2], const embed_i64 to[2], embed_i64 radius)
{
    CapsuleLine line = {.from_x = from[0], .from_y = from[1], .way_x = to[0] - from[0], .way_y = to[1] - from[1]};
    line.reach = radius + CAPSULE_HALF;
    // the threshold of the share s is the reach less (2 s - 1) / 512 of a pixel
    line.far = line.reach - (1LL << (CAPSULE_STEP_BITS - 1u));
    line.length = capsule_squared(line.way_x) + capsule_squared(line.way_y);
    // a side of the box is below 2^31 units, which a double holds
    const double across = (double)line.way_x;
    const double down = (double)line.way_y;
    const double units = arith_root((across * across) + (down * down));
    line.unit_x = (units > 0.0) ? (across / units) : 1.0;
    line.unit_y = (units > 0.0) ? (down / units) : 0.0;
    line.pixels = units / (double)CAPSULE_PIXEL;
    line.slope = (line.way_y != 0) ? arith_abs(across / down) : 0.0;
    line.reach_pixels = (float)line.reach / (float)CAPSULE_PIXEL;
    line.edge = (line.reach_pixels + (float)(2u * CAPSULE_RUN)) * CAPSULE_OFF;
    return line;
}

// 1 where the pixel whose middle is at `x`, `y` from the first end lies within the threshold of the share `share`
static int capsule_holds(const CapsuleLine *line, embed_i64 x, embed_i64 y, embed_u32 share)
{
    const embed_i64 most = line->far - ((embed_i64)(share - 1u) << CAPSULE_STEP_BITS);
    if (most < 0)
    {
        return 0;
    }
    const CapsuleWide along = ((CapsuleWide)x * line->way_x) + ((CapsuleWide)y * line->way_y);
    if ((along > 0) && (along < (CapsuleWide)line->length))
    {
        const CapsuleWide cross = ((CapsuleWide)x * line->way_y) - ((CapsuleWide)y * line->way_x);
        // The cross product is the distance times the length. The pixel is within a pixel of the reach, and thus the
        // square fits
        const CapsuleSquare size = (CapsuleSquare)((cross < 0) ? -cross : cross);
        return (size * size) <= (capsule_squared(most) * line->length);
    }
    const embed_i64 end_x = (along <= 0) ? x : (x - line->way_x);
    const embed_i64 end_y = (along <= 0) ? y : (y - line->way_y);
    return (capsule_squared(end_x) + capsule_squared(end_y)) <= capsule_squared(most);
}

// the share of the pixel `at` of the row, from a share `near` it, by whole squares alone
static embed_u32 capsule_share_checked(const CapsuleRow *row, embed_u32 at, embed_u32 near)
{
    const CapsuleLine *const line = row->line;
    const embed_i64 x = (row->x - line->from_x) + ((embed_i64)at * CAPSULE_PIXEL);
    const embed_i64 y = row->y - line->from_y;
    embed_u32 share = near;
    while ((share < CAPSULE_SHARES) && capsule_holds(line, x, y, share + 1u))
    {
        share += 1u;
    }
    while ((share > 0u) && !capsule_holds(line, x, y, share))
    {
        share -= 1u;
    }
    return share;
}

// the run of the row that starts at the pixel `at`
EMBED_INLINE CapsuleRun capsule_run(const CapsuleRow *row, embed_u32 at)
{
    const CapsuleLine *const line = row->line;
    // a place of a pixel is a whole number below 2^33, which a double holds
    const double x = (double)((row->x - line->from_x) + ((embed_i64)at * CAPSULE_PIXEL)) / (double)CAPSULE_PIXEL;
    const double y = (double)(row->y - line->from_y) / (double)CAPSULE_PIXEL;
    const double along = (x * line->unit_x) + (y * line->unit_y);
    return (CapsuleRun){.beside = (float)((x * line->unit_y) - (y * line->unit_x)),
                        .before = (float)-along,
                        .past = (float)(along - line->pixels),
                        .beside_step = (float)line->unit_y,
                        .along_step = (float)line->unit_x};
}

EMBED_INLINE float capsule_root(float value)
{
#if COMPOSITOR_ELEMENTWISE
    return __builtin_elementwise_sqrt(value);
#else
    return arith_root_f32(value);
#endif
}

EMBED_INLINE float capsule_most(float one, float other)
{
    return (one > other) ? one : other;
}

// the pixel `at` of the row, the pixel `step` of its run
EMBED_INLINE embed_u32 capsule_share_one(const CapsuleRow *row, const CapsuleRun *run, embed_u32 at, float step)
{
    const CapsuleLine *const line = row->line;
    const float beside = run->beside + (step * run->beside_step);
    const float before = run->before - (step * run->along_step);
    const float past = run->past + (step * run->along_step);
    const float over = capsule_most(capsule_most(before, past), 0.0f);
    const float distance = capsule_root((beside * beside) + (over * over));
    const float free = ((line->reach_pixels - distance) * 256.0f) + 0.5f;
    if ((free <= -line->edge) || (free >= (257.0f + line->edge)))
    {
        return (free < 1.0f) ? 0u : CAPSULE_SHARES;
    }
    // the share lies from 0 to 257 here
    const embed_u32 near = (embed_u32)capsule_most(free, 0.0f);
    const float rest = free - (float)near;
    const embed_u32 share = (near < CAPSULE_SHARES) ? near : CAPSULE_SHARES;
    return ((rest < line->edge) || (rest > (1.0f - line->edge))) ? capsule_share_checked(row, at, share) : share;
}

#if CAPSULE_VECTOR
// four floats, and four whole numbers
typedef float CapsuleFloats EMBED_VECTOR(16);
typedef embed_i32 CapsuleInts EMBED_VECTOR(16);
typedef unsigned short CapsuleShorts EMBED_VECTOR(8);

EMBED_INLINE CapsuleFloats capsule_splat(float value)
{
    return (CapsuleFloats){value, value, value, value};
}

// The four pixels of `color` by the four shares `shares`, as compositor_covered gives each. A share of 256 gives the
// color itself, and thus no pixel takes a branch
EMBED_INLINE CompositorBytes capsule_covered(embed_u32 color, CapsuleInts shares)
{
    const CompositorWords four = {color, color, color, color};
    const CompositorWide channels = __builtin_convertvector((CompositorBytes)four, CompositorWide);
    // a share lies from 0 to 256, and its product with a channel fits 16 bits
    const CapsuleShorts narrow = __builtin_convertvector(shares, CapsuleShorts);
    const CompositorWide spread =
        __builtin_shufflevector(narrow, narrow, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3);
    return __builtin_convertvector((channels * spread) >> (unsigned short)8u, CompositorBytes);
}

// The shares of four pixels of a run from its pixel `made` on. The run starts at the pixel `at` of the row
EMBED_INLINE CapsuleInts capsule_shares(const CapsuleRow *row, const CapsuleRun *run, embed_u32 at, embed_u32 made)
{
    const CapsuleLine *const line = row->line;
    const CapsuleFloats steps = {0.0f, 1.0f, 2.0f, 3.0f};
    const CapsuleFloats low = capsule_splat(line->edge);
    const CapsuleFloats high = capsule_splat(1.0f - line->edge);
    const CapsuleFloats step = capsule_splat((float)made) + steps;
    const CapsuleFloats beside = capsule_splat(run->beside) + (step * capsule_splat(run->beside_step));
    const CapsuleFloats way = step * capsule_splat(run->along_step);
    const CapsuleFloats over = __builtin_elementwise_max(
        __builtin_elementwise_max(capsule_splat(run->before) - way, capsule_splat(run->past) + way),
        capsule_splat(0.0f));
    const CapsuleFloats distance = __builtin_elementwise_sqrt((beside * beside) + (over * over));
    // Past the first and the last share the float stays at a half, away from each edge. It is off by less than a
    // half there, and thus the share is right
    const CapsuleFloats free =
        ((capsule_splat(line->reach_pixels) - distance) * capsule_splat(256.0f)) + capsule_splat(0.5f);
    const CapsuleFloats held =
        __builtin_elementwise_min(__builtin_elementwise_max(free, capsule_splat(0.5f)), capsule_splat(256.5f));
    CapsuleInts shares = __builtin_convertvector(held, CapsuleInts);
    const CapsuleFloats rest = held - __builtin_convertvector(shares, CapsuleFloats);
    const CapsuleInts near = (rest < low) | (rest > high);
    // the lanes do not decide a float beside the edge of a share
    const embed_u32 checked = ((near[0] | near[1] | near[2] | near[3]) != 0) ? 4u : 0u;
    for (embed_u32 lane = 0u; lane < checked; lane += 1u)
    {
        // a share lies from 0 to 256
        shares[lane] = (near[lane] != 0)
                           ? (embed_i32)capsule_share_checked(row, at + made + lane, (embed_u32)shares[lane])
                           : shares[lane];
    }
    return shares;
}

// The four pixels of a run from its pixel `made` on. The run starts at the pixel `at` of the row. The answer is 1 where
// the four are whole
EMBED_INLINE int capsule_four(const CapsuleRow *row, const CapsuleRun *run, embed_u32 at, embed_u32 made)
{
    const CapsuleInts shares = capsule_shares(row, run, at, made);
    const CompositorBytes pixels = capsule_covered(row->color, shares);
    __builtin_memcpy(row->pixels + at + made, &pixels, EMBED_SIZEOF(pixels));
    // the shares are 256 at most, and the four are whole where their sum is
    return (shares[0] + shares[1] + shares[2] + shares[3]) == (4 * (embed_i32)CAPSULE_SHARES);
}

// the pixels of a run four at a time, up to `count`. The answer is how many it made
static embed_u32 capsule_lanes(const CapsuleRow *row, const CapsuleRun *run, embed_u32 at, embed_u32 count)
{
    embed_u32 made = 0u;
    for (; (made + 4u) <= count; made += 4u)
    {
        (void)capsule_four(row, run, at, made);
    }
    return made;
}

// The pixels of a row of one run from both of its ends, up to the whole ones between them. `core` takes the first whole
// pixel and the place past the last one, which the row does not write. It takes the count two times where no four
// pixels from the left are whole, and the row then has each pixel
static void capsule_row_cored(const CapsuleRow *row, embed_u32 core[2])
{
    const CapsuleRun run = capsule_run(row, 0u);
    embed_u32 left = 0u;
    int whole = 0;
    while (!whole && ((left + 4u) <= row->count))
    {
        whole = capsule_four(row, &run, 0u, left);
        left += 4u;
    }
    embed_u32 right = row->count;
    int ended = 0;
    while (whole && !ended && (right >= (left + 4u)))
    {
        right -= 4u;
        ended = capsule_four(row, &run, 0u, right);
    }
    core[0] = ended ? (left - 4u) : row->count;
    core[1] = ended ? (right + 4u) : row->count;
    // the pixels that no four reached, where no four from the right are whole
    for (embed_u32 at = left; !ended && (at < right); at += 1u)
    {
        row->pixels[at] = compositor_covered(row->color, capsule_share_one(row, &run, at, (float)at));
    }
}
#endif

// the pixels of the row, each the color times its share
static void capsule_row_made(const CapsuleRow *row, int lanes)
{
    // a float that is off by a half or more tells no share from the next. The check then takes each pixel
    const int whole = row->line->edge >= 0.5f;
    for (embed_u32 at = 0u; at < row->count; at += CAPSULE_RUN)
    {
        const embed_u32 left = row->count - at;
        const embed_u32 count = (left < CAPSULE_RUN) ? left : CAPSULE_RUN;
        const CapsuleRun run = capsule_run(row, at);
        embed_u32 made = 0u;
#if CAPSULE_VECTOR
        made = (lanes && !whole) ? capsule_lanes(row, &run, at, count) : 0u;
#else
        (void)lanes;
#endif
        embed_u32 share = 0u;
        for (; made < count; made += 1u)
        {
            // the share of the pixel before is near the share of this one
            share = whole ? capsule_share_checked(row, at + made, share)
                          : capsule_share_one(row, &run, at + made, (float)made);
            row->pixels[at + made] = compositor_covered(row->color, share);
        }
    }
}

// The pixels of the row from both of its ends, and the whole pixels between them in `core`, as capsule_row_cored gives
// them. A target with no lanes, a row of more than one run and a capsule with a wide edge make each pixel
static void capsule_row_parted(const CapsuleRow *row, embed_u32 core[2])
{
#if CAPSULE_VECTOR
    if ((row->count <= CAPSULE_RUN) && (row->line->edge < 0.5f))
    {
        capsule_row_cored(row, core);
        return;
    }
#endif
    capsule_row_made(row, 1);
    core[0] = row->count;
    core[1] = row->count;
}

// The opaque color `color` over `count` pixels at `place`, as the blend row puts it there. A deep channel keeps one
// unit of a target that is not 0, as the product of the blend rounds down
static void capsule_solid(const CompositorPlace *place, embed_u32 from, embed_u32 count, embed_u32 color)
{
    if (place->deep == EMBED_NULL)
    {
        for (embed_u32 at = 0u; at < count; at += 1u)
        {
            place->pixels[from + at] = color;
        }
        return;
    }
    const embed_u64 lifted = compositor_deep(color);
    embed_u64 *const deep = place->deep + from;
    for (embed_u32 at = 0u; at < count; at += 1u)
    {
        deep[at] = lifted + compositor_deep_left(deep[at]);
    }
}

// a place of a row in pixels as units
EMBED_INLINE embed_i64 capsule_units(float place)
{
    return (embed_i64)arith_round_whole((double)place * (double)CAPSULE_PIXEL);
}

// the row of the call, in lanes where `lanes` is 1
static void capsule_row_given(const CompositorCapsuleRowCfg *args, int lanes)
{
    const embed_i64 from[2] = {capsule_units(args->from_x), capsule_units(args->from_y)};
    const embed_i64 to[2] = {capsule_units(args->to_x), capsule_units(args->to_y)};
    const CapsuleLine line = capsule_line(from, to, capsule_units(args->radius));
    const CapsuleRow row = {.line = &line,
                            .x = capsule_units(args->x),
                            .y = capsule_units(args->y),
                            .count = args->count,
                            .color = args->color,
                            .pixels = args->pixels};
    if (!lanes)
    {
        capsule_row_made(&row, 0);
        return;
    }
    embed_u32 core[2];
    capsule_row_parted(&row, core);
    for (embed_u32 at = core[0]; at < core[1]; at += 1u)
    {
        args->pixels[at] = args->color;
    }
}

void compositor_capsule_row_scalar(const CompositorCapsuleRowCfg *args)
{
    capsule_row_given(args, 0);
}

void compositor_capsule_row(const CompositorCapsuleRowCfg *args)
{
    capsule_row_given(args, 1);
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
    // The product is off by far less than a unit, as its factors are below 2^31. The part across goes out past it by a
    // unit at each side, and the columns hold each pixel that the capsule reaches
    const embed_i64 near = (embed_i64)((double)start * line->slope) - 1;
    const embed_i64 past = (embed_i64)((double)end * line->slope) + 2;
    const embed_i64 first = ((down != 0) && (near > 0)) ? near : 0;
    const embed_i64 last = ((down != 0) && (past < across)) ? past : across;
    const embed_i64 left = line->from_x + ((line->way_x < 0) ? -last : first) - line->reach;
    const embed_i64 right = line->from_x + ((line->way_x < 0) ? -first : last) + line->reach;
    // A shift of a number below 0 goes toward the lower one. The columns are the pixels whose middles lie in the part,
    // and a place of a capsule lies inside 32767 pixels
    span[0] = (embed_i32)((left - CAPSULE_HALF + CAPSULE_PIXEL - 1) >> 16u);
    span[1] = (embed_i32)((right - CAPSULE_HALF) >> 16u);
    return 1;
}

#if CAPSULE_VECTOR
// The row `row` over the deep pixels `deep`, four pixels at a time. Its first pixel is a column of the tile that is a
// multiple of four, and so is its count. Thus no four passes the row of the tile. A pixel past the capsule has a share
// of 0, and the blend of it keeps the deep pixel as it is
static void capsule_row_deep(const CapsuleRow *row, embed_u64 *deep)
{
    const CapsuleRun run = capsule_run(row, 0u);
    for (embed_u32 at = 0u; at < row->count; at += 4u)
    {
        const CompositorBytes pixels = capsule_covered(row->color, capsule_shares(row, &run, 0u, at));
        CompositorDeeps low;
        CompositorDeeps high;
        __builtin_memcpy(&low, deep + at, EMBED_SIZEOF(low));
        __builtin_memcpy(&high, deep + at + 2u, EMBED_SIZEOF(high));
        low = compositor_deep_two(low, __builtin_shufflevector(pixels, pixels, 0, 1, 2, 3, 4, 5, 6, 7),
                                  COMPOSITOR_NORMAL);
        high = compositor_deep_two(high, __builtin_shufflevector(pixels, pixels, 8, 9, 10, 11, 12, 13, 14, 15),
                                   COMPOSITOR_NORMAL);
        __builtin_memcpy(deep + at, &low, EMBED_SIZEOF(low));
        __builtin_memcpy(deep + at + 2u, &high, EMBED_SIZEOF(high));
    }
}
#endif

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
#if CAPSULE_VECTOR
    // a row of a deep tile is a tile wide, also where the surface ends before it does
    const int fours = (args->deep != EMBED_NULL) && (args->stride == COMPOSITOR_TILE) && (line.edge < 0.5f);
#endif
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
#if CAPSULE_VECTOR
        if (fours)
        {
            // the part lies inside the tile: no column here is negative, and each is below COMPOSITOR_TILE
            const embed_u32 from_four = (embed_u32)(first - args->rect.x) & ~3u;
            const embed_u32 past_four = ((embed_u32)(last - args->rect.x) & ~3u) + 4u;
            const embed_i32 column = args->rect.x + (embed_i32)from_four;
            capsule_row_deep(&(CapsuleRow){.line = &line,
                                           .x = ((embed_i64)column * CAPSULE_PIXEL) + CAPSULE_HALF,
                                           .y = y,
                                           .count = past_four - from_four,
                                           .color = command->color},
                             compositor_place(args, column, row).deep);
            continue;
        }
#endif
        // the part lies inside the tile: its row is a tile's at most, and no place here is negative
        const embed_u32 count = (embed_u32)(last - first + 1);
        embed_u32 core[2];
        capsule_row_parted(&(CapsuleRow){.line = &line,
                                         .x = ((embed_i64)first * CAPSULE_PIXEL) + CAPSULE_HALF,
                                         .y = y,
                                         .count = count,
                                         .color = command->color,
                                         .pixels = colors},
                           core);
        const int opaque = (command->color >> 24u) == 255u;
        for (embed_u32 at = core[0]; !opaque && (at < core[1]); at += 1u)
        {
            colors[at] = command->color;
        }
        const CompositorPlace place = compositor_place(args, first, row);
        // an opaque core parts the row in two, and any other row is one part
        const embed_u32 parts[2][2] = {{0u, opaque ? core[0] : count}, {opaque ? core[1] : count, count}};
        for (embed_u32 at = 0u; at < 2u; at += 1u)
        {
            const embed_u32 from = parts[at][0];
            const CompositorPlace part = {.pixels = (place.pixels != EMBED_NULL) ? (place.pixels + from) : EMBED_NULL,
                                          .deep = (place.deep != EMBED_NULL) ? (place.deep + from) : EMBED_NULL};
            if (parts[at][1] > from)
            {
                compositor_place_row(&part, &(CompositorBlendCfg){.source = colors + from,
                                                                  .count = parts[at][1] - from,
                                                                  .light = COMPOSITOR_LIGHT_NONE,
                                                                  .dark = COMPOSITOR_DARK_NONE,
                                                                  .mode = COMPOSITOR_NORMAL});
            }
        }
        if (opaque && (core[1] > core[0]))
        {
            capsule_solid(&place, core[0], core[1] - core[0], command->color);
        }
    }
}
