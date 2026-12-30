// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_top_menu.c: the check of the row across the head of the window. The tools are in a row, and a press hits the
// tool under it. The name of the tree goes before the tools, and a long name stops at its width. The pointed tool and
// the marked tool each draw their own pixels. Hidden tools take no press and draw nothing
#include "../../window_check.h"
#include "window/lights.h"
#include "window/top_menu.h"

#define TOP_WIDTH 1200u
#define TOP_HEIGHT 600u
#define TOP_TOOLS 3u

static WindowFrame s_frame;
static Raster s_raster;
static Buttons s_buttons;
static Color s_before[TOP_WIDTH * 80u];

// the one icon of the check, which the library takes from its program
static const IconShape s_icon = {.name = "search", .path = {"M3 3L13 13M13 3L3 13"}};

// a tool with a character, one with an icon, and one whose icon is not there
static const TopMenuTool s_tools[TOP_TOOLS] = {
    {"help", "?", "help"}, {"search", "search", "search"}, {"none", "no-such-icon", "none"}};

void setUp(void)
{
}

void tearDown(void)
{
}

static Rect tool_at(unsigned int which)
{
    return EMBED_CALL(window_top_menu.tool_rect, TopMenuCfg, .frame = &s_frame, .which = which);
}

static unsigned int hit(int x, int y)
{
    return EMBED_CALL(window_top_menu.tools_hit, TopMenuCfg, .frame = &s_frame, .x = x, .y = y);
}

static void drawn(const char *title, const TopMenuTool *tools, unsigned int pointed, unsigned int marked)
{
    EMBED_CALL(raster_rect_color.fill, RasterRectColorCfg, .raster = &s_raster,
               .rect = (Rect){0, 0, (int)TOP_WIDTH, (int)TOP_HEIGHT}, .color = 0xff000000u);
    EMBED_CALL(top_menu_raster.draw, TopMenuRasterCfg, .raster = &s_raster,
               .palette = EMBED_CALL(palette_scheme.palette, PaletteCfg, .scheme = SCHEME_DARK), .frame = &s_frame,
               .title = title, .tool_list = tools, .buttons = &s_buttons, .time_ms = 1000ULL, .pointed = pointed,
               .marked = marked);
}

// the count of the pixels in `rect` that are not the ground
static unsigned int painted(Rect rect)
{
    unsigned int count = 0u;
    for (int y = rect.y; y < rect.y + rect.height; y += 1)
    {
        for (int x = rect.x; x < rect.x + rect.width; x += 1)
        {
            // the place is inside the raster
            count += (s_raster.pixels[((unsigned int)y * TOP_WIDTH) + (unsigned int)x] != 0xff000000u) ? 1u : 0u;
        }
    }
    return count;
}

// the rows at the head of the raster kept, and then the count of the pixels in `rect` that differ from them
static void kept(void)
{
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = s_before, .src = s_raster.pixels, .bytes = EMBED_SIZEOF(s_before));
}

static unsigned int differing(Rect rect)
{
    unsigned int count = 0u;
    for (int y = rect.y; y < rect.y + rect.height; y += 1)
    {
        for (int x = rect.x; x < rect.x + rect.width; x += 1)
        {
            // the place is inside the rows at the head
            const unsigned int at = ((unsigned int)y * TOP_WIDTH) + (unsigned int)x;
            count += (s_raster.pixels[at] != s_before[at]) ? 1u : 0u;
        }
    }
    return count;
}

static void places_checked(void)
{
    const Rect first = tool_at(0u);
    const Rect last = tool_at(TOP_TOOLS - 1u);
    cli_check((first.width == first.height) && (first.x == s_frame.top_menu_tools.x) &&
                  (last.x + last.width == s_frame.top_menu_tools.x + s_frame.top_menu_tools.width),
              "the tools fill their row");
    unsigned int right = 0u;
    for (unsigned int which = 0u; which < TOP_TOOLS; which += 1u)
    {
        const Rect tool = tool_at(which);
        right += (hit(tool.x + (tool.width / 2), tool.y + (tool.height / 2)) == which) ? 1u : 0u;
    }
    cli_check(right == TOP_TOOLS, "a press hits the tool under it");
    cli_check((hit(first.x - 2, first.y) == TOP_MENU_TOOL_NONE) &&
                  (hit(last.x, last.y + last.height + 2) == TOP_MENU_TOOL_NONE),
              "a press off the tools hits none");
    const Rect other = {40, 60, 0, 0};
    const Rect moved =
        EMBED_CALL(window_top_menu.tool_rect, TopMenuCfg, .frame = &s_frame, .tools = &other, .which = 1u);
    cli_check((moved.y == 60) && (moved.x - 40 == tool_at(1u).x - first.x), "a tool takes its place in another row");
}

static void draw_checked(void)
{
    const Rect head = s_frame.top_menu;
    drawn("tree", s_tools, TOP_MENU_TOOL_NONE, TOP_MENU_TOOL_NONE);
    // the place of the name, from the left end of the row to the tools
    const Rect named = {head.x, head.y, s_frame.top_menu_tools.x - head.x, head.height};
    const unsigned int name = painted(named);
    cli_check((name != 0u) && (painted(tool_at(0u)) != 0u) && (painted(tool_at(1u)) != 0u),
              "the row has its name and its tools");
    kept();
    drawn("tree", s_tools, 1u, TOP_MENU_TOOL_NONE);
    cli_check((differing(tool_at(1u)) != 0u) && (differing(tool_at(0u)) == 0u), "the pointed tool is bright");
    drawn("tree", s_tools, 0u, TOP_MENU_TOOL_NONE);
    cli_check((differing(tool_at(0u)) != 0u) && (differing(tool_at(1u)) == 0u), "a pointed character is bright");
    drawn("tree", s_tools, TOP_MENU_TOOL_NONE, 2u);
    cli_check((differing(tool_at(2u)) != 0u) && (differing(tool_at(1u)) == 0u), "the marked tool has its dot");
    drawn("a tree with a name that is far too long for the row at the head of the window, which stops it at its width",
          EMBED_NULL, TOP_MENU_TOOL_NONE, TOP_MENU_TOOL_NONE);
    const Rect before = {head.x, head.y, named.width - 11 - 256, head.height};
    cli_check((painted(named) > name) && (painted(before) == 0u), "a long name stops at its width");
    cli_check(painted(s_frame.top_menu_tools) == 0u, "a row with no list of tools draws the name alone");
}

static void hidden_checked(void)
{
    const Rect tools = s_frame.top_menu_tools;
    const Rect band = s_frame.top_menu_band;
    s_frame.top_menu_band = (Rect){0, 0, 0, 0};
    drawn("tree", s_tools, TOP_MENU_TOOL_NONE, TOP_MENU_TOOL_NONE);
    cli_check(painted(s_frame.top_menu) == 0u, "a row that does not show draws nothing");
    s_frame.top_menu_band = band;
    s_frame.top_menu_tools.width = 0;
    drawn("tree", s_tools, TOP_MENU_TOOL_NONE, TOP_MENU_TOOL_NONE);
    cli_check((painted(tools) == 0u) && (hit(tools.x + 4, tools.y + 4) == TOP_MENU_TOOL_NONE),
              "hidden tools draw nothing and take no press");
    s_frame.top_menu_tools = tools;
    s_frame.top_menu_tools_count = TOP_MENU_TOOLS + 4u;
    const Rect past = tool_at(TOP_MENU_TOOLS);
    cli_check(hit(past.x + (past.width / 2), past.y + (past.height / 2)) == TOP_MENU_TOOL_NONE,
              "the row holds no more than its most tools");
}

void test_top_menu_checks(void)
{
    (void)pool_made(POOL_BYTES);
    cli_check(EMBED_CALL(window_block_size.init, BlockSizeCfg, .pages = window_block_pages(),
                         .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT),
              "the block is reserved for the monitor");
    char error_text[1024];
    VerbaLinea why = {error_text, EMBED_SIZEOF(error_text), 0ULL};
    cli_check(EMBED_CALL(window_glyphs.init, GlyphsCfg, .faces = window_glyph_faces(), .err_msg = &why),
              "the glyphs are read");
    s_frame.top_menu_tools_count = TOP_TOOLS;
    EMBED_CALL(frame_scale.layout, FrameScaleCfg, .frame = &s_frame, .width = TOP_WIDTH, .height = TOP_HEIGHT,
               .scale = SCALE_ONE);
    EMBED_CALL(lights_table.display, LightsCfg, .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT);
    EMBED_CALL(window_icons.init, IconsCfg, .shapes = &s_icon, .shapes_count = 1u);
    EMBED_CALL(window_buttons.init, ButtonsCfg, .buttons = &s_buttons);
    cli_check(
        EMBED_CALL(block_raster.init, BlockRasterCfg, .raster = &s_raster, .width = TOP_WIDTH, .height = TOP_HEIGHT),
        "a raster for the frame is made");
    places_checked();
    draw_checked();
    hidden_checked();
    EMBED_CALL(window_block_size.free, BlockSizeCfg);
    window_checks_ended();
}
