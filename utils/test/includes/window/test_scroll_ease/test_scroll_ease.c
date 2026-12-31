// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_scroll_ease.c: the check of the ease of a scroll. The share of each millisecond is the nearest over 2^32 to the
// exponential of arith. A late frame counts as the longest step. A scroll comes to its place and stops there
#include "../../window_check.h"
#include "base/arith/arith.h"
#include "window/scroll_ease.h"

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

static double share_of(unsigned long long since_ms)
{
    return EMBED_CALL(window_scroll_ease.share, ScrollEaseCfg, .since_ms = since_ms);
}

void test_each_share_is_the_nearest_to_the_exponential(void)
{
    // half of the last bit of 32, and room for the last bits of a double
    const double most = 0.5000001 / 4294967296.0;
    unsigned int apart = 0u;
    for (unsigned long long span = 0ULL; span <= WINDOW_SCROLL_STEP_MAX_MS; span += 1ULL)
    {
        const double right = 1.0 - arith_exp(-(double)span / WINDOW_SCROLL_EASE_MS);
        apart += (arith_abs(share_of(span) - right) > most) ? 1u : 0u;
    }
    cli_check(apart == 0u, "the share of each millisecond is the nearest whole number over 2^32");
    cli_check(share_of(0ULL) == 0.0, "a scroll goes no way in no time");
    cli_check(share_of(5000ULL) == share_of(WINDOW_SCROLL_STEP_MAX_MS), "a late frame counts as the longest step");
    window_checks_ended();
}

void test_a_scroll_comes_to_its_place_and_stops(void)
{
    double position = 0.0;
    double before = -1.0;
    unsigned int frames = 0u;
    int rises = 1;
    int moves = 1;
    while (moves && (frames < 1000u))
    {
        moves = EMBED_CALL(window_scroll_ease.toward, ScrollEaseCfg, .position = &position, .to = 900.0,
                           .share = share_of(16ULL));
        rises &= position > before;
        before = position;
        frames += 1u;
    }
    cli_check(!moves && rises && (position == 900.0) && (frames > 10u) && (frames < 60u),
              "a scroll nears its place at each frame, and stops on it");
    window_checks_ended();
}
