// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_text_room.c: the check of a text in a room. A text that fits goes whole. A text past its room ends after its
// last whole character. The room ends at each place in characters of one to four bytes
#include "../../window_check.h"
#include "window/text_room.h"

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

static unsigned long long fits(const char *text, unsigned long long room)
{
    return EMBED_CALL(window_text_room.fits, TextRoomCfg, .text = text, .room = room);
}

void test_a_text_inside_its_room_goes_whole(void)
{
    cli_check(fits("", 8ULL) == 0ULL, "a text with no byte takes none");
    cli_check(fits(EMBED_NULL, 8ULL) == 0ULL, "an absent text takes none");
    cli_check(fits("name", 8ULL) == 4ULL, "a short text goes whole");
    cli_check(fits("name", 4ULL) == 4ULL, "a text that fills its room goes whole");
    cli_check(fits("na\xe2\x82\xac", 5ULL) == 5ULL, "a last character that ends with the room stays");
    cli_check(fits("name", 0ULL) == 0ULL, "a room of no byte takes none");
    window_checks_ended();
}

void test_a_cut_leaves_each_character_whole(void)
{
    // characters of one, two, three and four bytes, and the places where one ends
    static const char s_text[] = "a\xc3\xa9\xe2\x82\xac\xf0\x9f\x98\x80z";
    static const unsigned long long s_ends[12] = {0ULL, 1ULL, 1ULL, 3ULL, 3ULL,  3ULL,
                                                  6ULL, 6ULL, 6ULL, 6ULL, 10ULL, 11ULL};
    unsigned int right = 0u;
    for (unsigned long long room = 0ULL; room < 12ULL; room += 1ULL)
    {
        right += (fits(s_text, room) == s_ends[room]) ? 1u : 0u;
    }
    cli_check(right == 12u, "each room ends after the last character that is whole in it");
    window_checks_ended();
}

void test_a_text_that_another_call_cut(void)
{
    // seven bytes of room that a system filled, with the first two bytes of a character of three at the end
    const char cut[8] = {'n', 'a', 'm', 'e', 's', '\xe2', '\x82', '\0'};
    cli_check(fits(cut, 7ULL) == 5ULL, "the part of a character at the end goes");
    window_checks_ended();
}
