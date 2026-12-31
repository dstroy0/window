// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_compositor_curve.c: the check of the falloff curve of a strength. A read lies near the power that arith gives,
// for each strength of a row of Unity, down to the smallest shares. The curve rises, and its ends are exact. A
// strength past an end takes that end
#include "../../../window_check.h"
#include "base/arith/arith.h"
#include "graphics/compositor/compositor.h"
#include "graphics/compositor/compositor_internal.h"

// the most that a read lies from the power, in steps of a byte
#define CURVE_FAR 0.0022

static CompositorCurve s_curve;
static CompositorCurve s_other;

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

// the farthest read of the curve of `strength` from its power, in steps of a byte, over 60 octaves of shares
static double farthest_read(float strength)
{
    const double base = ((127.0 * (double)strength) + 64.0) / 256.0;
    const double power = arith_log(1.0 - base) / arith_log(base);
    double farthest = 0.0;
    double octave = 0.5;
    for (unsigned int at = 0u; at < 60u; at += 1u)
    {
        // each step falls between two places of the curve and on them
        for (unsigned int step = 0u; step < 1024u; step += 7u)
        {
            const double share = octave * (1.0 + ((double)step / 1024.0));
            // the share has 11 bits, which a float holds
            const double read = (double)compositor_curve_read(&s_curve, (float)share);
            farthest = arith_max(farthest, arith_abs(read - arith_pow(share, power)) * 255.0);
        }
        octave *= 0.5;
    }
    return farthest;
}

void test_a_read_lies_near_the_power(void)
{
    double farthest = 0.0;
    for (unsigned int row = 0u; row < 128u; row += 1u)
    {
        const float strength = (float)row / 127.0f;
        compositor_curve_make(&s_curve, strength);
        farthest = arith_max(farthest, farthest_read(strength));
    }
    cli_check((farthest > 0.0) && (farthest < CURVE_FAR), "each read lies within 0.0022 of a byte of the power");
    window_checks_ended();
}

void test_the_curve_rises_to_exact_ends(void)
{
    static const float s_strengths[3] = {0.0f, 0.5f, 1.0f};
    int rises = 1;
    int ends = 1;
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        compositor_curve_make(&s_curve, s_strengths[at]);
        float before = 0.0f;
        for (unsigned int step = 1u; step < 4096u; step += 1u)
        {
            const float read = compositor_curve_read(&s_curve, (float)step / 4096.0f);
            rises &= (read >= before) && ((step < 512u) || (read > before));
            before = read;
        }
        rises &= before < 1.0f;
        ends &= (compositor_curve_read(&s_curve, 0.0f) == 0.0f) && (compositor_curve_read(&s_curve, -2.0f) == 0.0f) &&
                (compositor_curve_read(&s_curve, 1.0f) == 1.0f) && (compositor_curve_read(&s_curve, 7.0f) == 1.0f);
        // the smallest shares of a float lie on the curve too
        const float least = compositor_curve_read(&s_curve, 1.0e-38f);
        ends &= (least >= 0.0f) && (least < 0.00001f) && (compositor_curve_read(&s_curve, 1.0e-42f) <= 0.00001f);
    }
    cli_check(rises, "a greater share never reads lower, and past an eighth it reads greater");
    cli_check(ends, "a share of 0 reads 0 and a share of 1 reads 1");
    window_checks_ended();
}

// the count of the numbers of the two curves that differ
static unsigned int curves_apart(void)
{
    unsigned int apart = 0u;
    for (unsigned int at = 0u; at <= COMPOSITOR_CURVE_PLACES; at += 1u)
    {
        apart += (s_curve.mantissa[at] != s_other.mantissa[at]) ? 1u : 0u;
    }
    for (unsigned int at = 0u; at < COMPOSITOR_CURVE_OCTAVES; at += 1u)
    {
        apart += (s_curve.octave[at] != s_other.octave[at]) ? 1u : 0u;
    }
    return apart;
}

void test_a_strength_past_an_end_takes_the_end(void)
{
    compositor_curve_make(&s_curve, 0.0f);
    compositor_curve_make(&s_other, -3.0f);
    const unsigned int below = curves_apart();
    compositor_curve_make(&s_other, 1.0f);
    const unsigned int whole = curves_apart();
    compositor_curve_make(&s_curve, 9.0f);
    cli_check((below == 0u) && (whole != 0u) && (curves_apart() == 0u),
              "a strength below 0 gives the curve of 0, and one past 1 the curve of 1");
    window_checks_ended();
}
