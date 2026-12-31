// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// contrast.h: the table that lifts a byte of coverage through a gamma. The gamma is a fraction, and whole powers decide
// each byte (contrast.c)
#ifndef COMPOSITOR_CONTRAST_H
#define COMPOSITOR_CONTRAST_H
#include "embed_types.h"

#include "embed_compiler_directives.h"

EMBED_BEGIN_DECLS

// the bytes of a table, and the greatest `over` and `under` of a gamma, whose powers fit 128 bits
#define CONTRAST_BYTES 256u
#define CONTRAST_OVER_MAX 9u
#define CONTRAST_UNDER_MAX 5u

// the table `bytes` of CONTRAST_BYTES for the gamma `over` / `under`, each 1 at least
typedef struct
{
    unsigned char *bytes;
    unsigned int over;
    unsigned int under;
} ContrastCfg;

// Each byte i of the table takes 255 times (i / 255) to the power `under` / `over`, to the nearest whole number. The
// answer is 1, or 0 with no byte written where the fraction passes its greatest or has a 0
int contrast_table_made(const ContrastCfg *args);

EMBED_END_DECLS

#endif
