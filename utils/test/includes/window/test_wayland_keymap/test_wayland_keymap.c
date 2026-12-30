// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_wayland_keymap.c: the check of the keymap of Wayland. The text of a keymap gives the core map that the X server
// makes from it, and a text that is no keymap gives none. The keymap is a part of Linux, and the case has nothing to
// check on another system
#include "../../window_check.h"

#if defined(__linux__)
#include "platform/posix/linux/wayland_keymap.h"

// Each form of a statement that a compositor writes. The key of `a` has two groups, that of `e` has four levels, and
// that of the arrow has its symbols by the number of a group. The keys of the modifiers follow
static const char s_keymap[] =
    "xkb_keymap \"check\" {\n"
    "// a comment to the end of the line\n"
    "# and one of the other form\n"
    "xkb_keycodes \"check\" {\n"
    "  minimum = 8; maximum = 708;\n"
    "  <AC01> = 38; <AD03> = 26; <LFSH> = 50; <LCTL> = 37; <LALT> = 64; <CAPS> = 66; <NMLK> = 77;\n"
    "  <LEFT> = 113; <UNIC> = 0x18; <I372> = 380; <VOID> = 25;\n"
    "  indicator 1 = \"Caps Lock\";\n"
    "  alias <ALT> = <LALT>;\n"
    "};\n"
    "xkb_types \"check\" { type \"ONE_LEVEL\" { modifiers = none; level_name[1] = \"Any\"; }; };\n"
    "xkb_compatibility \"check\" { interpret Any+AnyOf(all) { action = SetMods(modifiers=modMapMods); }; };\n"
    "/* a comment\n over lines */\n"
    "xkb_symbols \"check\" {\n"
    "  name[1] = \"Check\";\n"
    "  key <AC01> { [ a, A ], [ Cyrillic_ef, Cyrillic_EF ] };\n"
    "  key <AD03> { type = \"FOUR_LEVEL\", [ e, E, EuroSign, { U00E9, a } ] };\n"
    "  key <LEFT> { symbols[Group1] = [ Left ], actions[Group1] = [ NoAction() ] };\n"
    "  key <UNIC> { symbols[1] = [ U2192, 0x41 ] };\n"
    "  key <VOID> { [ VoidSymbol, no_such_name ] };\n"
    "  key <I372> { [ b, B ] };\n"
    "  key <LFSH> { [ Shift_L ] };\n"
    "  key <LCTL> { [ Control_L ] };\n"
    "  key <LALT> { [ Alt_L ] };\n"
    "  key <CAPS> { [ Caps_Lock ] };\n"
    "  key <NMLK> { [ Num_Lock ] };\n"
    "  modifier_map Shift { Shift_L };\n"
    "  modifier_map Control { <LCTL> };\n"
    "  modifier_map Lock { <CAPS> };\n"
    "  modifier_map Mod1 { <ALT> };\n"
    "  modifier_map Mod2 { Num_Lock };\n"
    "  modifier_map none { <LEFT> };\n"
    "};\n"
    "};\n";

static X11Keys s_keys;

static int keymap_read_of(const char *text)
{
    return wayland_keymap_read(&s_keys, text, CLI_UNITY_LENGTH(text));
}

// the keysym of a column of a keycode in the core map
static embed_u32 column_of(unsigned int code, unsigned int column)
{
    return s_keys.keysyms[((code - s_keys.min_keycode) * s_keys.keysyms_per) + column];
}
#endif

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

void test_wayland_keymap_core_map(void)
{
#if defined(__linux__)
    cli_check(keymap_read_of(s_keymap) && s_keys.loaded, "the keymap reads");
    cli_check((s_keys.min_keycode == 24u) && (s_keys.max_keycode == 113u), "the range is that of the core protocol");
    // two columns for each group, and the third and the fourth level of the widest key
    cli_check(s_keys.keysyms_per == 6u, "the map is as wide as its widest key");
    cli_check((column_of(38u, 0u) == (embed_u32)'a') && (column_of(38u, 1u) == (embed_u32)'A'),
              "the first group has the first columns");
    cli_check((column_of(38u, 2u) == 0x6c6u) && (column_of(38u, 3u) == 0x6e6u), "the second group has the next ones");
    cli_check((column_of(26u, 2u) == (embed_u32)'e') && (column_of(26u, 3u) == (embed_u32)'E'),
              "a key of one group has it again");
    cli_check((column_of(26u, 4u) == 0x20acu) && (column_of(26u, 5u) == 0xe9u), "the last levels go last");
    cli_check(column_of(113u, 0u) == 0xff51u, "a group with a name has its symbols");
    cli_check((column_of(24u, 0u) == 0x01002192u) && (column_of(24u, 1u) == (embed_u32)'A'),
              "a code point and a number are keysyms");
    cli_check((column_of(25u, 0u) == X11_NO_SYMBOL) && (column_of(25u, 1u) == X11_NO_SYMBOL),
              "a void symbol and an unknown name are none");
    embed_u32 keysym = 0u;
    char text[8];
    (void)x11_keys_lookup(&s_keys, 38u, wayland_keymap_state(0u, 0u, 0u, 1u), &keysym, text, EMBED_SIZEOF(text));
    cli_check(keysym == 0x6c6u, "a key in the second group gives the keysym of that group");
    cli_check(s_keys.num_lock == (1u << 4u), "the modifier of Num Lock is the one that holds its key");
    cli_check(s_keys.lock_meaning == 0xffe5u, "the lock is that of the capitals");
#else
    cli_check(1, "the keymap is a part of Linux");
#endif
    window_checks_ended();
}

void test_wayland_keymap_refused(void)
{
#if defined(__linux__)
    cli_check(!keymap_read_of("") && !s_keys.loaded, "an empty text is no keymap");
    cli_check(!keymap_read_of("xkb_keymap { xkb_keycodes { <A> = 38; }; };"), "a text with no symbols is none");
    cli_check(!keymap_read_of("xkb_keymap { xkb_symbols { key <A> { [ a ] }; }; };"), "one with no keycodes is none");
    cli_check(!keymap_read_of("xkb_keymap { xkb_keycodes { <A> = 300; }; xkb_symbols { }; };"),
              "one with no keycode of the core protocol is none");
    // Each part of the text ends the read at its end. The part up to the section of the symbols is no keymap
    const char *const found = cellul.find(
        &(CatenaFinitaCfg){.src = s_keymap, .cap = EMBED_SIZEOF(s_keymap), .other = "xkb_symbols", .other_len = 11u});
    // Explicit cast counts the bytes before the section, which the text holds
    const embed_word symbols = (found != EMBED_NULL) ? (embed_word)(found - s_keymap) : 0u;
    unsigned int early = 0u;
    for (embed_word bytes = 0u; bytes < (EMBED_SIZEOF(s_keymap) - 1u); bytes += 1u)
    {
        early += (wayland_keymap_read(&s_keys, s_keymap, bytes) && (bytes <= symbols)) ? 1u : 0u;
    }
    cli_check((symbols != 0u) && (early == 0u), "a text cut off before its symbols is no keymap");
#else
    cli_check(1, "the keymap is a part of Linux");
#endif
    window_checks_ended();
}

void test_wayland_keymap_state(void)
{
#if defined(__linux__)
    cli_check(wayland_keymap_state(1u, 4u, 2u, 0u) == 7u, "the state has each modifier that is down or locked");
    cli_check(wayland_keymap_state(0x100u, 0u, 0u, 0u) == 0u, "the state has the real modifiers alone");
    cli_check(wayland_keymap_state(0u, 0u, 0u, 1u) == WAYLAND_KEYMAP_GROUP_BIT, "the second group has its own bit");
#else
    cli_check(1, "the keymap is a part of Linux");
#endif
    window_checks_ended();
}
