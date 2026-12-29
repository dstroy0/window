// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// window_check.h: the checks of a suite that draws. One case of such a suite makes many checks on one drawing, and a
// check that fails does not end the case. Each failure goes out with what it checks, and the end of the case gives the
// count to Unity
#ifndef WINDOW_CHECK_H
#define WINDOW_CHECK_H

#include "base/pool/pool.h"
#include "base/system_calls/command_line_base.h"
#include "embed_types.h"
#include "text/text.h"
#include "utils/test/support/suite.h"
#include "window/block.h"
#include "window/glyphs.h"

// The pages that the block of the window lays out in (window_pages.c), and the faces that its glyphs read
const BlockPages *window_block_pages(void);
const GlyphsFaces *window_glyph_faces(void);

// the largest monitor that a check reserves the block of the window for. Each raster of a check is a part of it
#define CLI_CHECK_MONITOR_WIDTH 3440u
#define CLI_CHECK_MONITOR_HEIGHT 1440u

// the checks of the case and those that failed
static unsigned int s_window_checks;
static unsigned int s_window_failed;

// a check made: whether it passed, and what it checks
EMBED_UNUSED static void cli_check(int passed, const char *what)
{
    s_window_checks += 1u;
    if (!passed)
    {
        s_window_failed += 1u;
        char text[4096];
        VerbaLinea line = {text, EMBED_SIZEOF(text), 0ULL};
        mmgr_line_put(&line, "check:FAIL: ");
        mmgr_line_put(&line, what);
        mmgr_line_ch(&line, '\n');
        EMBED_CALL(query_errors_internal.terminal_write, QueryErrorsCtx, .errors = 0, .text = line.out,
                   .length = mmgr_line_ok(&line) ? line.at : 0ULL);
    }
}

// a check that the `size` bytes at `text` are the string `required`
EMBED_UNUSED static void cli_check_text(const char *text, unsigned long long size, const char *required,
                                        const char *what)
{
    cli_check((CLI_UNITY_LENGTH(required) == size) &&
                  (memor.cmp(&(MemoriaCfg){.src = text, .other = required, .bytes = size}) == 0),
              what);
}

// the folder `name` under the folder of the run, deleted and created empty, its full path into `full`
EMBED_UNUSED static void cli_check_folder(const char *name, char *full)
{
    cli_unity_folder(name, full);
}

// the end of a case: Unity gets the count of the checks that failed. A case with no check fails
EMBED_UNUSED static void window_checks_ended(void)
{
    TEST_ASSERT_GREATER_THAN_UINT(0u, s_window_checks);
    TEST_ASSERT_EQUAL_UINT_MESSAGE(0u, s_window_failed, "checks of the case failed");
}

#endif
