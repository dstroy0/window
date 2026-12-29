// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_lights.c: the window's lights' check. The key light hangs over the wordmark's icon at the top menu's head, above
// the glass at full strength. The fill light is beyond the largest monitor's bottom right corner, and weaker. A window
// of another size has the same lights
#include "../../window_check.h"
#include "window/lights.h"

#define LIGHTS_TEST_WIDTH 1440u
#define LIGHTS_TEST_HEIGHT 920u
#define LIGHTS_TEST_NARROW 900u
#define LIGHTS_TEST_SHORT 600u

void setUp(void)
{
}

void tearDown(void)
{
}

void test_lights_checks(void)
{
    (void)pool_made(POOL_BYTES);
    EMBED_CALL(lights_table.display, LightsCfg, .width = CLI_CHECK_MONITOR_WIDTH, .height = CLI_CHECK_MONITOR_HEIGHT);
    Light lights[LIGHTS_MAX];
    WindowFrame frame = {0};
    EMBED_CALL(frame_scale.layout, FrameScaleCfg, .frame = &frame, .width = LIGHTS_TEST_WIDTH,
               .height = LIGHTS_TEST_HEIGHT, .scale = 100);
    const unsigned int light_count = EMBED_CALL(lights_table.lights, LightsCfg, .lights = lights, .frame = &frame);
    cli_check(light_count == 2u, "the window has a key light and a fill light");
    cli_check((lights[0].x > 0.0) && (lights[0].x < (double)frame.side_menu.width) && (lights[0].y > 0.0) &&
                  (lights[0].y < (double)frame.top_menu.height),
              "the key light hangs over the wordmark's icon at the top menu's head");
    cli_check((lights[0].z > 0.0) && (lights[0].strength == 1.0), "above the glass at full strength");
    cli_check((lights[1].x > (double)CLI_CHECK_MONITOR_WIDTH) && (lights[1].y > (double)CLI_CHECK_MONITOR_HEIGHT),
              "the fill light is beyond the largest monitor's bottom right");
    cli_check((lights[1].z > 0.0) && (lights[1].strength < lights[0].strength), "above the glass, weaker");
    Light sized[LIGHTS_MAX];
    WindowFrame other = {0};
    EMBED_CALL(frame_scale.layout, FrameScaleCfg, .frame = &other, .width = LIGHTS_TEST_NARROW,
               .height = LIGHTS_TEST_SHORT, .scale = 100);
    const unsigned int sized_count = EMBED_CALL(lights_table.lights, LightsCfg, .lights = sized, .frame = &other);
    int same = sized_count == light_count;
    for (unsigned int at = 0u; same && (at < light_count); at += 1u)
    {
        same = (sized[at].x == lights[at].x) && (sized[at].y == lights[at].y) && (sized[at].z == lights[at].z) &&
               (sized[at].strength == lights[at].strength);
    }
    cli_check(same, "a window of another size has the same lights");
    window_checks_ended();
}
