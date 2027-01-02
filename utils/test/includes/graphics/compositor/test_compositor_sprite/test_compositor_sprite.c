// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-TEST_FIXED(3)-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_compositor_sprite.c: the check of the sprite of the compositor, the rectangle of an image through a matrix. A
// scale repeats each texel, a turn moves the first texel, and a mirror puts the last texel first. A sprite with no
// scale and no turn gives the pixels of a region. A reach past the rectangle repeats it, and the linear filter blends
// four texels.
//
// The same sprite again marks no tile, and each field that changes marks its tiles. A matrix of no area draws nothing.
// The lamps read the normal map and the mask of a sprite through its matrix. Its normals turn with it. A region with
// the diagonal flip has the pixels, the normals and the mask of the sprite of the same turn. Last, sprites of many
// matrices draw, and each pixel is the texel that a lamp reads there.
//
// A triangle covers the pixels that the fill of a mesh covers, and its colors are near those of the fill. Two triangles
// that share a side cover no pixel twice and leave none. Each pixel is the texel that a lamp reads there
#include "../../../window_check.h"
#include "graphics/compositor/compositor.h"
#include "graphics/compositor/compositor_internal.h"
#include "memoria_operor/memoria_operor.h"

#define TEST_WIDTH 128u
#define TEST_HEIGHT 64u
#define TEST_GROUND 0xff101010u
// a whole number of pixels or of texels in 16.16
#define TEST_FIXED(whole_) ((embed_i64)(whole_) * 65536LL)
#define TEST_RED 0xffff0000u
#define TEST_GREEN 0xff00ff00u
#define TEST_BLUE 0xff0000ffu
#define TEST_WHITE 0xffffffffu
#define TEST_BLACK 0xff000000u
#define TEST_YELLOW 0xffffff00u
#define TEST_CYAN 0xff00ffffu
#define TEST_MAGENTA 0xffff00ffu

// the images of the check: the eight colors, a white and a black texel, a gray, the normals and the mask of the gray
#define TEST_COLORS 0u
#define TEST_PAIR 1u
#define TEST_GRAY 2u
#define TEST_NORMALS 3u
#define TEST_ACROSS 4u
#define TEST_MASK 5u

static unsigned char s_block[1u << 22u];
static unsigned char s_room[1u << 16u];
static Compositor s_compositor;
static embed_u32 s_pixels[TEST_WIDTH * TEST_HEIGHT];
static embed_u32 s_region[TEST_WIDTH * TEST_HEIGHT];

static const embed_u32 s_colors[8] = {TEST_RED,   TEST_GREEN,  TEST_BLUE, TEST_WHITE,
                                      TEST_BLACK, TEST_YELLOW, TEST_CYAN, TEST_MAGENTA};
static const embed_u32 s_pair[2] = {TEST_WHITE, TEST_BLACK};
static const embed_u32 s_gray[8] = {0xff808080u, 0xff808080u, 0xff808080u, 0xff808080u,
                                    0xff808080u, 0xff808080u, 0xff808080u, 0xff808080u};
// a normal of each way and share, no two texels the same
static const embed_u32 s_normals[8] = {0xffff80c0u, 0xff80ffa0u, 0xff0080e0u, 0xff8000b0u,
                                       0xffc0c0d0u, 0xff40c0f0u, 0xffc040ffu, 0xff4040c8u};
// the normal across the image, out of no plane
static const embed_u32 s_across[8] = {0xffff8080u, 0xffff8080u, 0xffff8080u, 0xffff8080u,
                                      0xffff8080u, 0xffff8080u, 0xffff8080u, 0xffff8080u};
// the red of the mask is whole on the first column alone
static const embed_u32 s_mask[8] = {TEST_RED, TEST_BLACK, TEST_BLACK, TEST_BLACK,
                                    TEST_RED, TEST_BLACK, TEST_BLACK, TEST_BLACK};

// the pixel at x, y
static embed_u32 pixel(embed_u32 x, embed_u32 y)
{
    return s_pixels[(y * TEST_WIDTH) + x];
}

static void begun(void)
{
    EMBED_CALL(compositor_compositor_record.begin, CompositorLayerCfg, .compositor = &s_compositor, .surface = 0u,
               .layer = COMPOSITOR_CONTENT);
}

// the record of the content layer ended and composed. The answer is the count of the tiles that the end marked
static embed_u32 ended(void)
{
    const embed_u32 marked = EMBED_CALL(compositor_compositor_record.end, CompositorLayerCfg,
                                        .compositor = &s_compositor, .surface = 0u, .layer = COMPOSITOR_CONTENT);
    Raster raster = {TEST_WIDTH, TEST_HEIGHT, s_pixels, EMBED_NULL, 0ULL, 0ULL, {0, 0, 0, 0}};
    (void)EMBED_CALL(compositor_compositor.compose, CompositorComposeCfg, .compositor = &s_compositor, .surface = 0u,
                     .raster = &raster);
    return marked;
}

// The content layer recorded with the sprite `sprite` alone, then composed. The answer is the answer of the record, and
// `marked` takes the tiles that the end of the record marked
static int sprite_composed(const CompositorSpriteCfg *sprite, embed_u32 *marked)
{
    begun();
    const int recorded = compositor_compositor_record.sprite(sprite);
    *marked = ended();
    return recorded;
}

// The whole rectangle of the colors at x, y through the matrix of the four numbers, with the nearest filter. Each
// number is in 16.16
static CompositorSpriteCfg colors_sprite(embed_i64 x, embed_i64 y, embed_i64 across_x, embed_i64 down_x,
                                         embed_i64 across_y, embed_i64 down_y)
{
    return (CompositorSpriteCfg){.compositor = &s_compositor,
                                 .surface = 0u,
                                 .layer = COMPOSITOR_CONTENT,
                                 .x = x,
                                 .y = y,
                                 .matrix = {across_x, down_x, across_y, down_y},
                                 .reach_x = TEST_FIXED(4),
                                 .reach_y = TEST_FIXED(2),
                                 .image = TEST_COLORS,
                                 .width = 4u,
                                 .height = 2u,
                                 .light = COMPOSITOR_LIGHT_NONE};
}

// 1 where each pixel of the last compose is the pixel of `other`
static int pixels_same(const embed_u32 *other)
{
    int same = 1;
    for (embed_u32 at = 0u; at < (TEST_WIDTH * TEST_HEIGHT); at += 1u)
    {
        same &= (s_pixels[at] == other[at]);
    }
    return same;
}

// The whole rectangle of the image `image` as a region at x, y with the flip `flip`, composed into s_region. It reads
// the normals of the check where `lit` is 1, and the mask of the check where `masked` is 1
static int region_composed(embed_u32 image, embed_i32 x, embed_i32 y, embed_u32 flip, int lit, int masked)
{
    begun();
    const int recorded =
        EMBED_CALL(compositor_compositor_record.region, CompositorRegionCfg, .compositor = &s_compositor, .surface = 0u,
                   .layer = COMPOSITOR_CONTENT, .x = COMPOSITOR_FIXED(x), .y = COMPOSITOR_FIXED(y), .image = image,
                   .width = 4u, .height = 2u, .light = COMPOSITOR_LIGHT_NONE, .flip = flip, .lit = lit,
                   .normals = lit ? TEST_NORMALS : 0u, .masked = masked, .mask = masked ? TEST_MASK : 0u);
    (void)ended();
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = s_region, .src = s_pixels, .bytes = EMBED_SIZEOF(s_region));
    return recorded;
}

static void matrix_checked(void)
{
    embed_u32 marked = 0u;
    const CompositorSpriteCfg scaled =
        colors_sprite(TEST_FIXED(30), TEST_FIXED(10), TEST_FIXED(2), 0, 0, TEST_FIXED(2));
    cli_check(sprite_composed(&scaled, &marked) && (pixel(30u, 10u) == TEST_RED) && (pixel(31u, 11u) == TEST_RED) &&
                  (pixel(32u, 10u) == TEST_GREEN) && (pixel(37u, 13u) == TEST_MAGENTA) &&
                  (pixel(38u, 10u) == TEST_GROUND) && (pixel(30u, 14u) == TEST_GROUND),
              "a scale of 2 gives each texel two pixels across and down");
    const CompositorSpriteCfg turned =
        colors_sprite(TEST_FIXED(10), TEST_FIXED(20), 0, TEST_FIXED(1), TEST_FIXED(-1), 0);
    cli_check(sprite_composed(&turned, &marked) && (pixel(10u, 19u) == TEST_RED) && (pixel(10u, 16u) == TEST_WHITE) &&
                  (pixel(11u, 19u) == TEST_BLACK) && (pixel(12u, 19u) == TEST_GROUND) &&
                  (pixel(10u, 20u) == TEST_GROUND),
              "a quarter turn puts the first texel at the bottom and the last at the top");
    const CompositorSpriteCfg mirrored =
        colors_sprite(TEST_FIXED(50), TEST_FIXED(10), TEST_FIXED(-1), 0, 0, TEST_FIXED(1));
    cli_check(sprite_composed(&mirrored, &marked) && (pixel(49u, 10u) == TEST_RED) && (pixel(46u, 10u) == TEST_WHITE) &&
                  (pixel(50u, 10u) == TEST_GROUND) && (pixel(45u, 10u) == TEST_GROUND),
              "a scale of -1 across puts the last texel first");
    const int region = region_composed(TEST_COLORS, 62, 10, 0u, 0, 0);
    const CompositorSpriteCfg plain = colors_sprite(TEST_FIXED(62), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    cli_check(region && sprite_composed(&plain, &marked) && pixels_same(s_region),
              "a sprite with no scale and no turn gives the pixels of a region, over two tiles");
}

static void reach_checked(void)
{
    embed_u32 marked = 0u;
    CompositorSpriteCfg repeated = colors_sprite(TEST_FIXED(70), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    repeated.reach_x = TEST_FIXED(10);
    cli_check(sprite_composed(&repeated, &marked) && (pixel(74u, 10u) == TEST_RED) && (pixel(79u, 10u) == TEST_GREEN) &&
                  (pixel(80u, 10u) == TEST_GROUND),
              "a reach past the rectangle repeats it, and it ends at the reach");
    CompositorSpriteCfg filtered = colors_sprite(TEST_FIXED(20), TEST_FIXED(40), TEST_FIXED(4), 0, 0, TEST_FIXED(1));
    filtered.image = TEST_PAIR;
    filtered.width = 2u;
    filtered.height = 1u;
    filtered.reach_x = TEST_FIXED(2);
    filtered.reach_y = TEST_FIXED(1);
    filtered.filter = COMPOSITOR_FILTER_LINEAR;
    cli_check(sprite_composed(&filtered, &marked) && (pixel(20u, 40u) == TEST_WHITE) &&
                  (pixel(23u, 40u) == 0xff9f9f9fu) && (pixel(27u, 40u) == TEST_BLACK),
              "the linear filter blends the two texels about a pixel by their shares");
    filtered.filter = COMPOSITOR_FILTER_NEAREST;
    cli_check(sprite_composed(&filtered, &marked) && (marked != 0u) && (pixel(23u, 40u) == TEST_WHITE) &&
                  (pixel(24u, 40u) == TEST_BLACK),
              "the nearest filter gives one of the two texels, and a new filter marks the tile");
}

// Each pair keeps the box of its command. Thus the field that differs alone marks the tile
static void changes_checked(void)
{
    embed_u32 marked = 0u;
    CompositorSpriteCfg sprite = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    (void)sprite_composed(&sprite, &marked);
    cli_check(sprite_composed(&sprite, &marked) && (marked == 0u), "the same sprite again marks no tile");
    sprite.matrix[0] = TEST_FIXED(3) / 2;
    cli_check(sprite_composed(&sprite, &marked) && (marked != 0u), "one number of the matrix that changes marks tiles");
    const CompositorSpriteCfg plain = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    const CompositorSpriteCfg mirrored =
        colors_sprite(TEST_FIXED(14), TEST_FIXED(10), TEST_FIXED(-1), 0, 0, TEST_FIXED(1));
    (void)sprite_composed(&plain, &marked);
    cli_check(sprite_composed(&mirrored, &marked) && (marked != 0u) && (pixel(10u, 10u) == TEST_WHITE),
              "a mirror inside the same box marks the tile");
    CompositorSpriteCfg narrow = plain;
    narrow.width = 2u;
    (void)sprite_composed(&plain, &marked);
    cli_check(sprite_composed(&narrow, &marked) && (marked != 0u) && (pixel(12u, 10u) == TEST_RED),
              "a narrower rectangle inside the same box marks the tile");
    CompositorSpriteCfg low = plain;
    low.height = 1u;
    (void)sprite_composed(&plain, &marked);
    cli_check(sprite_composed(&low, &marked) && (marked != 0u) && (pixel(10u, 11u) == TEST_RED),
              "a lower rectangle inside the same box marks the tile");
}

// Two triangles with the same box and the same way back to the image, and another third corner each. The second one
// marks the tile, and a pixel that the first one alone covers is clear
static void corners_checked(void)
{
    CompositorTriangleCfg call = {.compositor = &s_compositor,
                                  .surface = 0u,
                                  .layer = COMPOSITOR_CONTENT,
                                  .image = TEST_COLORS,
                                  .width = 4u,
                                  .height = 2u,
                                  .light = COMPOSITOR_LIGHT_NONE,
                                  .corners = {{2560, 2560}, {4608, 2560}, {2560, 4608}},
                                  .texels = {{0, 0}, {65536, 0}, {0, 65536}}};
    begun();
    int recorded = compositor_compositor_record.triangle(&call);
    (void)ended();
    const embed_u32 first = pixel(11u, 11u);
    call.corners[0][0] = 4608;
    call.corners[0][1] = 4608;
    call.texels[0][0] = 65536;
    call.texels[0][1] = 65536;
    begun();
    recorded = recorded && compositor_compositor_record.triangle(&call);
    const embed_u32 marked = ended();
    cli_check(recorded && (marked != 0u) && (first != TEST_GROUND) && (pixel(11u, 11u) == TEST_GROUND),
              "a corner that moves inside the same box marks the tile");
}

static void refusals_checked(void)
{
    embed_u32 marked = 0u;
    begun();
    (void)ended();
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = s_region, .src = s_pixels, .bytes = EMBED_SIZEOF(s_region));
    const CompositorSpriteCfg empty = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), 0, 0, 0, 0);
    CompositorSpriteCfg none = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    none.reach_x = 0;
    const CompositorSpriteCfg apart =
        colors_sprite(TEST_FIXED(1000000000), TEST_FIXED(-1000000000), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    cli_check(sprite_composed(&empty, &marked) && sprite_composed(&none, &marked) && sprite_composed(&apart, &marked) &&
                  (marked == 0u) && pixels_same(s_region),
              "a matrix or a reach of no area, or a place off each surface, draws nothing and is no refusal");
    const CompositorSpriteCfg large =
        colors_sprite(TEST_FIXED(-60000), TEST_FIXED(-20000), TEST_FIXED(30000), 0, 0, TEST_FIXED(30000));
    cli_check(sprite_composed(&large, &marked) && (pixel(0u, 0u) == TEST_BLUE) && (pixel(127u, 63u) == TEST_BLUE),
              "a sprite far larger than the surface covers it with the texel that lies there");
    CompositorSpriteCfg past = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    past.source_x = 3u;
    CompositorSpriteCfg wide = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    wide.reach_x = TEST_FIXED(1000000000);
    CompositorSpriteCfg strange = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    strange.filter = COMPOSITOR_FILTER_LINEAR + 1u;
    CompositorSpriteCfg unnamed = colors_sprite(TEST_FIXED(10), TEST_FIXED(10), TEST_FIXED(1), 0, 0, TEST_FIXED(1));
    unnamed.lit = 1;
    unnamed.normals = TEST_PAIR;
    cli_check(!sprite_composed(&past, &marked) && !sprite_composed(&wide, &marked) &&
                  !sprite_composed(&strange, &marked) && !sprite_composed(&unnamed, &marked),
              "a rectangle past its image, a reach past its bound, no such filter, or normals of other sides refuse");
}

// a white spot at x, y in the style `style`, all round, whole over its disc. It reads the normals at each pixel
static int spot_set(float x, float y, embed_u32 style)
{
    const CompositorLamp lamp = {.kind = COMPOSITOR_LAMP_SPOT,
                                 .layers = 1u << COMPOSITOR_CONTENT,
                                 .style = style,
                                 .color = TEST_WHITE,
                                 .intensity = 1.0f,
                                 .x = x,
                                 .y = y,
                                 .inner_radius = 60.0f,
                                 .outer_radius = 60.0f,
                                 .inner_angle = 360.0f,
                                 .outer_angle = 360.0f,
                                 .falloff_strength = 0.5f,
                                 .normals = COMPOSITOR_NORMALS_ACCURATE,
                                 .normal_distance = 4.0f};
    return EMBED_CALL(compositor_lamp.set, CompositorLampsCfg, .compositor = &s_compositor, .surface = 0u,
                      .lamps = &lamp, .count = 1u, .points = EMBED_NULL, .point_count = 0u, .styles = EMBED_NULL);
}

// the gray at x, y through the matrix of the four numbers, with the normals of the image `normals`
static CompositorSpriteCfg gray_sprite(embed_i64 x, embed_i64 y, embed_i64 across_x, embed_i64 down_x,
                                       embed_i64 across_y, embed_i64 down_y, embed_u32 normals)
{
    CompositorSpriteCfg sprite = colors_sprite(x, y, across_x, down_x, across_y, down_y);
    sprite.image = TEST_GRAY;
    sprite.lit = 1;
    sprite.normals = normals;
    return sprite;
}

// A region with the diagonal flip is the sprite whose matrix takes the way across the image down, and the way down the
// image across. The two have the same pixels with no light on them. They have the same pixels where a lamp reads their
// normals, and where a style reads their mask. The region of 2 by 4 pixels goes over the edge of a tile
static void diagonals_checked(void)
{
    embed_u32 marked = 0u;
    int same[3] = {1, 1, 1};
    for (embed_u32 turn = 0u; turn < 4u; turn += 1u)
    {
        const embed_u32 flip = COMPOSITOR_FLIP_DIAGONAL | turn;
        const embed_i64 across = ((flip & COMPOSITOR_FLIP_ACROSS) != 0u) ? TEST_FIXED(-1) : TEST_FIXED(1);
        const embed_i64 down = ((flip & COMPOSITOR_FLIP_DOWN) != 0u) ? TEST_FIXED(-1) : TEST_FIXED(1);
        const embed_i64 x = (across < 0) ? TEST_FIXED(65) : TEST_FIXED(63);
        const embed_i64 y = (down < 0) ? TEST_FIXED(34) : TEST_FIXED(30);
        const CompositorSpriteCfg plain = colors_sprite(x, y, 0, across, down, 0);
        same[0] &= spot_set(70.0f, 20.0f, 0u) && region_composed(TEST_COLORS, 63, 30, flip, 0, 0) &&
                   sprite_composed(&plain, &marked) && pixels_same(s_region) && (pixel(63u, 30u) != TEST_GROUND);
        const CompositorSpriteCfg lit = gray_sprite(x, y, 0, across, down, 0, TEST_NORMALS);
        same[1] &= region_composed(TEST_GRAY, 63, 30, flip, 1, 0) && sprite_composed(&lit, &marked) &&
                   pixels_same(s_region) && (pixel(63u, 30u) != TEST_GROUND);
        CompositorSpriteCfg masked = lit;
        masked.lit = 0;
        masked.masked = 1;
        masked.mask = TEST_MASK;
        same[2] &= spot_set(64.0f, 32.0f, 2u) && region_composed(TEST_GRAY, 63, 30, flip, 0, 1) &&
                   sprite_composed(&masked, &marked) && pixels_same(s_region);
        // the first column of the mask is the first row of the region, or its last where the region turns over down
        const embed_u32 whole = (down < 0) ? 33u : 30u;
        same[2] &= ((pixel(63u, whole) & 0xffu) != 0u) && ((pixel(64u, whole) & 0xffu) != 0u) &&
                   ((pixel(63u, 63u - whole) & 0xffu) == 0u);
    }
    cli_check(same[0], "a region turned across its diagonal has the pixels of the sprite of the same turn");
    cli_check(same[1], "a lamp lights its normals as it lights those of that sprite");
    cli_check(same[2], "a style reads its mask as it reads the mask of that sprite");
}

static void lamps_checked(void)
{
    embed_u32 marked = 0u;
    int same = spot_set(70.0f, 20.0f, 0u);
    for (embed_u32 flip = 0u; flip < 4u; flip += 1u)
    {
        const embed_i64 across = ((flip & COMPOSITOR_FLIP_ACROSS) != 0u) ? TEST_FIXED(-1) : TEST_FIXED(1);
        const embed_i64 down = ((flip & COMPOSITOR_FLIP_DOWN) != 0u) ? TEST_FIXED(-1) : TEST_FIXED(1);
        same &= region_composed(TEST_GRAY, 62, 30, flip, 1, 0);
        const CompositorSpriteCfg sprite =
            gray_sprite((across < 0) ? TEST_FIXED(66) : TEST_FIXED(62), (down < 0) ? TEST_FIXED(32) : TEST_FIXED(30),
                        across, 0, 0, down, TEST_NORMALS);
        same &= sprite_composed(&sprite, &marked) && pixels_same(s_region) && (pixel(62u, 30u) != TEST_GROUND);
    }
    cli_check(same, "a lamp lights a mirrored sprite as it lights the region of the same flip");
    diagonals_checked();
    // the normal goes across the image, and the turn takes that way up on the surface
    const CompositorSpriteCfg turned =
        gray_sprite(TEST_FIXED(40), TEST_FIXED(34), 0, TEST_FIXED(1), TEST_FIXED(-1), 0, TEST_ACROSS);
    const int above = spot_set(41.0f, 8.0f, 0u) && sprite_composed(&turned, &marked);
    const embed_u32 lit = pixel(40u, 32u) & 0xffu;
    const int below = spot_set(41.0f, 56.0f, 0u) && sprite_composed(&turned, &marked);
    const embed_u32 dark = pixel(40u, 32u) & 0xffu;
    cli_check(above && below && (lit > 0x70u) && (dark == 0u),
              "the normals of a turned sprite turn with it: a lamp above lights them, and a lamp below does not");
    // a scale that differs across and down does not change the length of a way
    const CompositorSpriteCfg stretched =
        gray_sprite(TEST_FIXED(40), TEST_FIXED(34), 0, TEST_FIXED(8), TEST_FIXED(-1), 0, TEST_ACROSS);
    cli_check(spot_set(41.0f, 8.0f, 0u) && sprite_composed(&stretched, &marked) && ((pixel(40u, 32u) & 0xffu) == lit),
              "a scale does not change the length of the normals");
    CompositorSpriteCfg masked =
        gray_sprite(TEST_FIXED(40), TEST_FIXED(30), TEST_FIXED(2), 0, 0, TEST_FIXED(2), TEST_ACROSS);
    masked.lit = 0;
    masked.masked = 1;
    masked.mask = TEST_MASK;
    cli_check(spot_set(41.0f, 31.0f, 2u) && sprite_composed(&masked, &marked) && ((pixel(41u, 32u) & 0xffu) != 0u) &&
                  ((pixel(42u, 32u) & 0xffu) == 0u),
              "a style with the red mask reads the mask through the matrix");
}

// the next number of the sequence of the check in 16.16, from `least` to `most`
static embed_i64 drawn_number(embed_u32 *state, embed_i64 least, embed_i64 most)
{
    *state = (*state * 1664525u) + 1013904223u;
    // the way from the least to the most is far below 2^39
    return least + (((most - least) * (embed_i64)(*state >> 8u)) / 16777216LL);
}

// 1 where each pixel of the last compose is the texel of the command `command`, or the ground where the texel is clear
static int texels_same(const CompositorCommand *command)
{
    const CompositorImage *const image = &s_compositor.image[command->image];
    int same = 1;
    for (embed_i32 at = 0; at < (embed_i32)(TEST_WIDTH * TEST_HEIGHT); at += 1)
    {
        const embed_u32 texel =
            compositor_sprite_texel(command, image, at % (embed_i32)TEST_WIDTH, at / (embed_i32)TEST_WIDTH);
        same &= (s_pixels[at] == ((texel == 0u) ? TEST_GROUND : texel));
    }
    return same;
}

// Sprites of the opaque colors through many matrices, with each filter, whole and in parts, and with a reach that
// repeats
static void rows_checked(void)
{
    embed_u32 state = 7u;
    embed_u32 marked = 0u;
    int same = 1;
    for (embed_u32 at = 0u; at < 600u; at += 1u)
    {
        const embed_i64 most = ((at % 3u) == 0u) ? (TEST_FIXED(3) / 2) : TEST_FIXED(30);
        CompositorSpriteCfg sprite = colors_sprite(
            drawn_number(&state, TEST_FIXED(-40), TEST_FIXED(140)),
            drawn_number(&state, TEST_FIXED(-40), TEST_FIXED(100)), drawn_number(&state, -most, most),
            drawn_number(&state, -most, most), drawn_number(&state, -most, most), drawn_number(&state, -most, most));
        // a scale with no turn has a row of the image for each row of the window
        sprite.matrix[1] = ((at % 5u) == 0u) ? 0 : sprite.matrix[1];
        sprite.matrix[2] = ((at % 5u) == 0u) ? 0 : sprite.matrix[2];
        sprite.filter = at % 2u;
        sprite.source_x = (at / 2u) % 2u;
        sprite.width = 1u + ((at / 4u) % 3u);
        sprite.source_y = (at / 8u) % 2u;
        sprite.height = 2u - sprite.source_y;
        sprite.reach_x = ((at % 4u) == 0u) ? drawn_number(&state, 6554, TEST_FIXED(40)) : TEST_FIXED(sprite.width);
        sprite.reach_y = ((at % 7u) == 0u) ? drawn_number(&state, 6554, TEST_FIXED(40)) : TEST_FIXED(sprite.height);
        const int recorded = sprite_composed(&sprite, &marked);
        const CompositorLayer *const layer = &s_compositor.surface[0].layer[COMPOSITOR_CONTENT];
        same &= recorded && ((layer->shown_count == 0u) || texels_same(&layer->shown[0]));
    }
    cli_check(same, "each pixel of a sprite is the texel that a lamp reads there, at each matrix, filter and reach");
}

// the image `handle` of the check named: `pixels`, `width` by `height`
// the next number below `most` of the generator `state`
static unsigned int drawn(unsigned int *state, unsigned int most)
{
    *state = (*state * 1664525u) + 1013904223u;
    return (unsigned int)(((unsigned long long)*state * most) >> 32u);
}

// The triangle of the corners `places` and the texels `texels` of the image `image` recorded in the content layer
static int triangle_recorded(embed_u32 image, const embed_u32 *side, const float *places, const float *uvs,
                             const embed_u32 *corners, embed_u32 filter, embed_u32 light)
{
    CompositorTriangleCfg call = {.compositor = &s_compositor,
                                  .surface = 0u,
                                  .layer = COMPOSITOR_CONTENT,
                                  .image = image,
                                  .width = side[0],
                                  .height = side[1],
                                  .filter = filter,
                                  .light = light};
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        // the fill of a mesh takes floats. A place is a part of 1/16 of a pixel, and a place on the image is 0 or 1
        call.corners[at][0] = (embed_i64)(places[2u * corners[at]] * 256.0f);
        call.corners[at][1] = (embed_i64)(places[(2u * corners[at]) + 1u] * 256.0f);
        call.texels[at][0] = (embed_i32)uvs[2u * corners[at]] * (embed_i32)side[0] * 65536;
        call.texels[at][1] = (embed_i32)uvs[(2u * corners[at]) + 1u] * (embed_i32)side[1] * 65536;
    }
    return compositor_compositor_record.triangle(&call);
}

// the most that a channel of `one` lies from the same channel of `other`
static unsigned int apart_of(embed_u32 one, embed_u32 other)
{
    unsigned int most = 0u;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        const unsigned int first = (one >> shift) & 0xffu;
        const unsigned int second = (other >> shift) & 0xffu;
        const unsigned int apart = (first > second) ? (first - second) : (second - first);
        most = (apart > most) ? apart : most;
    }
    return most;
}

static void triangles_checked(void)
{
    static const embed_u32 s_corners[6] = {0u, 1u, 2u, 2u, 1u, 3u};
    static const float s_uvs[8] = {0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f};
    static const embed_u32 s_side[2] = {4u, 2u};
    static embed_u32 filled[TEST_WIDTH * TEST_HEIGHT];
    const Raster source = {4u, 2u, (Color *)(void *)s_colors, EMBED_NULL, 0ULL, 0ULL, {0, 0, 0, 0}};
    Raster target = {TEST_WIDTH, TEST_HEIGHT, filled, EMBED_NULL, 0ULL, 0ULL, {0, 0, 0, 0}};
    unsigned int state = 77u;
    unsigned int uncovered = 0u;
    unsigned int farthest = 0u;
    unsigned int seams = 0u;
    unsigned int lamps = 0u;
    int recorded = 1;
    for (unsigned int turn = 0u; turn < 400u; turn += 1u)
    {
        float places[8];
        for (unsigned int at = 0u; at < 8u; at += 1u)
        {
            // each place is a part of 1/16 of a pixel, which a float holds
            places[at] = ((float)drawn(&state, ((at % 2u) == 0u) ? 2600u : 1400u) / 16.0f) - 16.0f;
        }
        const int linear = (turn % 2u) != 0u;
        for (unsigned int at = 0u; at < (TEST_WIDTH * TEST_HEIGHT); at += 1u)
        {
            filled[at] = TEST_GROUND;
        }
        recorded = recorded && EMBED_CALL(compositor_mesh.triangles, CompositorTrianglesCfg, .target = &target,
                                          .source = &source, .positions = places, .uvs = s_uvs, .triangles = s_corners,
                                          .vertices = 4u, .count = 3u, .linear = linear, .premultiplied = 1);
        begun();
        recorded =
            recorded && triangle_recorded(TEST_COLORS, s_side, places, s_uvs, s_corners,
                                          linear ? COMPOSITOR_FILTER_LINEAR : COMPOSITOR_FILTER_NEAREST, TEST_WHITE);
        (void)ended();
        const CompositorLayer *const layer = &s_compositor.surface[0].layer[COMPOSITOR_CONTENT];
        for (unsigned int at = 0u; at < (TEST_WIDTH * TEST_HEIGHT); at += 1u)
        {
            uncovered += ((filled[at] == TEST_GROUND) != (s_pixels[at] == TEST_GROUND)) ? 1u : 0u;
            const unsigned int apart = linear ? apart_of(filled[at], s_pixels[at]) : 0u;
            farthest = (apart > farthest) ? apart : farthest;
            // a place of the surface is a small whole number
            const embed_u32 texel =
                (layer->shown_count == 0u)
                    ? 0u
                    : compositor_sprite_texel(&layer->shown[0], &s_compositor.image[TEST_COLORS],
                                              (embed_i32)(at % TEST_WIDTH), (embed_i32)(at / TEST_WIDTH));
            lamps += (((texel == 0u) ? TEST_GROUND : texel) != s_pixels[at]) ? 1u : 0u;
        }
        // A white quad at half alpha in two triangles. A pixel of a seam would have none of it or two of it. The last
        // corner closes a parallelogram, and thus the two do not lie over each other
        places[6] = (places[2] + places[4]) - places[0];
        places[7] = (places[3] + places[5]) - places[1];
        begun();
        recorded = recorded && triangle_recorded(TEST_GRAY, s_side, places, s_uvs, s_corners, 0u, 0x80808080u) &&
                   triangle_recorded(TEST_GRAY, s_side, places, s_uvs, &s_corners[3], 0u, 0x80808080u);
        (void)ended();
        embed_u32 once = 0u;
        for (unsigned int at = 0u; at < (TEST_WIDTH * TEST_HEIGHT); at += 1u)
        {
            once = ((once == 0u) && (s_pixels[at] != TEST_GROUND)) ? s_pixels[at] : once;
            seams += ((s_pixels[at] != TEST_GROUND) && (s_pixels[at] != once)) ? 1u : 0u;
        }
        for (unsigned int row = 0u; row < TEST_HEIGHT; row += 1u)
        {
            // the pixels of a parallelogram on a row are one run
            unsigned int runs = 0u;
            for (unsigned int column = 0u; column < TEST_WIDTH; column += 1u)
            {
                const int on = pixel(column, row) != TEST_GROUND;
                runs += (on && ((column == 0u) || (pixel(column - 1u, row) == TEST_GROUND))) ? 1u : 0u;
            }
            seams += (runs > 1u) ? 1u : 0u;
        }
    }
    cli_check(recorded, "each triangle is recorded");
    cli_check(uncovered == 0u, "a triangle covers the pixels that the fill of a mesh covers");
    cli_check(farthest <= 2u, "the colors of a triangle are near those of the fill of a mesh");
    cli_check(lamps == 0u, "a lamp reads the texels that a triangle draws");
    cli_check(seams == 0u, "two triangles that share a side cover each pixel once");
    const float flat[6] = {1.0f, 1.0f, 9.0f, 9.0f, 5.0f, 5.0f};
    const float far_off[6] = {0.0f, 0.0f, 3000000.0f, 0.0f, 0.0f, 9.0f};
    begun();
    cli_check(triangle_recorded(TEST_COLORS, s_side, flat, s_uvs, s_corners, 0u, TEST_WHITE) &&
                  (s_compositor.surface[0].layer[COMPOSITOR_CONTENT].recorded_count == 0u),
              "a triangle with no area draws nothing");
    cli_check(!triangle_recorded(TEST_COLORS, s_side, far_off, s_uvs, s_corners, 0u, TEST_WHITE) &&
                  !triangle_recorded(COMPOSITOR_IMAGES, s_side, far_off, s_uvs, s_corners, 0u, TEST_WHITE),
              "a corner too far off and an image that is not there are refusals");
    (void)ended();
}

static int image_named(embed_u32 handle, const embed_u32 *pixels, embed_u32 width, embed_u32 height)
{
    return EMBED_CALL(compositor_compositor.image, CompositorImageCfg, .compositor = &s_compositor, .image = handle,
                      .pixels = pixels, .width = width, .height = height);
}

void setUp(void)
{
}

void tearDown(void)
{
}

void test_compositor_sprite_checks(void)
{
    const CompositorLimitsCfg limits = {256u, 192u, 64u, 4u, 32u, 64u, 2u, 64u, 64u, 1u};
    cli_check(EMBED_CALL(compositor_compositor.init, CompositorInitCfg, .compositor = &s_compositor, .limits = limits,
                         .block = s_block, .bytes = EMBED_SIZEOF(s_block)) &&
                  EMBED_CALL(compositor_surface.open, CompositorSurfaceCfg, .compositor = &s_compositor, .surface = 0u,
                             .width = TEST_WIDTH, .height = TEST_HEIGHT, .clear = TEST_GROUND, .retained = 0u) &&
                  image_named(TEST_COLORS, s_colors, 4u, 2u) && image_named(TEST_PAIR, s_pair, 2u, 1u) &&
                  image_named(TEST_GRAY, s_gray, 4u, 2u) && image_named(TEST_NORMALS, s_normals, 4u, 2u) &&
                  image_named(TEST_ACROSS, s_across, 4u, 2u) && image_named(TEST_MASK, s_mask, 4u, 2u),
              "the compositor and its surface open, and the images are named");
    matrix_checked();
    reach_checked();
    changes_checked();
    corners_checked();
    refusals_checked();
    rows_checked();
    triangles_checked();
    const CompositorRoomCfg room = {&s_compositor, s_room, EMBED_SIZEOF(s_room), 2u, 4u, 4u};
    cli_check(compositor_lamp.roomed(&room), "the compositor takes the room of its lamps");
    lamps_checked();
    window_checks_ended();
}
