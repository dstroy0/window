// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// scroll_ease.c: the steps of an eased scroll (scroll_ease.h)
#include "scroll_ease.h"

#include "base/arith/arith.h"

// The share of its way that a scroll goes in each whole millisecond, over 2^32, to the nearest whole number. The entry
// of t is 1 less e to the power -t / WINDOW_SCROLL_EASE_MS
#define SCROLL_EASE_ONE 4294967296.0
static const embed_u32 s_shares[WINDOW_SCROLL_STEP_MAX_MS + 1ULL] = {
    0u,          60920493u,   120976881u,  180181419u,  238546190u,  296083107u,  352803910u,  408720177u,  463843319u,
    518184586u,  571755067u,  624565696u,  676627251u,  727950357u,  778545487u,  828422969u,  877592980u,  926065556u,
    973850589u,  1020957832u, 1067396899u, 1113177266u, 1158308277u, 1202799143u, 1246658944u, 1289896630u, 1332521026u,
    1374540831u, 1415964620u, 1456800848u, 1497057849u, 1536743837u, 1575866914u, 1614435062u, 1652456154u, 1689937949u,
    1726888095u, 1763314136u, 1799223503u, 1834623527u, 1869521431u,
};
_Static_assert((WINDOW_SCROLL_EASE_MS == 70.0) && (WINDOW_SCROLL_STEP_MAX_MS == 40ULL),
               "the entries are those of 0 to 40 milliseconds, for an ease of 70");

double window_scroll_ease_share(const ScrollEaseCfg *args)
{
    const unsigned long long span =
        (args->since_ms < WINDOW_SCROLL_STEP_MAX_MS) ? args->since_ms : WINDOW_SCROLL_STEP_MAX_MS;
    // a double holds an entry of 32 bits over a power of two with no rounding
    return (double)s_shares[span] / SCROLL_EASE_ONE;
}

int window_scroll_ease_toward(const ScrollEaseCfg *args)
{
    *args->position += (args->to - *args->position) * args->share;
    if (arith_abs(args->to - *args->position) < WINDOW_SCROLL_STILL)
    {
        *args->position = args->to;
        return 0;
    }
    return 1;
}
