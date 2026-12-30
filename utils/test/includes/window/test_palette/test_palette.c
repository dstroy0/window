// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_palette.c: the check of the colors of the window. Each color goes in and comes out by its name, and as a text of
// hex digits. The light scheme keeps the contrast of the dark one. The tokens of a language go on the helix of their
// scheme, where two colors stay two colors. The reach of sRGB is the known chroma at its corners
#include "../../window_check.h"
#include "window/palette.h"

// the most difference of a contrast in the two schemes, in tenths. A byte of a color is a step of the contrast
#define PALETTE_CHECK_TENTHS 3u
// the least contrast of a token with the ground of the window in tenths, a ratio of 3 less the step of a byte
#define PALETTE_CHECK_TOKEN 29u
#define PALETTE_CHECK_NAME 64u
#define PALETTE_CHECK_WHITE 0xffffffffu
#define PALETTE_CHECK_BLACK 0xff000000u

static const TokenColor s_check_program[] = {{"check.first", 0xff112233u}, {"check.second", 0x80445566u}};
#define PALETTE_CHECK_PROGRAM 2u

// The tokens of the check, in the dark scheme. The first and the last are of one color. The rest differ in their light,
// and one is a gray
static const TokenColor s_check_tokens[] = {
    {"keyword", 0xff569cd6u},
    {"string", 0xffce9178u},
    {"comment", 0xff6a9955u},
    {"constant.numeric", 0xffb5cea8u},
    {"entity.name.function", 0xffdcdcaau},
    {"variable", 0xffd4d4d4u},
    {"keyword.control", 0xff569cd6u},
};
#define PALETTE_CHECK_TOKENS 7u

static PaletteOwn s_own;

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

// the own palette of a scheme, with the tokens of the check on its helix
static void own_made(unsigned int scheme)
{
    EMBED_CALL(palette_scheme.own_init, PaletteCfg, .scheme = scheme, .own = &s_own);
    for (unsigned int at = 0u; at < PALETTE_CHECK_TOKENS; at += 1u)
    {
        EMBED_CALL(palette_own_name.token_add, PaletteOwnNameCfg, .own = &s_own, .name = s_check_tokens[at].name,
                   .color = s_check_tokens[at].color);
    }
    EMBED_CALL(window_palette_own.tokens_place, PaletteOwnCfg, .own = &s_own);
}

static unsigned int contrast_of(Color color, Color ground)
{
    return EMBED_CALL(palette_foreground.contrast, PaletteForegroundCfg, .foreground_color = color, .back = ground,
                      .background_fill = PALETTE_CHECK_BLACK);
}

// the place of the color `name` in the own palette, or its count of colors where it has none
static unsigned int named_at(const char *name)
{
    const unsigned int count = EMBED_CALL(palette_length.name_count, PaletteLengthCfg, .palette = &s_own.colors);
    const unsigned long long length = CLI_UNITY_LENGTH(name);
    for (unsigned int at = 0u; at < count; at += 1u)
    {
        char known[PALETTE_CHECK_NAME];
        EMBED_CALL(window_palette_at.name_name, PaletteAtCfg, .palette = &s_own.colors, .at = at, .name = known,
                   .size = EMBED_SIZEOF(known));
        if ((CLI_UNITY_LENGTH(known) == length) &&
            (memor.cmp(&(MemoriaCfg){.src = known, .other = name, .bytes = length}) == 0))
        {
            return at;
        }
    }
    return count;
}

static Color color_at(unsigned int at)
{
    return EMBED_CALL(window_palette_at.name_color, PaletteAtCfg, .palette = &s_own.colors, .at = at);
}

void test_palette_names(void)
{
    EMBED_CALL(palette_program.colors, PaletteProgramCfg, .colors = s_check_program, .count = PALETTE_CHECK_PROGRAM);
    own_made(SCHEME_DARK);
    const unsigned int count = EMBED_CALL(palette_length.name_count, PaletteLengthCfg, .palette = &s_own.colors);
    unsigned int wrong = 0u;
    for (unsigned int at = 0u; at < count; at += 1u)
    {
        const Color wanted = 0xff010203u + at;
        EMBED_CALL(window_palette_own.name_set, PaletteOwnCfg, .own = &s_own, .at = at, .color = wanted);
        wrong += (color_at(at) != wanted) ? 1u : 0u;
    }
    cli_check(wrong == 0u, "each color that is set comes back");
    own_made(SCHEME_DARK);
    cli_check(color_at(named_at("check.first")) == s_check_program[0].color, "a color of the program has its name");
    cli_check(color_at(named_at("check.second")) == s_check_program[1].color, "each color of the program has its name");
    cli_check(named_at("token.string") == (count - PALETTE_CHECK_TOKENS + 1u), "a token comes after the colors");
    cli_check(named_at("no.color") == count, "a name of no color is not found");
    EMBED_CALL(palette_own_bar_percent.opacity_layout, PaletteOwnBarPercentCfg, .own = &s_own, .bar_percent = 50u,
               .editor_percent = 100u);
    EMBED_CALL(window_palette_own.name_set, PaletteOwnCfg, .own = &s_own, .at = named_at("glass.tint"),
               .color = 0xff123456u);
    cli_check(s_own.colors.glass == 0x80123456u, "the tint of the glass is the ink at the opacity of the bar");
    cli_check((s_own.colors.editor_background >> 24u) == 0xffu, "the editor is opaque at 100 percent");
    window_checks_ended();
}

void test_palette_tokens(void)
{
    static const char long_name[] = "a.name.that.has.more.bytes.than.the.name.of.a.token.holds";
    for (unsigned int scheme = SCHEME_DARK; scheme < SCHEMES; scheme += 1u)
    {
        own_made(scheme);
        unsigned int same = 0u;
        unsigned int low = 0u;
        unsigned int opaque = 0u;
        for (unsigned int at = 0u; at < PALETTE_CHECK_TOKENS; at += 1u)
        {
            opaque += (ALPHA_OF(s_own.token[at].color) == 0xffu) ? 1u : 0u;
            low += (contrast_of(s_own.token[at].color, s_own.colors.background_fill) < PALETTE_CHECK_TOKEN) ? 1u : 0u;
            for (unsigned int other = at + 1u; other < PALETTE_CHECK_TOKENS; other += 1u)
            {
                same += (s_own.token[at].color == s_own.token[other].color) ? 1u : 0u;
            }
        }
        cli_check(s_own.token[0].color == s_own.token[PALETTE_CHECK_TOKENS - 1u].color, "one color stays one color");
        cli_check(same == 1u, "two colors stay two colors");
        cli_check(opaque == PALETTE_CHECK_TOKENS, "a token keeps its alpha");
        cli_check(low == 0u, "each token has the contrast of text with the ground");
    }
    own_made(SCHEME_DARK);
    EMBED_CALL(palette_own_name.token_add, PaletteOwnNameCfg, .own = &s_own, .name = "", .color = 0xffffffffu);
    EMBED_CALL(palette_own_name.token_add, PaletteOwnNameCfg, .own = &s_own, .name = long_name, .color = 0xffffffffu);
    cli_check(s_own.colors.token_count == PALETTE_CHECK_TOKENS, "an empty name and a long name stay out");
    for (unsigned int at = 0u; at < PALETTE_TOKENS; at += 1u)
    {
        EMBED_CALL(palette_own_name.token_add, PaletteOwnNameCfg, .own = &s_own, .name = "more", .color = 0xff808080u);
    }
    cli_check(s_own.colors.token_count == PALETTE_TOKENS, "the palette takes its most tokens and no more");
    EMBED_CALL(window_palette_own.tokens_clear, PaletteOwnCfg, .own = &s_own);
    EMBED_CALL(window_palette_own.tokens_place, PaletteOwnCfg, .own = &s_own);
    cli_check(s_own.colors.token_count == 0u, "a language with no token has none after the place");
    window_checks_ended();
}

static Color token_of(const char *name)
{
    return EMBED_CALL(palette_length.token, PaletteLengthCfg, .palette = &s_own.colors,
                      .length = CLI_UNITY_LENGTH(name), .name_read = name);
}

void test_palette_token_names(void)
{
    own_made(SCHEME_DARK);
    cli_check(token_of("string") == s_own.token[1].color, "a token has its color");
    cli_check(token_of("string.quoted.double") == s_own.token[1].color, "a name takes the color of its head");
    cli_check(token_of("constant") == s_own.colors.editor_text, "a name with no head has the text of the editor");
    cli_check(token_of("strings") == s_own.colors.editor_text, "a longer word is no head");
    window_checks_ended();
}

void test_palette_light(void)
{
    const Palette *const dark = EMBED_CALL(palette_scheme.palette, PaletteCfg, .scheme = SCHEME_DARK);
    EMBED_CALL(palette_scheme.own_init, PaletteCfg, .scheme = SCHEME_LIGHT, .own = &s_own);
    const Palette *const light = &s_own.colors;
    const Color pairs[4][2] = {
        {dark->text, light->text}, {dark->link, light->link}, {dark->signal, light->signal}, {dark->fail, light->fail}};
    for (unsigned int at = 0u; at < 4u; at += 1u)
    {
        const unsigned int before = contrast_of(pairs[at][0], dark->background_fill);
        const unsigned int after = contrast_of(pairs[at][1], light->background_fill);
        cli_check(((before > after) ? (before - after) : (after - before)) <= PALETTE_CHECK_TENTHS,
                  "a color has the same contrast in the light scheme");
    }
    cli_check(contrast_of(light->background_fill, PALETTE_CHECK_WHITE) <
                  contrast_of(light->background_fill, PALETTE_CHECK_BLACK),
              "the ground of the light scheme is light");
    cli_check((light->lifted == dark->lifted) && (light->fuse_fire == dark->fuse_fire), "a shade stays as it is");
    cli_check(ALPHA_OF(window_palette_light(0x40808080u)) == 0x40u, "a color keeps its alpha");
    const unsigned int text = named_at("text.primary");
    cli_check(EMBED_CALL(palette_scheme.color, PaletteCfg, .scheme = SCHEME_LIGHT, .at = text) == light->text,
              "the color of a scheme is that of its palette");
    cli_check(EMBED_CALL(palette_scheme.color, PaletteCfg, .scheme = SCHEME_DARK, .at = text) == dark->text,
              "the color of the dark scheme is that of its palette");
    window_checks_ended();
}

static int near(float one, float other)
{
    const float apart = one - other;
    return (apart < 0.0002f) && (apart > -0.0002f);
}

void test_palette_reach(void)
{
    // the OKLCH of the red, the green and the blue of sRGB, from the matrices of Ottosson. The hue is in radians
    cli_check(near(window_palette_reach(0.627955f, 0.510228f), 0.257683f), "the reach at red is the chroma of red");
    cli_check(near(window_palette_reach(0.866440f, 2.487013f), 0.294827f), "the reach at green is the chroma of green");
    cli_check(near(window_palette_reach(0.0f, 1.0f), 0.0f), "black has no chroma");
    cli_check(window_palette_reach(2.0f, 1.0f) == window_palette_reach(1.0f, 1.0f), "a lightness stops at white");
    cli_check(near(window_palette_reach(0.6f, 1.0f), window_palette_reach(0.6f, 1.0f - 6.2831853f)),
              "a hue comes again after a turn");
    window_checks_ended();
}

static void value_checked(const char *text, Color current, int wanted, Color color)
{
    Color read = 0u;
    const int is_color = EMBED_CALL(palette_text.value_read, PaletteTextCfg, .text_read = text,
                                    .length = CLI_UNITY_LENGTH(text), .current = current, .color_pointer = &read);
    cli_check((is_color == wanted) && (!wanted || (read == color)), text);
}

static void written_checked(Color color, int alpha_always, const char *wanted)
{
    char text[16];
    EMBED_CALL(palette_size_color.value_text, PaletteSizeColorCfg, .size = EMBED_SIZEOF(text), .color = color,
               .text = text, .alpha_always = alpha_always);
    cli_check_text(text, CLI_UNITY_LENGTH(text), wanted, wanted);
}

void test_palette_values(void)
{
    value_checked("#336699", 0x80000000u, 1, 0x80336699u);
    value_checked("aBcDeF", 0xff000000u, 1, 0xffabcdefu);
    value_checked("#33669940", 0xff000000u, 1, 0x40336699u);
    value_checked("#33669", 0u, 0, 0u);
    value_checked("#33669g", 0u, 0, 0u);
    value_checked("", 0u, 0, 0u);
    written_checked(0xff336699u, 0, "#336699");
    written_checked(0xff336699u, 1, "#336699ff");
    written_checked(0x40abcdefu, 0, "#abcdef40");
    window_checks_ended();
}

void test_palette_contrast(void)
{
    cli_check(contrast_of(PALETTE_CHECK_WHITE, PALETTE_CHECK_BLACK) == 210u, "white on black has the most contrast");
    cli_check(contrast_of(PALETTE_CHECK_BLACK, PALETTE_CHECK_WHITE) == 210u, "the contrast has no order");
    cli_check(contrast_of(0xff336699u, 0xff336699u) == 10u, "a color on itself has the least contrast");
    char text[16];
    EMBED_CALL(palette_size.contrast_text, PaletteSizeCfg, .size = EMBED_SIZEOF(text), .text = text,
               .tenths_value = 28u);
    cli_check_text(text, CLI_UNITY_LENGTH(text), "2.8:1", "a contrast in tenths is a ratio");
    own_made(SCHEME_DARK);
    unsigned int tenths = 0u;
    char under[PALETTE_CHECK_NAME] = "";
    const unsigned int primary = named_at("text.primary");
    cli_check(!EMBED_CALL(palette_at_size.name_low, PaletteAtSizeCfg, .palette = &s_own.colors, .at = primary,
                          .size = EMBED_SIZEOF(under), .tenths = &tenths, .under = under),
              "the text of the dark scheme has its contrast");
    s_own.colors.text = s_own.colors.background_fill;
    cli_check(EMBED_CALL(palette_at_size.name_low, PaletteAtSizeCfg, .palette = &s_own.colors, .at = primary,
                         .size = EMBED_SIZEOF(under), .tenths = &tenths, .under = under) &&
                  (tenths == 10u),
              "a text of the color of its ground is low");
    cli_check_text(under, CLI_UNITY_LENGTH(under), "window.background", "the check names the ground");
    const unsigned int token = named_at("token.string");
    s_own.token[1].color = s_own.colors.editor_background | 0xff000000u;
    cli_check(EMBED_CALL(palette_at_size.name_low, PaletteAtSizeCfg, .palette = &s_own.colors, .at = token,
                         .size = EMBED_SIZEOF(under), .tenths = &tenths, .under = under),
              "a token of the color of the editor is low");
    window_checks_ended();
}
