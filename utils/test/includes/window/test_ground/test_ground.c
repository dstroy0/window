// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_ground.c: the check of the ground of the lattice. A paint that leaves an area out draws each pixel outside the
// area as a paint of the whole does. The paint writes nothing deep in the area, and the ground tells what its drawing
// left out
#include "../../window_check.h"
#include "window/block.h"
#include "window/ground.h"

#define GROUND_WIDTH 800u
#define GROUND_HEIGHT 600u
// a color that no paint of the lattice gives
#define GROUND_UNTOUCHED 0xffff00ffu
// a moment on the clock of the ground at which the lattice moves
#define GROUND_MOVES_MS 60000ULL

void setUp(void)
{
}

void tearDown(void)
{
}

// each pixel of `raster` in the color that no paint gives
static void untouched(Raster *raster)
{
    EMBED_CALL(raster_rect_color.fill, RasterRectColorCfg, .raster = raster,
               .rect = (Rect){0, 0, (int)GROUND_WIDTH, (int)GROUND_HEIGHT}, .color = GROUND_UNTOUCHED);
}

// the count of the pixels of `one` that differ from `other`, inside `rect` where `in` is 1, and else outside it
static unsigned int differ(const Raster *one, const Raster *other, Rect rect, int in)
{
    unsigned int count = 0u;
    for (int y = 0; y < (int)GROUND_HEIGHT; y += 1)
    {
        for (int x = 0; x < (int)GROUND_WIDTH; x += 1)
        {
            const unsigned int at = ((unsigned int)y * one->width) + (unsigned int)x;
            const int holds = EMBED_CALL(glass_raster_rect.rect_holds, RasterRectCfg, .rect = rect, .x = x, .y = y);
            count += ((holds == in) && (one->pixels[at] != other->pixels[at])) ? 1u : 0u;
        }
    }
    return count;
}

void test_ground_checks(void)
{
    (void)pool_made(POOL_BYTES);
    cli_check(EMBED_CALL(window_block_size.init, BlockSizeCfg, .pages = window_block_pages(),
                         .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT),
              "the block is reserved for the monitor");
    const Palette *const palette = EMBED_CALL(palette_scheme.palette, PaletteCfg, .scheme = SCHEME_DARK);
    Raster shown;
    Raster next;
    Raster whole;
    Raster blank;
    Raster *const rasters[4] = {&shown, &next, &whole, &blank};
    int made = 1;
    for (unsigned int at = 0u; at < 4u; at += 1u)
    {
        made = EMBED_CALL(block_raster.init, BlockRasterCfg, .raster = rasters[at], .width = GROUND_WIDTH,
                          .height = GROUND_HEIGHT, .part = (at < 2u) ? BLOCK_FRAMES : BLOCK_BACKGROUND,
                          .segment = at % 2u) &&
               made;
    }
    cli_check(made, "four rasters are made");
    static Background ground;
    cli_check(EMBED_CALL(window_background.init, BackgroundCfg, .background_fill = &ground, .now_ms = 0ULL),
              "the ground has a lattice");
    cli_check(EMBED_CALL(window_background_raster.layout, BackgroundRasterCfg, .background_fill = &ground,
                         .raster = &shown, .raster_next = &next, .width = GROUND_WIDTH, .height = GROUND_HEIGHT,
                         .scale = 100, .palette = palette, .now_ms = 0ULL),
              "the lattice is laid out");
    const Rect area = {60, 90, 700, 440};
    const Rect deep = {70, 100, 680, 420};
    untouched(&next);
    const unsigned long long whole_next_ms =
        EMBED_CALL(background_paint_table.paint, BackgroundPaintCfg, .background_fill = &ground,
                   .elapsed_ms = GROUND_MOVES_MS, .deep = palette->deep);
    memor.cpy(&(MemoriaCfg){.dst = whole.pixels,
                            .src = next.pixels,
                            .bytes = (embed_word)next.width * GROUND_HEIGHT * EMBED_SIZEOF(Color)});
    untouched(&blank);
    cli_check(differ(&whole, &blank, area, 1) == (unsigned int)(area.width * area.height),
              "a paint with no hidden area writes each pixel");
    untouched(&next);
    const unsigned long long part_next_ms =
        EMBED_CALL(background_paint_table.paint, BackgroundPaintCfg, .background_fill = &ground,
                   .elapsed_ms = GROUND_MOVES_MS, .deep = palette->deep, .hidden = area);
    cli_check(part_next_ms == whole_next_ms, "the two paints give the same moment for the next draw");
    cli_check(differ(&next, &whole, area, 0) == 0u, "outside the hidden area the two paints are the same");
    cli_check(differ(&next, &blank, deep, 1) == 0u, "deep in the hidden area the paint writes nothing");
    EMBED_CALL(background_paint_table.shown, BackgroundPaintCfg, .background_fill = &ground,
               .next_draw_ms = part_next_ms, .hidden = area);
    cli_check((ground.raster_hidden.width == area.width) && (ground.raster.pixels == next.pixels),
              "the ground shows the paint, and tells the area that it left out");
    EMBED_CALL(window_background_raster.draw, BackgroundRasterCfg, .background_fill = &ground, .palette = palette,
               .now_ms = GROUND_MOVES_MS);
    cli_check((ground.raster_hidden.width == 0) && (differ(&ground.raster, &whole, area, 1) == 0u),
              "a draw with no hidden area gives the whole ground again");
    EMBED_CALL(window_background.free, BackgroundCfg, .background_fill = &ground);
    EMBED_CALL(window_block_size.free, BlockSizeCfg);
    window_checks_ended();
}
