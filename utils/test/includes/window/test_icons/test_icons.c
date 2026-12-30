// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_icons.c: the check of the draw of icons. The program gives the shapes, and a name finds its shape. A shape draws
// from its lines, its dots, its filled path, its own box or the teeth of the cog. The cache gives a drawn icon again,
// and a full cache empties. A polygon fills the pixels inside it
#include "../../window_check.h"
#include "window/icons.h"

#define ICON_SIDE 32u

static const float s_dot[3] = {8.0f, 8.0f, 3.0f};
static const float s_wide_box[4] = {0.0f, 0.0f, 32.0f, 8.0f};
// the shapes of the check, in the byte order of their names
static const IconShape s_shapes[] = {
    {.name = "box", .path = {"M0 4L32 4"}, .box = s_wide_box},
    {.name = "cog", .cog = 1},
    {.name = "dot", .fill = s_dot, .fills = 1u},
    {.name = "lines", .path = {"M2 8L14 8", "M8 2L8 14"}},
    {.name = "solid", .filled = "M4 4L12 4L12 12L4 12z"},
};
#define ICON_SHAPES (EMBED_SIZEOF(s_shapes) / EMBED_SIZEOF(s_shapes[0]))

static const RasterMask *icon(const char *name, unsigned int size)
{
    return EMBED_CALL(window_icons.icon, IconsCfg, .name = name, .size = size, .stroke = ICON_STROKE);
}

// the cover of the pixel at x, y of the icon `mask`, in the units of a square of sixteen
static unsigned int cover_at(const RasterMask *mask, unsigned int x, unsigned int y)
{
    return (mask != EMBED_NULL) ? mask->cover[(y * 2u * mask->width) + (x * 2u)] : 0u;
}

static void names_checked(void)
{
    cli_check(!EMBED_CALL(window_icons.ready, IconsCfg), "the icons are not ready before their start");
    EMBED_CALL(window_icons.init, IconsCfg, .shapes_count = 4u);
    cli_check(EMBED_CALL(window_icons.ready, IconsCfg) &&
                  !EMBED_CALL(window_icons.icon_by_name, IconsCfg, .name = "box"),
              "a program with no shapes has no icon");
    EMBED_CALL(window_icons.init, IconsCfg, .shapes = s_shapes, .shapes_count = ICON_SHAPES);
    unsigned int found = 0u;
    for (unsigned int each = 0u; each < ICON_SHAPES; each += 1u)
    {
        found += EMBED_CALL(window_icons.icon_by_name, IconsCfg, .name = s_shapes[each].name) ? 1u : 0u;
    }
    cli_check(found == ICON_SHAPES, "each shape has its name");
    cli_check(!EMBED_CALL(window_icons.icon_by_name, IconsCfg, .name = "a") &&
                  !EMBED_CALL(window_icons.icon_by_name, IconsCfg, .name = "do") &&
                  !EMBED_CALL(window_icons.icon_by_name, IconsCfg, .name = "dots") &&
                  !EMBED_CALL(window_icons.icon_by_name, IconsCfg, .name = "z"),
              "a part of a name and a longer name find nothing");
    cli_check((icon("none", ICON_SIDE) == EMBED_NULL) && (icon("box", 0u) == EMBED_NULL),
              "no shape and no size draw no icon");
}

static void shapes_checked(void)
{
    const RasterMask *mask = icon("lines", ICON_SIDE);
    cli_check((mask != EMBED_NULL) && (mask->width == ICON_SIDE) && (mask->height == ICON_SIDE) &&
                  (cover_at(mask, 4u, 8u) > 128u) && (cover_at(mask, 8u, 4u) > 128u) && (cover_at(mask, 4u, 4u) == 0u),
              "an icon draws each of its paths");
    mask = icon("dot", ICON_SIDE);
    cli_check((cover_at(mask, 8u, 8u) == 255u) && (cover_at(mask, 2u, 2u) == 0u), "a dot is a disc");
    mask = icon("solid", ICON_SIDE);
    cli_check((cover_at(mask, 8u, 8u) == 255u) && (cover_at(mask, 5u, 11u) == 255u) && (cover_at(mask, 2u, 8u) == 0u),
              "a closed path fills whole");
    mask = icon("cog", ICON_SIDE);
    // the first tooth points to the right, and the middle of the cog is clear
    cli_check((cover_at(mask, 14u, 8u) != 0u) && (cover_at(mask, 8u, 8u) == 0u), "the cog draws from its teeth");
    mask = icon("box", ICON_SIDE);
    cli_check((cover_at(mask, 2u, 8u) != 0u) && (cover_at(mask, 13u, 8u) != 0u) && (cover_at(mask, 8u, 2u) == 0u),
              "a shape on its own box fits the square about its middle");
}

static void cache_checked(void)
{
    const RasterMask *const first = icon("dot", 24u);
    cli_check((first != EMBED_NULL) && (icon("dot", 24u) == first) && (icon("dot", 25u) != first),
              "the cache gives a drawn icon again at its size");
    unsigned int drawn = 0u;
    for (unsigned int size = 1u; size <= ICON_CACHE_ENTRIES + 8u; size += 1u)
    {
        const RasterMask *const mask = icon("solid", size);
        drawn += ((mask != EMBED_NULL) && (mask->width == size)) ? 1u : 0u;
    }
    cli_check(drawn == ICON_CACHE_ENTRIES + 8u, "a full cache empties and draws on");
    EMBED_CALL(window_icons.end, IconsCfg);
    cli_check(!EMBED_CALL(window_icons.ready, IconsCfg), "the icons are not ready after their end");
}

void setUp(void)
{
}

void tearDown(void)
{
}

void test_icons_checks(void)
{
    (void)pool_made(POOL_BYTES);
    cli_check(EMBED_CALL(window_block_size.init, BlockSizeCfg, .pages = window_block_pages(),
                         .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT),
              "the block is reserved for the monitor");
    names_checked();
    shapes_checked();
    cache_checked();
    float cover[64] = {0.0f};
    static const float s_corners[8] = {2.0f, 2.0f, 6.0f, 2.0f, 6.0f, 6.0f, 2.0f, 6.0f};
    icons_polygon_fill(&(IconsCoverCfg){.cover = cover, .width = 8u, .height = 8u, .corner = s_corners, .corners = 4u});
    cli_check((cover[(3u * 8u) + 3u] > 0.9f) && (cover[(3u * 8u) + 1u] < 0.1f) && (cover[(6u * 8u) + 3u] < 0.1f),
              "a polygon fills the pixels inside it");
    EMBED_CALL(window_block_size.free, BlockSizeCfg);
    window_checks_ended();
}
