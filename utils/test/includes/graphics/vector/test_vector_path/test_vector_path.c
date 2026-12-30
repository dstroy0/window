// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_vector_path.c: the check of the read of a path. Each command in its relative form gives the outline of its
// absolute form. The points of an arc lie at its radius. A path that the language does not have is a refusal, and so is
// an outline with no room. The vertices have the end of each command, and a transform moves each point
#include "../../../window_check.h"
#include "graphics/vector/vector.h"

// the room of an outline of a check
#define PATH_POINTS 512u
#define PATH_CONTOURS 16u
#define PATH_VERTICES 32u
// the distance between two places that a check takes as one
#define PATH_NEAR 0.01f

typedef struct
{
    VectorPoint points[PATH_POINTS];
    unsigned int ends[PATH_CONTOURS];
    unsigned char closed[PATH_CONTOURS];
    VectorOutline outline;
} PathRoom;

static PathRoom s_first;
static PathRoom s_second;

// the path `text` read into `room`, whose outline is empty at the start, at one pixel a unit: the answer
static unsigned int path_got(PathRoom *room, const char *text)
{
    room->outline = (VectorOutline){.points = room->points,
                                    .points_room = PATH_POINTS,
                                    .ends = room->ends,
                                    .closed = room->closed,
                                    .contours_room = PATH_CONTOURS};
    // Explicit cast counts the bytes of a short text
    return EMBED_CALL(vector_path.read, VectorCfg, .text = text, .length = (unsigned int)CLI_UNITY_LENGTH(text),
                      .pixels = 1.0f, .outline = &room->outline);
}

static int near(VectorPoint point, float x, float y)
{
    return (arith_abs_f32(point.x - x) < PATH_NEAR) && (arith_abs_f32(point.y - y) < PATH_NEAR);
}

// whether the paths `first` and `second` read as the same outline
static int same(const char *first, const char *second)
{
    int right = (path_got(&s_first, first) == VECTOR_READ) && (path_got(&s_second, second) == VECTOR_READ) &&
                (s_first.outline.points_count == s_second.outline.points_count) &&
                (s_first.outline.contours_count == s_second.outline.contours_count);
    for (unsigned int at = 0u; right && (at < s_first.outline.points_count); at += 1u)
    {
        right = near(s_first.points[at], s_second.points[at].x, s_second.points[at].y);
    }
    for (unsigned int at = 0u; right && (at < s_first.outline.contours_count); at += 1u)
    {
        right = (s_first.ends[at] == s_second.ends[at]) && (s_first.closed[at] == s_second.closed[at]);
    }
    return right;
}

// whether the outline read first ends at x, y
static int ends_at(float x, float y)
{
    const unsigned int count = s_first.outline.points_count;
    return (count != 0u) && near(s_first.points[count - 1u], x, y);
}

static void commands_checked(void)
{
    cli_check(same("m5 5 10 0h5v5H5V20", "M5 5L15 5L20 5L20 10L5 10L5 20") && ends_at(5.0f, 20.0f),
              "the lines have their relative forms, and the pairs after a move are lines");
    cli_check(same("m5 20c0 10 10 10 10 0s10-10 10 0", "M5 20C5 30 15 30 15 20S25 10 25 20") && ends_at(25.0f, 20.0f),
              "the cubic curves have their relative forms");
    cli_check(same("M5 20C5 30 15 30 15 20S25 10 25 20", "M5 20C5 30 15 30 15 20C15 10 25 10 25 20"),
              "a smooth cubic curve takes the control point of the curve before it");
    cli_check(same("M5 20S15 30 15 20", "M5 20C5 20 15 30 15 20"),
              "a smooth cubic curve after no curve begins at the pen");
    cli_check(same("m5 20q5 10 10 0t10 0", "M5 20Q10 30 15 20T25 20") && ends_at(25.0f, 20.0f),
              "the quadratic curves have their relative forms");
    cli_check(same("M5 20Q10 30 15 20T25 20", "M5 20Q10 30 15 20Q20 10 25 20"),
              "a smooth quadratic curve takes the control point of the curve before it");
    cli_check(same("M5 20T15 20", "M5 20Q5 20 15 20"), "a smooth quadratic curve after no curve begins at the pen");
    cli_check(same("M5 5L15 5L15 15zl0 4", "M5 5L15 5L15 15L5 5ZM5 5L5 9") && ends_at(5.0f, 9.0f),
              "a close goes back to the start, and a line after it begins there");
    cli_check(same("M5 5L15 5L5 5ZZ", "M5 5L15 5L5 5z") && (s_first.outline.points_count == 3u),
              "a close at the start adds no point, and a second close adds nothing");
    cli_check(same("M1 1M2 2M5 5L6 6", "M5 5L6 6"), "a move takes the place of a move that drew nothing");
    cli_check(same("M.5.5L1e1,+2\t\r\n-3 4", "M0.5 0.5L10 2L-3 4"),
              "the numbers have their signs, points and powers, with each byte between them");
}

// the points of the path `text`, from the second on: how many lie at the distance `radius` from x, y
static unsigned int around(const char *text, float x, float y, float radius)
{
    unsigned int count = 0u;
    if (path_got(&s_first, text) == VECTOR_READ)
    {
        for (unsigned int at = 1u; at < s_first.outline.points_count; at += 1u)
        {
            const float distance = arith_hypot_f32(s_first.points[at].x - x, s_first.points[at].y - y);
            count += (arith_abs_f32(distance - radius) < PATH_NEAR) ? 1u : 0u;
        }
    }
    return count;
}

// whether a point of the outline read first lies near x, y, inside half a unit
static int passes(float x, float y)
{
    int found = 0;
    for (unsigned int at = 0u; at < s_first.outline.points_count; at += 1u)
    {
        found |= arith_hypot_f32(s_first.points[at].x - x, s_first.points[at].y - y) < 0.5f;
    }
    return found;
}

static void arcs_checked(void)
{
    unsigned int count = around("M10 20A10 10 0 0 1 20 10", 20.0f, 20.0f, 10.0f);
    cli_check((count >= 4u) && (count == (s_first.outline.points_count - 1u)) && ends_at(20.0f, 10.0f),
              "the smaller arc that sweeps lies about its center");
    const unsigned int small = count;
    count = around("M10 20a10 10 0 0 0 10-10", 10.0f, 10.0f, 10.0f);
    cli_check((count == small) && (count == (s_first.outline.points_count - 1u)) && ends_at(20.0f, 10.0f),
              "the arc that does not sweep has the other center");
    count = around("M10 20A10 10 0 1 0 20 10", 20.0f, 20.0f, 10.0f);
    cli_check((count > small) && (count == (s_first.outline.points_count - 1u)) && ends_at(20.0f, 10.0f),
              "the larger arc goes the long way about the same center");
    count = around("M10 20A10 10 0 1120 10", 10.0f, 10.0f, 10.0f);
    cli_check((count > small) && (count == (s_first.outline.points_count - 1u)) && ends_at(20.0f, 10.0f),
              "the flags of an arc need no byte between them");
    count = around("M10 20A1-1 0 0 1 30 20", 20.0f, 20.0f, 10.0f);
    cli_check((count >= 4u) && (count == (s_first.outline.points_count - 1u)) && passes(20.0f, 10.0f),
              "radii that are too short grow until the arc reaches its end");
    cli_check((path_got(&s_first, "M10 20A5 10 90 0 1 30 20") == VECTOR_READ) && passes(20.0f, 15.0f) &&
                  ends_at(30.0f, 20.0f),
              "an ellipse turns by its angle");
    cli_check(same("M10 20A0 5 0 0 1 30 20", "M10 20L30 20") && same("M10 20A5 0 0 0 1 30 20", "M10 20L30 20"),
              "an arc with no radius is a line");
    cli_check(same("M10 20A5 5 0 0 1 10 20", "M10 20L10 20"), "an arc to its own start is a point");
}

static void refusals_checked(void)
{
    static const char *const s_wrong[] = {
        "L5 5",         "5 5",      "M5",        "M5 5X1 1", "M5 5Lz", "M5 5L.z", "M5 5A5 5 0 2 1 9 9",
        "M5 5A5 5 0 0", "M5 5z4 4", "M5 5L6 6 #"};
    unsigned int refused = 0u;
    for (unsigned int each = 0u; each < (EMBED_SIZEOF(s_wrong) / EMBED_SIZEOF(s_wrong[0])); each += 1u)
    {
        refused += (path_got(&s_first, s_wrong[each]) == VECTOR_SYNTAX) ? 1u : 0u;
    }
    cli_check(refused == (EMBED_SIZEOF(s_wrong) / EMBED_SIZEOF(s_wrong[0])),
              "a path that the language does not have is a refusal");
    cli_check((path_got(&s_first, "M5 5L6 6L7") == VECTOR_SYNTAX) && (s_first.outline.points_count == 2u),
              "a refusal leaves the parts before it");
    cli_check((path_got(&s_first, " \n") == VECTOR_READ) && (s_first.outline.points_count == 0u),
              "a path with no command is empty");
}

static void room_checked(void)
{
    static const char s_path[] = "M5 5C5 50 50 50 50 5M1 1L2 2";
    VectorOutline into = {.points = s_first.points,
                          .points_room = 3u,
                          .ends = s_first.ends,
                          .closed = s_first.closed,
                          .contours_room = PATH_CONTOURS};
    cli_check((EMBED_CALL(vector_path.read, VectorCfg, .text = s_path, .length = EMBED_SIZEOF(s_path) - 1u,
                          .pixels = 1.0f, .outline = &into) == VECTOR_FULL) &&
                  (into.points_count == 3u),
              "a path stops where the points have no room");
    into.points_room = PATH_POINTS;
    into.points_count = 0u;
    into.contours_count = 0u;
    into.contours_room = 1u;
    cli_check((EMBED_CALL(vector_path.read, VectorCfg, .text = s_path, .length = EMBED_SIZEOF(s_path) - 1u,
                          .pixels = 1.0f, .outline = &into) == VECTOR_FULL) &&
                  (into.contours_count == 1u),
              "a path stops where the contours have no room");
}

static void vertices_checked(void)
{
    static const char s_path[] = "M1 1M5 5L15 5C15 9 9 9 9 5z";
    unsigned int vertices[PATH_VERTICES] = {0u};
    unsigned int count = 0u;
    (void)path_got(&s_first, "");
    unsigned int answer = EMBED_CALL(vector_path.read, VectorCfg, .text = s_path, .length = EMBED_SIZEOF(s_path) - 1u,
                                     .pixels = 1.0f, .outline = &s_first.outline, .vertices = vertices,
                                     .vertices_room = PATH_VERTICES, .vertices_out = &count);
    cli_check((answer == VECTOR_READ) && (count == 4u) && near(s_first.points[vertices[0]], 5.0f, 5.0f) &&
                  near(s_first.points[vertices[1]], 15.0f, 5.0f) && near(s_first.points[vertices[2]], 9.0f, 5.0f) &&
                  near(s_first.points[vertices[3]], 5.0f, 5.0f),
              "each command has its vertex, and a move takes the vertex of a lone move");
    (void)path_got(&s_first, "");
    answer =
        EMBED_CALL(vector_path.read, VectorCfg, .text = s_path, .length = EMBED_SIZEOF(s_path) - 1u, .pixels = 1.0f,
                   .outline = &s_first.outline, .vertices = vertices, .vertices_room = 2u, .vertices_out = &count);
    cli_check((answer == VECTOR_FULL) && (count == 2u), "a path stops where the vertices have no room");
}

static void transform_checked(void)
{
    const unsigned int answer = path_got(&s_first, "M1 2L3 4");
    EMBED_CALL(vector_outline.transform, VectorCfg, .outline = &s_first.outline,
               .transform = {
                   .scale_x = 2.0f, .skew_y = 3.0f, .skew_x = 5.0f, .scale_y = 7.0f, .move_x = 11.0f, .move_y = 13.0f});
    cli_check((answer == VECTOR_READ) && near(s_first.points[0], 23.0f, 30.0f) && near(s_first.points[1], 37.0f, 50.0f),
              "a transform scales, skews and moves each point");
}

void setUp(void)
{
}

void tearDown(void)
{
}

void test_vector_path_checks(void)
{
    commands_checked();
    arcs_checked();
    refusals_checked();
    room_checked();
    vertices_checked();
    transform_checked();
    window_checks_ended();
}
