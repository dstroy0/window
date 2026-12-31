// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_contrast.c: the check of the table that lifts coverage through a gamma. Each byte is the nearest one to the
// power, as the power of arith gives it. A gamma of 1 lifts nothing. A fraction past its greatest makes no table
#include "../../../window_check.h"
#include "base/arith/arith.h"
#include "graphics/compositor/contrast.h"

static unsigned char s_bytes[CONTRAST_BYTES];

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

void test_each_byte_is_the_nearest_to_the_power(void)
{
    static const unsigned int s_over[5] = {7u, 8u, 9u, 10u - 1u, 2u};
    static const unsigned int s_under[5] = {5u, 5u, 5u, 4u, 1u};
    for (unsigned int gamma = 0u; gamma < 5u; gamma += 1u)
    {
        const int made = EMBED_CALL(contrast_table_made, ContrastCfg, .bytes = s_bytes, .over = s_over[gamma],
                                    .under = s_under[gamma]);
        const double power = (double)s_under[gamma] / (double)s_over[gamma];
        unsigned int apart = 0u;
        for (unsigned int at = 0u; at < CONTRAST_BYTES; at += 1u)
        {
            const double lifted = arith_pow((double)at / 255.0, power) * 255.0;
            apart += ((long long)s_bytes[at] != arith_round_whole(lifted)) ? 1u : 0u;
        }
        cli_check(made && (apart == 0u), "each byte of a gamma is the nearest whole number to its power");
    }
    window_checks_ended();
}

void test_a_gamma_of_one_lifts_nothing(void)
{
    const int made = EMBED_CALL(contrast_table_made, ContrastCfg, .bytes = s_bytes, .over = 1u, .under = 1u);
    unsigned int apart = 0u;
    for (unsigned int at = 0u; at < CONTRAST_BYTES; at += 1u)
    {
        apart += (s_bytes[at] != at) ? 1u : 0u;
    }
    cli_check(made && (apart == 0u), "a gamma of 1 gives each byte itself");
    window_checks_ended();
}

void test_a_fraction_past_its_greatest_makes_no_table(void)
{
    s_bytes[9] = 77u;
    cli_check(
        !EMBED_CALL(contrast_table_made, ContrastCfg, .bytes = s_bytes, .over = CONTRAST_OVER_MAX + 1u, .under = 5u) &&
            !EMBED_CALL(contrast_table_made, ContrastCfg, .bytes = s_bytes, .over = 7u,
                        .under = CONTRAST_UNDER_MAX + 1u) &&
            !EMBED_CALL(contrast_table_made, ContrastCfg, .bytes = s_bytes, .over = 0u, .under = 5u) &&
            !EMBED_CALL(contrast_table_made, ContrastCfg, .bytes = s_bytes, .over = 7u, .under = 0u) &&
            (s_bytes[9] == 77u),
        "a fraction with a part past its greatest, or of 0, writes no byte");
    window_checks_ended();
}
