// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_lattice.c: the check of the lattice. A box holds the points that fit in it, and a point keeps its place in a
// larger box. The loop goes through its stages and starts again. The shades go from the first pen to the last. A
// lattice in order puts each dot at its origin with no ink, and a lattice out of order moves the dots inside their
// reach. The loop tells when it next shows
#include "../../window_check.h"
#include "window/block.h"
#include "window/lattice.h"

// the box of the check, with the columns and the rows of points that fit in it at the step of the lattice
#define BOX_WIDTH 100.0
#define BOX_HEIGHT 50.0
#define BOX_COLUMNS 22u
#define BOX_ROWS 11u

static LatticePens s_pens;
static LatticeShades s_shades;

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
    static int s_reserved;
    if (!s_reserved)
    {
        (void)pool_made(POOL_BYTES);
        s_reserved = EMBED_CALL(window_block_size.init, BlockSizeCfg, .pages = window_block_pages(),
                                .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT);
    }
    // the pens go from black with no ink and a radius of 1 to white with all its ink and a radius of 2
    for (unsigned int level = 0u; level < (unsigned int)LATTICE_LEVELS; level += 1u)
    {
        const float share = (float)level / (float)(LATTICE_LEVELS - 1);
        for (unsigned int channel = 0u; channel < 4u; channel += 1u)
        {
            s_pens.color[(level * 4u) + channel] = share;
        }
        s_pens.radius[level] = 1.0f + share;
    }
    lattice_shaded(&s_pens, &s_shades);
}

void tearDown(void)
{
    lattice_given(0u);
    lattice_given(1u);
}

static int near(double value, double expected)
{
    return (value > (expected - 0.0001)) && (value < (expected + 0.0001));
}

void test_a_box_holds_the_points_that_fit(void)
{
    cli_check((lattice_position(0u, BOX_WIDTH, BOX_HEIGHT) == (BOX_COLUMNS * BOX_ROWS)) &&
                  (lattice_slot(0u)->columns == BOX_COLUMNS) && (lattice_slot(0u)->rows == BOX_ROWS),
              "a box has the points that are a step apart in it");
    cli_check(near(lattice_slot(0u)->half * 2.0, lattice_slot(0u)->step),
              "the first point is half a step in from the top left");
    cli_check(lattice_position(1u, 1.0, 1.0) == 1u, "a box smaller than a step has one point");
    cli_check(lattice_position(LATTICE_SLOTS, BOX_WIDTH, BOX_HEIGHT) == 0u, "a slot past the last has no points");
    lattice_given(0u);
    cli_check(lattice_slot(0u)->count == 0u, "a lattice given back has no points");
    lattice_given(LATTICE_SLOTS);
    window_checks_ended();
}

void test_a_point_keeps_its_place_in_a_larger_box(void)
{
    const int positioned = (lattice_position(0u, BOX_WIDTH, BOX_HEIGHT) != 0u) &&
                           (lattice_position(1u, BOX_WIDTH * 2.0, BOX_HEIGHT * 2.0) != 0u);
    cli_check(positioned, "two boxes have their points");
    const LatticeSlot *const small = lattice_slot(0u);
    const LatticeSlot *const large = lattice_slot(1u);
    unsigned int apart = 0u;
    unsigned int moved = 0u;
    for (unsigned int row = 0u; positioned && (row < small->rows); row += 1u)
    {
        for (unsigned int column = 0u; column < small->columns; column += 1u)
        {
            const embed_i8 *const one = &small->offsets[((row * small->columns) + column) * 2u];
            const embed_i8 *const other = &large->offsets[((row * large->columns) + column) * 2u];
            apart += ((one[0] != other[0]) || (one[1] != other[1])) ? 1u : 0u;
            moved += ((one[0] != 0) || (one[1] != 0)) ? 1u : 0u;
        }
    }
    cli_check(positioned && (apart == 0u), "each point of the small box has the same offset in the large one");
    cli_check(moved > (small->count / 2u), "the seed gives most points an offset");
    window_checks_ended();
}

void test_the_loop_goes_through_its_stages(void)
{
    const LatticeStageAt rest = lattice_stage(8.0);
    cli_check((rest.type == LATTICE_SIDED) && (rest.angle == 0.0) && near(rest.part, 0.5), "the loop starts at rest");
    // the ease of a half is a half
    const LatticeStageAt spread = lattice_stage(36.0);
    cli_check((spread.type == LATTICE_SPREAD) && near(spread.front, 0.55), "the order then spreads from a front");
    const LatticeStageAt inverted = lattice_stage(66.0);
    cli_check((inverted.type == LATTICE_WHOLE) && near(inverted.part, 0.5), "the whole lattice then has one disorder");
    const LatticeStageAt gathered = lattice_stage(90.0);
    cli_check((gathered.type == LATTICE_GATHER) && near(gathered.angle, LATTICE_PI / 2.0) && near(gathered.part, 0.5),
              "the order then comes in from the top");
    const LatticeStageAt first = lattice_stage(120.0);
    const LatticeStageAt last = lattice_stage(184.0);
    cli_check((first.type == LATTICE_SIDED) && near(first.angle, LATTICE_PI * 0.75) &&
                  near(last.angle, LATTICE_PI * 1.75),
              "the side in order then turns, a quarter turn in each of three stages");
    const LatticeStageAt again = lattice_stage(236.0);
    cli_check((again.type == spread.type) && near(again.front, spread.front), "the loop starts again after its end");
    window_checks_ended();
}

void test_the_shades_go_from_the_first_pen_to_the_last(void)
{
    cli_check((s_shades.color[0] == 0u) && near((double)s_shades.radius[0], LATTICE_FITS),
              "the first shade is the first pen");
    cli_check((s_shades.color[LATTICE_SHADES - 1u] == 0xffffffffu) &&
                  near((double)s_shades.radius[LATTICE_SHADES - 1u], 2.0 * LATTICE_FITS),
              "the last shade is the last pen");
    int rises = 1;
    for (unsigned int shade = 1u; shade < LATTICE_SHADES; shade += 1u)
    {
        rises &= (s_shades.radius[shade] > s_shades.radius[shade - 1u]) &&
                 (s_shades.color[shade] >= s_shades.color[shade - 1u]);
    }
    cli_check(rises, "each shade between two pens is between their shades");
    for (unsigned int channel = 0u; channel < 4u; channel += 1u)
    {
        s_pens.color[channel] = -1.0f;
        s_pens.color[((LATTICE_LEVELS - 1) * 4u) + channel] = 2.0f;
    }
    lattice_shaded(&s_pens, &s_shades);
    cli_check((s_shades.color[0] == 0u) && (s_shades.color[LATTICE_SHADES - 1u] == 0xffffffffu),
              "a color outside its range takes the end of the range");
    window_checks_ended();
}

// the greatest move of a dot of the lattice of slot 0 from its origin, across or down. `inked` takes the count of the
// dots with ink
static double moved_most(unsigned int *inked)
{
    const LatticeSlot *const lattice = lattice_slot(0u);
    double most = 0.0;
    *inked = 0u;
    for (unsigned int point = 0u; point < lattice->count; point += 1u)
    {
        const LatticeDot *const dot = &lattice->dots[point];
        const double across =
            (double)dot->across - (lattice->half + ((double)(point % lattice->columns) * lattice->step));
        const double down = (double)dot->down - (lattice->half + ((double)(point / lattice->columns) * lattice->step));
        const double moves[4] = {across, -across, down, -down};
        for (unsigned int at = 0u; at < 4u; at += 1u)
        {
            most = (moves[at] > most) ? moves[at] : most;
        }
        *inked += ((dot->color >> 24u) != 0u) ? 1u : 0u;
    }
    return most;
}

void test_the_dots_move_by_the_disorder(void)
{
    const int positioned = lattice_position(0u, BOX_WIDTH, BOX_HEIGHT) != 0u;
    unsigned int inked = 1u;
    // the whole lattice has no disorder as this stage starts
    const int ordered = positioned && lattice_dots_moved(lattice_slot(0u), BOX_WIDTH, BOX_HEIGHT, 56.0, &s_shades);
    cli_check(ordered && near(moved_most(&inked), 0.0) && (inked == 0u),
              "a lattice in order has each dot at its origin, with no ink");
    // and all of its disorder just before this stage ends
    const int loose = positioned && lattice_dots_moved(lattice_slot(0u), BOX_WIDTH, BOX_HEIGHT, 75.9999, &s_shades);
    const double most = moved_most(&inked);
    cli_check(loose && (most > (LATTICE_REACH / 2.0)) && (most <= (LATTICE_REACH + 0.001)),
              "a lattice out of order moves its dots far, and none past its reach");
    cli_check(loose && (inked == lattice_slot(0u)->count), "each dot of a lattice out of order has ink");
    window_checks_ended();
}

void test_the_loop_tells_when_it_shows(void)
{
    cli_check(lattice_shows(1.0, 1.0) == 0u, "the loop does not show a change at one moment");
    cli_check(lattice_shows(0.0, 15.0) == 0u, "the loop shows no change at rest");
    cli_check(lattice_shows(56.0, 66.0) == 1u, "the loop shows a change as the whole lattice loses its order");
    const double next = lattice_displayed_after(57.0, 57.0);
    cli_check((next > 57.0) && (next < 76.0) && (lattice_shows(57.0, next) == 1u) &&
                  (lattice_shows(57.0, next - 0.002) == 0u),
              "the next moment that shows is the first one, to a thousandth of a second");
    cli_check(lattice_displayed_after(0.0, 0.0) >= 16.0, "a loop at rest shows nothing before the rest ends");
    window_checks_ended();
}
