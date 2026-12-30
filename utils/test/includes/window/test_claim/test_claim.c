// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_claim.c: the check of the claim. A pointer at rest in the band of an edge brings the part of that edge. The part
// goes a linger after the pointer leaves it. Each case drives the claim on a clock of its own
#include "../../window_check.h"
#include "window/claim.h"

#define CLAIM_WIDTH 1000
#define CLAIM_HEIGHT 800
#define CLAIM_CONTROLS 120
// the top of the work under the bar, and a place in the middle of the window
#define CLAIM_WORK_TOP 100
#define CLAIM_MIDDLE 400
// the first moment of a case. A moment of 0 is the clock of the system
#define CLAIM_BEGIN_MS 10000ULL
// a time in which each slide ends
#define CLAIM_SETTLED_MS 1000ULL

static Autohide s_claim;
static unsigned long long s_now_ms;

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
    s_now_ms = CLAIM_BEGIN_MS;
    EMBED_CALL(autohide_still_table.init, AutohideStillCfg, .claim = &s_claim, .now_ms = s_now_ms);
}

void tearDown(void)
{
}

static void claimed(int on, int left_alone)
{
    EMBED_CALL(autohide_on.set, AutohideOnCfg, .claim = &s_claim, .now_ms = s_now_ms, .on = on,
               .left_alone = left_alone);
}

static void moved(unsigned int zone, int x, int y, int over_parts, int menu_open)
{
    EMBED_CALL(autohide_pointer.move, AutohidePointerCfg, .claim = &s_claim, .now_ms = s_now_ms, .zone = zone, .x = x,
               .y = y, .over_parts = over_parts, .menu_open = menu_open);
}

// the clock put on by `span_ms`, and the deadlines that expired run
static int stepped(unsigned long long span_ms, int menu_open)
{
    s_now_ms += span_ms;
    return EMBED_CALL(autohide_state.step, AutohideStateCfg, .claim = &s_claim, .time_ms = s_now_ms,
                      .menu_open = menu_open);
}

static AutohideNumbers numbers(void)
{
    AutohideNumbers read;
    EMBED_CALL(autohide_state.numbers, AutohideStateCfg, .claim = &s_claim, .time_ms = s_now_ms, .numbers = &read);
    return read;
}

static unsigned long long deadline_ms(void)
{
    return EMBED_CALL(autohide.next_deadline_ms, AutohideCfg, .autohide_read = &s_claim, .time_ms = s_now_ms);
}

static unsigned int zone_at(int x, int y, int single_view)
{
    return EMBED_CALL(autohide_width.zone, AutohideWidthCfg, .width = CLAIM_WIDTH, .height = CLAIM_HEIGHT,
                      .scale = SCALE_ONE, .controls_width = CLAIM_CONTROLS, .x = x, .y = y, .work_top = CLAIM_WORK_TOP,
                      .single_view = single_view);
}

void test_claim_zones(void)
{
    cli_check(zone_at(CLAIM_MIDDLE, 0, 0) == AUTOHIDE_TOP, "the top has the band of the head");
    cli_check(zone_at(CLAIM_WIDTH - 1, 0, 0) == AUTOHIDE_CONTROLS, "the corner has the band of the controls");
    cli_check(zone_at(CLAIM_MIDDLE, CLAIM_HEIGHT - 1, 0) == AUTOHIDE_BOTTOM, "the foot has its band");
    cli_check(zone_at(0, CLAIM_MIDDLE, 0) == AUTOHIDE_LEFT, "the left has its band");
    cli_check(zone_at(CLAIM_WIDTH - 1, CLAIM_MIDDLE, 0) == AUTOHIDE_RIGHT, "the right has its band");
    cli_check(zone_at(CLAIM_MIDDLE, CLAIM_WORK_TOP, 0) == AUTOHIDE_TABS,
              "the top of the work has the band of the tabs");
    cli_check(zone_at(CLAIM_MIDDLE, CLAIM_WORK_TOP, 1) == AUTOHIDE_NONE, "a work of one view has no band of the tabs");
    cli_check(zone_at(CLAIM_MIDDLE, CLAIM_MIDDLE, 0) == AUTOHIDE_NONE, "the middle has no band");
    window_checks_ended();
}

void test_claim_rest(void)
{
    static const unsigned int zones[] = {AUTOHIDE_TOP, AUTOHIDE_BOTTOM, AUTOHIDE_LEFT, AUTOHIDE_RIGHT, AUTOHIDE_TABS};
    moved(AUTOHIDE_TOP, CLAIM_MIDDLE, 0, 0, 0);
    cli_check(!stepped(CLAIM_SETTLED_MS, 0) && (deadline_ms() == 0ULL), "a claim that does not hold brings no part");
    claimed(1, 0);
    cli_check(EMBED_CALL(autohide.moving, AutohideCfg, .autohide_read = &s_claim, .time_ms = s_now_ms),
              "the work slides as the claim starts to hold");
    (void)stepped(CLAIM_SETTLED_MS, 0);
    cli_check((numbers().claim == FIXED_ONE) && (numbers().claim_left == FIXED_ONE), "the claim takes the whole work");
    for (unsigned int at = 0u; at < (unsigned int)(EMBED_SIZEOF(zones) / EMBED_SIZEOF(zones[0])); at += 1u)
    {
        moved(zones[at], CLAIM_MIDDLE, CLAIM_MIDDLE, 0, 0);
        cli_check(deadline_ms() == (s_now_ms + AUTOHIDE_SHOW_DELAY_MS), "a rest waits for the show delay");
        cli_check(!stepped(AUTOHIDE_SHOW_DELAY_MS - 1ULL, 0) && (s_claim.displayed == AUTOHIDE_NONE),
                  "no part comes before the delay");
        cli_check(stepped(1ULL, 0) && (s_claim.displayed == zones[at]), "the part comes at the delay");
        (void)stepped(CLAIM_SETTLED_MS, 0);
        const AutohideNumbers shown = numbers();
        const int reveals[] = {shown.reveal_top, shown.reveal_bottom, shown.reveal_left, shown.reveal_right,
                               shown.reveal_tabs};
        unsigned int right = 0u;
        for (unsigned int other = 0u; other < (unsigned int)(EMBED_SIZEOF(reveals) / EMBED_SIZEOF(reveals[0]));
             other += 1u)
        {
            right += (reveals[other] == ((other == at) ? FIXED_ONE : 0)) ? 1u : 0u;
        }
        cli_check(right == (unsigned int)(EMBED_SIZEOF(reveals) / EMBED_SIZEOF(reveals[0])),
                  "that part alone is whole after its slide");
        moved(AUTOHIDE_NONE, CLAIM_MIDDLE, CLAIM_MIDDLE, 0, 0);
        cli_check(!stepped(AUTOHIDE_HIDE_DELAY_MS - 1ULL, 0) && (s_claim.displayed == zones[at]), "the part lingers");
        cli_check(stepped(1ULL, 0) && (s_claim.displayed == AUTOHIDE_NONE), "the part goes after the linger");
        cli_check(EMBED_CALL(autohide.animation_end_ms, AutohideCfg, .autohide_read = &s_claim, .time_ms = s_now_ms) >
                      s_now_ms,
                  "the part goes over a slide");
        (void)stepped(CLAIM_SETTLED_MS, 0);
        cli_check(EMBED_CALL(autohide.animation_end_ms, AutohideCfg, .autohide_read = &s_claim, .time_ms = s_now_ms) ==
                      s_now_ms,
                  "no slide runs after its end");
    }
    claimed(0, 0);
    (void)stepped(CLAIM_SETTLED_MS, 0);
    cli_check((numbers().claim == 0) && (numbers().grown_top == FIXED_ONE), "a claim let go gives the work back");
    window_checks_ended();
}

void test_claim_passing(void)
{
    claimed(1, 0);
    (void)stepped(CLAIM_SETTLED_MS, 0);
    // more points than the path holds, ten pixels a millisecond. The path begins outside the corner
    for (int at = 0; at < 20; at += 1)
    {
        moved((at < 2) ? AUTOHIDE_NONE : AUTOHIDE_CONTROLS, CLAIM_MIDDLE + (at * 20), 0, 0, 0);
        s_now_ms += 2ULL;
    }
    cli_check(s_claim.displayed == AUTOHIDE_NONE, "a fast pointer brings no controls");
    cli_check(stepped(2ULL * AUTOHIDE_TRAIL_WINDOW_MS, 0) && (s_claim.displayed == AUTOHIDE_CONTROLS),
              "the controls come after the pointer settles in the corner");
    claimed(0, 0);
    claimed(1, 0);
    (void)stepped(CLAIM_SETTLED_MS, 0);
    moved(AUTOHIDE_CONTROLS, CLAIM_WIDTH - 1, 0, 0, 0);
    cli_check(s_claim.displayed == AUTOHIDE_CONTROLS, "a slow pointer brings the controls at once");
    moved(AUTOHIDE_TOP, CLAIM_MIDDLE, 0, 0, 0);
    (void)stepped(CLAIM_SETTLED_MS, 0);
    cli_check((s_claim.displayed == AUTOHIDE_TOP) && (s_claim.waiting == AUTOHIDE_NONE),
              "the head comes with the controls and does not wait");
    window_checks_ended();
}

void test_claim_one_part(void)
{
    claimed(1, 0);
    EMBED_CALL(autohide_pointer.show_now, AutohidePointerCfg, .claim = &s_claim, .now_ms = s_now_ms,
               .zone = AUTOHIDE_LEFT, .x = 0, .y = CLAIM_MIDDLE);
    cli_check((numbers().reveal_left == FIXED_ONE) && (numbers().pulled_left == CLAIM_MIDDLE),
              "a press brings its part with no slide");
    moved(AUTOHIDE_BOTTOM, CLAIM_MIDDLE, CLAIM_HEIGHT - 1, 0, 0);
    cli_check(stepped(AUTOHIDE_SHOW_DELAY_MS, 0) && (s_claim.displayed == AUTOHIDE_NONE) &&
                  (s_claim.waiting == AUTOHIDE_BOTTOM),
              "a part waits for the part of another edge to go");
    cli_check(stepped(AUTOHIDE_ANIMATION_MS, 0) && (s_claim.displayed == AUTOHIDE_BOTTOM),
              "the part comes after the other went");
    moved(AUTOHIDE_LEFT, CLAIM_MIDDLE, CLAIM_HEIGHT - 1, 1, 0);
    cli_check(!stepped(CLAIM_SETTLED_MS, 0) && (s_claim.displayed == AUTOHIDE_BOTTOM),
              "a pointer over the part keeps it");
    moved(AUTOHIDE_NONE, CLAIM_MIDDLE, CLAIM_MIDDLE, 0, 1);
    cli_check(!stepped(AUTOHIDE_HIDE_DELAY_MS, 1) && (s_claim.displayed == AUTOHIDE_BOTTOM), "an open menu keeps it");
    cli_check(stepped(AUTOHIDE_HIDE_DELAY_MS, 0) && (s_claim.displayed == AUTOHIDE_NONE),
              "the part goes after the menu closes");
    window_checks_ended();
}

void test_claim_leave(void)
{
    claimed(1, 0);
    moved(AUTOHIDE_TOP, CLAIM_MIDDLE, 0, 0, 0);
    EMBED_CALL(autohide_still_table.leave, AutohideStillCfg, .claim = &s_claim, .now_ms = s_now_ms);
    cli_check(stepped(AUTOHIDE_SHOW_DELAY_MS, 0) && (s_claim.displayed == AUTOHIDE_TOP),
              "a pointer that leaves past an edge brings its part");
    EMBED_CALL(autohide_pointer.show_now, AutohidePointerCfg, .claim = &s_claim, .now_ms = s_now_ms,
               .zone = AUTOHIDE_NONE);
    moved(AUTOHIDE_NONE, CLAIM_MIDDLE, CLAIM_MIDDLE, 0, 0);
    EMBED_CALL(autohide_still_table.leave, AutohideStillCfg, .claim = &s_claim, .now_ms = s_now_ms);
    cli_check(!stepped(CLAIM_SETTLED_MS, 0) && (s_claim.displayed == AUTOHIDE_NONE),
              "a pointer that leaves elsewhere brings no part");
    window_checks_ended();
}

static int foot_kept(int on)
{
    return EMBED_CALL(autohide_on.foot_keep, AutohideOnCfg, .claim = &s_claim, .now_ms = s_now_ms, .on = on);
}

void test_claim_foot(void)
{
    cli_check(!foot_kept(1), "a window with no claim has no foot to bring");
    claimed(1, 0);
    cli_check(s_claim.displayed == AUTOHIDE_BOTTOM, "the claim keeps out the foot that has a message");
    cli_check(!foot_kept(1), "a foot that is out does not come again");
    cli_check(!foot_kept(0), "a foot let go does not come");
    cli_check(stepped(AUTOHIDE_HIDE_DELAY_MS, 0) && (s_claim.displayed == AUTOHIDE_NONE), "it goes after the linger");
    cli_check(foot_kept(1) && (s_claim.displayed == AUTOHIDE_BOTTOM), "a message brings the foot");
    window_checks_ended();
}

void test_claim_left_alone(void)
{
    claimed(1, 0);
    EMBED_CALL(autohide_pointer.show_now, AutohidePointerCfg, .claim = &s_claim, .now_ms = s_now_ms,
               .zone = AUTOHIDE_TOP);
    claimed(1, 1);
    cli_check(s_claim.displayed == AUTOHIDE_NONE, "the claim of the strip takes back the head");
    (void)stepped(CLAIM_SETTLED_MS, 0);
    cli_check((numbers().claim == 0) && (numbers().claim_left == FIXED_ONE), "it takes the column of the strip alone");
    moved(AUTOHIDE_TOP, CLAIM_MIDDLE, 0, 0, 0);
    cli_check(!stepped(CLAIM_SETTLED_MS, 0), "it brings no head");
    EMBED_CALL(autohide_pointer.show_now, AutohidePointerCfg, .claim = &s_claim, .now_ms = s_now_ms,
               .zone = AUTOHIDE_TOP);
    cli_check(s_claim.displayed == AUTOHIDE_NONE, "a press brings no head");
    moved(AUTOHIDE_LEFT, 0, CLAIM_MIDDLE, 0, 0);
    cli_check(stepped(AUTOHIDE_SHOW_DELAY_MS, 0) && (s_claim.displayed == AUTOHIDE_LEFT), "it brings the strip");
    window_checks_ended();
}

void test_claim_still(void)
{
    claimed(1, 0);
    moved(AUTOHIDE_TOP, CLAIM_MIDDLE, 0, 0, 0);
    (void)stepped(AUTOHIDE_SHOW_DELAY_MS, 0);
    s_now_ms += AUTOHIDE_ANIMATION_MS / 3ULL;
    const AutohideNumbers part = numbers();
    cli_check((part.reveal_top > 0) && (part.reveal_top < FIXED_ONE), "a part is on its way in its slide");
    cli_check((part.lag_top < part.reveal_top) && (part.grown_top == part.reveal_top),
              "the far edge trails, and the slat grows as it comes");
    EMBED_CALL(autohide_still_table.still, AutohideStillCfg, .claim = &s_claim, .now_ms = s_now_ms, .still = 1);
    cli_check((numbers().reveal_top == FIXED_ONE) && (numbers().lag_top == FIXED_ONE),
              "less motion ends the slide at once");
    moved(AUTOHIDE_LEFT, 0, CLAIM_MIDDLE, 0, 0);
    (void)stepped(AUTOHIDE_SHOW_DELAY_MS, 0);
    cli_check(numbers().reveal_top == 0, "a part goes at once with less motion");
    cli_check(stepped(1ULL, 0) && (numbers().reveal_left == FIXED_ONE), "the next part comes at once");
    window_checks_ended();
}

void test_claim_curves(void)
{
    int table[EASE_STEPS + 1u];
    EMBED_CALL(autohide_table.ease_table_init, AutohideTableCfg, .table = table, .x1 = 0.25, .y1 = 0.1, .x2 = 0.25,
               .y2 = 1.0);
    unsigned int apart = 0u;
    unsigned int back = 0u;
    int last = 0;
    for (int share = 0; share <= FIXED_ONE; share += FIXED_ONE / 256)
    {
        const int eased = EMBED_CALL(autohide_share.ease, AutohideShareCfg, .share = share);
        const int read =
            EMBED_CALL(autohide_share.ease_table_read, AutohideShareCfg, .share = share, .table_read = table);
        apart += (eased != read) ? 1u : 0u;
        back += (eased < last) ? 1u : 0u;
        last = eased;
    }
    cli_check(apart == 0u, "the ease is the table of its bezier");
    cli_check((back == 0u) && (last == FIXED_ONE), "the ease goes on to its end");
    cli_check((EMBED_CALL(autohide_share.ease_out, AutohideShareCfg, .share = 0) == 0) &&
                  (EMBED_CALL(autohide_share.ease_out, AutohideShareCfg, .share = FIXED_ONE) == FIXED_ONE),
              "the ease-out has the ends of the way");
    cli_check(EMBED_CALL(autohide_share.ease_out, AutohideShareCfg, .share = FIXED_ONE / 2) > (FIXED_ONE / 2),
              "the ease-out is past the middle at half its time");
    window_checks_ended();
}
