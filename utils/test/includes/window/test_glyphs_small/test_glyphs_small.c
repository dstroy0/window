// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_glyphs_small.c: the check of the fonts on a small display. The window reads a font whose file takes more bytes
// than a raster of the display. A file past the room of a face gives a reason that names its bytes, and a system with
// no font gives another
#include "../../window_check.h"
#include "cellularum_laboro/cellularum_laboro.h"
#include "window/block.h"
#include "window/glyphs.h"

// the display, and the bytes that follow the file of a font. A reader of a font reads none of them
#define SMALL_WIDTH 640u
#define SMALL_HEIGHT 480u
static unsigned long long s_more;
static int s_missing;

static int grown_size(unsigned int face, unsigned long long *size)
{
    if (s_missing || !window_glyph_faces()->size(face, size))
    {
        return 0;
    }
    *size += s_more;
    return 1;
}

static int grown_read(unsigned int face, unsigned char *at, unsigned long long size)
{
    memor.set(&(MemoriaCfg){.dst = at + (size - s_more), .val = 0, .bytes = s_more});
    return window_glyph_faces()->read(face, at, size - s_more);
}

static const GlyphsFaces s_grown = {.size = grown_size, .read = grown_read};
static char s_text[256];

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
                                .width = SMALL_WIDTH, .height = SMALL_HEIGHT);
    }
    s_missing = 0;
    s_more = 0ULL;
}

void tearDown(void)
{
}

// the glyphs read through the grown files, given back at once. The reason goes into s_text, 0-ended
static int glyphs_read(void)
{
    VerbaLinea why = mmgr_line_over(s_text, EMBED_SIZEOF(s_text) - 1u);
    const int made = EMBED_CALL(window_glyphs.init, GlyphsCfg, .faces = &s_grown, .err_msg = &why);
    s_text[why.at] = '\0';
    if (made)
    {
        EMBED_CALL(window_glyphs.free, GlyphsCfg);
    }
    return made;
}

static int says(const char *part)
{
    return EMBED_CALL(cellul.has, CatenaFinitaCfg, .src = s_text, .cap = EMBED_SIZEOF(s_text), .other = part,
                      .other_cap = 64u) != 0;
}

void test_a_font_past_a_raster_of_the_display_is_read(void)
{
    const unsigned long long raster = EMBED_CALL(window_block_size.raster_bytes, BlockSizeCfg);
    cli_check((raster != 0ULL) && (raster < (2ULL << 20u)), "the display is a small one");
    s_more = 4ULL << 20u;
    cli_check(glyphs_read(), "the window reads a font whose file is larger than a raster of the display");
    window_checks_ended();
}

void test_a_file_past_the_room_gives_its_bytes(void)
{
    s_more = BLOCK_FACE_BYTES;
    cli_check(!glyphs_read() && says("a file of ") && !says("no monospace font"),
              "a file past the room of a face gives a reason with its bytes");
    window_checks_ended();
}

void test_no_font_gives_its_own_reason(void)
{
    s_missing = 1;
    cli_check(!glyphs_read() && says("no monospace font"), "a system with no font says so");
    window_checks_ended();
}
