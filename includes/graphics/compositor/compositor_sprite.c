// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// compositor_sprite.c: the rectangle of an image through a matrix of 2 by 2, thus with a scale, a mirror and a turn.
// The record keeps the matrix, and a triangle keeps its corners, each as a whole number that the caller gave. The draw
// works out the way back from a pixel to its texel from those. Each pixel of the box goes back by its middle, and a
// pixel whose texel lies outside the reach stays clear.
//
// The place of a texel has 32 bits after the point. Its three parts are the place of the first pixel, and the ways of a
// pixel across and down. Each part is a quotient of whole numbers, rounded up once. Thus a place is never below the
// exact one, and it is less than 2^-16 of a texel above it. A pixel whose middle lies on the border of two texels keeps
// the texel that the border belongs to.
//
// The nearest filter takes the texel under the middle. The linear filter blends the four texels about it. A reach past
// the rectangle repeats the rectangle.
//
// The draw goes a row at a time. Along a row, each place in the image only grows or only falls. Thus the pixels inside
// the reach are one run, and a division of whole numbers gives each of its ends. Inside the run no pixel tests the
// reach.
//
// A triangle of a mesh is a sprite whose matrix comes from its three corners. Its three sides cut the run of a row in
// place of the reach, by whole numbers. A texel past the rectangle is the texel at its edge
#include "base/exact_types/integers/exact_integer.h"
#include "compositor_internal.h"

// the last pixel of a surface that a box can reach, in 16.16. Thus the side of a box in 16.16 fits an int
#define SPRITE_REACH COMPOSITOR_FIXED(32766)

// the most texels that a sprite covers along a side, in 16.16
#define SPRITE_TEXELS (16777216LL * 65536LL)

// the most of a place of a side of a sprite in 16.16, far past each surface. A sum of a few of them fits 64 bits
#define SPRITE_FAR (1LL << 55u)

// the most of a number of the matrix of a sprite in 16.16
#define SPRITE_SCALE 2147483647LL

// the bits of the place of a texel after the point, and the half of a texel
#define SPRITE_TEXEL_SHIFT 32u
#define SPRITE_TEXEL_HALF (1ULL << 31u)

// 1 where the handle `handle` names an image with the sides of `image`, or where nothing reads it
static int sprite_companion(const Compositor *compositor, const CompositorImage *image, int used, embed_u32 handle)
{
    return !used ||
           ((handle < COMPOSITOR_IMAGES) && (compositor->image[handle].pixels != EMBED_NULL) &&
            (compositor->image[handle].width == image->width) && (compositor->image[handle].height == image->height));
}

// `value` in 16.16 kept from the pixel before the surface to SPRITE_REACH
static embed_i32 sprite_place(embed_i64 value)
{
    const embed_i64 before = -65536LL;
    const embed_i64 raised = (value < before) ? before : value;
    // the kept value fits an int
    return (embed_i32)((raised > SPRITE_REACH) ? SPRITE_REACH : raised);
}

// A whole number of 128 bits with a sign, its low half first, as the complement of two
typedef struct
{
    embed_u64 low;
    embed_u64 high;
} SpriteWide;

// the product of `one` and `other`, which always fits, through the product of export
static SpriteWide sprite_wide(embed_i64 one, embed_i64 other)
{
    // a magnitude of a value of 64 bits fits a word without a sign
    const embed_u64 left = (one < 0) ? (0ULL - (embed_u64)one) : (embed_u64)one;
    const embed_u64 right = (other < 0) ? (0ULL - (embed_u64)other) : (embed_u64)other;
    const embed_u32 factor[2][2] = {{(embed_u32)left, (embed_u32)(left >> 32u)},
                                    {(embed_u32)right, (embed_u32)(right >> 32u)}};
    embed_u32 limb[4];
    limbs_long_product(limb, factor[0], 2u, factor[1], 2u);
    const SpriteWide whole = {((embed_u64)limb[1] << 32u) | limb[0], ((embed_u64)limb[3] << 32u) | limb[2]};
    return ((one < 0) == (other < 0))
               ? whole
               : (SpriteWide){0ULL - whole.low, ~whole.high + ((whole.low == 0ULL) ? 1ULL : 0ULL)};
}

// the product of two numbers in 16.16, rounded down, and kept inside SPRITE_FAR
static embed_i64 sprite_times(embed_i64 one, embed_i64 other)
{
    const SpriteWide product = sprite_wide(one, other);
    // a product fits 64 bits with a sign where each bit of its high half is the top bit of its low half
    if (product.high != (0ULL - (product.low >> 63u)))
    {
        return ((one < 0) != (other < 0)) ? -SPRITE_FAR : SPRITE_FAR;
    }
    // The cast keeps the bits of the product. A shift of a number below 0 goes toward the lower one, and 63 bits less
    // 16 lie inside SPRITE_FAR
    return (embed_i64)product.low >> 16u;
}

// the sum of `one` and `other`, which fits
static SpriteWide sprite_wide_sum(SpriteWide one, SpriteWide other)
{
    const embed_u64 low = one.low + other.low;
    return (SpriteWide){low, one.high + other.high + ((low < one.low) ? 1ULL : 0ULL)};
}

// `one` times 2 to the power `bits`, from 1 to 63, which fits
static SpriteWide sprite_wide_raised(SpriteWide one, unsigned int bits)
{
    return (SpriteWide){one.low << bits, (one.high << bits) | (one.low >> (64u - bits))};
}

// The quotient of `part` and `whole` rounded up, its low 64 bits. `whole` is above 0 and below 2^63. `high` takes the
// high 64 bits where it is not EMBED_NULL
static embed_u64 sprite_wide_quotient(SpriteWide part, embed_i64 whole, embed_u64 *high)
{
    const embed_u64 divisor = (embed_u64)whole;
    const int below = (part.high >> 63u) != 0ULL;
    // Up is toward 0 for a number below 0. A number above 0 takes the divisor less 1 on first
    const SpriteWide size = below ? (SpriteWide){0ULL - part.low, ~part.high + ((part.low == 0ULL) ? 1ULL : 0ULL)}
                                  : sprite_wide_sum(part, (SpriteWide){divisor - 1ULL, 0ULL});
    SpriteWide quotient = {0ULL, size.high / divisor};
    embed_u64 rest = size.high % divisor;
    if (rest == 0ULL)
    {
        quotient.low = size.low / divisor;
    }
    else
    {
        // the rest stays below the divisor, and twice it with a bit fits 64 bits
        for (unsigned int bit = 64u; bit != 0u; bit -= 1u)
        {
            rest = (rest << 1u) | ((size.low >> (bit - 1u)) & 1ULL);
            const embed_u64 takes = (rest >= divisor) ? 1ULL : 0ULL;
            rest -= divisor * takes;
            quotient.low = (quotient.low << 1u) | takes;
        }
    }
    if (high != EMBED_NULL)
    {
        *high = below ? (~quotient.high + ((quotient.low == 0ULL) ? 1ULL : 0ULL)) : quotient.high;
    }
    return below ? (0ULL - quotient.low) : quotient.low;
}

// the words of `way` of a command where the place, the reach and the texels begin (compositor.h)
#define SPRITE_WAY_PLACE 4u
#define SPRITE_WAY_REACH 8u
#define TRIANGLE_WAY_TEXEL 6u

// the number of 64 bits `value` in the two words at `word`, its low one first
static void sprite_word_put(embed_u32 *word, embed_i64 value)
{
    // each cast takes the bits of a half
    word[0] = (embed_u32)((embed_u64)value & 0xffffffffULL);
    word[1] = (embed_u32)((embed_u64)value >> 32u);
}

// the number of 64 bits in the two words at `word`
static embed_i64 sprite_word(const embed_u32 *word)
{
    return (embed_i64)(((embed_u64)word[1] << 32u) | word[0]);
}

int compositor_sprite(const CompositorSpriteCfg *args)
{
    if ((args->image >= COMPOSITOR_IMAGES) || (args->compositor->image[args->image].pixels == EMBED_NULL) ||
        (args->mode >= COMPOSITOR_MODES) || (args->filter > COMPOSITOR_FILTER_LINEAR) || (args->source_x > 0xffffu) ||
        (args->source_y > 0xffffu) || (args->width == 0u) || (args->width > 0xffffu) || (args->height == 0u) ||
        (args->height > 0xffffu) || (args->reach_x > SPRITE_TEXELS) || (args->reach_y > SPRITE_TEXELS) ||
        !compositor_shadow_valid(args->shadow, args->cutoff, args->caster_layers))
    {
        return 0;
    }
    const CompositorImage *const image = &args->compositor->image[args->image];
    if (((args->source_x + args->width) > image->width) || ((args->source_y + args->height) > image->height) ||
        !sprite_companion(args->compositor, image, args->lit, args->normals) ||
        !sprite_companion(args->compositor, image, args->masked, args->mask))
    {
        return 0;
    }
    const embed_i64 *const matrix = args->matrix;
    for (unsigned int at = 0u; at < 4u; at += 1u)
    {
        if ((matrix[at] > SPRITE_SCALE) || (matrix[at] < -SPRITE_SCALE))
        {
            return 0;
        }
    }
    if ((args->x > SPRITE_FAR) || (args->x < -SPRITE_FAR) || (args->y > SPRITE_FAR) || (args->y < -SPRITE_FAR))
    {
        return 0;
    }
    // The ways of the two sides. The box of a parallelogram goes from the sum of the least ways to the sum of the most
    const embed_i64 side[2] = {sprite_times(matrix[0], args->reach_x), sprite_times(matrix[2], args->reach_x)};
    const embed_i64 rise[2] = {sprite_times(matrix[1], args->reach_y), sprite_times(matrix[3], args->reach_y)};
    const embed_i64 left = args->x + ((side[0] < 0) ? side[0] : 0) + ((rise[0] < 0) ? rise[0] : 0);
    const embed_i64 right = args->x + ((side[0] > 0) ? side[0] : 0) + ((rise[0] > 0) ? rise[0] : 0);
    const embed_i64 top = args->y + ((side[1] < 0) ? side[1] : 0) + ((rise[1] < 0) ? rise[1] : 0);
    const embed_i64 bottom = args->y + ((side[1] > 0) ? side[1] : 0) + ((rise[1] > 0) ? rise[1] : 0);
    // each product is below 2^62, and thus their difference fits
    const embed_i64 turn = (matrix[0] * matrix[3]) - (matrix[1] * matrix[2]);
    const int area = (turn != 0) && (args->reach_x > 0) && (args->reach_y > 0);
    if (!area || (right <= -65536LL) || (bottom <= -65536LL) || (left >= SPRITE_REACH) || (top >= SPRITE_REACH))
    {
        return 1;
    }
    const embed_i32 x = sprite_place(left);
    const embed_i32 y = sprite_place(top);
    // The places and the sides of the source fit 16 bits, and so does a handle of the normals plus 1. The mode, the
    // shadow role, the cutoff and the caster layers each fit a byte, and a number of the matrix fits an int
    CompositorCommand command = {
        .type = COMPOSITOR_SPRITE,
        .color = args->light,
        .x = x,
        .y = y,
        .width = sprite_place(right) - x,
        .height = sprite_place(bottom) - y,
        .image = args->image,
        .count = args->filter,
        .dark = args->dark & 0x00ffffffu,
        .source_x = (embed_u16)args->source_x,
        .source_y = (embed_u16)args->source_y,
        .mode = (embed_u8)args->mode,
        .normals = args->lit ? (embed_u16)(args->normals + 1u) : 0u,
        .mask = args->masked ? (args->mask + 1u) : 0u,
        .rendering = args->rendering,
        .shadow = (embed_u8)args->shadow,
        .unlit = (embed_u8)(args->unlit != 0),
        .cutoff = (embed_u8)args->cutoff,
        .caster_layers = (embed_u8)args->caster_layers,
        .source_width = (embed_u16)args->width,
        .source_height = (embed_u16)args->height,
    };
    for (unsigned int at = 0u; at < 4u; at += 1u)
    {
        // a number of the matrix has 32 bits, and the cast keeps them
        command.way[at] = (embed_u32)(embed_i32)matrix[at];
    }
    sprite_word_put(&command.way[SPRITE_WAY_PLACE], args->x);
    sprite_word_put(&command.way[SPRITE_WAY_PLACE + 2u], args->y);
    sprite_word_put(&command.way[SPRITE_WAY_REACH], args->reach_x);
    sprite_word_put(&command.way[SPRITE_WAY_REACH + 2u], args->reach_y);
    return compositor_record(args->compositor, args->surface, args->layer, &command);
}

// The most of a corner from the first pixel of a surface, in steps: 2^21 pixels. Two ways of it multiply inside 64 bits
#define TRIANGLE_FURTHEST (2097152LL * COMPOSITOR_CORNER_STEPS)

// the whole pixel at or below the place `steps`, kept from the pixel before the surface to SPRITE_REACH
static embed_i32 triangle_pixel(embed_i64 steps)
{
    // a shift of a number below 0 goes toward the lower one
    const embed_i64 pixel = steps >> 8u;
    const embed_i64 most = COMPOSITOR_PIXEL(SPRITE_REACH);
    // the kept pixel fits an int
    return (embed_i32)((pixel < -1) ? -1 : ((pixel > most) ? most : pixel));
}

int compositor_triangle(const CompositorTriangleCfg *args)
{
    if ((args->image >= COMPOSITOR_IMAGES) || (args->compositor->image[args->image].pixels == EMBED_NULL) ||
        (args->mode >= COMPOSITOR_MODES) || (args->filter > COMPOSITOR_FILTER_LINEAR) || (args->source_x > 0xffffu) ||
        (args->source_y > 0xffffu) || (args->width == 0u) || (args->width > 0xffffu) || (args->height == 0u) ||
        (args->height > 0xffffu) || !compositor_shadow_valid(args->shadow, args->cutoff, args->caster_layers))
    {
        return 0;
    }
    const CompositorImage *const image = &args->compositor->image[args->image];
    if (((args->source_x + args->width) > image->width) || ((args->source_y + args->height) > image->height) ||
        !sprite_companion(args->compositor, image, args->lit, args->normals) ||
        !sprite_companion(args->compositor, image, args->masked, args->mask))
    {
        return 0;
    }
    CompositorCorner corner[3];
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        const embed_i64 *const place = args->corners[at];
        if ((place[0] > TRIANGLE_FURTHEST) || (place[0] < -TRIANGLE_FURTHEST) || (place[1] > TRIANGLE_FURTHEST) ||
            (place[1] < -TRIANGLE_FURTHEST))
        {
            return 0;
        }
        corner[at] = (CompositorCorner){place[0], place[1]};
    }
    const embed_i64 area = compositor_side_weight(&corner[0], &corner[1], corner[2].x, corner[2].y);
    if (area == 0)
    {
        return 1;
    }
    // the corners go round the one way that the sides take
    const unsigned int order[3] = {0u, (area > 0) ? 1u : 2u, (area > 0) ? 2u : 1u};
    embed_i64 low[2] = {corner[0].x, corner[0].y};
    embed_i64 high[2] = {corner[0].x, corner[0].y};
    for (unsigned int at = 1u; at < 3u; at += 1u)
    {
        low[0] = (corner[at].x < low[0]) ? corner[at].x : low[0];
        low[1] = (corner[at].y < low[1]) ? corner[at].y : low[1];
        high[0] = (corner[at].x > high[0]) ? corner[at].x : high[0];
        high[1] = (corner[at].y > high[1]) ? corner[at].y : high[1];
    }
    const embed_i32 left = triangle_pixel(low[0]);
    const embed_i32 top = triangle_pixel(low[1]);
    // the box has each pixel that a side can touch, and a box of none records nothing
    const embed_i32 across = (triangle_pixel(high[0]) - left) + 1;
    const embed_i32 down = (triangle_pixel(high[1]) - top) + 1;
    // the fields narrow as those of a sprite do
    CompositorCommand command = {.type = COMPOSITOR_TRIANGLE,
                                 .color = args->light,
                                 .x = COMPOSITOR_FIXED(left),
                                 .y = COMPOSITOR_FIXED(top),
                                 .width = COMPOSITOR_FIXED(across),
                                 .height = COMPOSITOR_FIXED(down),
                                 .image = args->image,
                                 .count = args->filter,
                                 .dark = args->dark & 0x00ffffffu,
                                 .source_x = (embed_u16)args->source_x,
                                 .source_y = (embed_u16)args->source_y,
                                 .mode = (embed_u8)args->mode,
                                 .normals = args->lit ? (embed_u16)(args->normals + 1u) : 0u,
                                 .mask = args->masked ? (args->mask + 1u) : 0u,
                                 .rendering = args->rendering,
                                 .shadow = (embed_u8)args->shadow,
                                 .unlit = (embed_u8)(args->unlit != 0),
                                 .cutoff = (embed_u8)args->cutoff,
                                 .caster_layers = (embed_u8)args->caster_layers,
                                 .source_width = (embed_u16)args->width,
                                 .source_height = (embed_u16)args->height};
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        // A corner lies inside TRIANGLE_FURTHEST, and its way from the box fits an int in steps. Each cast to a word
        // keeps its bits
        const embed_i32 across = (embed_i32)(corner[order[at]].x - ((embed_i64)left * COMPOSITOR_CORNER_STEPS));
        const embed_i32 down = (embed_i32)(corner[order[at]].y - ((embed_i64)top * COMPOSITOR_CORNER_STEPS));
        command.way[2u * at] = (embed_u32)across;
        command.way[(2u * at) + 1u] = (embed_u32)down;
        command.way[TRIANGLE_WAY_TEXEL + (2u * at)] = (embed_u32)args->texels[order[at]][0];
        command.way[TRIANGLE_WAY_TEXEL + (2u * at) + 1u] = (embed_u32)args->texels[order[at]][1];
    }
    return compositor_record(args->compositor, args->surface, args->layer, &command);
}

// The run from `*left` to before `*past` of the row `row` cut to the pixels of the triangle `command`
static void triangle_run_cut(const CompositorCommand *command, embed_i32 row, embed_i32 *left, embed_i32 *past)
{
    const embed_i32 first = COMPOSITOR_PIXEL(command->x);
    const embed_i64 middle =
        ((embed_i64)(row - COMPOSITOR_PIXEL(command->y)) * COMPOSITOR_CORNER_STEPS) + COMPOSITOR_CORNER_HALF;
    embed_i64 span[2] = {(embed_i64)*left - first, (embed_i64)*past - first - 1};
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        // each word has the bits of an int
        const embed_u32 *const one = &command->way[2u * at];
        const embed_u32 *const other = &command->way[2u * ((at == 2u) ? 0u : (at + 1u))];
        const CompositorSide side = compositor_side(&(CompositorCorner){(embed_i32)one[0], (embed_i32)one[1]},
                                                    &(CompositorCorner){(embed_i32)other[0], (embed_i32)other[1]},
                                                    COMPOSITOR_CORNER_HALF, middle);
        compositor_side_cut(&side, span);
    }
    const int some = span[1] >= span[0];
    // a run that is not empty lies inside the run of the call
    *left = some ? (embed_i32)(first + span[0]) : *past;
    *past = some ? (embed_i32)(first + span[1] + 1) : *past;
}

// A sprite or a triangle on its way to the draw. The place of a texel on an axis of the image is a quotient over
// `whole`. Its numerator is `across` times x and `down` times y. Here x and y are the place of a pixel from the first
// corner.
//
// `from` is the place of the texel at the middle of the first pixel of the box, with SPRITE_TEXEL_SHIFT bits after the
// point. `right` and `below` are its ways for a pixel across and down. They wrap at 64 bits, and a place inside the
// image does not. `last` is the last texel that the reach has on each axis
typedef struct
{
    const CompositorCommand *command;
    embed_i64 across[2];
    embed_i64 down[2];
    embed_i64 whole;
    embed_i64 first[2];
    embed_u64 from[2];
    embed_u64 right[2];
    embed_u64 below[2];
    embed_i32 last[2];
} SpriteWalk;

// The walk of a sprite. The inverse of its matrix is the matrix turned over its area, and the area is above 0 with the
// sign that the four numbers take
static void sprite_walk_matrix(const CompositorCommand *command, SpriteWalk *walk)
{
    // each of the first four words has the bits of an int
    const embed_i64 matrix[4] = {(embed_i32)command->way[0], (embed_i32)command->way[1], (embed_i32)command->way[2],
                                 (embed_i32)command->way[3]};
    const embed_i64 turn = (matrix[0] * matrix[3]) - (matrix[1] * matrix[2]);
    const embed_i64 sign = (turn < 0) ? -1 : 1;
    walk->whole = turn * sign;
    walk->across[0] = matrix[3] * sign;
    walk->down[0] = -matrix[1] * sign;
    walk->across[1] = -matrix[2] * sign;
    walk->down[1] = matrix[0] * sign;
    walk->first[0] =
        ((embed_i64)COMPOSITOR_PIXEL(command->x) * 65536LL) + 32768LL - sprite_word(&command->way[SPRITE_WAY_PLACE]);
    walk->first[1] = ((embed_i64)COMPOSITOR_PIXEL(command->y) * 65536LL) + 32768LL -
                     sprite_word(&command->way[SPRITE_WAY_PLACE + 2u]);
    for (unsigned int axis = 0u; axis < 2u; axis += 1u)
    {
        const SpriteWide from = sprite_wide_sum(sprite_wide(walk->across[axis], walk->first[0]),
                                                sprite_wide(walk->down[axis], walk->first[1]));
        walk->from[axis] = sprite_wide_quotient(sprite_wide_raised(from, SPRITE_TEXEL_SHIFT), walk->whole, EMBED_NULL);
        // a pixel is 2^16 units of the place
        walk->right[axis] = sprite_wide_quotient(sprite_wide(walk->across[axis], 1LL << (SPRITE_TEXEL_SHIFT + 16u)),
                                                 walk->whole, EMBED_NULL);
        walk->below[axis] = sprite_wide_quotient(sprite_wide(walk->down[axis], 1LL << (SPRITE_TEXEL_SHIFT + 16u)),
                                                 walk->whole, EMBED_NULL);
        // a reach is above 0 and SPRITE_TEXELS at most, and its texels fit an int
        walk->last[axis] =
            (embed_i32)((sprite_word(&command->way[SPRITE_WAY_REACH + (2u * axis)]) + 65535LL) >> 16u) - 1;
    }
}

// The walk of a triangle. The ways of two of its sides on the surface and on the image give the way back from a pixel
// to its texel. Its corners go round so that the area is above 0
static void sprite_walk_corners(const CompositorCommand *command, SpriteWalk *walk)
{
    // each word has the bits of an int
    embed_i64 corner[6];
    embed_i64 texel[6];
    for (unsigned int at = 0u; at < 6u; at += 1u)
    {
        corner[at] = (embed_i32)command->way[at];
        texel[at] = (embed_i32)command->way[TRIANGLE_WAY_TEXEL + at];
    }
    const embed_i64 side[4] = {corner[2] - corner[0], corner[4] - corner[0], corner[3] - corner[1],
                               corner[5] - corner[1]};
    walk->whole = (side[0] * side[3]) - (side[1] * side[2]);
    walk->first[0] = COMPOSITOR_CORNER_HALF - corner[0];
    walk->first[1] = COMPOSITOR_CORNER_HALF - corner[1];
    for (unsigned int axis = 0u; axis < 2u; axis += 1u)
    {
        // a way on the image has 33 bits and a side has 31, and the difference of two products fits 64 bits
        const embed_i64 one = texel[2u + axis] - texel[axis];
        const embed_i64 two = texel[4u + axis] - texel[axis];
        walk->across[axis] = (one * side[3]) - (two * side[2]);
        walk->down[axis] = (two * side[0]) - (one * side[1]);
        const SpriteWide from = sprite_wide_sum(sprite_wide(walk->across[axis], walk->first[0]),
                                                sprite_wide(walk->down[axis], walk->first[1]));
        // a texel of the record is in 16.16, and a pixel is 2^8 steps
        walk->from[axis] =
            ((embed_u64)texel[axis] << (SPRITE_TEXEL_SHIFT - 16u)) +
            sprite_wide_quotient(sprite_wide_raised(from, SPRITE_TEXEL_SHIFT - 16u), walk->whole, EMBED_NULL);
        walk->right[axis] = sprite_wide_quotient(sprite_wide(walk->across[axis], 1LL << (SPRITE_TEXEL_SHIFT - 8u)),
                                                 walk->whole, EMBED_NULL);
        walk->below[axis] = sprite_wide_quotient(sprite_wide(walk->down[axis], 1LL << (SPRITE_TEXEL_SHIFT - 8u)),
                                                 walk->whole, EMBED_NULL);
    }
    walk->last[0] = (embed_i32)command->source_width - 1;
    walk->last[1] = (embed_i32)command->source_height - 1;
}

// the walk of the sprite or the triangle `command`
static void sprite_walked(const CompositorCommand *command, SpriteWalk *walk)
{
    walk->command = command;
    if (command->type == COMPOSITOR_TRIANGLE)
    {
        sprite_walk_corners(command, walk);
        return;
    }
    sprite_walk_matrix(command, walk);
}

void compositor_sprite_columns(const CompositorCommand *command, embed_i64 column[4])
{
    if (command->type != COMPOSITOR_TRIANGLE)
    {
        // each of the first four words has the bits of an int
        column[0] = (embed_i32)command->way[0];
        column[1] = (embed_i32)command->way[2];
        column[2] = (embed_i32)command->way[1];
        column[3] = (embed_i32)command->way[3];
        return;
    }
    // each word has the bits of an int
    embed_i64 corner[6];
    embed_i64 texel[6];
    for (unsigned int at = 0u; at < 6u; at += 1u)
    {
        corner[at] = (embed_i32)command->way[at];
        texel[at] = (embed_i32)command->way[TRIANGLE_WAY_TEXEL + at];
    }
    const embed_i64 side[4] = {corner[2] - corner[0], corner[4] - corner[0], corner[3] - corner[1],
                               corner[5] - corner[1]};
    const embed_i64 one[2] = {texel[2] - texel[0], texel[3] - texel[1]};
    const embed_i64 two[2] = {texel[4] - texel[0], texel[5] - texel[1]};
    // the texels of a side lie inside 2^31, and the turn of the texels fits 63 bits
    const embed_i64 turn = (one[0] * two[1]) - (one[1] * two[0]);
    const embed_i64 sign = (turn == 0) ? 0 : ((turn < 0) ? -1 : 1);
    column[0] = sign * ((side[0] * two[1]) - (side[1] * one[1]));
    column[1] = sign * ((side[2] * two[1]) - (side[3] * one[1]));
    column[2] = sign * ((side[1] * one[0]) - (side[0] * two[0]));
    column[3] = sign * ((side[3] * one[0]) - (side[2] * two[0]));
}

// the place `place` inside a side of `side` texels that repeats. The divide runs only for a place past the side
EMBED_INLINE embed_u32 sprite_repeated(embed_u32 place, embed_u32 side)
{
    return ((place < side) || (side == 0u)) ? place : (place % side);
}

// The texel at the whole place `across`, `down` of the texels that the sprite covers. A place past them takes the last
static embed_u32 sprite_at(const SpriteWalk *walk, const CompositorImage *image, embed_i32 across, embed_i32 down)
{
    const CompositorCommand *const command = walk->command;
    const embed_i32 x = (across < 0) ? 0 : ((across > walk->last[0]) ? walk->last[0] : across);
    const embed_i32 y = (down < 0) ? 0 : ((down > walk->last[1]) ? walk->last[1] : down);
    // neither place is negative, and the rectangle repeats
    const embed_u32 column = command->source_x + sprite_repeated((embed_u32)x, command->source_width);
    const embed_u32 row = command->source_y + sprite_repeated((embed_u32)y, command->source_height);
    return image->pixels[((embed_u64)row * image->width) + column];
}

// The channels 0 and 16 of `texel` in the two halves of a word of 64 bits. A half has room for a channel times 65536
EMBED_INLINE embed_u64 sprite_parted(embed_u32 texel)
{
    return (embed_u64)(texel & 0xffu) | ((embed_u64)(texel & 0x00ff0000u) << 16u);
}

// Four texels mixed by the shares `across` and `down` of 256. Each channel is the sum of the first texel and of three
// steps from it, rounded to the nearest. A step below 0 borrows from the half over it, and the sum gives it back
EMBED_INLINE embed_u32 sprite_mixed(const embed_u32 texel[4], embed_u32 across, embed_u32 down)
{
    const embed_u64 weight[4] = {0u, across * (256u - down), (256u - across) * down, across * down};
    const embed_u64 first_low = sprite_parted(texel[0]);
    const embed_u64 first_high = sprite_parted(texel[0] >> 8u);
    embed_u64 low = (first_low << 16u) + 0x0000800000008000ULL;
    embed_u64 high = (first_high << 16u) + 0x0000800000008000ULL;
    for (unsigned int at = 1u; at < 4u; at += 1u)
    {
        low += (sprite_parted(texel[at]) - first_low) * weight[at];
        high += (sprite_parted(texel[at] >> 8u) - first_high) * weight[at];
    }
    low = (low >> 16u) & 0x000000ff000000ffULL;
    high = (high >> 16u) & 0x000000ff000000ffULL;
    // each half has one byte, and the word of a color takes the four
    return (embed_u32)(low | (low >> 16u)) | ((embed_u32)(high | (high >> 16u)) << 8u);
}

// A row of a walk: the places across and down the image of the first column of the box
typedef struct
{
    const SpriteWalk *walk;
    embed_i32 row;
    embed_u64 from[2];
} SpriteRow;

// the row `row` of the surface, which is at the box of `walk` or below its top
EMBED_INLINE SpriteRow sprite_row(const SpriteWalk *walk, embed_i32 row)
{
    // the rows from the top of the box are not below 0
    const embed_u64 rows = (embed_u64)(embed_i64)(row - COMPOSITOR_PIXEL(walk->command->y));
    return (SpriteRow){walk, row, {walk->from[0] + (walk->below[0] * rows), walk->from[1] + (walk->below[1] * rows)}};
}

// the place on the axis `axis` of the image of the middle of the pixel at `column`, with SPRITE_TEXEL_SHIFT bits after
// the point
EMBED_INLINE embed_i64 sprite_along(const SpriteRow *line, unsigned int axis, embed_i32 column)
{
    // the columns from the left of the box are not below 0, and a place inside the image fits with its sign
    const embed_u64 columns = (embed_u64)(embed_i64)(column - COMPOSITOR_PIXEL(line->walk->command->x));
    return (embed_i64)(line->from[axis] + (line->walk->right[axis] * columns));
}

// The whole texel at or below the place `place`. The share of the way to the next texel goes into `share`, from 0 to
// 255
EMBED_INLINE embed_i32 sprite_below(embed_i64 place, embed_u32 *share)
{
    *share = (embed_u32)((embed_u64)place >> (SPRITE_TEXEL_SHIFT - 8u)) & 0xffu;
    // a shift of a number below 0 goes toward the lower one, and a place of the reach fits an int
    return (embed_i32)(place >> SPRITE_TEXEL_SHIFT);
}

// the four texels about the place `across`, `down` inside the reach, blended by their shares
static embed_u32 sprite_blended(const SpriteWalk *walk, const CompositorImage *image, embed_i64 across, embed_i64 down)
{
    embed_u32 share_x = 0u;
    embed_u32 share_y = 0u;
    const embed_i32 x = sprite_below(across - (embed_i64)SPRITE_TEXEL_HALF, &share_x);
    const embed_i32 y = sprite_below(down - (embed_i64)SPRITE_TEXEL_HALF, &share_y);
    const embed_u32 texel[4] = {sprite_at(walk, image, x, y), sprite_at(walk, image, x + 1, y),
                                sprite_at(walk, image, x, y + 1), sprite_at(walk, image, x + 1, y + 1)};
    return sprite_mixed(texel, share_x, share_y);
}

// The first column past the first of the box where `bound` is at most the texel, for a way `step` above 0. The
// numerator of the texel is `weight` at that first column and grows by `step`. The answer is kept from 0 to
// SPRITE_REACH
static embed_i64 sprite_column_from(SpriteWide weight, embed_i64 step, SpriteWide bound)
{
    const SpriteWide minus = {0ULL - weight.low, ~weight.high + ((weight.low == 0ULL) ? 1ULL : 0ULL)};
    embed_u64 high = 0ULL;
    const embed_u64 low = sprite_wide_quotient(sprite_wide_sum(bound, minus), step, &high);
    const embed_i64 most = COMPOSITOR_PIXEL(SPRITE_REACH) + 2;
    if ((high >> 63u) != 0ULL)
    {
        return 0;
    }
    return ((high != 0ULL) || (low > (embed_u64)most)) ? most : (embed_i64)low;
}

// The run from `*left` to before `*past` cut to the columns whose place on the axis `axis` lies from 0 to before the
// reach of the sprite. The compare is that of whole numbers, with no round
static void sprite_run_cut(const SpriteRow *line, unsigned int axis, embed_i32 *left, embed_i32 *past)
{
    const SpriteWalk *const walk = line->walk;
    const CompositorCommand *const command = walk->command;
    const embed_i32 first = COMPOSITOR_PIXEL(command->x);
    const embed_i64 rows = (embed_i64)line->row - COMPOSITOR_PIXEL(command->y);
    // The numerator at the first column, and the reach over the same whole. Both grow by 2^16, as a reach is in 16.16
    const SpriteWide weight = sprite_wide_sum(sprite_wide(walk->across[axis], walk->first[0]),
                                              sprite_wide(walk->down[axis], walk->first[1] + (rows * 65536LL)));
    const SpriteWide none = {0ULL, 0ULL};
    const SpriteWide reach = sprite_wide(walk->whole, sprite_word(&command->way[SPRITE_WAY_REACH + (2u * axis)]));
    const SpriteWide raised = sprite_wide_raised(weight, 16u);
    // a number of the matrix has 32 bits, and its step has 64
    const embed_i64 step = walk->across[axis];
    embed_i64 from = 0;
    embed_i64 to = COMPOSITOR_PIXEL(SPRITE_REACH) + 2;
    if (step == 0)
    {
        const int below = (weight.high >> 63u) != 0ULL;
        const SpriteWide minus = {0ULL - reach.low, ~reach.high + ((reach.low == 0ULL) ? 1ULL : 0ULL)};
        const int inside = !below && ((sprite_wide_sum(raised, minus).high >> 63u) != 0ULL);
        to = inside ? to : 0;
    }
    if (step > 0)
    {
        // a step of the raised numerator is 2^32 of `step`, which fits 63 bits
        from = sprite_column_from(raised, step * (1LL << 31u) * 2LL, none);
        to = sprite_column_from(raised, step * (1LL << 31u) * 2LL, reach);
    }
    if (step < 0)
    {
        // The numerator falls. It is below the reach from the column where the turned one passes the reach by 1. It is
        // at 0 or above up to the column where the turned one passes 1
        const SpriteWide turned = {0ULL - raised.low, ~raised.high + ((raised.low == 0ULL) ? 1ULL : 0ULL)};
        const SpriteWide minus = {0ULL - reach.low, ~reach.high + ((reach.low == 0ULL) ? 1ULL : 0ULL)};
        const SpriteWide one = {1ULL, 0ULL};
        from = sprite_column_from(turned, -step * (1LL << 31u) * 2LL, sprite_wide_sum(minus, one));
        to = sprite_column_from(turned, -step * (1LL << 31u) * 2LL, one);
    }
    // a column of a run fits an int
    const embed_i32 least = (embed_i32)(first + from);
    const embed_i32 most = (embed_i32)(first + to);
    *left = (least > *left) ? least : *left;
    *past = (most < *past) ? most : *past;
    *past = (*past < *left) ? *left : *past;
}

// the run from `*left` to before `*past` of the row `line` cut to the pixels that the sprite or the triangle covers
static void sprite_row_cut(const SpriteRow *line, embed_i32 *left, embed_i32 *past)
{
    if (line->walk->command->type == COMPOSITOR_TRIANGLE)
    {
        triangle_run_cut(line->walk->command, line->row, left, past);
        return;
    }
    sprite_run_cut(line, 0u, left, past);
    sprite_run_cut(line, 1u, left, past);
}

// the texel of the pixel at `column` of the row `line`, which the sprite covers
static embed_u32 sprite_taken(const SpriteRow *line, const CompositorImage *image, embed_i32 column)
{
    const embed_i64 across = sprite_along(line, 0u, column);
    const embed_i64 down = sprite_along(line, 1u, column);
    // a place of the reach fits an int
    return (line->walk->command->count == COMPOSITOR_FILTER_NEAREST)
               ? sprite_at(line->walk, image, (embed_i32)(across >> SPRITE_TEXEL_SHIFT),
                           (embed_i32)(down >> SPRITE_TEXEL_SHIFT))
               : sprite_blended(line->walk, image, across, down);
}

embed_u32 compositor_sprite_texel(const CompositorCommand *command, const CompositorImage *image, embed_i32 column,
                                  embed_i32 row)
{
    if ((column < COMPOSITOR_PIXEL(command->x)) || (row < COMPOSITOR_PIXEL(command->y)))
    {
        return 0u;
    }
    SpriteWalk walk;
    sprite_walked(command, &walk);
    const SpriteRow line = sprite_row(&walk, row);
    embed_i32 left = column;
    embed_i32 past = column + 1;
    sprite_row_cut(&line, &left, &past);
    return (left < past) ? sprite_taken(&line, image, column) : 0u;
}

// `place` kept from 0 to `last`
EMBED_INLINE embed_u32 sprite_kept(embed_i32 place, embed_i32 last)
{
    // the clamp leaves no place below 0
    return (embed_u32)((place < 0) ? 0 : ((place > last) ? last : place));
}

#if COMPOSITOR_VECTOR
// two texels next to each other as eight lanes of 16 bits, and the four channels of a pixel as lanes of 32 bits
typedef unsigned short SpritePair EMBED_VECTOR(16);
typedef short SpriteWays EMBED_VECTOR(16);
typedef embed_i32 SpriteSums EMBED_VECTOR(16);
// the lanes at any address, for a load and a store
EMBED_RAW_TYPE(CompositorPair, SpritePairRaw);
// the four bytes of a pixel as its word
EMBED_RAW_TYPE(embed_u32, SpriteTexelRaw);

// The two texels `near` and `next` as lanes
EMBED_INLINE SpritePair sprite_paired(embed_u32 near, embed_u32 next)
{
    const embed_u64 both = (embed_u64)near | ((embed_u64)next << 32u);
    const CompositorPair bytes = *(const SpritePairRaw *)&both;
    return (SpritePair){bytes[0], bytes[1], bytes[2], bytes[3], bytes[4], bytes[5], bytes[6], bytes[7]};
}

// Four texels mixed, as sprite_mixed mixes them. The mix down comes first and is a whole number of 65280 at most. The
// mix across then takes each lane less 32768, as a lane with a sign, and the sum takes that back. The shares of a way
// sum to 256, and thus the two steps give the sum of the four products
EMBED_INLINE embed_u32 sprite_mixed_lanes(SpritePair above, SpritePair below, embed_u32 across, embed_u32 down)
{
    // a share is 256 at most
    const SpritePair mixed = (above * (unsigned short)(256u - down)) + (below * (unsigned short)down);
    const SpriteWays ways = (SpriteWays)(mixed ^ (unsigned short)0x8000u);
    const SpriteSums near = (SpriteSums){ways[0], ways[1], ways[2], ways[3]};
    const SpriteSums next = (SpriteSums){ways[4], ways[5], ways[6], ways[7]};
    const SpriteSums sums = (near * (embed_i32)(256u - across)) + (next * (embed_i32)across);
    // 32768 times 256 for the sign, and a half of 65536 for the round
    const SpriteSums whole = (sums + (embed_i32)(8388608 + 32768)) >> 16u;
    typedef unsigned char SpriteBytes EMBED_VECTOR(4);
    // a mix of bytes is a byte
    const SpriteBytes bytes = (SpriteBytes){(unsigned char)whole[0], (unsigned char)whole[1], (unsigned char)whole[2],
                                            (unsigned char)whole[3]};
    return *(const SpriteTexelRaw *)&bytes;
}
#endif

// The `count` texels of the run at `left` of the row `line` into `texels`, with the linear filter, where the reach
// does not pass the rectangle. The places and the shares come first, a loop that the compiler puts in lanes
static void sprite_run_linear(const SpriteRow *line, const CompositorImage *image, embed_i32 left, embed_u32 count,
                              embed_u32 *texels)
{
    const CompositorCommand *const command = line->walk->command;
    embed_i32 columns[COMPOSITOR_TILE];
    embed_i32 rows[COMPOSITOR_TILE];
    embed_u32 shares_x[COMPOSITOR_TILE];
    embed_u32 shares_y[COMPOSITOR_TILE];
    for (embed_u32 at = 0u; at < count; at += 1u)
    {
        const embed_i32 column = left + (embed_i32)at;
        columns[at] = sprite_below(sprite_along(line, 0u, column) - (embed_i64)SPRITE_TEXEL_HALF, &shares_x[at]);
        rows[at] = sprite_below(sprite_along(line, 1u, column) - (embed_i64)SPRITE_TEXEL_HALF, &shares_y[at]);
    }
    const embed_i32 last_x = line->walk->last[0];
    const embed_i32 last_y = line->walk->last[1];
    const embed_u32 *const first = &image->pixels[((embed_u64)command->source_y * image->width) + command->source_x];
    for (embed_u32 at = 0u; at < count; at += 1u)
    {
        const embed_u32 *const above = &first[(embed_u64)sprite_kept(rows[at], last_y) * image->width];
        const embed_u32 *const below = &first[(embed_u64)sprite_kept(rows[at] + 1, last_y) * image->width];
        const embed_u32 near = sprite_kept(columns[at], last_x);
        const embed_u32 next = sprite_kept(columns[at] + 1, last_x);
#if COMPOSITOR_VECTOR
        texels[at] = sprite_mixed_lanes(sprite_paired(above[near], above[next]),
                                        sprite_paired(below[near], below[next]), shares_x[at], shares_y[at]);
#else
        const embed_u32 texel[4] = {above[near], above[next], below[near], below[next]};
        texels[at] = sprite_mixed(texel, shares_x[at], shares_y[at]);
#endif
    }
}

// The `count` texels of the run at `left` of the row `line` into `texels`, with the nearest filter, where the reach
// does not pass the rectangle. A place past the last texel takes that one. The places come first, a loop that the
// compiler puts in lanes
static void sprite_run_edged(const SpriteRow *line, const CompositorImage *image, embed_i32 left, embed_u32 count,
                             embed_u32 *texels)
{
    const CompositorCommand *const command = line->walk->command;
    embed_i32 columns[COMPOSITOR_TILE];
    embed_i32 rows[COMPOSITOR_TILE];
    for (embed_u32 at = 0u; at < count; at += 1u)
    {
        // a place is a few texels past the rectangle at most, and it fits an int
        const embed_i32 column = left + (embed_i32)at;
        columns[at] = (embed_i32)(sprite_along(line, 0u, column) >> SPRITE_TEXEL_SHIFT);
        rows[at] = (embed_i32)(sprite_along(line, 1u, column) >> SPRITE_TEXEL_SHIFT);
    }
    const embed_i32 last_x = line->walk->last[0];
    const embed_i32 last_y = line->walk->last[1];
    const embed_u32 *const first = &image->pixels[((embed_u64)command->source_y * image->width) + command->source_x];
    for (embed_u32 at = 0u; at < count; at += 1u)
    {
        texels[at] =
            first[((embed_u64)sprite_kept(rows[at], last_y) * image->width) + sprite_kept(columns[at], last_x)];
    }
}

void compositor_sprite_draw(const CompositorDrawCfg *args)
{
    const CompositorCommand *const command = args->command;
    const CompositorImage *const image = &args->compositor_read->image[command->image];
    if (image->pixels == EMBED_NULL)
    {
        return;
    }
    embed_u32 texels[COMPOSITOR_TILE];
    SpriteWalk walk;
    sprite_walked(command, &walk);
    const int repeats =
        (walk.last[0] >= (embed_i32)command->source_width) || (walk.last[1] >= (embed_i32)command->source_height);
    const int nearest = command->count == COMPOSITOR_FILTER_NEAREST;
    for (embed_i32 row = args->top; row <= args->bottom; row += 1)
    {
        const SpriteRow line = sprite_row(&walk, row);
        embed_i32 left = args->left;
        embed_i32 past = args->right + 1;
        sprite_row_cut(&line, &left, &past);
        if (left >= past)
        {
            continue;
        }
        // the run lies inside the tile: its count is a tile's side at most, and no place here is negative
        const embed_u32 count = (embed_u32)(past - left);
        if (!repeats && nearest)
        {
            sprite_run_edged(&line, image, left, count, texels);
        }
        if (!repeats && !nearest)
        {
            sprite_run_linear(&line, image, left, count, texels);
        }
        for (embed_u32 at = 0u; repeats && (at < count); at += 1u)
        {
            texels[at] = sprite_taken(&line, image, left + (embed_i32)at);
        }
        const CompositorPlace place = compositor_place(args, left, row);
        compositor_place_row(&place, &(CompositorBlendCfg){.source = texels,
                                                           .count = count,
                                                           .light = command->color,
                                                           .dark = command->dark,
                                                           .mode = command->mode});
    }
}
