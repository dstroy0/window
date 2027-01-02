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
// `slope` is the way across for each unit of the way down, 0 for a capsule that lies flat. `edge` is the most that the
// float of a share is off in a run of CAPSULE_RUN pixels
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
// beside the line, the place before the first end, and the place past the second end, in pixels. `edge` is how near to
// the edge of a share a float of the run has to lie for the check
typedef struct
{
    float beside;
    float before;
    float past;
    float beside_step;
    float along_step;
    float edge;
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
    const embed_u32 rest = row->count - at;
    const embed_u32 count = (rest < CAPSULE_RUN) ? rest : CAPSULE_RUN;
    const double along = (x * line->unit_x) + (y * line->unit_y);
    return (CapsuleRun){.beside = (float)((x * line->unit_y) - (y * line->unit_x)),
                        .before = (float)-along,
                        .past = (float)(along - line->pixels),
                        .beside_step = (float)line->unit_y,
                        .along_step = (float)line->unit_x,
                        .edge = (line->reach_pixels + (float)(2u * count)) * CAPSULE_OFF};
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
    if ((free <= -run->edge) || (free >= (257.0f + run->edge)))
    {
        return (free < 1.0f) ? 0u : CAPSULE_SHARES;
    }
    // the share lies from 0 to 257 here
    const embed_u32 near = (embed_u32)capsule_most(free, 0.0f);
    const float rest = free - (float)near;
    const embed_u32 share = (near < CAPSULE_SHARES) ? near : CAPSULE_SHARES;
    return ((rest < run->edge) || (rest > (1.0f - run->edge))) ? capsule_share_checked(row, at, share) : share;
}

#if CAPSULE_VECTOR
// four floats, and four whole numbers
typedef float CapsuleFloats EMBED_VECTOR(16);
typedef embed_i32 CapsuleInts EMBED_VECTOR(16);
// the forms of the lanes at any address, for a load and a store
EMBED_RAW_TYPE(CompositorBytes, CapsuleBytesRaw);
EMBED_RAW_TYPE(CompositorDeeps, CapsuleDeepsRaw);

EMBED_INLINE CapsuleFloats capsule_splat(float value)
{
    return (CapsuleFloats){value, value, value, value};
}

// The four pixels of `color` by the four shares `shares`, as compositor_covered gives each. A share of 256 gives the
// color itself, and thus no pixel takes a branch
EMBED_INLINE CompositorBytes capsule_covered(embed_u32 color, CapsuleInts shares)
{
    const CompositorWords four = {color, color, color, color};
    const CompositorWide channels = compositor_lanes_wide((CompositorBytes)four);
    // a share lies from 0 to 256, and its product with a channel fits 16 bits
    const unsigned short share[4] = {(unsigned short)shares[0], (unsigned short)shares[1], (unsigned short)shares[2],
                                     (unsigned short)shares[3]};
    const CompositorWide spread = {share[0], share[0], share[0], share[0], share[1], share[1], share[1], share[1],
                                   share[2], share[2], share[2], share[2], share[3], share[3], share[3], share[3]};
    return compositor_lanes_bytes((channels * spread) >> (unsigned short)8u);
}

// the larger and the smaller of each lane. No lane holds a float that is not a number
EMBED_INLINE CapsuleFloats capsule_lanes_most(CapsuleFloats one, CapsuleFloats other)
{
    const CapsuleInts past = one > other;
    return (CapsuleFloats)(((CapsuleInts)one & past) | ((CapsuleInts)other & ~past));
}

EMBED_INLINE CapsuleFloats capsule_lanes_least(CapsuleFloats one, CapsuleFloats other)
{
    const CapsuleInts under = one < other;
    return (CapsuleFloats)(((CapsuleInts)one & under) | ((CapsuleInts)other & ~under));
}

// The numbers of a run and of its capsule, each in all four lanes
typedef struct
{
    CapsuleFloats beside;
    CapsuleFloats before;
    CapsuleFloats past;
    CapsuleFloats reach;
    CapsuleFloats low;
    CapsuleFloats high;
} CapsuleFours;

EMBED_INLINE CapsuleFours capsule_fours(const CapsuleLine *line, const CapsuleRun *run)
{
    return (CapsuleFours){.beside = capsule_splat(run->beside),
                          .before = capsule_splat(run->before),
                          .past = capsule_splat(run->past),
                          .reach = capsule_splat(line->reach_pixels),
                          .low = capsule_splat(run->edge),
                          .high = capsule_splat(1.0f - run->edge)};
}

// The ways of four pixels of a run from its first pixel, beside the line and along it. The first of them is its pixel
// `made`
typedef struct
{
    CapsuleFloats beside;
    CapsuleFloats along;
} CapsuleWays;

EMBED_INLINE CapsuleWays capsule_ways(float beside_step, float along_step, embed_u32 made)
{
    const CapsuleFloats steps = {0.0f, 1.0f, 2.0f, 3.0f};
    const CapsuleFloats step = capsule_splat((float)made) + steps;
    return (CapsuleWays){step * capsule_splat(beside_step), step * capsule_splat(along_step)};
}

// The shares of the four pixels of a run at the ways `ways`. The first of them is the pixel `at` of the row
EMBED_INLINE CapsuleInts capsule_shares(const CapsuleRow *row, const CapsuleFours *run, const CapsuleWays *ways,
                                        embed_u32 at)
{
    const CapsuleFloats beside = run->beside + ways->beside;
    const CapsuleFloats way = ways->along;
    const CapsuleFloats over =
        capsule_lanes_most(capsule_lanes_most(run->before - way, run->past + way), capsule_splat(0.0f));
    const CapsuleFloats distance = __builtin_elementwise_sqrt((beside * beside) + (over * over));
    // Past the first and the last share the float stays at a half, away from each edge. It is off by less than a
    // half there, and thus the share is right
    const CapsuleFloats free = ((run->reach - distance) * capsule_splat(256.0f)) + capsule_splat(0.5f);
    const CapsuleFloats held =
        capsule_lanes_least(capsule_lanes_most(free, capsule_splat(0.5f)), capsule_splat(256.5f));
    // a lane lies from 0.5 to 256.5, and the cast takes its whole part
    CapsuleInts shares = (CapsuleInts){(embed_i32)held[0], (embed_i32)held[1], (embed_i32)held[2], (embed_i32)held[3]};
    const CapsuleFloats rest =
        held - (CapsuleFloats){(float)shares[0], (float)shares[1], (float)shares[2], (float)shares[3]};
    const CapsuleInts near = (rest < run->low) | (rest > run->high);
    // the lanes do not decide a float beside the edge of a share
    const embed_u32 checked = ((near[0] | near[1] | near[2] | near[3]) != 0) ? 4u : 0u;
    for (embed_u32 lane = 0u; lane < checked; lane += 1u)
    {
        // a share lies from 0 to 256
        shares[lane] = (near[lane] != 0) ? (embed_i32)capsule_share_checked(row, at + lane, (embed_u32)shares[lane])
                                         : shares[lane];
    }
    return shares;
}

// the pixels of a run four at a time. The run starts at the pixel `at` of the row. The answer is how many it made
static embed_u32 capsule_lanes(const CapsuleRow *row, const CapsuleRun *run, embed_u32 at, embed_u32 count)
{
    const CapsuleFours fours = capsule_fours(row->line, run);
    embed_u32 made = 0u;
    for (; (made + 4u) <= count; made += 4u)
    {
        const CapsuleWays ways = capsule_ways(run->beside_step, run->along_step, made);
        const CompositorBytes pixels = capsule_covered(row->color, capsule_shares(row, &fours, &ways, at + made));
        *(CapsuleBytesRaw *)(row->pixels + at + made) = pixels;
    }
    return made;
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
    capsule_row_made(&row, lanes);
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
// the fours of a row of a tile
#define CAPSULE_TILE_FOURS (COMPOSITOR_TILE / 4u)

// the smaller and the larger of two doubles that are numbers
EMBED_INLINE double capsule_lower(double one, double other)
{
    return (one < other) ? one : other;
}

EMBED_INLINE double capsule_higher(double one, double other)
{
    return (one > other) ? one : other;
}

// The capsule over the deep pixels of its part of the tile, four pixels at a time. Each four starts at a column of the
// tile that is a multiple of four, and thus none passes the row of the tile. A pixel past the capsule has a share of 0,
// and the blend of it keeps the deep pixel as it is.
//
// The parts of the distance change by one step from a row to the next. Thus the numbers of the capsule come once, and a
// row takes three products. The columns that a row reaches are pixels from the first four. They come from
// the part of the line within its reach, as capsule_span has it. They can go past the reach by a pixel, and no less
static void capsule_deep_drawn(const CompositorDrawCfg *args, const CapsuleLine *line, embed_u32 color)
{
    // the part lies inside the tile: no column here is negative, and each is below COMPOSITOR_TILE
    const embed_u32 from_four = (embed_u32)(args->left - args->rect.x) & ~3u;
    const embed_u32 fours = (((embed_u32)(args->right - args->rect.x) - from_four) / 4u) + 1u;
    const embed_i32 column = args->rect.x + (embed_i32)from_four;
    CapsuleRow row = {
        .line = line, .x = ((embed_i64)column * CAPSULE_PIXEL) + CAPSULE_HALF, .count = fours * 4u, .color = color};
    CapsuleWays ways[CAPSULE_TILE_FOURS];
    for (embed_u32 four = 0u; four < fours; four += 1u)
    {
        ways[four] = capsule_ways((float)line->unit_y, (float)line->unit_x, four * 4u);
    }
    // a place of a capsule is a whole number below 2^33, which a double holds
    const double pixel = 1.0 / (double)CAPSULE_PIXEL;
    const double x = (double)(row.x - line->from_x) * pixel;
    const double reach = (double)line->reach * pixel;
    const double down = arith_abs((double)line->way_y) * pixel;
    const double across = arith_abs((double)line->way_x) * pixel;
    const double rises = (line->way_y < 0) ? -1.0 : 1.0;
    const double sideways = (line->way_x < 0) ? -1.0 : 1.0;
    // a flat line has each of its columns on a row
    const double flat = (line->way_y == 0) ? across : 0.0;
    const double first_x = 0.5 - x;
    const double last_four = (double)(fours * 4u) - 1.0;
    const float edge = (line->reach_pixels + (float)(2u * row.count)) * CAPSULE_OFF;
    CapsuleFours run = {
        .reach = capsule_splat(line->reach_pixels), .low = capsule_splat(edge), .high = capsule_splat(1.0f - edge)};
    embed_u64 *deep = compositor_place(args, column, args->top).deep;
    for (embed_i32 at_row = args->top; at_row <= args->bottom; at_row += 1)
    {
        row.y = ((embed_i64)at_row * CAPSULE_PIXEL) + CAPSULE_HALF;
        const double y = (double)(row.y - line->from_y) * pixel;
        const double start = capsule_higher((y * rises) - reach, 0.0);
        const double end = capsule_lower((y * rises) + reach, down);
        const double near = capsule_higher((start * line->slope) - 0.5, 0.0);
        const double past = capsule_lower((end * line->slope) + flat + 0.5, across);
        const double left = first_x + capsule_lower(near * sideways, past * sideways) - reach;
        const double right = first_x + capsule_higher(near * sideways, past * sideways) + reach;
        // each kept place lies from 0 to the last column of the fours
        const embed_u32 first = (embed_u32)(embed_i32)capsule_lower(capsule_higher(left, 0.0), last_four) / 4u;
        const embed_u32 last = (embed_u32)(embed_i32)capsule_lower(capsule_higher(right, 0.0), last_four) / 4u;
        const double along = (x * line->unit_x) + (y * line->unit_y);
        run.beside = capsule_splat((float)((x * line->unit_y) - (y * line->unit_x)));
        run.before = capsule_splat((float)-along);
        run.past = capsule_splat((float)(along - line->pixels));
        // a row past the reach of the line has no four
        const embed_u32 after = (start > end) ? first : (last + 1u);
        for (embed_u32 four = first; four < after; four += 1u)
        {
            embed_u64 *const place = deep + (four * 4u);
            const CompositorBytes pixels = capsule_covered(color, capsule_shares(&row, &run, &ways[four], four * 4u));
            CompositorDeeps low = *(const CapsuleDeepsRaw *)place;
            CompositorDeeps high = *(const CapsuleDeepsRaw *)(place + 2u);
            low = compositor_deep_two(low,
                                      (CompositorPair){pixels[0], pixels[1], pixels[2], pixels[3], pixels[4], pixels[5],
                                                       pixels[6], pixels[7]},
                                      COMPOSITOR_NORMAL);
            high = compositor_deep_two(high,
                                       (CompositorPair){pixels[8], pixels[9], pixels[10], pixels[11], pixels[12],
                                                        pixels[13], pixels[14], pixels[15]},
                                       COMPOSITOR_NORMAL);
            *(CapsuleDeepsRaw *)place = low;
            *(CapsuleDeepsRaw *)(place + 2u) = high;
        }
        deep += args->stride;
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
    if ((args->deep != EMBED_NULL) && (args->stride == COMPOSITOR_TILE) && (line.edge < 0.5f))
    {
        capsule_deep_drawn(args, &line, command->color);
        return;
    }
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
        // the part lies inside the tile: its row is a tile's at most, and no place here is negative
        const embed_u32 count = (embed_u32)(last - first + 1);
        capsule_row_made(&(CapsuleRow){.line = &line,
                                       .x = ((embed_i64)first * CAPSULE_PIXEL) + CAPSULE_HALF,
                                       .y = y,
                                       .count = count,
                                       .color = command->color,
                                       .pixels = colors},
                         1);
        const CompositorPlace place = compositor_place(args, first, row);
        compositor_place_row(&place, &(CompositorBlendCfg){.source = colors,
                                                           .count = count,
                                                           .light = COMPOSITOR_LIGHT_NONE,
                                                           .dark = COMPOSITOR_DARK_NONE,
                                                           .mode = COMPOSITOR_NORMAL});
    }
}
