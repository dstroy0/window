// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_compositor_capsule.c: the check of the capsule of the compositor. A capsule across covers the pixels inside its
// radius whole, and a pixel at its edge by the share that its distance gives. Its round ends reach past its ends. A
// line of no length is a disc. A slant line goes from its top end to its bottom end, at the right or at the left.
//
// Each share of a row meets its definition, by the squares of the distances alone. The two rows give the same pixels.
// The same capsule again marks no tile, and a capsule that moves marks its tiles. A radius below 0 records nothing, and
// a box with a side past 32767 pixels records nothing
#include "../../../window_check.h"
#include "graphics/compositor/compositor.h"
#include "graphics/compositor/compositor_internal.h"

#define TEST_WIDTH 128u
#define TEST_HEIGHT 64u
#define TEST_ROW 37u
#define TEST_RED 0xffff0000u

static unsigned char s_block[1u << 20u];
static Compositor s_compositor;
static embed_u32 s_pixels[TEST_WIDTH * TEST_HEIGHT];
static embed_u32 s_row[TEST_ROW];
static embed_u32 s_row_scalar[TEST_ROW];

// the pixel at x, y
static embed_u32 pixel(embed_u32 x, embed_u32 y)
{
    return s_pixels[(y * TEST_WIDTH) + x];
}

// The content layer recorded with the capsule from x0, y0 to x1, y1 with the radius `radius`, all in pixels, then
// composed. The answer of the record, and the tiles that the end of the record marked in `marked`
static int capsule_composed(float x0, float y0, float x1, float y1, float radius, embed_u32 *marked)
{
    EMBED_CALL(compositor_compositor_record.begin, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
               .layer = COMPOSITOR_CONTENT);
    // a place of the check is a few pixels, which 16.16 holds
    const int recorded =
        EMBED_CALL(compositor_compositor_record.capsule, CompositorCapsuleCfg, .compositor = &s_compositor,
                   .surface = 0u, .layer = COMPOSITOR_CONTENT, .x0 = (embed_i32)(x0 * 65536.0f),
                   .y0 = (embed_i32)(y0 * 65536.0f), .x1 = (embed_i32)(x1 * 65536.0f), .y1 = (embed_i32)(y1 * 65536.0f),
                   .radius = (embed_i32)(radius * 65536.0f), .color = TEST_RED);
    *marked = EMBED_CALL(compositor_compositor_record.end, CompositorLayerCfg, .compositor = &s_compositor,
                         .surface = 0u, .layer = COMPOSITOR_CONTENT);
    Raster raster = {TEST_WIDTH, TEST_HEIGHT, s_pixels, EMBED_NULL, 0ULL, 0ULL, {0, 0, 0, 0}};
    (void)EMBED_CALL(compositor_compositor.compose, CompositorComposeCfg, .compositor = &s_compositor, .surface = 0u,
                     .raster = &raster);
    return recorded;
}

// the red of a pixel over the clear black of the surface
static embed_u32 red_of(embed_u32 value)
{
    return (value >> 16u) & 0xffu;
}

static void across_checked(void)
{
    embed_u32 marked = 0u;
    cli_check(capsule_composed(10.0f, 10.5f, 30.0f, 10.5f, 2.25f, &marked), "a capsule records");
    cli_check((pixel(20u, 10u) == TEST_RED) && (pixel(20u, 9u) == TEST_RED) && (pixel(20u, 11u) == TEST_RED),
              "the pixels inside the radius take the whole color");
    cli_check((red_of(pixel(20u, 12u)) >= 0xbeu) && (red_of(pixel(20u, 12u)) <= 0xc0u) &&
                  (red_of(pixel(20u, 13u)) == 0u),
              "a pixel at the edge takes the share of its distance, and a pixel past it takes none");
    cli_check((pixel(8u, 10u) == TEST_RED) && (red_of(pixel(7u, 10u)) != 0u) && (red_of(pixel(6u, 10u)) == 0u),
              "the round end reaches the radius past the end of the line");
    cli_check(capsule_composed(10.0f, 10.5f, 30.0f, 10.5f, 2.25f, &marked) && (marked == 0u),
              "the same capsule again marks no tile");
}

static void disc_checked(void)
{
    embed_u32 marked = 0u;
    cli_check(capsule_composed(80.5f, 40.5f, 80.5f, 40.5f, 3.0f, &marked) && (marked != 0u) &&
                  (pixel(80u, 40u) == TEST_RED) && (pixel(82u, 40u) == TEST_RED) &&
                  (red_of(pixel(83u, 40u)) >= 0x7fu) && (red_of(pixel(83u, 40u)) <= 0x80u) &&
                  (red_of(pixel(84u, 40u)) == 0u),
              "a line of no length is a disc, and a capsule that moves marks its tiles");
}

static void slant_checked(void)
{
    embed_u32 marked = 0u;
    (void)capsule_composed(60.5f, 10.5f, 40.5f, 30.5f, 1.0f, &marked);
    cli_check((pixel(60u, 10u) == TEST_RED) && (pixel(40u, 30u) == TEST_RED) && (pixel(50u, 20u) == TEST_RED) &&
                  (red_of(pixel(40u, 10u)) == 0u) && (red_of(pixel(60u, 30u)) == 0u),
              "a line down to the left goes from its top end at the right");
    (void)capsule_composed(40.5f, 10.5f, 60.5f, 30.5f, 1.0f, &marked);
    cli_check((pixel(40u, 10u) == TEST_RED) && (pixel(60u, 30u) == TEST_RED) && (red_of(pixel(60u, 10u)) == 0u),
              "a line down to the right goes from its top end at the left");
}

static void rows_checked(void)
{
    static const float s_ends[3][5] = {
        {1.25f, 3.5f, 30.75f, 9.0f, 2.5f}, {12.0f, 0.0f, 12.0f, 0.0f, 4.0f}, {33.0f, -6.0f, 2.0f, 7.25f, 0.75f}};
    int same = 1;
    for (embed_u32 at = 0u; at < 3u; at += 1u)
    {
        for (embed_u32 row = 0u; row < 8u; row += 1u)
        {
            const float y = (float)row + 0.5f;
            EMBED_CALL(compositor_capsule_table.row, CompositorCapsuleRowCfg, .pixels = s_row, .count = TEST_ROW,
                       .x = 0.5f, .y = y, .from_x = s_ends[at][0], .from_y = s_ends[at][1], .to_x = s_ends[at][2],
                       .to_y = s_ends[at][3], .radius = s_ends[at][4], .color = TEST_RED);
            EMBED_CALL(compositor_capsule_table.row_scalar, CompositorCapsuleRowCfg, .pixels = s_row_scalar,
                       .count = TEST_ROW, .x = 0.5f, .y = y, .from_x = s_ends[at][0], .from_y = s_ends[at][1],
                       .to_x = s_ends[at][2], .to_y = s_ends[at][3], .radius = s_ends[at][4], .color = TEST_RED);
            for (embed_u32 place = 0u; place < TEST_ROW; place += 1u)
            {
                same &= (s_row[place] == s_row_scalar[place]);
            }
        }
    }
    cli_check(same, "the two rows give the same pixels");
}

__extension__ typedef __int128 Wide;

// 1 where the middle of a pixel at `x`, `y` lies at most `most` from the line from 0, 0 to `way_x`, `way_y`, all in
// 1/65536 of a pixel
static int lies_within(long long x, long long y, long long way_x, long long way_y, long long most)
{
    if (most < 0)
    {
        return 0;
    }
    const Wide along = ((Wide)x * way_x) + ((Wide)y * way_y);
    const Wide length = ((Wide)way_x * way_x) + ((Wide)way_y * way_y);
    const Wide square = (Wide)most * most;
    if ((along > 0) && (along < length))
    {
        const Wide cross = ((Wide)x * way_y) - ((Wide)y * way_x);
        return (cross * cross) <= (square * length);
    }
    const Wide end_x = (along <= 0) ? x : ((Wide)x - way_x);
    const Wide end_y = (along <= 0) ? y : ((Wide)y - way_y);
    return ((end_x * end_x) + (end_y * end_y)) <= square;
}

// a whole number from 0 to `below` less one, from the state of a generator
static int drawn(unsigned int *state, unsigned int below)
{
    *state = (*state * 1664525u) + 1013904223u;
    // the product over 2^32 is below `below`, which an int holds
    return (int)(((embed_u64)*state * below) >> 32u);
}

// The share s of a pixel is the greatest one whose threshold holds its distance. The threshold is the radius and half
// a pixel, less (2 s - 1) / 512 of a pixel. The red of the row is the share of 256 of 255, cut to a byte
static void shares_checked(void)
{
    unsigned int state = 5u;
    unsigned int wrong = 0u;
    unsigned int between = 0u;
    for (unsigned int at = 0u; at < 400u; at += 1u)
    {
        // each place is a multiple of 1/4096 of a pixel inside 64 pixels, which a float holds
        int place[5];
        for (unsigned int part = 0u; part < 4u; part += 1u)
        {
            place[part] = drawn(&state, 64u * 4096u) * 16;
        }
        // a thin capsule, one of a few pixels, and now and then a disc
        place[4] = drawn(&state, ((at % 3u) == 0u) ? 2048u : 32768u) * 16;
        if ((at % 16u) == 0u)
        {
            place[2] = place[0];
            place[3] = place[1];
        }
        const int row = drawn(&state, 64u);
        EMBED_CALL(compositor_capsule_table.row, CompositorCapsuleRowCfg, .pixels = s_row, .count = TEST_ROW, .x = 0.5f,
                   .y = (float)row + 0.5f, .from_x = (float)place[0] / 65536.0f, .from_y = (float)place[1] / 65536.0f,
                   .to_x = (float)place[2] / 65536.0f, .to_y = (float)place[3] / 65536.0f,
                   .radius = (float)place[4] / 65536.0f, .color = TEST_RED);
        for (unsigned int column = 0u; column < TEST_ROW; column += 1u)
        {
            const long long x = ((long long)column * 65536LL) + 32768LL - place[0];
            const long long y = ((long long)row * 65536LL) + 32768LL - place[1];
            unsigned int share = 0u;
            while ((share < 256u) && lies_within(x, y, (long long)place[2] - place[0], (long long)place[3] - place[1],
                                                 (long long)place[4] + 32768LL - (((2LL * share) + 1LL) * 128LL)))
            {
                share += 1u;
            }
            wrong += (red_of(s_row[column]) != ((255u * share) >> 8u)) ? 1u : 0u;
            between += ((share > 0u) && (share < 256u)) ? 1u : 0u;
        }
    }
    cli_check((wrong == 0u) && (between > 100u),
              "each share of a row is the greatest whose threshold holds its distance");
}

// The same for capsules of thousands of pixels, with a radius of up to 512. Each row starts beside a side or an end of
// its capsule, where the shares go from 0 to 256
static void long_shares_checked(void)
{
    unsigned int state = 77u;
    unsigned int wrong = 0u;
    unsigned int between = 0u;
    for (unsigned int at = 0u; at < 6000u; at += 1u)
    {
        // Each place is a multiple of 1/256 of a pixel below 8192, which a float holds. A pixel has 65536 units
        const int from_x = drawn(&state, 8192u * 256u);
        const int from_y = drawn(&state, 8192u * 256u);
        const int to_x = ((at % 5u) == 0u) ? from_x : drawn(&state, 8192u * 256u);
        const int to_y = ((at % 7u) == 0u) ? from_y : drawn(&state, 8192u * 256u);
        const int radius = drawn(&state, 1u << (5u + (at % 13u)));
        // a place of the line, and a place at the radius from it by one of eight ways
        static const int s_ways[8][2] = {{128, 0}, {-128, 0}, {0, 128},  {0, -128},
                                         {90, 90}, {-90, 90}, {90, -90}, {-90, -90}};
        const int part = drawn(&state, 257u);
        const int *const way = s_ways[at % 8u];
        const int near_x = from_x + (int)((((long long)to_x - from_x) * part) / 256LL) + ((radius / 128) * way[0]);
        const int near_y = from_y + (int)((((long long)to_y - from_y) * part) / 256LL) + ((radius / 128) * way[1]);
        const int first = (near_x / 256) - ((int)TEST_ROW / 2);
        const int row = near_y / 256;
        EMBED_CALL(compositor_capsule_table.row, CompositorCapsuleRowCfg, .pixels = s_row, .count = TEST_ROW,
                   .x = (float)first + 0.5f, .y = (float)row + 0.5f, .from_x = (float)from_x / 256.0f,
                   .from_y = (float)from_y / 256.0f, .to_x = (float)to_x / 256.0f, .to_y = (float)to_y / 256.0f,
                   .radius = (float)radius / 256.0f, .color = TEST_RED);
        for (unsigned int column = 0u; column < TEST_ROW; column += 1u)
        {
            const long long x = ((((long long)first + column) * 256LL) + 128LL - from_x) * 256LL;
            const long long y = (((long long)row * 256LL) + 128LL - from_y) * 256LL;
            const long long way_x = ((long long)to_x - from_x) * 256LL;
            const long long way_y = ((long long)to_y - from_y) * 256LL;
            const long long reach = ((long long)radius * 256LL) + 32768LL;
            // the red gives the share: it is a byte of 255 times the share over 256
            const unsigned int red = red_of(s_row[column]);
            unsigned int share = (red == 255u) ? 256u : (((red * 256u) + 254u) / 255u);
            const int holds = (share == 0u) || lies_within(x, y, way_x, way_y, reach - (((2LL * share) - 1LL) * 128LL));
            // two shares can give one red, and the greater of them holds where the red is right
            while ((share < 256u) && (((255u * (share + 1u)) >> 8u) == red))
            {
                share += 1u;
            }
            const int past = (share < 256u) && lies_within(x, y, way_x, way_y, reach - (((2LL * share) + 1LL) * 128LL));
            wrong += (!holds || past) ? 1u : 0u;
            between += ((red > 0u) && (red < 255u)) ? 1u : 0u;
        }
    }
    cli_check((wrong == 0u) && (between > 10000u), "each share of a long capsule is right at its sides and its ends");
}

// Capsules of many sizes over each other, some with alpha, against the same capsules from the scalar row and the deep
// blend of each pixel. The two have the same pixels
static void drawn_checked(void)
{
    static embed_u64 deep[TEST_WIDTH * TEST_HEIGHT];
    unsigned int state = 41u;
    unsigned int wrong = 0u;
    for (unsigned int turn = 0u; turn < 40u; turn += 1u)
    {
        for (unsigned int at = 0u; at < (TEST_WIDTH * TEST_HEIGHT); at += 1u)
        {
            deep[at] = compositor_deep(0xff000000u);
        }
        EMBED_CALL(compositor_compositor_record.begin, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
                   .layer = COMPOSITOR_CONTENT);
        for (unsigned int at = 0u; at < 24u; at += 1u)
        {
            // each place is a multiple of 1/16 of a pixel, which a float holds
            float place[4];
            for (unsigned int part = 0u; part < 4u; part += 1u)
            {
                place[part] = ((float)drawn(&state, ((part % 2u) == 0u) ? 2400u : 1400u) / 16.0f) - 10.0f;
            }
            const float radius = (float)drawn(&state, 260u) / 16.0f;
            const embed_u32 alpha = ((at % 3u) == 0u) ? (embed_u32)drawn(&state, 256u) : 255u;
            const embed_u32 share = alpha + (alpha >> 7u);
            const embed_u32 color =
                compositor_covered(0xff000000u | ((embed_u32)drawn(&state, 256u) << 16u) |
                                       ((embed_u32)drawn(&state, 256u) << 8u) | (embed_u32)drawn(&state, 256u),
                                   share);
            (void)EMBED_CALL(compositor_compositor_record.capsule, CompositorCapsuleCfg, .compositor = &s_compositor,
                             .surface = 0u, .layer = COMPOSITOR_CONTENT, .x0 = (embed_i32)(place[0] * 65536.0f),
                             .y0 = (embed_i32)(place[1] * 65536.0f), .x1 = (embed_i32)(place[2] * 65536.0f),
                             .y1 = (embed_i32)(place[3] * 65536.0f), .radius = (embed_i32)(radius * 65536.0f),
                             .color = color);
            for (unsigned int row = 0u; row < TEST_HEIGHT; row += 1u)
            {
                static embed_u32 scalar[TEST_WIDTH];
                EMBED_CALL(compositor_capsule_table.row_scalar, CompositorCapsuleRowCfg, .pixels = scalar,
                           .count = TEST_WIDTH, .x = 0.5f, .y = (float)row + 0.5f, .from_x = place[0],
                           .from_y = place[1], .to_x = place[2], .to_y = place[3], .radius = radius, .color = color);
                for (unsigned int column = 0u; column < TEST_WIDTH; column += 1u)
                {
                    embed_u64 *const pixel_deep = &deep[(row * TEST_WIDTH) + column];
                    *pixel_deep = compositor_deep_over_one(*pixel_deep, scalar[column]);
                }
            }
        }
        (void)EMBED_CALL(compositor_compositor_record.end, CompositorLayerCfg, .compositor = &s_compositor,
                         .surface = 0u, .layer = COMPOSITOR_CONTENT);
        Raster raster = {TEST_WIDTH, TEST_HEIGHT, s_pixels, EMBED_NULL, 0ULL, 0ULL, {0, 0, 0, 0}};
        (void)EMBED_CALL(compositor_compositor.compose, CompositorComposeCfg, .compositor = &s_compositor,
                         .surface = 0u, .raster = &raster);
        for (unsigned int at = 0u; at < (TEST_WIDTH * TEST_HEIGHT); at += 1u)
        {
            wrong += (s_pixels[at] != compositor_deep_rounded(deep[at])) ? 1u : 0u;
        }
    }
    cli_check(wrong == 0u, "capsules over each other have the pixels of the scalar row and the scalar blend");
}

static void refusals_checked(void)
{
    embed_u32 marked = 0u;
    cli_check(!capsule_composed(10.0f, 10.0f, 20.0f, 10.0f, -1.0f, &marked) &&
                  !capsule_composed(10.0f, 10.0f, 32767.0f, 10.0f, 1.0f, &marked),
              "a radius below 0 or a place past 32767 pixels records nothing");
    cli_check(!capsule_composed(-20000.0f, 10.0f, 20000.0f, 10.0f, 1.0f, &marked) &&
                  !capsule_composed(10.0f, -20000.0f, 10.0f, 20000.0f, 1.0f, &marked),
              "a box with a side past 32767 pixels records nothing");
}

void setUp(void)
{
}

void tearDown(void)
{
}

void test_compositor_capsule_checks(void)
{
    const CompositorLimitsCfg limits = {256u, 192u, 64u, 4u, 32u, 64u, 2u, 64u, 64u};
    cli_check(EMBED_CALL(compositor_compositor.init, CompositorInitCfg, .compositor = &s_compositor, .limits = limits,
                         .block = s_block, .bytes = EMBED_SIZEOF(s_block)) &&
                  EMBED_CALL(compositor_surface.open, CompositorSurfaceCfg, .compositor = &s_compositor, .surface = 0u,
                             .width = TEST_WIDTH, .height = TEST_HEIGHT, .clear = 0xff000000u, .retained = 0u),
              "the compositor and its surface open");
    across_checked();
    disc_checked();
    slant_checked();
    rows_checked();
    shares_checked();
    long_shares_checked();
    drawn_checked();
    refusals_checked();
    window_checks_ended();
}
