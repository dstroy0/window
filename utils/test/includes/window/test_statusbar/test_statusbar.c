// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_statusbar.c: the check of the bar at the foot. Each item writes its text, and an item that has none takes no
// room. The places of the bar are those that a press hits. A notice that is too long ends in an ellipsis
#include "../../window_check.h"
#include "window/statusbar.h"

#define STATUS_WIDTH 1200u
#define STATUS_HEIGHT 600u

static WindowFrame s_frame;
static Raster s_raster;

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

// the text of an item of the program
static void host_text(const WindowStatusbarCfg *args)
{
    (void)cellul.copy(&(CatenaFinitaCfg){.dst = args->text, .src = "host", .cap = args->size});
}

// the crumbs of the program, forty pixels wide
static GlyphsFixed crumbs_drawn(const WindowStatusCrumbsCfg *args)
{
    return args->x_fixed + GLYPHS_FIXED(40);
}

static const WindowStatusItem s_items[WINDOW_STATUS_ITEMS] = {
    {"lock", WINDOW_STATUS_ITEM_LOCK},           {"indentation", WINDOW_STATUS_ITEM_INDENTATION},
    {"encoding", WINDOW_STATUS_ITEM_ENCODING},   {"line-ends", WINDOW_STATUS_ITEM_LINE_ENDS},
    {"selection", WINDOW_STATUS_ITEM_SELECTION}, {"cursor", WINDOW_STATUS_ITEM_CURSOR},
    {"focus", WINDOW_STATUS_ITEM_FOCUS},         {"memory", WINDOW_STATUS_ITEM_MEMORY},
    {"host", WINDOW_STATUS_ITEM_HOST},
};

// the count of the pixels of the bar that a draw of `status` changes, and the places of the bar
static unsigned int drawn(const WindowStatus *status, WindowStatusPlaces *places)
{
    EMBED_CALL(raster_rect_color.fill, RasterRectColorCfg, .raster = &s_raster,
               .rect = (Rect){0, 0, (int)STATUS_WIDTH, (int)STATUS_HEIGHT}, .color = 0xff000000u);
    EMBED_CALL(window_statusbar_status.draw, WindowStatusbarStatusCfg, .status = status, .raster = &s_raster,
               .palette = EMBED_CALL(palette_scheme.palette, PaletteCfg, .scheme = SCHEME_DARK), .frame = &s_frame,
               .places = places);
    unsigned int count = 0u;
    for (unsigned int at = 0u; at < (STATUS_WIDTH * STATUS_HEIGHT); at += 1u)
    {
        count += (s_raster.pixels[at] != 0xff000000u) ? 1u : 0u;
    }
    return count;
}

static unsigned int hit(const WindowStatus *status, Rect place)
{
    return EMBED_CALL(window_statusbar_x.hit, WindowStatusbarXCfg, .status = status, .frame = &s_frame,
                      .x = place.x + (place.width / 2), .y = place.y + (place.height / 2));
}

static void memory_checked(unsigned long long bytes, const char *wanted)
{
    char text[WINDOW_STATUS_TEXT];
    EMBED_CALL(window_statusbar_bytes.status_memory_text, WindowStatusbarBytesCfg, .bytes = bytes, .text = text,
               .size = EMBED_SIZEOF(text));
    cli_check_text(text, CLI_UNITY_LENGTH(text), wanted, wanted);
}

void test_statusbar_texts(void)
{
    char text[WINDOW_STATUS_TEXT];
    memory_checked(1536ULL * 1024ULL, "1.5 MB");
    memory_checked(250ULL * 1024ULL * 1024ULL, "250 MB");
    WindowStatus status = {.line = 11ULL, .col = 4ULL, .anchor_line = 11ULL, .anchor_col = 1ULL, .indent_tabs = 1};
    EMBED_CALL(window_statusbar.status_cursor_text, WindowStatusbarCfg, .status = &status, .text = text,
               .size = EMBED_SIZEOF(text));
    cli_check_text(text, CLI_UNITY_LENGTH(text), "12:5", "the cursor counts from one");
    EMBED_CALL(window_statusbar.status_selection_text, WindowStatusbarCfg, .status = &status, .text = text,
               .size = EMBED_SIZEOF(text));
    cli_check_text(text, CLI_UNITY_LENGTH(text), "3 selected", "a selection in a line has its characters");
    EMBED_CALL(window_statusbar.status_indent_text, WindowStatusbarCfg, .status = &status, .text = text,
               .size = EMBED_SIZEOF(text));
    cli_check_text(text, CLI_UNITY_LENGTH(text), "Tab 4", "a tab has the step of four where none is set");
    status.anchor_col = status.col;
    status.indent_tabs = 0;
    status.indent_size = 2u;
    EMBED_CALL(window_statusbar.status_selection_text, WindowStatusbarCfg, .status = &status, .text = text,
               .size = EMBED_SIZEOF(text));
    cli_check(text[0] == 0, "a selection of nothing has no text");
    EMBED_CALL(window_statusbar.status_indent_text, WindowStatusbarCfg, .status = &status, .text = text,
               .size = EMBED_SIZEOF(text));
    cli_check_text(text, CLI_UNITY_LENGTH(text), "2 spaces", "spaces have their step");
    window_checks_ended();
}

void test_statusbar_draw(void)
{
    (void)pool_made(POOL_BYTES);
    cli_check(EMBED_CALL(window_block_size.init, BlockSizeCfg, .pages = window_block_pages(),
                         .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT),
              "the block is reserved for the monitor");
    char error_text[1024];
    VerbaLinea why = {error_text, EMBED_SIZEOF(error_text), 0ULL};
    cli_check(EMBED_CALL(window_glyphs.init, GlyphsCfg, .faces = window_glyph_faces(), .err_msg = &why),
              "the glyphs are read");
    EMBED_CALL(frame_scale.layout, FrameScaleCfg, .frame = &s_frame, .width = STATUS_WIDTH, .height = STATUS_HEIGHT,
               .scale = SCALE_ONE);
    cli_check(EMBED_CALL(block_raster.init, BlockRasterCfg, .raster = &s_raster, .width = STATUS_WIDTH,
                         .height = STATUS_HEIGHT),
              "a raster for the frame is made");
    WindowStatusPlaces places;
    WindowStatus status = {.items = s_items, .items_count = WINDOW_STATUS_ITEMS, .item_text = host_text};
    WindowStatusLayout layout = WINDOW_STATUS_LAYOUT_FIRST;
    const unsigned int host = drawn(&status, &places);
    cli_check(host != 0u, "the item of the program shows with no file open");
    layout.hidden = 1u << 8u;
    status.layout = &layout;
    cli_check(drawn(&status, &places) == 0u, "an item that the layout hides does not show");
    status.has_cursor = 1;
    const unsigned int editing = drawn(&status, &places);
    cli_check(editing > host, "the items of the editor show with a cursor");
    status.memory = 5ULL * 1024ULL * 1024ULL;
    const unsigned int memory = drawn(&status, &places);
    cli_check(memory > editing, "the memory shows after its reading");
    cli_check((places.focus.width == 0) && (places.notice.width == 0) && (places.silence.width == 0),
              "a bar with no notice has no place to press");
    status.focus = 1;
    status.focus_waiting = 3u;
    status.notice = "The file is saved";
    (void)drawn(&status, &places);
    cli_check((places.focus.width > 0) && (places.notice.width > 0) && (places.silence.width > 0),
              "each place of the bar shows");
    cli_check(places.notice.x + places.notice.width <= places.silence.x, "the silence is after the notice");
    cli_check(places.silence.x + places.silence.width <= places.focus.x, "the items are after the silence");
    cli_check(hit(&status, places.notice) == WINDOW_HIT_STATUS_NOTICE, "a press hits the notice");
    cli_check(hit(&status, places.silence) == WINDOW_HIT_STATUS_SILENCE, "a press hits the silence");
    cli_check(hit(&status, places.focus) == WINDOW_HIT_STATUS_FOCUS, "a press hits the focus");
    cli_check(hit(&status, (Rect){0, 0, 2, 2}) == WINDOW_HIT_NONE, "a press off the bar hits nothing");
    const int before = places.notice.x;
    status.crumbs = crumbs_drawn;
    status.notice_alone = 1;
    (void)drawn(&status, &places);
    cli_check((places.notice.x > before + 40) && (places.silence.width == 0), "a notice alone is after the crumbs");
    status.notice_failed = 1;
    status.notice =
        "A notice that is far too long for the half of the window that it can have, with \u00e9 and \u20ac in it. "
        "It goes on and on, and it has more words than any person reads in the bar at the foot of a window. "
        "The rest of this notice is there to pass the width of the bar.";
    (void)drawn(&status, &places);
    cli_check(places.notice.width <= (int)((STATUS_WIDTH * WINDOW_STATUS_NOTICE_SHARE) / 100u) + 20,
              "a long notice stops at its share of the window");
    window_checks_ended();
}

void test_statusbar_badges(void)
{
    static const WindowStatusItem items[] = {{"plugins", WINDOW_STATUS_ITEM_PLUGINS}};
    WindowStatus status = {.items = items, .items_count = 1u};
    WindowStatusPlaces places;
    cli_check(drawn(&status, &places) == 0u, "no badge takes no room");
    status.badge = "short";
    const unsigned int one = drawn(&status, &places);
    status.badge = "a badge of a plugin that is longer than the share of the window that the badges take, and it "
                   "goes on past that share until the ellipsis ends it, which this text is long enough to reach";
    const unsigned int cut = drawn(&status, &places);
    cli_check((one != 0u) && (cut > one), "a badge shows, and a long one shows more");
    unsigned int outside = 0u;
    for (unsigned int at = 0u; at < (STATUS_WIDTH * STATUS_HEIGHT); at += 1u)
    {
        const unsigned int start = STATUS_WIDTH - ((STATUS_WIDTH * WINDOW_STATUS_BADGE_SHARE) / 100u) - 40u;
        outside += ((s_raster.pixels[at] != 0xff000000u) && ((at % STATUS_WIDTH) < start)) ? 1u : 0u;
    }
    cli_check(outside == 0u, "a long badge stops at its share of the window");
    EMBED_CALL(window_block_size.free, BlockSizeCfg);
    window_checks_ended();
}
