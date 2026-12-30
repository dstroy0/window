// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_stages.c: the check of the side pane and of the stages. The pane collapses a rest after the pointer leaves it,
// and a rest on its edge or on an icon brings it. The stages of a slide are the frames that the slide has at each of
// their moments
#include "../../window_check.h"
#include "window/stages.h"

#define STAGES_WIDTH 1000u
#define STAGES_HEIGHT 700u
#define STAGES_BEGIN_MS 10000ULL
// a time in which each slide ends
#define STAGES_SETTLED_MS 1000ULL

static WindowFrame s_frame;
static SidePanes s_panes;
static SideMenu s_side_menu;
static Sides s_sides;
static unsigned long long s_now_ms;

// two tools of the side, and none with a window of its own
static const Tool s_tools[] = {{"one", "unlock", "", "", TOOL_TOP, 0, 1}, {"two", "unlock", "", "", TOOL_TOP, 0, 1}};

static void framed(void)
{
    const int displayed = EMBED_CALL(window_sides.is, SidesCfg, .sides_read = &s_sides, .side_menu_read = &s_side_menu,
                                     .time_ms = s_now_ms);
    EMBED_CALL(frame_scale.layout, FrameScaleCfg, .frame = &s_frame, .width = STAGES_WIDTH, .height = STAGES_HEIGHT,
               .scale = SCALE_ONE);
    EMBED_CALL(frame_displayed.side, FrameDisplayedCfg, .frame = &s_frame, .displayed = displayed,
               .away = EMBED_CALL(window_sides.away, SidesCfg, .sides_read = &s_sides, .time_ms = s_now_ms));
}

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
    s_now_ms = STAGES_BEGIN_MS;
    EMBED_CALL(side_menu_table.init, SideMenuInitCfg, .side_menu = &s_side_menu, .panes = &s_panes);
    s_side_menu.tools = s_tools;
    s_side_menu.tools_count = 2u;
    EMBED_CALL(window_sides.init, SidesCfg, .sides = &s_sides);
    framed();
}

void tearDown(void)
{
}

static void toggled(unsigned int at)
{
    EMBED_CALL(window_sides.toggle, SidesCfg, .sides = &s_sides, .side_menu = &s_side_menu, .at = at,
               .time_ms = s_now_ms);
    framed();
}

static void moved(int x, int y)
{
    (void)EMBED_CALL(window_sides.move, SidesCfg, .sides = &s_sides, .side_menu = &s_side_menu, .frame = &s_frame,
                     .x = x, .y = y, .time_ms = s_now_ms);
}

static int ticked(unsigned long long span_ms, int menu_open)
{
    s_now_ms += span_ms;
    const int changed = EMBED_CALL(window_sides.tick, SidesCfg, .sides = &s_sides, .side_menu = &s_side_menu,
                                   .menu_open = menu_open, .time_ms = s_now_ms);
    framed();
    return changed;
}

static unsigned long long deadline_ms(void)
{
    return EMBED_CALL(window_sides.next_deadline_ms, SidesCfg, .sides_read = &s_sides);
}

void test_sides_collapse(void)
{
    toggled(0u);
    cli_check((s_panes.displayed == 0) && !s_panes.collapsed, "a press shows the pane of its tool");
    cli_check(EMBED_CALL(window_sides.away, SidesCfg, .sides_read = &s_sides, .time_ms = s_now_ms) == FIXED_ONE,
              "a new pane comes in from its edge");
    (void)ticked(STAGES_SETTLED_MS, 0);
    cli_check(EMBED_CALL(window_sides.away, SidesCfg, .sides_read = &s_sides, .time_ms = s_now_ms) == 0,
              "the pane is in place after its slide");
    const int x = s_frame.side.x + (s_frame.side.width / 2);
    const int y = s_frame.side.y + (s_frame.side.height / 2);
    moved(x, y);
    cli_check(deadline_ms() == 0ULL, "a pointer on the pane has no wait");
    moved((int)STAGES_WIDTH - 1, y);
    cli_check(deadline_ms() == (s_now_ms + SIDES_REST_MS), "the rest begins as the pointer leaves");
    cli_check(!ticked(SIDES_REST_MS, 1) && !s_panes.collapsed, "an open menu keeps the pane");
    cli_check(ticked(SIDES_REST_MS, 0) && s_panes.collapsed, "the pane collapses after the rest");
    cli_check(EMBED_CALL(window_sides.is, SidesCfg, .sides_read = &s_sides, .side_menu_read = &s_side_menu,
                         .time_ms = s_now_ms),
              "the pane has its width until its slide ends");
    (void)ticked(STAGES_SETTLED_MS, 0);
    cli_check(!EMBED_CALL(window_sides.is, SidesCfg, .sides_read = &s_sides, .side_menu_read = &s_side_menu,
                          .time_ms = s_now_ms),
              "it has none after the slide");
    // the edge brings it back
    moved(s_frame.inside.x + 1, y);
    s_now_ms += 10ULL;
    moved((int)STAGES_WIDTH - 1, y);
    cli_check(!ticked(SIDES_EDGE_GRACE_MS, 0) && (deadline_ms() == 0ULL), "a pointer off the edge ends its rest");
    moved(s_frame.inside.x + 1, y);
    cli_check(ticked(SIDES_EDGE_REST_MS, 0) && !s_panes.collapsed, "a rest on the edge shows the pane");
    EMBED_CALL(window_sides.leave, SidesCfg, .sides = &s_sides, .time_ms = s_now_ms);
    s_sides.held = 1;
    cli_check(!ticked(SIDES_REST_MS, 0) && !s_panes.collapsed, "a pane that stays does not collapse");
    s_sides.held = 0;
    EMBED_CALL(window_sides.settle, SidesCfg, .sides = &s_sides, .time_ms = s_now_ms);
    cli_check(ticked(SIDES_REST_MS, 0) && s_panes.collapsed, "a window that begins looks at the pane after a rest");
    window_checks_ended();
}

void test_sides_preview(void)
{
    toggled(0u);
    (void)ticked(STAGES_SETTLED_MS, 0);
    const int x = s_frame.side_menu.x + (s_frame.side_menu.width / 2);
    const int y = s_frame.side_menu.y + (s_frame.side_menu.height / 2);
    s_side_menu.pointed = 1;
    moved(x, y);
    cli_check(!ticked(SIDES_ICON_REST_MS - 1ULL, 0), "no preview comes before the rest on an icon");
    cli_check(ticked(1ULL, 0) && (s_panes.displayed == 1), "a rest on an icon shows its pane");
    s_side_menu.pointed = SIDE_MENU_NONE;
    moved((int)STAGES_WIDTH - 1, y);
    cli_check(ticked(SIDES_REST_MS, 0) && (s_panes.displayed == 0), "the pane before the preview comes back");
    s_side_menu.pointed = 1;
    moved(x, y);
    (void)ticked(SIDES_ICON_REST_MS, 0);
    cli_check(EMBED_CALL(window_sides.press, SidesCfg, .sides = &s_sides, .side_menu = &s_side_menu, .frame = &s_frame,
                         .x = x, .y = y) == 1,
              "a press on the icon keeps its preview");
    moved((int)STAGES_WIDTH - 1, y);
    cli_check(ticked(SIDES_REST_MS, 0) && (s_panes.displayed == 1) && s_panes.collapsed,
              "a preview that a press kept collapses as a pane does");
    cli_check(!EMBED_CALL(window_sides.press, SidesCfg, .sides = &s_sides, .side_menu = &s_side_menu, .frame = &s_frame,
                          .x = x, .y = y),
              "a press with no preview has more to do");
    window_checks_ended();
}

void test_stages_slide(void)
{
    (void)pool_made(POOL_BYTES);
    cli_check(EMBED_CALL(window_block_size.init, BlockSizeCfg, .pages = window_block_pages(),
                         .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT),
              "the block is reserved for the monitor");
    static Base base;
    cli_check(EMBED_CALL(base_width.init, BaseWidthCfg, .base = &base, .width = STAGES_WIDTH, .height = STAGES_HEIGHT),
              "a base for the window is made");
    static Autohide claim;
    static Docks docks;
    WindowStages stages = {0};
    EMBED_CALL(autohide_still_table.init, AutohideStillCfg, .claim = &claim);
    EMBED_CALL(window_docks.init, DocksCfg, .docks = &docks);
    cli_check(EMBED_CALL(window_stages_read.at, WindowStagesReadCfg, .stages_read = &stages) == EMBED_NULL,
              "no stages have no stage");
    toggled(0u);
    EMBED_CALL(autohide_on.set, AutohideOnCfg, .claim = &claim, .on = 1, .now_ms = s_now_ms);
    EMBED_CALL(window_docks.show, DocksCfg, .docks = &docks, .time_ms = s_now_ms);
    cli_check(EMBED_CALL(window_docks.away, DocksCfg, .docks_read = &docks, .time_ms = s_now_ms) == FIXED_ONE,
              "the panel begins the whole way off");
    const int made = EMBED_CALL(
        window_stages_autohide.init, WindowStagesAutohideCfg, .stages = &stages, .claim = &claim,
        .sides_read = &s_sides, .side_menu_read = &s_side_menu, .docks_read = &docks, .frame = &s_frame, .base = &base,
        .palette = EMBED_CALL(palette_scheme.palette, PaletteCfg, .scheme = SCHEME_DARK), .time_ms = s_now_ms);
    cli_check(made && (stages.count > 2u), "the slide has its stages");
    cli_check(stages.end_ms ==
                  EMBED_CALL(autohide.animation_end_ms, AutohideCfg, .autohide_read = &claim, .time_ms = s_now_ms),
              "the last stage is as the longest slide ends");
    unsigned int wrong = 0u;
    int last = -1;
    for (unsigned long long now_ms = s_now_ms; now_ms <= stages.end_ms; now_ms += WINDOW_STAGE_MS)
    {
        const WindowStage *const stage =
            EMBED_CALL(window_stages_read.at, WindowStagesReadCfg, .stages_read = &stages, .time_ms = now_ms);
        AutohideNumbers numbers;
        EMBED_CALL(autohide_state.numbers, AutohideStateCfg, .claim = &claim, .time_ms = now_ms, .numbers = &numbers);
        wrong += (stage->frame.claim.claim != numbers.claim) ? 1u : 0u;
        wrong += (stage->frame.claim.claim < last) ? 1u : 0u;
        wrong += ((stage->map.bands == 0u) || (stage->titles != 0u)) ? 1u : 0u;
        last = stage->frame.claim.claim;
    }
    cli_check(wrong == 0u, "each stage has the claim of its moment");
    const WindowStage *const end = EMBED_CALL(window_stages_read.at, WindowStagesReadCfg, .stages_read = &stages,
                                              .time_ms = stages.end_ms + STAGES_SETTLED_MS);
    cli_check((end == &stages.stage[stages.count - 1u]) && (end->frame.claim.claim == FIXED_ONE),
              "the last stage has the whole claim");
    claim.grown_top = 0;
    EMBED_CALL(window_stages_table.stage_autohide_alloc, WindowStagesCfg, .claim = &claim, .stage = end);
    cli_check(claim.grown_top == end->frame.claim.grown_top, "a claim goes on from the slats of a stage");
    EMBED_CALL(window_block_size.free, BlockSizeCfg);
    window_checks_ended();
}
