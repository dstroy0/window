// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// compositor_capsule.c: the line with round ends, as the round pen draws one. The share of a pixel is the distance
// from its middle to the edge of the capsule, from 0 to 1. Thus the edge is smooth at each place in 16.16.
//
// The share s of a pixel, from 0 to 256, is the greatest one whose threshold holds the distance. Each number here is
// whole, and each share is exact.
//
// A row of a capsule has three sections: the pixels beside its line, and those past each end. Beside the line, the
// distance changes by one step a pixel, and lanes work the shares out with adds alone. The step has a round, and thus
// a distance can lie too near to a threshold for the lanes to decide. The compare of whole squares then decides it.
//
// Past an end, the square of the distance is a whole number. Eight compares of it with the squares of thresholds find
// the share. No pixel takes a root, and no compare there has a branch
#include "base/fparith/fparith_exact.h"
#include "compositor_internal.h"

// a pixel and its half in units of 1/65536 of a pixel, and the units between the thresholds of two shares
#define CAPSULE_PIXEL 65536LL
#define CAPSULE_HALF 32768LL
#define CAPSULE_STEP_BITS 8u
#define CAPSULE_SHARES 256
// the pixels that a run of the lanes has at most, which is a row of a tile
#define CAPSULE_RUN COMPOSITOR_TILE
// the shares that the lanes can put past a row
#define CAPSULE_ROOM 3u
// The most bits of a distance past a unit, and the bits that a distance of the lanes stays inside. Thus the difference
// of two of them fits 32 bits
#define CAPSULE_FINE_MOST 14u
#define CAPSULE_LANE_BITS 30u
// the bits of the inverse and of the slope of a line
#define CAPSULE_INVERSE 46u
#define CAPSULE_SLOPE 31u

// A capsule: its first end, and the way to its second end with its squared length, in units. `reach` is the radius plus
// half a pixel. `far` is the threshold of the share 1.
//
// Then comes the way as a unit in 2.30, for the lanes. A distance of the lanes has `fine` bits past a unit, and `step`
// is its change from a pixel to the next one.
//
// `inverse` is 2 to the power CAPSULE_INVERSE over the size of the way across, rounded down. `slope` is the size of the
// way across over that of the way down, with CAPSULE_SLOPE bits below the point, rounded down. Each is 0 for a way of 0
typedef struct
{
    embed_i64 from_x;
    embed_i64 from_y;
    embed_i64 way_x;
    embed_i64 way_y;
    embed_i64 reach;
    embed_i64 far;
    embed_i64 length;
    embed_i64 unit[2];
    unsigned int fine;
    embed_i64 step;
    embed_i64 inverse;
    embed_i64 slope;
} CapsuleLine;

// A row of a capsule: the middle of its first pixel, in units from the first end of the line. Then comes the count of
// its pixels
typedef struct
{
    const CapsuleLine *line;
    embed_i64 x;
    embed_i64 y;
    embed_u32 count;
} CapsuleRow;

// the capsule from `from` to `to`, each a place across and down, with the radius `radius`, all in units
static CapsuleLine capsule_line(const embed_i64 from[2], const embed_i64 to[2], embed_i64 radius)
{
    CapsuleLine line = {.from_x = from[0], .from_y = from[1], .way_x = to[0] - from[0], .way_y = to[1] - from[1]};
    line.reach = radius + CAPSULE_HALF;
    // the threshold of the share s is the reach less (2 s - 1) / 512 of a pixel
    line.far = line.reach - (1LL << (CAPSULE_STEP_BITS - 1u));
    // a side of the box is 32767 pixels at most, and the two squares fit 63 bits
    line.length = (line.way_x * line.way_x) + (line.way_y * line.way_y);
    (void)fparith_unit(line.way_x, line.way_y, line.unit, FPARITH_NEAREST);
    // the distances of a row lie inside two reaches and the run
    const embed_i64 most = (2LL * line.reach) + ((embed_i64)(CAPSULE_RUN + 2u) * CAPSULE_PIXEL);
    while ((line.fine < CAPSULE_FINE_MOST) && ((most << (line.fine + 1u)) < (1LL << CAPSULE_LANE_BITS)))
    {
        line.fine += 1u;
    }
    // the unit in 2.30 times a pixel has 46 bits below the point
    line.step = fparith_scaled(line.unit[1], CAPSULE_PIXEL, 30u - line.fine, FPARITH_NEAREST);
    const embed_i64 across = (line.way_x < 0) ? -line.way_x : line.way_x;
    const embed_i64 down = (line.way_y < 0) ? -line.way_y : line.way_y;
    line.inverse = (across != 0) ? ((1LL << CAPSULE_INVERSE) / across) : 0;
    // a side is below 2^31
    line.slope = (down != 0) ? ((across << CAPSULE_SLOPE) / down) : 0;
    return line;
}

// the threshold of the share `share`, which is below 0 where no distance has the share
EMBED_INLINE embed_i64 capsule_threshold(const CapsuleLine *line, embed_i32 share)
{
    return line->far - ((embed_i64)(share - 1) * (1LL << CAPSULE_STEP_BITS));
}

// 1 where the pixel `x`, `y` beside the line lies within the threshold of the share `share`. The cross product is the
// distance times the length of the line, and the compare takes the squares of the two sides
static int capsule_holds(const CapsuleLine *line, embed_i64 x, embed_i64 y, embed_i32 share)
{
    const embed_i64 most = capsule_threshold(line, share);
    const FparithExact cross = fparith_exact_sum(fparith_exact_product(x, line->way_y),
                                                 fparith_exact_minus(fparith_exact_product(y, line->way_x)));
    // a threshold is below 2^31 and a length below 2^32, and thus their product is below 2^63
    if ((most < 0) || (cross.high != 0ULL) || ((cross.low >> 63u) != 0ULL))
    {
        return 0;
    }
    const FparithExact square = fparith_exact_product((embed_i64)cross.low, (embed_i64)cross.low);
    return !fparith_exact_less(fparith_exact_product(most * most, line->length), square);
}

// the share of the pixel `x`, `y` beside the line, from a share `near` it
static embed_i32 capsule_share_checked(const CapsuleLine *line, embed_i64 x, embed_i64 y, embed_i32 near)
{
    embed_i32 share = near;
    while ((share < CAPSULE_SHARES) && capsule_holds(line, x, y, share + 1))
    {
        share += 1;
    }
    while ((share > 0) && !capsule_holds(line, x, y, share))
    {
        share -= 1;
    }
    return share;
}

// the share of the pixel `x`, `y` beside the line, by the compares of whole squares alone
static embed_i32 capsule_share_beside(const CapsuleLine *line, embed_i64 x, embed_i64 y)
{
    if (capsule_holds(line, x, y, CAPSULE_SHARES))
    {
        return CAPSULE_SHARES;
    }
    embed_i32 share = 0;
    for (embed_i32 bit = CAPSULE_SHARES / 2; bit != 0; bit /= 2)
    {
        share += capsule_holds(line, x, y, share + bit) ? bit : 0;
    }
    return share;
}

// All ones where `value` is below 0, else 0. A shift of a number below 0 keeps its sign
EMBED_INLINE embed_i64 capsule_below(embed_i64 value)
{
    return value >> 63u;
}

// The share of a pixel whose distance has the square `square`, for one between the thresholds of the shares 0 and 256.
// `held` is the least threshold that holds the distance. Each step tries one below it, by half the shares that the step
// before tried. The sign of a difference is the mask of its choice, and no step has a branch
EMBED_INLINE embed_i32 capsule_share_between(embed_i64 far, embed_i64 square)
{
    const embed_i64 whole = far + (1LL << CAPSULE_STEP_BITS);
    embed_i64 held = whole;
    for (embed_i64 by = (1LL << CAPSULE_STEP_BITS) * (CAPSULE_SHARES / 2); by != (1LL << (CAPSULE_STEP_BITS - 1u));
         by >>= 1u)
    {
        const embed_i64 tried = held - by;
        // a threshold below 0 holds no distance, and neither does one whose square is below that of the distance
        held = tried + (by & capsule_below(tried | ((tried * tried) - square)));
    }
    // the thresholds of two shares are 2^CAPSULE_STEP_BITS apart, and a share is from 0 to 256
    return (embed_i32)((whole - held) >> CAPSULE_STEP_BITS);
}

// The shares of the pixels `from` up to `to` of the row, which lie past the end of the line at `end_x`, `end_y` from
// its first end. The pixels that the capsule does not touch lie at the two sides, and then those with a part of it. The
// whole ones are between them
static void capsule_end_shares(const CapsuleRow *row, embed_u32 from, embed_u32 to, const embed_i64 end[2],
                               embed_i32 *shares)
{
    if (from >= to)
    {
        return;
    }
    const embed_i64 far = row->line->far;
    const embed_i64 core = capsule_threshold(row->line, CAPSULE_SHARES);
    const embed_i64 y = row->y - end[1];
    // the squares of the thresholds less that of the way down. Each is below 0 where no pixel of the row comes as near
    const embed_i64 down = ((y > far) || (y < -far)) ? ((far * far) + 1) : (y * y);
    const embed_i64 touched = (far * far) - down;
    const embed_i64 whole = (core >= 0) ? ((core * core) - down) : -1;
    embed_i64 x = (row->x - end[0]) + ((embed_i64)from * CAPSULE_PIXEL);
    for (embed_u32 at = from; at < to; at += 1u)
    {
        // a pixel past the reach across counts as one at the reach and a unit, whose square fits
        const embed_i64 size = (x < 0) ? -x : x;
        const embed_i64 kept = (size > far) ? (far + 1) : size;
        const embed_i64 square = kept * kept;
        const int outside = square > touched;
        const int inside = square <= whole;
        shares[at] = (outside || inside) ? (inside ? CAPSULE_SHARES : 0) : capsule_share_between(far, square + down);
        x += CAPSULE_PIXEL;
    }
}

// The distances of a run of the lanes, from its first pixel. `first` is the distance there, and `step` the change to
// the next pixel. `off` is the most that a distance of the run is off
typedef struct
{
    embed_i32 first;
    embed_i32 step;
    embed_i32 off;
} CapsuleRun;

// The run of the lanes over the `count` pixels from the pixel `from` of the row. The answer is 0 where a distance of it
// does not fit the lanes, and 1 for a run
static int capsule_run(const CapsuleRow *row, embed_u32 from, embed_u32 count, CapsuleRun *run)
{
    const CapsuleLine *const line = row->line;
    const embed_i64 x = row->x + ((embed_i64)from * CAPSULE_PIXEL);
    const unsigned int down = 30u - line->fine;
    const embed_i64 first = fparith_cross(x, row->y, line->unit[0], line->unit[1], down, FPARITH_NEAREST);
    const embed_i64 last = first + (line->step * (embed_i64)(count - 1u));
    const embed_i64 most = 1LL << CAPSULE_LANE_BITS;
    if ((first <= -most) || (first >= most) || (last <= -most) || (last >= most))
    {
        return 0;
    }
    // A side of the unit is off by less than 2^-30. Thus the first distance is off by less than its two sides over
    // 2^30 and a round, and each step by less than one
    const embed_i64 sides = ((x < 0) ? -x : x) + ((row->y < 0) ? -row->y : row->y);
    const embed_i64 off = (sides >> down) + 2LL + (embed_i64)count;
    if (off >= (1LL << (CAPSULE_STEP_BITS + line->fine - 1u)))
    {
        return 0;
    }
    // the compares above keep each of the three inside 31 bits
    *run = (CapsuleRun){(embed_i32)first, (embed_i32)line->step, (embed_i32)off};
    return 1;
}

#if COMPOSITOR_VECTOR
// four whole numbers
typedef embed_i32 CapsuleInts EMBED_VECTOR(16);
// the forms of the lanes at any address, for a load and a store
EMBED_RAW_TYPE(CapsuleInts, CapsuleIntsRaw);
EMBED_RAW_TYPE(CompositorBytes, CapsuleBytesRaw);
EMBED_RAW_TYPE(CompositorDeeps, CapsuleDeepsRaw);

// each lane of `one` where the lane of `mask` is all ones, else the lane of `other`
EMBED_INLINE CapsuleInts capsule_picked(CapsuleInts mask, CapsuleInts one, CapsuleInts other)
{
    return (one & mask) | (other & ~mask);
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

// The shares of a run four pixels at a time, from the pixel `from` of the row. The last four can go up to three pixels
// past the run, and `shares` has room for them
static void capsule_lanes(const CapsuleRow *row, const CapsuleRun *run, embed_u32 from, embed_u32 count,
                          embed_i32 *shares)
{
    const CapsuleLine *const line = row->line;
    const unsigned int bits = CAPSULE_STEP_BITS + line->fine;
    // the threshold of the share 1 in the parts of the lanes, which the bits of `fine` keep below 2^30
    const embed_i32 far = (embed_i32)(line->far << line->fine);
    const embed_i32 mask = (embed_i32)((1LL << bits) - 1LL);
    const CapsuleInts zero = {0, 0, 0, 0};
    const CapsuleInts most = zero + CAPSULE_SHARES;
    CapsuleInts distance = {run->first, run->first + run->step, run->first + (2 * run->step),
                            run->first + (3 * run->step)};
    for (embed_u32 made = 0u; made < count; made += 4u)
    {
        // a compare gives all ones in a lane where it holds
        const CapsuleInts left = far - capsule_picked(distance < 0, -distance, distance);
        // the shift of a number below 0 goes toward the lower one
        const CapsuleInts raw = (left >> (embed_i32)bits) + 1;
        const CapsuleInts low = capsule_picked(raw < 0, zero, raw);
        CapsuleInts share = capsule_picked(low > CAPSULE_SHARES, most, low);
        const CapsuleInts rest = left & mask;
        const CapsuleInts near =
            ((rest < run->off) | (rest > (mask - run->off))) & (raw >= 0) & (raw <= (CAPSULE_SHARES + 1));
        // the lanes do not decide a distance beside a threshold
        const embed_u32 checked = ((near[0] | near[1] | near[2] | near[3]) != 0) ? 4u : 0u;
        for (embed_u32 lane = 0u; lane < checked; lane += 1u)
        {
            const embed_i64 x = row->x + ((embed_i64)(from + made + lane) * CAPSULE_PIXEL);
            share[lane] = (near[lane] != 0) ? capsule_share_checked(line, x, row->y, share[lane]) : share[lane];
        }
        *(CapsuleIntsRaw *)(shares + from + made) = share;
        distance += 4 * run->step;
    }
}
#endif

// The shares of the pixels `from` up to `to` of the row, which lie beside the line. They go in lanes where `lanes` is 1
static void capsule_beside_shares(const CapsuleRow *row, embed_u32 from, embed_u32 to, int lanes, embed_i32 *shares)
{
    CapsuleRun run = {0};
#if COMPOSITOR_VECTOR
    if (lanes && (from < to) && capsule_run(row, from, to - from, &run))
    {
        capsule_lanes(row, &run, from, to - from, shares);
        return;
    }
#else
    (void)run;
#endif
    for (embed_u32 at = from; at < to; at += 1u)
    {
        const embed_i64 x = row->x + ((embed_i64)at * CAPSULE_PIXEL);
        // the share of the pixel before is near the share of this one
        shares[at] = (lanes && (at > from)) ? capsule_share_checked(row->line, x, row->y, shares[at - 1u])
                                            : capsule_share_beside(row->line, x, row->y);
    }
}

// The pixels of a row in `part` of the way across, of the size `size` for each: the quotient of the two rounded up,
// kept from 0 to `most`. `inverse` is that of the line
EMBED_INLINE embed_u32 capsule_pixels(embed_i64 part, embed_i64 size, embed_i64 inverse, embed_u32 most)
{
    if (part <= 0)
    {
        return 0u;
    }
    if (part > ((embed_i64)most * size))
    {
        return most;
    }
    // The part is 64 sizes at most, and its product with the inverse fits 53 bits. The inverse has its last part cut.
    // Thus the quotient is right or one below
    const embed_i64 under = ((part - 1) * inverse) >> CAPSULE_INVERSE;
    const embed_i64 pixels = under + 1 + (embed_i64)(((under + 1) * size) <= (part - 1));
    // the count is `most` at most
    return (embed_u32)pixels;
}

// The shares of the row into `shares`, which has room for its pixels and CAPSULE_ROOM more. The count is CAPSULE_RUN at
// most
static void capsule_shares(const CapsuleRow *row, int lanes, embed_i32 *shares)
{
    const CapsuleLine *const line = row->line;
    const embed_i64 way_x = line->way_x;
    // The place of a pixel along the line is the dot product of its way from the first end with the line. Each way is a
    // whole count of pixels and a rest that each pixel of the row has. Thus the place is `along` pixels and `rest`, and
    // each of the two fits 64 bits. A shift of a number below 0 goes toward the lower one
    const embed_i64 along = ((row->x >> 16u) * way_x) + ((row->y >> 16u) * line->way_y);
    const embed_i64 rest = ((row->x & (CAPSULE_PIXEL - 1)) * way_x) + ((row->y & (CAPSULE_PIXEL - 1)) * line->way_y);
    // a pixel lies past the first end where `along` is below `first`, and past the second where it is at `last` or more
    const embed_i64 first = (-rest >> 16u) + 1;
    const embed_i64 last = -((rest - line->length) >> 16u);
    const embed_i64 start[2] = {0, 0};
    const embed_i64 stop[2] = {way_x, line->way_y};
    const embed_i64 size = (way_x < 0) ? -way_x : way_x;
    const embed_u32 count = row->count;
    // the pixels up to the line, and then those up to its end. A line with no way across has one section in the row
    embed_u32 near = (along < first) ? count : 0u;
    embed_u32 past = (along < last) ? count : 0u;
    if (way_x > 0)
    {
        near = capsule_pixels(first - along, size, line->inverse, count);
        past = capsule_pixels(last - along, size, line->inverse, count);
    }
    if (way_x < 0)
    {
        // the row comes from the second end, and `along` falls
        near = capsule_pixels((along - last) + 1, size, line->inverse, count);
        past = capsule_pixels((along - first) + 1, size, line->inverse, count);
    }
    // the lanes can go past their section, and thus the section after it comes later
    capsule_end_shares(row, 0u, near, (way_x < 0) ? stop : start, shares);
    capsule_beside_shares(row, near, past, lanes, shares);
    capsule_end_shares(row, past, count, (way_x < 0) ? start : stop, shares);
}

// the pixels of the row, each `color` times its share
static void capsule_row_made(const CapsuleRow *row, int lanes, embed_u32 color, embed_u32 *pixels)
{
    for (embed_u32 at = 0u; at < row->count; at += CAPSULE_RUN)
    {
        const embed_u32 left = row->count - at;
        const CapsuleRow run = {.line = row->line,
                                .x = row->x + ((embed_i64)at * CAPSULE_PIXEL),
                                .y = row->y,
                                .count = (left < CAPSULE_RUN) ? left : CAPSULE_RUN};
        embed_i32 shares[CAPSULE_RUN + CAPSULE_ROOM];
        capsule_shares(&run, lanes, shares);
        embed_u32 made = 0u;
#if COMPOSITOR_VECTOR
        for (; lanes && ((made + 4u) <= run.count); made += 4u)
        {
            *(CapsuleBytesRaw *)(pixels + at + made) = capsule_covered(color, *(const CapsuleIntsRaw *)(shares + made));
        }
#endif
        for (; made < run.count; made += 1u)
        {
            // a share lies from 0 to 256
            pixels[at + made] = compositor_covered(color, (embed_u32)shares[made]);
        }
    }
}

// the row of the call, in lanes where `lanes` is 1
static void capsule_row_given(const CompositorCapsuleRowCfg *args, int lanes)
{
    const embed_i64 from[2] = {args->from_x, args->from_y};
    const embed_i64 to[2] = {args->to_x, args->to_y};
    const CapsuleLine line = capsule_line(from, to, args->radius);
    const CapsuleRow row = {
        .line = &line, .x = args->x - line.from_x, .y = args->y - line.from_y, .count = args->count};
    capsule_row_made(&row, lanes, args->color, args->pixels);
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
    // A part of the way down times the slope fits 62 bits. The slope has its last part cut, and its product is less
    // than a unit below the exact one. Thus the part across goes out past it at each side
    const embed_i64 first = (start * line->slope) >> CAPSULE_SLOPE;
    const embed_i64 past = ((end * line->slope) >> CAPSULE_SLOPE) + 2;
    const embed_i64 last = ((end < down) && (past < across)) ? past : across;
    const embed_i64 left = line->from_x + ((line->way_x < 0) ? -last : first) - line->reach;
    const embed_i64 right = line->from_x + ((line->way_x < 0) ? -first : last) + line->reach;
    // A shift of a number below 0 goes toward the lower one. The columns are the pixels whose middles lie in the part,
    // and a place of a capsule lies inside 32767 pixels
    span[0] = (embed_i32)((left - CAPSULE_HALF + CAPSULE_PIXEL - 1) >> 16u);
    span[1] = (embed_i32)((right - CAPSULE_HALF) >> 16u);
    return 1;
}

#if COMPOSITOR_VECTOR
// The `count` pixels of `color` by their shares over the deep pixels at `deep`, four at a time. A pixel with a share of
// 0 keeps the deep pixel as it is
static void capsule_deep_blended(embed_u64 *deep, embed_u32 color, const embed_i32 *shares, embed_u32 count)
{
    for (embed_u32 at = 0u; at < count; at += 4u)
    {
        embed_u64 *const place = deep + at;
        const CompositorBytes pixels = capsule_covered(color, *(const CapsuleIntsRaw *)(shares + at));
        CompositorDeeps low = *(const CapsuleDeepsRaw *)place;
        CompositorDeeps high = *(const CapsuleDeepsRaw *)(place + 2u);
        low = compositor_deep_two(
            low,
            (CompositorPair){pixels[0], pixels[1], pixels[2], pixels[3], pixels[4], pixels[5], pixels[6], pixels[7]},
            COMPOSITOR_NORMAL);
        high = compositor_deep_two(high,
                                   (CompositorPair){pixels[8], pixels[9], pixels[10], pixels[11], pixels[12],
                                                    pixels[13], pixels[14], pixels[15]},
                                   COMPOSITOR_NORMAL);
        *(CapsuleDeepsRaw *)place = low;
        *(CapsuleDeepsRaw *)(place + 2u) = high;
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
#if COMPOSITOR_VECTOR
    // a row of a deep tile is a tile wide, also where the surface ends before it does
    const int fours = (args->deep != EMBED_NULL) && (args->stride == COMPOSITOR_TILE);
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
        const CapsuleRow pixels = {.line = &line,
                                   .x = (((embed_i64)first * CAPSULE_PIXEL) + CAPSULE_HALF) - line.from_x,
                                   .y = y - line.from_y,
                                   .count = count};
#if COMPOSITOR_VECTOR
        if (fours)
        {
            // Each four starts at a column of the tile that is a multiple of four, and thus none passes the row of the
            // tile. The pixels of the first four before the row and of the last one after it have a share of 0
            embed_i32 shares[CAPSULE_RUN + 8u];
            const embed_u32 before = (embed_u32)(first - args->rect.x) & 3u;
            const CapsuleInts zero = {0, 0, 0, 0};
            *(CapsuleIntsRaw *)shares = zero;
            capsule_shares(&pixels, 1, shares + before);
            *(CapsuleIntsRaw *)(shares + before + count) = zero;
            capsule_deep_blended(compositor_place(args, first - (embed_i32)before, row).deep, command->color, shares,
                                 (before + count + 3u) & ~3u);
            continue;
        }
#endif
        embed_u32 colors[COMPOSITOR_TILE];
        capsule_row_made(&pixels, 1, command->color, colors);
        const CompositorPlace place = compositor_place(args, first, row);
        compositor_place_row(&place, &(CompositorBlendCfg){.source = colors,
                                                           .count = count,
                                                           .light = COMPOSITOR_LIGHT_NONE,
                                                           .dark = COMPOSITOR_DARK_NONE,
                                                           .mode = COMPOSITOR_NORMAL});
    }
}
