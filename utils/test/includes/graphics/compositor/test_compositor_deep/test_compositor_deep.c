// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_compositor_deep.c: the check of the deep pixels, in which a tile sums its layers. Many half clear layers stay
// near the exact sum in each blend mode, and a row of any length gives the pixels of its parts. A sum past 255 rounds
// to 255. A fill that hides a tile gives the same pixels with and without the layers below it. A kept layer gives the
// same pixels from its pool tiles as from its commands
#include "../../../window_check.h"
#include "base/arith/arith.h"
#include "graphics/compositor/compositor.h"
#include "graphics/compositor/compositor_internal.h"

#define DEEP_COUNT 61u
#define DEEP_LAYERS 40u
// the most that a sum of the check lies from the exact one, in steps of a byte
#define DEEP_FAR 0.1

static embed_u64 s_deep[DEEP_COUNT];
static embed_u64 s_parts[DEEP_COUNT];
static embed_u32 s_layer[DEEP_COUNT];
static double s_right[DEEP_COUNT][4];
static embed_u32 s_rounded[DEEP_COUNT];

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

// a layer of pixels multiplied by their alpha, from the state of a generator
static void layer_drawn(unsigned int *state)
{
    for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
    {
        *state = (*state * 1664525u) + 1013904223u;
        const embed_u32 alpha = 12u + ((*state >> 24u) / 2u);
        embed_u32 pixel = alpha << 24u;
        for (embed_u32 shift = 0u; shift < 24u; shift += 8u)
        {
            pixel |= (((((*state >> shift) & 0xffu) * alpha) / 255u) << shift);
        }
        s_layer[at] = pixel;
    }
}

// the layer blended over the exact channels by `mode`
static void right_blended(embed_u32 mode)
{
    for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
    {
        const double alpha = (double)(s_layer[at] >> 24u) / 255.0;
        for (unsigned int channel = 0u; channel < 4u; channel += 1u)
        {
            const double put = (double)((s_layer[at] >> (8u * channel)) & 0xffu);
            const double had = s_right[at][channel];
            double sum = put + (had * (1.0 - alpha));
            if (mode == COMPOSITOR_ADDITIVE)
            {
                sum = put + had;
            }
            else if (mode == COMPOSITOR_SCREEN)
            {
                sum = put + (had * (1.0 - (put / 255.0)));
            }
            else if ((mode == COMPOSITOR_MULTIPLY) && (channel < 3u))
            {
                sum = ((put * had) / 255.0) + (had * (1.0 - alpha));
            }
            s_right[at][channel] = arith_min(sum, 255.0);
        }
    }
}

void test_many_layers_stay_near_the_exact_sum(void)
{
    static const embed_u32 s_modes[4] = {COMPOSITOR_NORMAL, COMPOSITOR_ADDITIVE, COMPOSITOR_SCREEN,
                                         COMPOSITOR_MULTIPLY};
    unsigned int state = 3u;
    for (unsigned int mode = 0u; mode < 4u; mode += 1u)
    {
        double farthest = 0.0;
        unsigned int apart = 0u;
        for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
        {
            const embed_u32 start = 0xff000000u | (at * 0x00030201u);
            s_deep[at] = compositor_deep(start);
            s_parts[at] = s_deep[at];
            for (unsigned int channel = 0u; channel < 4u; channel += 1u)
            {
                s_right[at][channel] = (double)((start >> (8u * channel)) & 0xffu);
            }
        }
        for (unsigned int layer = 0u; layer < DEEP_LAYERS; layer += 1u)
        {
            layer_drawn(&state);
            right_blended(s_modes[mode]);
            EMBED_CALL(compositor_deep_row, CompositorDeepCfg, .deep = s_deep, .source = s_layer, .count = DEEP_COUNT,
                       .light = COMPOSITOR_LIGHT_NONE, .dark = COMPOSITOR_DARK_NONE, .mode = s_modes[mode]);
            // one pixel at a time goes through the form with no lanes
            for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
            {
                EMBED_CALL(compositor_deep_row, CompositorDeepCfg, .deep = s_parts + at, .source = s_layer + at,
                           .count = 1u, .light = COMPOSITOR_LIGHT_NONE, .dark = COMPOSITOR_DARK_NONE,
                           .mode = s_modes[mode]);
            }
            for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
            {
                apart += (s_parts[at] != s_deep[at]) ? 1u : 0u;
                for (unsigned int channel = 0u; channel < 4u; channel += 1u)
                {
                    const double sum = (double)((s_deep[at] >> (16u * channel)) & 0xffffu) / 256.0;
                    // a sum past 255 is 255 to a pixel
                    farthest = arith_max(farthest, arith_abs(arith_min(sum, 255.0) - s_right[at][channel]));
                }
            }
        }
        cli_check(farthest < DEEP_FAR, "forty layers lie within a tenth of a step of their exact sum");
        cli_check(apart == 0u, "a row gives the deep pixels of its parts");
    }
    window_checks_ended();
}

void test_a_deep_pixel_rounds_to_the_nearest_byte(void)
{
    unsigned int wrong = 0u;
    for (embed_u32 value = 0u; value <= 0xffffu; value += DEEP_COUNT)
    {
        for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
        {
            const embed_u64 channel = ((value + at) > 0xffffu) ? 0xffffu : (value + at);
            s_deep[at] = channel | (channel << 16u) | (channel << 32u) | (channel << 48u);
        }
        compositor_deep_row_rounded(s_deep, s_rounded, DEEP_COUNT);
        for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
        {
            const embed_u32 channel = ((value + at) > 0xffffu) ? 0xffffu : (value + at);
            const embed_u32 nearest = ((channel + 128u) / 256u > 255u) ? 255u : ((channel + 128u) / 256u);
            wrong += (s_rounded[at] != (nearest * 0x01010101u)) ? 1u : 0u;
            wrong += (compositor_deep_rounded(s_deep[at]) != s_rounded[at]) ? 1u : 0u;
        }
    }
    cli_check(wrong == 0u, "each sum rounds to the nearest byte, at 255 at most");
    for (embed_u32 byte = 0u; byte < 256u; byte += 1u)
    {
        wrong += (compositor_deep_rounded(compositor_deep(byte * 0x01010101u)) != (byte * 0x01010101u)) ? 1u : 0u;
    }
    cli_check(wrong == 0u, "a pixel of bytes comes back from its deep pixel");
    window_checks_ended();
}

#define HIDE_SIDE 96u
static unsigned char s_block[1u << 21u];
static Compositor s_compositor;
static embed_u32 s_pixels[2][HIDE_SIDE * HIDE_SIDE];

// The surface composed into `pixels`, with a half clear fill over a fill of its whole. Where `below` is 1, two fills
// lie below that one
static int hidden_composed(int below, embed_u32 *pixels)
{
    EMBED_CALL(compositor_compositor_record.begin, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
               .layer = COMPOSITOR_CONTENT);
    static const embed_u32 s_colors[4] = {0xff102030u, 0x80403020u, 0xff556677u, 0x60201008u};
    int recorded = 1;
    for (unsigned int at = below ? 0u : 2u; at < 4u; at += 1u)
    {
        const embed_i32 inset = ((at % 2u) == 0u) ? 0 : 20;
        recorded &= EMBED_CALL(compositor_compositor_record.fill, CompositorFillCfg, .compositor = &s_compositor,
                               .surface = 0u, .layer = COMPOSITOR_CONTENT, .x = COMPOSITOR_FIXED(inset),
                               .y = COMPOSITOR_FIXED(inset), .width = COMPOSITOR_FIXED((embed_i32)HIDE_SIDE - inset),
                               .height = COMPOSITOR_FIXED((embed_i32)HIDE_SIDE - inset), .color = s_colors[at]);
    }
    (void)EMBED_CALL(compositor_compositor_record.end, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
                     .layer = COMPOSITOR_CONTENT);
    EMBED_CALL(compositor_compositor.damage, CompositorDamageCfg, .compositor = &s_compositor, .surface = 0u,
               .rect = {0, 0, (embed_i32)HIDE_SIDE, (embed_i32)HIDE_SIDE});
    Raster raster = {HIDE_SIDE, HIDE_SIDE, pixels, EMBED_NULL, 0ULL, 0ULL, {0, 0, 0, 0}};
    return recorded && (EMBED_CALL(compositor_compositor.compose, CompositorComposeCfg, .compositor = &s_compositor,
                                   .surface = 0u, .raster = &raster) == 4u);
}

void test_a_fill_hides_all_below_it(void)
{
    const CompositorLimitsCfg limits = {HIDE_SIDE, HIDE_SIDE, 64u, 4u, 32u, 64u, 2u, 64u, 64u};
    const int opened =
        (compositor_compositor.bytes(&limits) <= EMBED_SIZEOF(s_block)) &&
        EMBED_CALL(compositor_compositor.init, CompositorInitCfg, .compositor = &s_compositor, .limits = limits,
                   .block = s_block, .bytes = EMBED_SIZEOF(s_block)) &&
        EMBED_CALL(compositor_surface.open, CompositorSurfaceCfg, .compositor = &s_compositor, .surface = 0u,
                   .width = HIDE_SIDE, .height = HIDE_SIDE, .clear = 0xff00ff00u, .retained = 0u);
    cli_check(opened && hidden_composed(0, s_pixels[0]) && hidden_composed(1, s_pixels[1]), "both scenes are composed");
    unsigned int apart = 0u;
    for (unsigned int at = 0u; at < (HIDE_SIDE * HIDE_SIDE); at += 1u)
    {
        apart += (s_pixels[0][at] != s_pixels[1][at]) ? 1u : 0u;
    }
    cli_check((apart == 0u) && (s_pixels[0][0] == 0xff556677u), "a fill of a whole tile hides what lies below it");
    window_checks_ended();
}

// The kept layer 0 with a fill for each tile: an opaque one, a half clear one, and one that covers a part of its tile.
// The last tile stays empty
static void kept_recorded(void)
{
    static const embed_i32 s_places[3][4] = {{0, 0, 64, 64}, {64, 0, 32, 64}, {10, 70, 30, 20}};
    static const embed_u32 s_colors[3] = {0xff81027fu, 0x80402010u, 0xff0a0b0cu};
    EMBED_CALL(compositor_compositor_record.begin, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
               .layer = 0u);
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        (void)EMBED_CALL(compositor_compositor_record.fill, CompositorFillCfg, .compositor = &s_compositor,
                         .surface = 0u, .layer = 0u, .x = COMPOSITOR_FIXED(s_places[at][0]),
                         .y = COMPOSITOR_FIXED(s_places[at][1]), .width = COMPOSITOR_FIXED(s_places[at][2]),
                         .height = COMPOSITOR_FIXED(s_places[at][3]), .color = s_colors[at]);
    }
    (void)EMBED_CALL(compositor_compositor_record.end, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
                     .layer = 0u);
}

// The surface composed whole into `pixels`, with many thin layers in the layer 1 over the kept layer. The sum of thin
// layers shows a step of a deep pixel
static int kept_composed(embed_u32 *pixels)
{
    EMBED_CALL(compositor_compositor_record.begin, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
               .layer = 1u);
    for (unsigned int at = 0u; at < 20u; at += 1u)
    {
        // each channel is below the alpha of its color
        (void)EMBED_CALL(compositor_compositor_record.fill, CompositorFillCfg, .compositor = &s_compositor,
                         .surface = 0u, .layer = 1u, .x = COMPOSITOR_FIXED((embed_i32)at * 3), .y = 0,
                         .width = COMPOSITOR_FIXED(HIDE_SIDE), .height = COMPOSITOR_FIXED(HIDE_SIDE),
                         .color = 0x20000000u + (at * 0x00010001u));
    }
    (void)EMBED_CALL(compositor_compositor_record.end, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
                     .layer = 1u);
    EMBED_CALL(compositor_compositor.damage, CompositorDamageCfg, .compositor = &s_compositor, .surface = 0u,
               .rect = {0, 0, (embed_i32)HIDE_SIDE, (embed_i32)HIDE_SIDE});
    Raster raster = {HIDE_SIDE, HIDE_SIDE, pixels, EMBED_NULL, 0ULL, 0ULL, {0, 0, 0, 0}};
    return EMBED_CALL(compositor_compositor.compose, CompositorComposeCfg, .compositor = &s_compositor, .surface = 0u,
                      .raster = &raster) == 4u;
}

void test_a_kept_tile_gives_the_pixels_of_its_commands(void)
{
    const CompositorLimitsCfg limits = {HIDE_SIDE, HIDE_SIDE, 64u, 4u, 32u, 64u, 2u, 64u, 64u};
    static const embed_u32 s_clears[3] = {0xff00ff00u, 0u, 0xff102030u};
    unsigned int apart = 0u;
    int composed = 1;
    for (unsigned int turn = 0u; turn < 3u; turn += 1u)
    {
        composed = composed &&
                   EMBED_CALL(compositor_compositor.init, CompositorInitCfg, .compositor = &s_compositor,
                              .limits = limits, .block = s_block, .bytes = EMBED_SIZEOF(s_block)) &&
                   EMBED_CALL(compositor_surface.open, CompositorSurfaceCfg, .compositor = &s_compositor, .surface = 0u,
                              .width = HIDE_SIDE, .height = HIDE_SIDE, .clear = s_clears[turn], .retained = 1u);
        kept_recorded();
        // the first compose draws each pool tile from the commands, and the second one reads the pool tiles
        composed = composed && kept_composed(s_pixels[0]) && kept_composed(s_pixels[1]);
        for (unsigned int at = 0u; at < (HIDE_SIDE * HIDE_SIDE); at += 1u)
        {
            apart += (s_pixels[0][at] != s_pixels[1][at]) ? 1u : 0u;
        }
    }
    cli_check(composed, "a kept layer composes twice over each clear color");
    cli_check(apart == 0u, "a pool tile that is clear or opaque gives the pixels of its commands");
    window_checks_ended();
}

void test_opaque_pixels_lie_as_their_blend(void)
{
    unsigned int state = 9u;
    unsigned int wrong = 0u;
    for (unsigned int turn = 0u; turn < 200u; turn += 1u)
    {
        layer_drawn(&state);
        const embed_u64 below = compositor_deep((turn % 4u == 0u) ? (state & 0x00ff00ffu) : state);
        for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
        {
            s_layer[at] |= 0xff000000u;
            s_parts[at] = compositor_deep_over_one(below, s_layer[at]);
        }
        compositor_deep_opaque(s_deep, s_layer, below, DEEP_COUNT);
        for (unsigned int at = 0u; at < DEEP_COUNT; at += 1u)
        {
            wrong += (s_parts[at] != s_deep[at]) ? 1u : 0u;
        }
    }
    cli_check(wrong == 0u, "a row of opaque pixels has the deep pixels of their blend");
    window_checks_ended();
}
