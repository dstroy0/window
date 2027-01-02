// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// ios_pad.h: the pads of iOS and iPadOS, which the body of the window calls on the main thread (ios_pad.c). The window
// reads them at each of its wakes. A pad of GameController goes through the one mapping of this body to the standard
// pad
#ifndef IOS_PAD_H
#define IOS_PAD_H
#include "../../../window/system.h"

typedef struct IosPadsCfg IosPadsCfg;

// The pads read from now on, each input given to `each` with `context`, with the mappings of `pads`. The answer is 1,
// or 0 where the pool has no cell
int ios_pads_on(const IosPadsCfg *args);
// Each pad that joined or left since the last read, and each control that changed, given as inputs. With no pads on,
// the call does nothing
void ios_pads_read(void);
// The pads no longer read: each pad goes on as a pad gone
void ios_pads_off(void);

struct IosPadsCfg
{
    void (*each)(void *context, const Input *input);
    void *context;
    const SystemPadsCfg *pads;
};

#endif
