// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// text_room.c: the whole characters of a text that go into a room (text_room.h)
#include "text_room.h"

#include "cellularum_laboro/cellularum_laboro.h"
#include "text/utf8/utf8.h"

// the most bytes of a character of UTF-8 that a cut leaves: all of its four but the last
#define TEXT_ROOM_CUT_MAX 3u

unsigned long long window_text_room_fits(const TextRoomCfg *args)
{
    if (args->text == EMBED_NULL)
    {
        return 0ULL;
    }
    unsigned long long size = EMBED_CALL(cellul.len, CatenaFinitaCfg, .src = args->text, .cap = args->room);
    if (size < args->room)
    {
        return size;
    }
    // The text fills its room, and its last character can be in part. The bytes of a part are each no character, and
    // the read before a place gives each as one byte from 0x80
    for (unsigned int cut = 0u; cut < TEXT_ROOM_CUT_MAX; cut += 1u)
    {
        unsigned long long length = 0ULL;
        const unsigned int character =
            EMBED_CALL(utf8_end.character_before, Utf8EndCfg, .text = args->text, .end = size, .length = &length);
        if ((length != 1ULL) || (character < 0x80u))
        {
            break;
        }
        size -= 1ULL;
    }
    return size;
}
