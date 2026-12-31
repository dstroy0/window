// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// compositor_curve.c: the falloff curve of a strength, made once in whole numbers. The curve is that of Unity: a share
// to the power p = ln(1 - b) / ln(b), with b = (127 * strength + 64) / 256. That b is the base of a row of the falloff
// lookup of Unity (Light2DLookupTexture.cs), whose 128 rows give b from 64 / 256 to 191 / 256.
//
// A share is (1 + m) 2^-(k + 1), and its power is the product of two values. The first is ((1 + m) / 2)^p, and the
// second is 2^-(p k). Neither changes for a strength. The curve holds the first at 257 even places of m, and the second
// at each k. A read slides along the line between two places of m, and takes the product (compositor_curve_read)
#include "compositor_internal.h"

// a mantissa from 1 to 2 over 2^63, and its square
__extension__ typedef unsigned __int128 CurveSquare;

// the bits after the point of a logarithm and of a power, and those of a mantissa
#define CURVE_BITS 40u
#define CURVE_ONE (1ULL << CURVE_BITS)
#define CURVE_MANTISSA_BITS 63u

// 2 to the power -2^-(i + 1) over 2^63, to the nearest whole number
static const embed_u64 s_halves[CURVE_BITS] = {
    0x5a827999fcef3242ULL, 0x6ba27e656b4eb57aULL, 0x75606373ee921c97ULL, 0x7a92be8a92436616ULL, 0x7d41d96db915019dULL,
    0x7e9f06067a4360baULL, 0x7f4f08ae3dc7c426ULL, 0x7fa765aca88f6453ULL, 0x7fd3ab290e46d769ULL, 0x7fe9d3a8e07bf086ULL,
    0x7ff4e9597bed93abULL, 0x7ffa748dff8dc61fULL, 0x7ffd3a3f50020332ULL, 0x7ffe9d1dbc0a75aaULL, 0x7fff4e8e6306ed59ULL,
    0x7fffa74712c3cdfdULL, 0x7fffd3a381b1fa29ULL, 0x7fffe9d1beed018aULL, 0x7ffff4e8defb81d7ULL, 0x7ffffa746f5f012fULL,
    0x7ffffd3a37a7d0a8ULL, 0x7ffffe9d1bd1fc58ULL, 0x7fffff4e8de8832dULL, 0x7fffffa746f422d7ULL, 0x7fffffd3a37a09bbULL,
    0x7fffffe9d1bd02f2ULL, 0x7ffffff4e8de80feULL, 0x7ffffffa746f4060ULL, 0x7ffffffd3a37a028ULL, 0x7ffffffe9d1bd012ULL,
    0x7fffffff4e8de809ULL, 0x7fffffffa746f404ULL, 0x7fffffffd3a37a02ULL, 0x7fffffffe9d1bd01ULL, 0x7ffffffff4e8de81ULL,
    0x7ffffffffa746f40ULL, 0x7ffffffffd3a37a0ULL, 0x7ffffffffe9d1bd0ULL, 0x7fffffffff4e8de8ULL, 0x7fffffffffa746f4ULL,
};

// the logarithm of base 2 of (256 + i) / 256 over 2^40, to the nearest whole number
static const embed_u64 s_logs[COMPOSITOR_CURVE_PLACES + 1u] = {
    0x0ULL,          0x1709c46d8ULL,  0x2dfca16deULL,  0x44d8c45eaULL,  0x5b9e5a171ULL,   0x724d8eea1ULL,
    0x88e68ea8aULL,  0x9f6984a34ULL,  0xb5d69bac7ULL,  0xcc2dfe1a5ULL,  0xe26fd5c85ULL,   0xf89c4c199ULL,
    0x10eb389fa3ULL, 0x124b5b7e13ULL, 0x13aa2fdd28ULL, 0x1507b83603ULL, 0x1663f6fac9ULL,  0x17beee96b9ULL,
    0x1918a16e46ULL, 0x1a7111df35ULL, 0x1bc84240aeULL, 0x1d1e34e35cULL, 0x1e72ec1180ULL,  0x1fc66a0f0bULL,
    0x2118b119b5ULL, 0x2269c36912ULL, 0x23b9a32eaaULL, 0x250852960fULL, 0x2655d3c4f1ULL,  0x27a228db35ULL,
    0x28ed53f308ULL, 0x2a375720f5ULL, 0x2b803473f8ULL, 0x2cc7edf592ULL, 0x2e0e85a9deULL,  0x2f53fd8fa1ULL,
    0x309857a05eULL, 0x31db95d06aULL, 0x331dba0efdULL, 0x345ec64641ULL, 0x359ebc5b6aULL,  0x36dd9e2ebfULL,
    0x381b6d9bb3ULL, 0x39582c78eeULL, 0x3a93dc9865ULL, 0x3bce7fc763ULL, 0x3d0817ce9dULL,  0x3e40a67241ULL,
    0x3f782d7205ULL, 0x40aeae8934ULL, 0x41e42b6ec1ULL, 0x4318a5d551ULL, 0x444c1f6b4cULL,  0x457e99daecULL,
    0x46b016ca48ULL, 0x47e097db62ULL, 0x49101eac38ULL, 0x4a3eacd6cdULL, 0x4b6c43f136ULL,  0x4c98e58dadULL,
    0x4dc4933a93ULL, 0x4eef4e8287ULL, 0x501918ec6cULL, 0x5141f3fb75ULL, 0x5269e12f34ULL,  0x5390e203a4ULL,
    0x54b6f7f132ULL, 0x55dc246cceULL, 0x570068e7efULL, 0x5823c6d0a5ULL, 0x59463f919eULL,  0x5a67d49233ULL,
    0x5b88873674ULL, 0x5ca858df2fULL, 0x5dc74ae9fcULL, 0x5ee55eb147ULL, 0x6002958c58ULL,  0x611ef0cf62ULL,
    0x623a71cb83ULL, 0x635519ced7ULL, 0x646eea247cULL, 0x6587e4149dULL, 0x66a008e479ULL,  0x67b759d66dULL,
    0x68cdd829feULL, 0x69e3851bdfULL, 0x6af861e5fcULL, 0x6c0c6fbf82ULL, 0x6d1fafdce2ULL,  0x6e32236fe2ULL,
    0x6f43cba79eULL, 0x7054a9b093ULL, 0x7164beb4a5ULL, 0x72740bdb29ULL, 0x73829248e9ULL,  0x7490532030ULL,
    0x759d4f80ccULL, 0x76a9888819ULL, 0x77b4ff5109ULL, 0x78bfb4f426ULL, 0x79c9aa879dULL,  0x7ad2e11f45ULL,
    0x7bdb59cca4ULL, 0x7ce3159ef3ULL, 0x7dea15a32cULL, 0x7ef05ae40aULL, 0x7ff5e66a10ULL,  0x80fab93b93ULL,
    0x81fed45cbdULL, 0x830238cf92ULL, 0x8404e793fcULL, 0x8506e1a7c7ULL, 0x86082806b2ULL,  0x8708bbaa6cULL,
    0x88089d8a9eULL, 0x8907ce9cf1ULL, 0x8a064fd50fULL, 0x8b042224afULL, 0x8c01467b95ULL,  0x8cfdbdc799ULL,
    0x8df988f4afULL, 0x8ef4a8ece6ULL, 0x8fef1e9874ULL, 0x90e8eaddb7ULL, 0x91e20ea139ULL,  0x92da8ac5baULL,
    0x93d2602c2eULL, 0x94c98fb3c9ULL, 0x95c01a39fcULL, 0x96b6009a81ULL, 0x97ab43af5aULL,  0x989fe450daULL,
    0x9993e355a5ULL, 0x9a874192b8ULL, 0x9b79ffdb6dULL, 0x9c6c1f017bULL, 0x9d5d9fd501ULL,  0x9e4e832485ULL,
    0x9f3ec9bcfcULL, 0xa02e7469c8ULL, 0xa11d83f4c3ULL, 0xa20bf92641ULL, 0xa2f9d4c510ULL,  0xa3e7179681ULL,
    0xa4d3c25e69ULL, 0xa5bfd5df25ULL, 0xa6ab52d99eULL, 0xa7963a0d50ULL, 0xa8808c3845ULL,  0xa96a4a1724ULL,
    0xaa5374652aULL, 0xab3c0bdc36ULL, 0xac241134c5ULL, 0xad0b8525fcULL, 0xadf26865a9ULL,  0xaed8bba842ULL,
    0xafbe7fa0f0ULL, 0xb0a3b5018eULL, 0xb1885c7aaaULL, 0xb26c76bb8dULL, 0xb35004723cULL,  0xb433064b7bULL,
    0xb5157cf2d0ULL, 0xb5f7691286ULL, 0xb6d8cb53b1ULL, 0xb7b9a45e2eULL, 0xb899f4d8abULL,  0xb979bd68a6ULL,
    0xba58feb270ULL, 0xbb37b95932ULL, 0xbc15edfeedULL, 0xbcf39d4480ULL, 0xbdd0c7c9a8ULL,  0xbead6e2d04ULL,
    0xbf89910c16ULL, 0xc06531034aULL, 0xc1404eadf4ULL, 0xc21aeaa652ULL, 0xc2f5058594ULL,  0xc3ce9fe3daULL,
    0xc4a7ba5837ULL, 0xc5805578b7ULL, 0xc65871da5aULL, 0xc73010111fULL, 0xc80730b000ULL,  0xc8ddd448f9ULL,
    0xc9b3fb6d05ULL, 0xca89a6ac27ULL, 0xcb5ed69566ULL, 0xcc338bb6d2ULL, 0xcd07c69d87ULL,  0xcddb87d5aeULL,
    0xceaecfea81ULL, 0xcf819f6647ULL, 0xd053f6d261ULL, 0xd125d6b740ULL, 0xd1f73f9c71ULL,  0xd2c8320899ULL,
    0xd398ae8179ULL, 0xd468b58bf1ULL, 0xd53847ac01ULL, 0xd6076564c9ULL, 0xd6d60f388eULL,  0xd7a445a8bdULL,
    0xd8720935e6ULL, 0xd93f5a5fc8ULL, 0xda0c39a548ULL, 0xdad8a7847dULL, 0xdba4a47aaaULL,  0xdc70310444ULL,
    0xdd3b4d9cf2ULL, 0xde05fabf92ULL, 0xded038e634ULL, 0xdf9a088a23ULL, 0xe0636a23e3ULL,  0xe12c5e2b32ULL,
    0xe1f4e5170dULL, 0xe2bcff5daeULL, 0xe384ad748fULL, 0xe44befd06eULL, 0xe512c6e54aULL,  0xe5d9332668ULL,
    0xe69f350654ULL, 0xe764ccf6e3ULL, 0xe829fb6930ULL, 0xe8eec0cda6ULL, 0xe9b31d93faULL,  0xea77122b2eULL,
    0xeb3a9f0197ULL, 0xebfdc484d9ULL, 0xecc08321ebULL, 0xed82db4518ULL, 0xee44cd5a00ULL,  0xef0659cb9aULL,
    0xefc7810435ULL, 0xf088436d7cULL, 0xf148a17070ULL, 0xf2089b7573ULL, 0xf2c831e441ULL,  0xf3876523f8ULL,
    0xf446359b13ULL, 0xf504a3af72ULL, 0xf5c2afc654ULL, 0xf6805a445fULL, 0xf73da38d9dULL,  0xf7fa8c057fULL,
    0xf8b7140edcULL, 0xf9733c0bf6ULL, 0xfa2f045e78ULL, 0xfaea6d677aULL, 0xfba577877dULL,  0xfc60231e74ULL,
    0xfd1a708bbeULL, 0xfdd4602e2aULL, 0xfe8df263f9ULL, 0xff47278adfULL, 0x10000000000ULL,
};

// The logarithm of base 2 of `value` over 2^40, for a value of 1 or more below 2^63. Each square of the mantissa
// gives one bit
static embed_u64 curve_log(embed_u64 value)
{
    embed_u32 whole = 0u;
    embed_u64 mantissa = value;
    while (mantissa < (1ULL << CURVE_MANTISSA_BITS))
    {
        mantissa <<= 1u;
        whole += 1u;
    }
    embed_u64 log = (embed_u64)(CURVE_MANTISSA_BITS - whole);
    for (embed_u32 bit = 0u; bit < CURVE_BITS; bit += 1u)
    {
        const CurveSquare square = ((CurveSquare)mantissa * mantissa) >> CURVE_MANTISSA_BITS;
        const embed_u32 past = (embed_u32)(square >> 64u);
        log = (log << 1u) | past;
        // the square is below 4 over 2^63, and its half fits the word
        mantissa = (embed_u64)(square >> past);
    }
    return log;
}

// 2 to the power -`power` over 2^31, to the nearest whole number, for a power over 2^40
static embed_u32 curve_lowered(embed_u64 power)
{
    const embed_u64 whole = power >> CURVE_BITS;
    if (whole > (CURVE_MANTISSA_BITS - 31u))
    {
        return 0u;
    }
    embed_u64 value = 1ULL << CURVE_MANTISSA_BITS;
    for (embed_u32 bit = 0u; bit < CURVE_BITS; bit += 1u)
    {
        if (((power >> (CURVE_BITS - 1u - bit)) & 1ULL) != 0ULL)
        {
            value = (embed_u64)(((CurveSquare)value * s_halves[bit]) >> CURVE_MANTISSA_BITS);
        }
    }
    // the value is 1 at most, and 2^31 fits the word
    return (embed_u32)(((value >> whole) + (1ULL << 31u)) >> 32u);
}

// `top` over `under`, over 2^40, one bit at a time, for a quotient below 2^24
static embed_u64 curve_quotient(embed_u64 top, embed_u64 under)
{
    embed_u64 quotient = top / under;
    embed_u64 rest = top % under;
    for (embed_u32 bit = 0u; bit < CURVE_BITS; bit += 1u)
    {
        rest <<= 1u;
        const embed_u32 holds = (rest >= under) ? 1u : 0u;
        quotient = (quotient << 1u) | holds;
        rest -= (holds != 0u) ? under : 0ULL;
    }
    return quotient;
}

void compositor_curve_make(CompositorCurve *curve, float strength)
{
    // a strength past an end, or one that is no number, takes an end
    const float held = !(strength > 0.0f) ? 0.0f : ((strength < 1.0f) ? strength : 1.0f);
    // the base over 2^40. A strength from 0 to 1 over 2^32 fits the word
    const embed_u64 base = (127ULL * (embed_u64)(held * 4294967296.0f)) + (64ULL << 32u);
    const embed_u64 all = (embed_u64)CURVE_BITS << CURVE_BITS;
    // each logarithm is below 0, and the quotient takes their sizes
    const embed_u64 power = curve_quotient(all - curve_log(CURVE_ONE - base), all - curve_log(base));
    for (embed_u32 place = 0u; place <= COMPOSITOR_CURVE_PLACES; place += 1u)
    {
        // the power is below 5, and the product fits 128 bits with room
        const CurveSquare lowered = ((CurveSquare)power * (CURVE_ONE - s_logs[place])) >> CURVE_BITS;
        curve->mantissa[place] = curve_lowered((embed_u64)lowered);
    }
    for (embed_u32 octave = 0u; octave < COMPOSITOR_CURVE_OCTAVES; octave += 1u)
    {
        curve->octave[octave] = curve_lowered(power * octave);
    }
}
