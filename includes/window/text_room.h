// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// text_room.h: how much of a text goes into a room of fixed bytes, with each of its characters whole (text_room.c). The
// title of a window and the name of a pad come from other programs and devices, and can be longer than their room
#ifndef WINDOW_TEXT_ROOM_H
#define WINDOW_TEXT_ROOM_H
#include "base/callback_cfg/callback_cfg.h"

typedef struct TextRoomCfg TextRoomCfg;

// The bytes of the terminated UTF-8 `text` that go into a room of `room` bytes, its terminator not among them. A text
// that fills the room ends after its last whole character. `text` can thus also be one that another call cut at `room`
// bytes. The call reads no byte past the terminator, and none past `room`. A `text` of EMBED_NULL takes no byte
unsigned long long window_text_room_fits(const TextRoomCfg *args);

struct TextRoomCfg
{
    const char *text;
    unsigned long long room;
};

typedef struct
{
    unsigned long long (*fits)(const TextRoomCfg *args);
} TextRoomNs;
EMBED_TABLE_LAYOUT(TextRoomNs, fits);
EMBED_TABLE_STORAGE TextRoomNs window_text_room EMBED_UNUSED = {
    .fits = window_text_room_fits,
};

#endif
