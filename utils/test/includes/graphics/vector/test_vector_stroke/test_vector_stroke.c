// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_vector_stroke.c: the check of the outline of a stroke. Each case strokes a contour, fills the outline by
// nonzero, and reads the cover of single pixels. The cases read the three caps, the three joins on each side of a turn
// and the limit of a miter. They also read a closed contour, a dot, the dashes and an outline with no room
#include "../../../window_check.h"
#include "graphics/vector/vector.h"

// the raster of a check, and the room of an outline
#define STROKE_SIDE 64u
#define STROKE_POINTS 1024u
#define STROKE_CONTOURS 128u
// the width of the stroke of a cap and a dash, and that of a join
#define STROKE_THIN 6.0f
#define STROKE_WIDE 10.0f

static VectorPoint s_points[STROKE_POINTS];
static unsigned int s_ends[STROKE_CONTOURS];
static unsigned char s_closed[STROKE_CONTOURS];
static VectorOutline s_outline;
static float s_cover[STROKE_SIDE * STROKE_SIDE];
static unsigned char s_counts[STROKE_SIDE];
static VectorFillWork s_work[STROKE_POINTS];
static VectorFillWork s_scratch[STROKE_POINTS];

// The one contour of `count` points at `points` stroked as `stroke` says, and its outline filled into the cover. The
// answer is that of the stroke
static unsigned int stroked(const VectorPoint *points, unsigned int count, unsigned char closed, VectorCfg stroke)
{
    // the stroke reads the points and does not write them, and the type of an outline has no const
    VectorPoint line[8];
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = line, .src = points, .bytes = count * EMBED_SIZEOF(line[0]));
    unsigned int end = count;
    const VectorOutline read = {.points = line,
                                .points_room = 8u,
                                .points_count = count,
                                .ends = &end,
                                .closed = &closed,
                                .contours_room = 1u,
                                .contours_count = 1u};
    s_outline = (VectorOutline){.points = s_points,
                                .points_room = STROKE_POINTS,
                                .ends = s_ends,
                                .closed = s_closed,
                                .contours_room = STROKE_CONTOURS};
    stroke.outline = &s_outline;
    stroke.outline_read = &read;
    const unsigned int answer = vector_outline.stroke(&stroke);
    EMBED_CALL(memor.set, MemoriaCfg, .dst = s_cover, .val = 0, .bytes = EMBED_SIZEOF(s_cover));
    EMBED_CALL(vector_cover.fill, VectorCfg, .outline_read = &s_outline, .rule = VECTOR_NONZERO, .cover = s_cover,
               .width = STROKE_SIDE, .height = STROKE_SIDE, .counts = s_counts, .work = s_work, .scratch = s_scratch);
    return answer;
}

// whether the line covers the pixel at x, y whole, and whether it leaves the pixel clear
static int inside(unsigned int x, unsigned int y)
{
    return s_cover[(y * STROKE_SIDE) + x] > 0.9f;
}

static int outside(unsigned int x, unsigned int y)
{
    return s_cover[(y * STROKE_SIDE) + x] < 0.1f;
}

static void caps_checked(void)
{
    static const VectorPoint s_line[2] = {{10.0f, 20.0f}, {40.0f, 20.0f}};
    unsigned int answer = stroked(s_line, 2u, 0u, (VectorCfg){.line_width = STROKE_THIN, .cap = VECTOR_CAP_BUTT});
    cli_check((answer == VECTOR_READ) && inside(25u, 18u) && inside(25u, 21u) && outside(25u, 16u) && outside(25u, 23u),
              "a line has the width of its stroke");
    cli_check(inside(10u, 20u) && outside(9u, 20u) && inside(39u, 20u) && outside(40u, 20u),
              "a butt cap ends at the end of the line");
    answer = stroked(s_line, 2u, 0u, (VectorCfg){.line_width = STROKE_THIN, .cap = VECTOR_CAP_SQUARE});
    cli_check((answer == VECTOR_READ) && inside(42u, 22u) && outside(43u, 20u) && inside(7u, 17u) && outside(6u, 20u),
              "a square cap goes past each end by the half width");
    answer = stroked(s_line, 2u, 0u, (VectorCfg){.line_width = STROKE_THIN, .cap = VECTOR_CAP_ROUND});
    cli_check((answer == VECTOR_READ) && inside(41u, 20u) && inside(8u, 20u) && outside(43u, 20u) && !inside(42u, 22u),
              "a round cap is a half disc past each end");
}

static void dots_checked(void)
{
    static const VectorPoint s_dot[2] = {{20.0f, 20.0f}, {20.0f, 20.0f}};
    unsigned int answer = stroked(s_dot, 2u, 0u, (VectorCfg){.line_width = STROKE_THIN, .cap = VECTOR_CAP_BUTT});
    cli_check((answer == VECTOR_READ) && (s_outline.contours_count == 0u), "a dot with butt caps draws nothing");
    answer = stroked(s_dot, 2u, 0u, (VectorCfg){.line_width = STROKE_THIN, .cap = VECTOR_CAP_SQUARE});
    cli_check((answer == VECTOR_READ) && inside(22u, 22u) && inside(17u, 17u) && outside(23u, 20u),
              "a dot with square caps is a square");
    answer = stroked(s_dot, 2u, 0u, (VectorCfg){.line_width = STROKE_THIN, .cap = VECTOR_CAP_ROUND});
    cli_check((answer == VECTOR_READ) && inside(20u, 20u) && !inside(22u, 22u) && outside(23u, 20u),
              "a dot with round caps is a disc");
}

// The three joins of a corner at 40, 40, whose outer side is down and right. `points` goes to it one way or the other
static void corner_checked(const VectorPoint *points, const char *miter, const char *bevel, const char *round)
{
    const VectorCfg stroke = {.line_width = STROKE_WIDE, .miter_limit = 4.0f};
    VectorCfg given = stroke;
    given.join = VECTOR_JOIN_MITER;
    cli_check((stroked(points, 3u, 0u, given) == VECTOR_READ) && inside(44u, 44u) && outside(45u, 45u), miter);
    given.miter_limit = 1.0f;
    cli_check((stroked(points, 3u, 0u, given) == VECTOR_READ) && outside(44u, 44u) && inside(41u, 41u),
              "a miter past its limit is a bevel");
    given = stroke;
    given.join = VECTOR_JOIN_BEVEL;
    cli_check((stroked(points, 3u, 0u, given) == VECTOR_READ) && outside(43u, 43u) && inside(41u, 41u), bevel);
    given.join = VECTOR_JOIN_ROUND;
    cli_check((stroked(points, 3u, 0u, given) == VECTOR_READ) && outside(44u, 44u) && inside(42u, 42u), round);
}

static void joins_checked(void)
{
    static const VectorPoint s_left[3] = {{10.0f, 40.0f}, {40.0f, 40.0f}, {40.0f, 10.0f}};
    static const VectorPoint s_right[3] = {{40.0f, 10.0f}, {40.0f, 40.0f}, {10.0f, 40.0f}};
    corner_checked(s_left, "a miter fills the corner of a turn to the left", "a bevel cuts a turn to the left",
                   "a round join turns to the left");
    corner_checked(s_right, "a miter fills the corner of a turn to the right", "a bevel cuts a turn to the right",
                   "a round join turns to the right");
    static const VectorPoint s_straight[3] = {{10.0f, 20.0f}, {20.0f, 20.0f}, {40.0f, 20.0f}};
    cli_check(
        (stroked(s_straight, 3u, 0u, (VectorCfg){.line_width = STROKE_THIN, .miter_limit = 4.0f}) == VECTOR_READ) &&
            (s_outline.contours_count == 2u),
        "two lines of one way have no join");
    static const VectorPoint s_back[3] = {{10.0f, 20.0f}, {40.0f, 20.0f}, {10.0f, 20.0f}};
    cli_check((stroked(s_back, 3u, 0u, (VectorCfg){.line_width = STROKE_THIN, .miter_limit = 4.0f}) == VECTOR_READ) &&
                  (s_outline.contours_count == 3u) && outside(41u, 20u),
              "a line that goes back has no miter");
}

static void closed_checked(void)
{
    static const VectorPoint s_square[5] = {
        {10.0f, 10.0f}, {40.0f, 10.0f}, {40.0f, 40.0f}, {10.0f, 40.0f}, {10.0f, 10.0f}};
    const VectorCfg stroke = {.line_width = STROKE_THIN, .miter_limit = 4.0f};
    cli_check((stroked(s_square, 5u, 1u, stroke) == VECTOR_READ) && inside(7u, 7u) && inside(42u, 42u) &&
                  outside(25u, 25u),
              "a closed contour joins its last line to its first");
    cli_check((stroked(s_square, 5u, 0u, stroke) == VECTOR_READ) && outside(7u, 7u) && inside(42u, 42u),
              "an open contour has no join where it ends");
}

static void dashes_checked(void)
{
    static const VectorPoint s_line[3] = {{0.0f, 20.0f}, {22.0f, 20.0f}, {60.0f, 20.0f}};
    static const float s_dashes[2] = {10.0f, 5.0f};
    VectorCfg stroke = {.line_width = STROKE_THIN, .miter_limit = 4.0f, .dashes = s_dashes, .dash_count = 2u};
    cli_check((stroked(s_line, 3u, 0u, stroke) == VECTOR_READ) && inside(5u, 20u) && outside(12u, 20u) &&
                  inside(16u, 20u) && inside(23u, 20u) && outside(27u, 20u) && inside(31u, 20u),
              "the dashes go along the line and past its points");
    stroke.dash_offset = 10.0f;
    cli_check((stroked(s_line, 3u, 0u, stroke) == VECTOR_READ) && outside(2u, 20u) && inside(6u, 20u) &&
                  inside(14u, 20u) && outside(17u, 20u),
              "an offset begins the dashes further along");
    stroke.dash_offset = -5.0f;
    cli_check((stroked(s_line, 3u, 0u, stroke) == VECTOR_READ) && outside(2u, 20u) && inside(6u, 20u),
              "an offset below zero goes the other way");
    stroke.dash_offset = 0.0f;
    stroke.dash_count = 1u;
    cli_check((stroked(s_line, 3u, 0u, stroke) == VECTOR_READ) && inside(5u, 20u) && outside(15u, 20u) &&
                  inside(25u, 20u),
              "one length is a dash and a gap");
    static const float s_none[2] = {0.0f, -4.0f};
    stroke.dashes = s_none;
    stroke.dash_count = 2u;
    cli_check((stroked(s_line, 3u, 0u, stroke) == VECTOR_READ) && inside(12u, 20u) && inside(27u, 20u),
              "dashes of no length leave the line whole");
}

static void room_checked(void)
{
    static const VectorPoint s_line[2] = {{10.0f, 20.0f}, {40.0f, 20.0f}};
    VectorPoint line[2] = {s_line[0], s_line[1]};
    unsigned int ends[2] = {0u, 2u};
    unsigned char closed[2] = {0u, 0u};
    const VectorOutline read = {
        .points = line, .points_count = 2u, .ends = ends, .closed = closed, .contours_count = 2u};
    VectorOutline into = {
        .points = s_points, .points_room = 3u, .ends = s_ends, .closed = s_closed, .contours_room = STROKE_CONTOURS};
    cli_check((EMBED_CALL(vector_outline.stroke, VectorCfg, .outline = &into, .outline_read = &read,
                          .line_width = STROKE_THIN) == VECTOR_FULL) &&
                  (into.points_count == 0u),
              "an outline with no room for its points is full");
    into.points_room = STROKE_POINTS;
    into.contours_room = 0u;
    cli_check(EMBED_CALL(vector_outline.stroke, VectorCfg, .outline = &into, .outline_read = &read,
                         .line_width = STROKE_THIN) == VECTOR_FULL,
              "an outline with no room for its contours is full");
    into.contours_room = STROKE_CONTOURS;
    cli_check((EMBED_CALL(vector_outline.stroke, VectorCfg, .outline = &into, .outline_read = &read) == VECTOR_READ) &&
                  (into.contours_count == 0u),
              "a line of no width draws nothing");
    cli_check((EMBED_CALL(vector_outline.stroke, VectorCfg, .outline = &into, .outline_read = &read,
                          .line_width = STROKE_THIN) == VECTOR_READ) &&
                  (into.contours_count == 1u),
              "a contour with no point draws nothing, and the next one draws");
}

void setUp(void)
{
}

void tearDown(void)
{
}

void test_vector_stroke_checks(void)
{
    caps_checked();
    dots_checked();
    joins_checked();
    closed_checked();
    dashes_checked();
    room_checked();
    window_checks_ended();
}
