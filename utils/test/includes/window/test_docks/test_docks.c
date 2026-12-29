// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_docks.c: the check of the docks. A panel that shows begins its arrival with all its way left. The ease-out
// brings it past half its way by half its time, and leaves less at each moment after. The arrival ends at
// DOCKS_ARRIVING_MS. Where motion is still, a panel shows at once. No arrival is there before the first panel shows
#include "../../window_check.h"
#include "window/docks.h"

// the share of its way the panel left at `time_ms`, and when its arrival ends
static int away(const Docks *docks, unsigned long long time_ms)
{
    return EMBED_CALL(window_docks.away, DocksCfg, .docks_read = docks, .time_ms = time_ms);
}

static unsigned long long ends(const Docks *docks, unsigned long long time_ms)
{
    return EMBED_CALL(window_docks.arrive_end_ms, DocksCfg, .docks_read = docks, .time_ms = time_ms);
}

void setUp(void)
{
}

void tearDown(void)
{
}

void test_docks_checks(void)
{
    Docks docks;
    EMBED_CALL(window_docks.init, DocksCfg, .docks = &docks);
    cli_check((away(&docks, 500ULL) == 0) && (ends(&docks, 500ULL) == 0ULL),
              "before any panel shows none of the way is left and no arrival runs");

    EMBED_CALL(window_docks.show, DocksCfg, .docks = &docks, .time_ms = 1000ULL);
    cli_check(away(&docks, 1000ULL) == FIXED_ONE, "a panel displayed has all its way left as it begins");
    const int halfway = away(&docks, 1000ULL + (DOCKS_ARRIVING_MS / 2ULL));
    cli_check((halfway > 0) && (halfway < FIXED_ONE / 2),
              "by half its time the ease-out has brought the panel past half its way, with some left");
    cli_check((away(&docks, 1035ULL) > halfway) && (halfway > away(&docks, 1105ULL)),
              "and less of its way is left at each moment after");
    cli_check((ends(&docks, 1000ULL) == 1000ULL + DOCKS_ARRIVING_MS) &&
                  (ends(&docks, 1000ULL + DOCKS_ARRIVING_MS - 1ULL) == 1000ULL + DOCKS_ARRIVING_MS),
              "while it runs the arrival ends DOCKS_ARRIVING_MS from when the panel showed");
    cli_check((away(&docks, 1000ULL + DOCKS_ARRIVING_MS) == 0) && (ends(&docks, 1000ULL + DOCKS_ARRIVING_MS) == 0ULL),
              "at DOCKS_ARRIVING_MS the panel has arrived and the arrival no longer runs");

    EMBED_CALL(window_docks.show, DocksCfg, .docks = &docks, .still = 1, .time_ms = 2000ULL);
    cli_check((away(&docks, 2000ULL) == 0) && (ends(&docks, 2000ULL) == 0ULL),
              "a panel displayed while motion is still is at once");
    window_checks_ended();
}
