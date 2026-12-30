// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_backdrop.c: the check of an image behind a part of the window. An image covers its place at its share, and the
// ground keeps its alpha. A wide image and a tall one each show their middle. The draw stays inside the place, the
// raster and the clip. An image with no pixels, no share or no place draws nothing
#include "../../window_check.h"
#include "window/backdrop.h"

#define BACKDROP_SIDE 8u
// the ground of a check, with an alpha of its own, and the color of a plain image
#define BACKDROP_GROUND 0x80000000u
#define BACKDROP_COLOR 0xffc86432u

static Color s_pixels[BACKDROP_SIDE * BACKDROP_SIDE];
static Raster s_raster = {.width = BACKDROP_SIDE, .height = BACKDROP_SIDE, .pixels = s_pixels};
static const Rect s_whole = {0, 0, (int)BACKDROP_SIDE, (int)BACKDROP_SIDE};

// The image drawn at `percent` over `place` on a clear ground: the count of the pixels that changed
static unsigned int drawn(const Raster *image, Rect place, unsigned int percent)
{
    for (unsigned int at = 0u; at < (BACKDROP_SIDE * BACKDROP_SIDE); at += 1u)
    {
        s_pixels[at] = BACKDROP_GROUND;
    }
    EMBED_CALL(window_backdrop.draw, BackdropCfg, .raster = &s_raster, .image = image, .place = place,
               .percent = percent);
    unsigned int count = 0u;
    for (unsigned int at = 0u; at < (BACKDROP_SIDE * BACKDROP_SIDE); at += 1u)
    {
        count += (s_pixels[at] != BACKDROP_GROUND) ? 1u : 0u;
    }
    return count;
}

static void share_checked(void)
{
    Color color = BACKDROP_COLOR;
    const Raster image = {.width = 1u, .height = 1u, .pixels = &color};
    cli_check((drawn(&image, s_whole, 100u) == (BACKDROP_SIDE * BACKDROP_SIDE)) && (s_pixels[0] == 0x80c86432u) &&
                  (s_pixels[(BACKDROP_SIDE * BACKDROP_SIDE) - 1u] == 0x80c86432u),
              "a whole image covers its place, and the ground keeps its alpha");
    cli_check((drawn(&image, s_whole, 50u) == (BACKDROP_SIDE * BACKDROP_SIDE)) && (s_pixels[0] == 0x80643219u),
              "an image at half its share goes half over the ground");
    color = BACKDROP_COLOR & 0x00ffffffu;
    cli_check(drawn(&image, s_whole, 100u) == 0u, "a clear image leaves the ground");
}

// whether the pixels go from dark to light over eight steps of `step` pixels, from the first
static int lightens(unsigned int step)
{
    int right = (RED_OF(s_pixels[0]) < 32u) && (RED_OF(s_pixels[7u * step]) > 224u);
    for (unsigned int at = 1u; at < BACKDROP_SIDE; at += 1u)
    {
        right = right && (RED_OF(s_pixels[at * step]) > RED_OF(s_pixels[(at - 1u) * step]));
    }
    return right;
}

static void shapes_checked(void)
{
    static Color s_pair[2] = {0xff000000u, 0xffffffffu};
    const Raster wide = {.width = 2u, .height = 1u, .pixels = s_pair};
    (void)drawn(&wide, s_whole, 100u);
    cli_check(lightens(1u) && (s_pixels[3] == s_pixels[(7u * BACKDROP_SIDE) + 3u]),
              "a wide image shows its middle, and each pixel mixes the pixels about it");
    const Raster tall = {.width = 1u, .height = 2u, .pixels = s_pair};
    (void)drawn(&tall, s_whole, 100u);
    cli_check(lightens(BACKDROP_SIDE) && (s_pixels[3u * BACKDROP_SIDE] == s_pixels[(3u * BACKDROP_SIDE) + 7u]),
              "a tall image shows its middle");
    static Color s_line[64];
    for (unsigned int at = 0u; at < 64u; at += 1u)
    {
        s_line[at] = BACKDROP_COLOR;
    }
    const Raster row = {.width = 64u, .height = 1u, .pixels = s_line};
    cli_check(drawn(&row, (Rect){2, 0, 1, 8}, 100u) == 8u, "a line of pixels covers a place of the other shape");
    const Raster column = {.width = 1u, .height = 64u, .pixels = s_line};
    cli_check(drawn(&column, (Rect){0, 2, 8, 1}, 100u) == 8u, "a column of pixels covers a place of the other shape");
}

static void bounds_checked(void)
{
    Color color = BACKDROP_COLOR;
    const Raster image = {.width = 1u, .height = 1u, .pixels = &color};
    cli_check((drawn(&image, (Rect){-4, -4, 8, 8}, 100u) == 16u) && (s_pixels[0] != BACKDROP_GROUND) &&
                  (s_pixels[4] == BACKDROP_GROUND),
              "a place past the raster draws its part inside");
    cli_check(drawn(&image, (Rect){20, 20, 8, 8}, 100u) == 0u, "a place off the raster draws nothing");
    s_raster.clip = (Rect){2, 3, 2, 1};
    cli_check((drawn(&image, s_whole, 100u) == 2u) && (s_pixels[(3u * BACKDROP_SIDE) + 2u] != BACKDROP_GROUND),
              "the draw stays inside the clip");
    s_raster.clip = (Rect){0, 0, 0, 0};
}

static void nothing_checked(void)
{
    Color color = BACKDROP_COLOR;
    const Raster image = {.width = 1u, .height = 1u, .pixels = &color};
    const Raster none = {.width = 1u, .height = 1u};
    const Raster narrow = {.width = 0u, .height = 1u, .pixels = &color};
    const Raster flat = {.width = 1u, .height = 0u, .pixels = &color};
    cli_check((drawn(&none, s_whole, 100u) == 0u) && (drawn(&narrow, s_whole, 100u) == 0u) &&
                  (drawn(&flat, s_whole, 100u) == 0u),
              "an image with no pixels draws nothing");
    cli_check((drawn(&image, s_whole, 0u) == 0u) && (drawn(&image, (Rect){0, 0, 0, 8}, 100u) == 0u) &&
                  (drawn(&image, (Rect){0, 0, 8, -1}, 100u) == 0u),
              "no share and no place draw nothing");
}

void setUp(void)
{
}

void tearDown(void)
{
}

void test_backdrop_checks(void)
{
    share_checked();
    shapes_checked();
    bounds_checked();
    nothing_checked();
    window_checks_ended();
}
