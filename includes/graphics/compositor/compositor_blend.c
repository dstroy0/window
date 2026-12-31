// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// compositor_blend.c: the two-color tint and the blend modes of a region, and the draw of a region into a tile. The
// tint and the modes are those of the runtimes of Spine, on pixels multiplied by their alpha. A row goes four pixels
// at a time in a vector where the target has one, else one at a time. Both ways give the same pixels.
//
// A region draws a row of a tile at a time. A region turned over across reads its row of the image from the end into
// a row of its own, and then blends that row. A region that turns across its diagonal reads a column of the image in
// the same way
#include "compositor_internal.h"
#include "memoria_operor/memoria_operor.h"

typedef struct
{
    embed_u32 *target;
    const embed_u32 *source;
    embed_u32 count;
    embed_u32 light;
    embed_u32 dark;
    embed_u32 mode;
    int tinted;
} BlendCtx;

// the dark color multiplied by the alpha of the light color, with no alpha of its own
EMBED_INLINE embed_u32 blend_dark_lit(embed_u32 dark, embed_u32 light)
{
    return compositor_scaled_all(dark & 0x00ffffffu, light >> 24u);
}

// One pixel through the two-color tint: (t.a - t)·k + t·l on each channel, with k the dark color that the light's
// alpha multiplies. On the alpha the first term is 0. A channel past the alpha of the pixel counts as the alpha
EMBED_INLINE embed_u32 blend_tinted_one(embed_u32 pixel, embed_u32 light, embed_u32 dark_lit)
{
    const embed_u32 alpha = pixel >> 24u;
    embed_u32 made = 0u;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        const embed_u32 channel = (pixel >> shift) & 0xffu;
        const embed_u32 apart = (alpha > channel) ? (alpha - channel) : 0u;
        made |= compositor_rounded((apart * ((dark_lit >> shift) & 0xffu)) + (channel * ((light >> shift) & 0xffu)))
                << shift;
    }
    return made;
}

// `source` blended over `target` by `mode`, one pixel, each channel at 255 at most
EMBED_INLINE embed_u32 blend_one(embed_u32 target, embed_u32 source, embed_u32 mode)
{
    const embed_u32 retain = 255u - (source >> 24u);
    embed_u32 made = 0u;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        const embed_u32 put = (source >> shift) & 0xffu;
        const embed_u32 had = (target >> shift) & 0xffu;
        const embed_u32 kept = compositor_scaled(had, retain);
        embed_u32 sum = put + kept;
        if (mode == COMPOSITOR_ADDITIVE)
        {
            sum = put + had;
        }
        else if (mode == COMPOSITOR_SCREEN)
        {
            sum = put + compositor_scaled(had, 255u - put);
        }
        else if ((mode == COMPOSITOR_MULTIPLY) && (shift < 24u))
        {
            sum = compositor_scaled(put, had) + kept;
        }
        made |= ((sum > 255u) ? 255u : sum) << shift;
    }
    return made;
}

#if COMPOSITOR_VECTOR
// a product of two channels in each lane, as a channel of 255, rounded as compositor_rounded rounds it
EMBED_INLINE CompositorWide blend_rounded_four(CompositorWide product)
{
    const CompositorWide lifted = product + 128u;
    return (lifted + (lifted >> 8u)) >> 8u;
}

// the alpha of each of four pixels, in each lane of its pixel
EMBED_INLINE CompositorWide blend_alpha_four(CompositorBytes pixels)
{
    const CompositorBytes alpha =
        __builtin_shufflevector(pixels, pixels, 3, 3, 3, 3, 7, 7, 7, 7, 11, 11, 11, 11, 15, 15, 15, 15);
    return __builtin_convertvector(alpha, CompositorWide);
}

// four pixels through the two-color tint, as blend_tinted_one tints one
EMBED_INLINE CompositorBytes blend_tinted_four(CompositorBytes pixels, CompositorWide light, CompositorWide dark_lit)
{
    const CompositorWide channel = __builtin_convertvector(pixels, CompositorWide);
    const CompositorWide alpha = blend_alpha_four(pixels);
    // a lane past its alpha counts as the alpha. The compare is all ones in a lane below its alpha
    const CompositorWide apart = (alpha - channel) & (CompositorWide)(alpha > channel);
    return __builtin_convertvector(blend_rounded_four((apart * dark_lit) + (channel * light)), CompositorBytes);
}

// four pixels of `source` blended over four of `target` by `mode`, as blend_one blends one
EMBED_INLINE CompositorBytes blend_four(CompositorBytes target, CompositorBytes source, embed_u32 mode)
{
    // the lanes of the alpha of each pixel, all ones, for the alpha of a multiply
    static const CompositorWide s_alpha_lanes = {0u, 0u, 0u, 0xffffu, 0u, 0u, 0u, 0xffffu,
                                                 0u, 0u, 0u, 0xffffu, 0u, 0u, 0u, 0xffffu};
    const CompositorWide put = __builtin_convertvector(source, CompositorWide);
    const CompositorWide had = __builtin_convertvector(target, CompositorWide);
    const CompositorWide kept = blend_rounded_four(had * (255u - blend_alpha_four(source)));
    CompositorWide sum = put + kept;
    if (mode == COMPOSITOR_ADDITIVE)
    {
        sum = put + had;
    }
    else if (mode == COMPOSITOR_SCREEN)
    {
        sum = put + blend_rounded_four(had * (255u - put));
    }
    else if (mode == COMPOSITOR_MULTIPLY)
    {
        const CompositorWide colors = blend_rounded_four(put * had) + kept;
        sum = (colors & ~s_alpha_lanes) | (sum & s_alpha_lanes);
    }
    // a lane past 255 comes down to 255. The compare is all ones in such a lane
    sum = sum - ((CompositorWide)(sum > 255u) & (sum - 255u));
    return __builtin_convertvector(sum, CompositorBytes);
}

// a color in each of four pixels, its bytes widened to lanes
EMBED_INLINE CompositorWide blend_wide_four(embed_u32 color)
{
    const CompositorWords words = {color, color, color, color};
    return __builtin_convertvector((CompositorBytes)words, CompositorWide);
}
#endif

// the pixels from `at` on, one at a time
EMBED_INLINE void blend_rest(const BlendCtx *args, embed_u32 at)
{
    for (; at < args->count; at += 1u)
    {
        const embed_u32 source =
            args->tinted ? blend_tinted_one(args->source[at], args->light, args->dark) : args->source[at];
        args->target[at] = blend_one(args->target[at], source, args->mode);
    }
}

void compositor_blend_row_scalar(const CompositorBlendCfg *args)
{
    const BlendCtx row = {args->target,
                          args->source,
                          args->count,
                          args->light,
                          blend_dark_lit(args->dark, args->light),
                          args->mode,
                          (args->light != COMPOSITOR_LIGHT_NONE) || ((args->dark & 0x00ffffffu) != 0u)};
    blend_rest(&row, 0u);
}

void compositor_blend_row(const CompositorBlendCfg *args)
{
    const BlendCtx row = {args->target,
                          args->source,
                          args->count,
                          args->light,
                          blend_dark_lit(args->dark, args->light),
                          args->mode,
                          (args->light != COMPOSITOR_LIGHT_NONE) || ((args->dark & 0x00ffffffu) != 0u)};
    embed_u32 at = 0u;
#if COMPOSITOR_VECTOR
    const CompositorWide light = blend_wide_four(row.light);
    const CompositorWide dark = blend_wide_four(row.dark);
    for (; (at + 4u) <= row.count; at += 4u)
    {
        CompositorBytes target;
        CompositorBytes source;
        __builtin_memcpy(&target, row.target + at, EMBED_SIZEOF(target));
        __builtin_memcpy(&source, row.source + at, EMBED_SIZEOF(source));
        if (row.tinted)
        {
            source = blend_tinted_four(source, light, dark);
        }
        const CompositorBytes made = blend_four(target, source, row.mode);
        __builtin_memcpy(row.target + at, &made, EMBED_SIZEOF(made));
    }
#endif
    blend_rest(&row, at);
}

// `source` blended over the deep pixel `target` by `mode`, as blend_one blends it over a pixel of bytes
EMBED_INLINE embed_u64 blend_deep_one(embed_u64 target, embed_u32 source, embed_u32 mode)
{
    if (mode == COMPOSITOR_NORMAL)
    {
        return compositor_deep_over_one(target, source);
    }
    const embed_u32 lost = (source >> 24u) * COMPOSITOR_DEEP_SHARE;
    embed_u64 made = 0ULL;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        const embed_u32 put = (source >> shift) & 0xffu;
        const embed_u32 had = (embed_u32)(target >> (2u * shift)) & 0xffffu;
        // a channel of 16 bits times a share of 16 bits fits the word
        const embed_u32 kept = had - ((had * lost) >> 16u);
        const embed_u32 shared = (had * (put * COMPOSITOR_DEEP_SHARE)) >> 16u;
        embed_u32 sum = (put << 8u) + kept;
        if (mode == COMPOSITOR_ADDITIVE)
        {
            sum = (put << 8u) + had;
        }
        else if (mode == COMPOSITOR_SCREEN)
        {
            sum = (put << 8u) + (had - shared);
        }
        else if ((mode == COMPOSITOR_MULTIPLY) && (shift < 24u))
        {
            sum = shared + kept;
        }
        made |= (embed_u64)((sum > COMPOSITOR_DEEP_MOST) ? COMPOSITOR_DEEP_MOST : sum) << (2u * shift);
    }
    return made;
}

#if COMPOSITOR_VECTOR
// two deep pixels, and their eight channels as words for the products
typedef unsigned char BlendPair EMBED_VECTOR(8);
typedef unsigned short BlendDeep EMBED_VECTOR(16);
typedef embed_u32 BlendProducts EMBED_VECTOR(32);

// the high 16 bits of the product of each lane
EMBED_INLINE BlendDeep blend_high(BlendDeep one, BlendDeep other)
{
    return __builtin_convertvector(
        (__builtin_convertvector(one, BlendProducts) * __builtin_convertvector(other, BlendProducts)) >> 16u,
        BlendDeep);
}

// the sum of each lane, at 65535 at most. The compare is all ones in a lane that wrapped
EMBED_INLINE BlendDeep blend_held(BlendDeep one, BlendDeep other)
{
    const BlendDeep sum = one + other;
    return sum | (BlendDeep)(sum < one);
}

// two pixels of `source` blended over two deep ones by `mode`, as blend_deep_one blends one
EMBED_INLINE BlendDeep blend_deep_two(BlendDeep target, BlendPair source, embed_u32 mode)
{
    const BlendDeep put = __builtin_convertvector(source, BlendDeep);
    const BlendDeep alpha = __builtin_shufflevector(put, put, 3, 3, 3, 3, 7, 7, 7, 7);
    const BlendDeep lifted = put << (unsigned short)8u;
    if (mode == COMPOSITOR_ADDITIVE)
    {
        return blend_held(target, lifted);
    }
    if (mode == COMPOSITOR_SCREEN)
    {
        return blend_held(target - blend_high(target, put * (unsigned short)COMPOSITOR_DEEP_SHARE), lifted);
    }
    const BlendDeep kept = target - blend_high(target, alpha * (unsigned short)COMPOSITOR_DEEP_SHARE);
    if (mode == COMPOSITOR_MULTIPLY)
    {
        static const BlendDeep s_alpha_lanes = {0u, 0u, 0u, 0xffffu, 0u, 0u, 0u, 0xffffu};
        const BlendDeep shared = blend_high(target, put * (unsigned short)COMPOSITOR_DEEP_SHARE);
        return blend_held(kept, (shared & ~s_alpha_lanes) | (lifted & s_alpha_lanes));
    }
    return blend_held(kept, lifted);
}

// the pixels of a row two at a time, by the one mode that the caller names. The answer is how many it made
EMBED_INLINE embed_u32 blend_deep_lanes(const CompositorDeepCfg *args, const embed_u32 *source, embed_u32 count,
                                        embed_u32 mode)
{
    embed_u32 at = 0u;
    for (; (at + 2u) <= count; at += 2u)
    {
        BlendDeep target;
        BlendPair pair;
        __builtin_memcpy(&target, args->deep + at, EMBED_SIZEOF(target));
        __builtin_memcpy(&pair, source + at, EMBED_SIZEOF(pair));
        const BlendDeep made = blend_deep_two(target, pair, mode);
        __builtin_memcpy(args->deep + at, &made, EMBED_SIZEOF(made));
    }
    return at;
}
#endif

// the pixels of a row that has its tint already
static void blend_deep_plain(const CompositorDeepCfg *args, const embed_u32 *source, embed_u32 count)
{
    embed_u32 at = 0u;
#if COMPOSITOR_VECTOR
    // each call has a mode that the compiler knows, and thus the loop of it has no branch
    switch (args->mode)
    {
    case COMPOSITOR_ADDITIVE:
        at = blend_deep_lanes(args, source, count, COMPOSITOR_ADDITIVE);
        break;
    case COMPOSITOR_MULTIPLY:
        at = blend_deep_lanes(args, source, count, COMPOSITOR_MULTIPLY);
        break;
    case COMPOSITOR_SCREEN:
        at = blend_deep_lanes(args, source, count, COMPOSITOR_SCREEN);
        break;
    default:
        at = blend_deep_lanes(args, source, count, COMPOSITOR_NORMAL);
        break;
    }
#endif
    for (; at < count; at += 1u)
    {
        args->deep[at] = blend_deep_one(args->deep[at], source[at], args->mode);
    }
}

void compositor_deep_row(const CompositorDeepCfg *args)
{
    if ((args->light == COMPOSITOR_LIGHT_NONE) && ((args->dark & 0x00ffffffu) == 0u))
    {
        blend_deep_plain(args, args->source, args->count);
        return;
    }
    // the tint of a run goes into a row of bytes first, as a clear row of bytes takes it
    embed_u32 tinted[COMPOSITOR_TILE];
    for (embed_u32 from = 0u; from < args->count; from += COMPOSITOR_TILE)
    {
        const embed_u32 left = args->count - from;
        const embed_u32 count = (left < COMPOSITOR_TILE) ? left : COMPOSITOR_TILE;
        embed_u32 at = 0u;
        const embed_u32 dark_lit = blend_dark_lit(args->dark, args->light);
#if COMPOSITOR_VECTOR
        const CompositorWide light = blend_wide_four(args->light);
        const CompositorWide dark = blend_wide_four(dark_lit);
        for (; (at + 4u) <= count; at += 4u)
        {
            CompositorBytes pixels;
            __builtin_memcpy(&pixels, args->source + from + at, EMBED_SIZEOF(pixels));
            pixels = blend_tinted_four(pixels, light, dark);
            __builtin_memcpy(tinted + at, &pixels, EMBED_SIZEOF(pixels));
        }
#endif
        for (; at < count; at += 1u)
        {
            tinted[at] = blend_tinted_one(args->source[from + at], args->light, dark_lit);
        }
        const CompositorDeepCfg run = {.deep = args->deep + from, .mode = args->mode};
        blend_deep_plain(&run, tinted, count);
    }
}

void compositor_deep_color(embed_u64 *deep, embed_u32 color, embed_u32 count)
{
    const embed_u32 alpha = color >> 24u;
    if (alpha == 0u)
    {
        return;
    }
    embed_u32 at = 0u;
    if (alpha == 255u)
    {
        const embed_u64 whole = compositor_deep(color);
        for (; at < count; at += 1u)
        {
            deep[at] = whole;
        }
        return;
    }
#if COMPOSITOR_VECTOR
    const embed_u32 two[2] = {color, color};
    BlendPair pair;
    __builtin_memcpy(&pair, two, EMBED_SIZEOF(pair));
    for (; (at + 2u) <= count; at += 2u)
    {
        BlendDeep target;
        __builtin_memcpy(&target, deep + at, EMBED_SIZEOF(target));
        const BlendDeep made = blend_deep_two(target, pair, COMPOSITOR_NORMAL);
        __builtin_memcpy(deep + at, &made, EMBED_SIZEOF(made));
    }
#endif
    for (; at < count; at += 1u)
    {
        deep[at] = compositor_deep_over_one(deep[at], color);
    }
}

void compositor_deep_row_rounded(const embed_u64 *deep, embed_u32 *pixels, embed_u32 count)
{
    embed_u32 at = 0u;
#if COMPOSITOR_VECTOR
    for (; (at + 4u) <= count; at += 4u)
    {
        CompositorWide channels;
        __builtin_memcpy(&channels, deep + at, EMBED_SIZEOF(channels));
        // The add of a half can wrap a sum past 65407, and that sum is a byte of 255. The compare is all ones there
        const CompositorWide lifted = channels + (unsigned short)128u;
        const CompositorWide whole = (lifted | (CompositorWide)(lifted < channels)) >> (unsigned short)8u;
        const CompositorBytes bytes = __builtin_convertvector(whole, CompositorBytes);
        __builtin_memcpy(pixels + at, &bytes, EMBED_SIZEOF(bytes));
    }
#endif
    for (; at < count; at += 1u)
    {
        pixels[at] = compositor_deep_rounded(deep[at]);
    }
}

void compositor_region_draw(const CompositorDrawCfg *args)
{
    const CompositorCommand *const command = args->command;
    const Compositor *const compositor = args->compositor_read;
    const CompositorImage *const image = &compositor->image[command->image];
    if (image->pixels == EMBED_NULL)
    {
        return;
    }
    // a region with no normal map left to read draws unlit, and so does a region that the lamps light later
    const CompositorImage *const normals =
        (!args->lamps && (command->normals != 0u) && (compositor->image[command->normals - 1u].pixels != EMBED_NULL))
            ? &compositor->image[command->normals - 1u]
            : EMBED_NULL;
    const embed_i32 x = COMPOSITOR_PIXEL(command->x);
    const embed_i32 y = COMPOSITOR_PIXEL(command->y);
    const embed_i32 height = COMPOSITOR_PIXEL(command->height);
    // the part lies inside the region and the tile: its row is a tile's at most, and no place here is negative
    const embed_u32 count = (embed_u32)(args->right - args->left + 1);
    const embed_u32 across = (embed_u32)(args->left - x);
    embed_u32 turned[COMPOSITOR_TILE];
    embed_u32 turned_normals[COMPOSITOR_TILE];
    embed_u32 lit[COMPOSITOR_TILE];
    for (embed_i32 row = args->top; row <= args->bottom; row += 1)
    {
        const embed_u32 down = (embed_u32)(row - y);
        const embed_u32 source_row =
            ((command->flip & COMPOSITOR_FLIP_DOWN) != 0u) ? ((embed_u32)height - 1u - down) : down;
        const embed_u32 *const source = region_row(&(RegionCtx){.command = command,
                                                                .image = image,
                                                                .source_row = source_row,
                                                                .across = across,
                                                                .count = count,
                                                                .turned = turned});
        const CompositorPlace place = compositor_place(args, args->left, row);
        if (normals == EMBED_NULL)
        {
            compositor_place_row(&place, &(CompositorBlendCfg){.source = source,
                                                               .count = count,
                                                               .light = command->color,
                                                               .dark = command->dark,
                                                               .mode = command->mode});
            continue;
        }
        // A lit row goes through its tint over a clear row, then through the lights, then blends by its mode. A
        // pixel's place is its center
        EMBED_CALL(memor.set, MemoriaCfg, .dst = lit, .val = 0, .bytes = (embed_u64)count * EMBED_SIZEOF(embed_u32));
        EMBED_CALL(compositor_blend_row, CompositorBlendCfg, .target = lit, .source = source, .count = count,
                   .light = command->color, .dark = command->dark, .mode = COMPOSITOR_NORMAL);
        EMBED_CALL(compositor_light_row, CompositorLightRowCfg, .pixels = lit,
                   .normals = region_row(&(RegionCtx){.command = command,
                                                      .image = normals,
                                                      .source_row = source_row,
                                                      .across = across,
                                                      .count = count,
                                                      .turned = turned_normals}),
                   .count = count, .x = (float)args->left + 0.5f, .y = (float)row + 0.5f, .flip = command->flip,
                   .lights = args->surface_read->light, .light_count = args->surface_read->lights,
                   .ambient = args->surface_read->ambient);
        compositor_place_row(&place, &(CompositorBlendCfg){.source = lit,
                                                           .count = count,
                                                           .light = COMPOSITOR_LIGHT_NONE,
                                                           .dark = COMPOSITOR_DARK_NONE,
                                                           .mode = command->mode});
    }
}

void compositor_covered_row(const CompositorCoverCfg *args)
{
    for (embed_u32 at = 0u; at < args->count; at += 1u)
    {
        // a cover of 0 to 1 is a share of 255 once scaled and rounded
        const embed_u32 retain = (embed_u32)((args->cover[at] * 255.0f) + 0.5f);
        const embed_u32 pixel = args->target[at];
        embed_u32 kept = 0u;
        for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
        {
            kept |= compositor_scaled((pixel >> shift) & 0xffu, retain) << shift;
        }
        args->target[at] = kept;
    }
}
