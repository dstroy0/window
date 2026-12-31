// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// contrast.c: the table that lifts a byte of coverage through a gamma (contrast.h). The byte r of i is the greatest
// with (r - 1/2) / 255 at or below (i / 255) to the power under / over. Both sides to the power `over`, times their
// denominators, are whole: (2 r - 1)^over 255^under <= i^under 510^over. No step rounds
#include "contrast.h"

__extension__ typedef unsigned __int128 ContrastPower;

_Static_assert((CONTRAST_OVER_MAX <= 9u) && (CONTRAST_UNDER_MAX <= 5u),
               "510^9 is below 2^81 and 255^5 below 2^40: a product of the two fits 128 bits");

// `base` to the power `times`
static ContrastPower contrast_power(unsigned int base, unsigned int times)
{
    ContrastPower power = 1u;
    for (unsigned int at = 0u; at < times; at += 1u)
    {
        power *= base;
    }
    return power;
}

int contrast_table_made(const ContrastCfg *args)
{
    if ((args->over == 0u) || (args->over > CONTRAST_OVER_MAX) || (args->under == 0u) ||
        (args->under > CONTRAST_UNDER_MAX))
    {
        return 0;
    }
    const ContrastPower whole = contrast_power(CONTRAST_BYTES - 1u, args->under);
    const ContrastPower twice = contrast_power(2u * (CONTRAST_BYTES - 1u), args->over);
    // the bytes of the table rise with their place
    unsigned int lifted = 0u;
    for (unsigned int at = 0u; at < CONTRAST_BYTES; at += 1u)
    {
        const ContrastPower most = contrast_power(at, args->under) * twice;
        while ((lifted < (CONTRAST_BYTES - 1u)) && ((contrast_power((2u * lifted) + 1u, args->over) * whole) <= most))
        {
            lifted += 1u;
        }
        // the loop stops at 255
        args->bytes[at] = (unsigned char)lifted;
    }
    return 1;
}
