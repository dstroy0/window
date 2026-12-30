// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_tip.c: the check of the tooltip. A rest on a button shows its tip as the rest ends, and another button starts
// the rest again. The box goes under its button, or above it where below has no room. A box beside its button goes at
// the right, or at the left where the right has no room, and stays inside the bounds
#include "../../window_check.h"
#include "window/tip.h"

#define TIP_WIDTH 600u
#define TIP_HEIGHT 400u

static Raster s_raster;
static const Rect s_bounds = {0, 0, (int)TIP_WIDTH, (int)TIP_HEIGHT};

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

// the pointer at `time_ms` on the button `anchor` with the label `label`
static int pointed(const char *label, const char *keys, Rect anchor, int beside, unsigned long long time_ms)
{
    return EMBED_CALL(tip_pointer.point, TipPointCfg, .label = label, .keys = keys, .anchor = anchor, .beside = beside,
                      .time_ms = time_ms);
}

static int ticked(unsigned long long time_ms)
{
    return EMBED_CALL(tip_time.tick, TipCfg, .time_ms = time_ms);
}

static unsigned long long due(void)
{
    return EMBED_CALL(window_tip_read.deadline_ms, TipCfg);
}

void test_tip_rest(void)
{
    const Rect button = {100, 50, 30, 30};
    EMBED_CALL(window_tip.init, TipCfg);
    cli_check((due() == 0ULL) && !ticked(5000ULL), "a tip on no button never shows");
    cli_check(!pointed("Search", "Ctrl+F", button, 0, 1000ULL) && (due() == 1000ULL + TIP_REST_MS),
              "a rest starts as the pointer comes onto a button");
    cli_check(!ticked(1000ULL + TIP_REST_MS - 1ULL) && ticked(1000ULL + TIP_REST_MS) && (due() == 0ULL),
              "the tip shows as the rest ends");
    cli_check(!ticked(9000ULL), "a tip that shows does not come again");
    cli_check(!pointed("Search", "Ctrl+F", button, 0, 9000ULL) && EMBED_CALL(window_tip_read.state, TipCfg)->displayed,
              "the pointer on the same button keeps the tip");
    static const Rect s_others[4] = {{101, 50, 30, 30}, {101, 51, 30, 30}, {101, 51, 31, 30}, {101, 51, 31, 31}};
    unsigned int again = 0u;
    for (unsigned int each = 0u; each < 4u; each += 1u)
    {
        const unsigned long long at = 10000ULL * (each + 1ULL);
        again += (pointed("Open", EMBED_NULL, s_others[each], 0, at) && (due() == at + TIP_REST_MS)) ? 1u : 0u;
        (void)ticked(at + TIP_REST_MS);
    }
    cli_check(again == 4u, "each other button takes the tip away and starts its own rest");
    cli_check(pointed(EMBED_NULL, EMBED_NULL, button, 0, 60000ULL) && (due() == 0ULL) && !ticked(90000ULL),
              "the tip goes as the pointer leaves the buttons");
    (void)pointed("Open", EMBED_NULL, button, 0, 91000ULL);
    cli_check(EMBED_CALL(tip_time.tick, TipCfg, .time_ms = 91000ULL, .at_once = 1), "a rest can end at once");
    window_checks_ended();
}

// the tip of a button drawn on a clear raster inside `bounds`: the place of its box
static Rect box_drawn(const char *label, const char *keys, Rect anchor, int beside, Rect bounds)
{
    (void)pointed(EMBED_NULL, EMBED_NULL, anchor, 0, 0ULL);
    (void)pointed(label, keys, anchor, beside, 0ULL);
    (void)ticked(TIP_REST_MS);
    EMBED_CALL(raster_rect_color.fill, RasterRectColorCfg, .raster = &s_raster, .rect = s_bounds, .color = 0xff000000u);
    EMBED_CALL(tip_raster.draw, TipRasterCfg, .raster = &s_raster,
               .palette = EMBED_CALL(palette_scheme.palette, PaletteCfg, .scheme = SCHEME_DARK), .bounds = bounds,
               .scale = 100);
    return EMBED_CALL(window_tip_read.state, TipCfg)->rect;
}

// the count of the pixels of the raster that a draw changed
static unsigned int changed(void)
{
    unsigned int count = 0u;
    for (unsigned int at = 0u; at < (TIP_WIDTH * TIP_HEIGHT); at += 1u)
    {
        count += (s_raster.pixels[at] != 0xff000000u) ? 1u : 0u;
    }
    return count;
}

// whether the box is inside `bounds`
static int held(Rect box, Rect bounds)
{
    return (box.width > 0) && (box.height > 0) && (box.x >= bounds.x) && (box.y >= bounds.y) &&
           (box.x + box.width <= bounds.x + bounds.width) && (box.y + box.height <= bounds.y + bounds.height);
}

void test_tip_draw(void)
{
    (void)pool_made(POOL_BYTES);
    cli_check(EMBED_CALL(window_block_size.init, BlockSizeCfg, .pages = window_block_pages(),
                         .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT),
              "the block is reserved for the monitor");
    char error_text[1024];
    VerbaLinea why = {error_text, EMBED_SIZEOF(error_text), 0ULL};
    cli_check(EMBED_CALL(window_glyphs.init, GlyphsCfg, .faces = window_glyph_faces(), .err_msg = &why),
              "the glyphs are read");
    cli_check(
        EMBED_CALL(block_raster.init, BlockRasterCfg, .raster = &s_raster, .width = TIP_WIDTH, .height = TIP_HEIGHT),
        "a raster for the tip is made");
    const Rect button = {300, 100, 30, 30};
    const Rect none = box_drawn(EMBED_NULL, EMBED_NULL, button, 0, s_bounds);
    cli_check((none.width == 0) && (changed() == 0u), "a tip on no button draws nothing");
    const Rect under = box_drawn("Search", EMBED_NULL, button, 0, s_bounds);
    const unsigned int label = changed();
    cli_check(held(under, s_bounds) && (under.y >= button.y + button.height) && (label != 0u),
              "the box goes under its button");
    // the middle of the box and that of the button, each times two
    const int off = ((2 * under.x) + under.width) - ((2 * button.x) + button.width);
    cli_check((off >= -2) && (off <= 2), "the box centers on its button");
    const Rect keyed = box_drawn("Search", "Ctrl+F", button, 0, s_bounds);
    cli_check((keyed.width > under.width + TIP_GAP) && (keyed.height == under.height), "the keys come after the label");
    const Rect foot = {300, (int)TIP_HEIGHT - 32, 30, 30};
    const Rect above = box_drawn("Search", EMBED_NULL, foot, 0, s_bounds);
    cli_check(held(above, s_bounds) && (above.y + above.height <= foot.y), "a box with no room below goes above");

    const Rect beside = box_drawn("Search", "Ctrl+F", button, 1, s_bounds);
    cli_check(held(beside, s_bounds) && (beside.x == button.x + button.width + TIP_OFF),
              "a box beside its button goes at the right");
    const Rect right = {(int)TIP_WIDTH - 32, 100, 30, 30};
    const Rect left = box_drawn("Search", EMBED_NULL, right, 1, s_bounds);
    cli_check(held(left, s_bounds) && (left.x + left.width == right.x - TIP_OFF),
              "a box with no room at the right goes at the left");
    const Rect low = box_drawn("Search", EMBED_NULL, (Rect){10, (int)TIP_HEIGHT - 4, 30, 4}, 1, s_bounds);
    const Rect high = box_drawn("Search", EMBED_NULL, (Rect){10, 0, 30, 4}, 1, s_bounds);
    cli_check(held(low, s_bounds) && held(high, s_bounds), "a box beside its button stays inside the bounds");
    const Rect narrow = box_drawn("Search", EMBED_NULL, (Rect){20, 100, 10, 30}, 1, (Rect){10, 0, 40, 400});
    cli_check(narrow.x == 10, "a box wider than the bounds begins at their edge");
    EMBED_CALL(window_block_size.free, BlockSizeCfg);
    window_checks_ended();
}
