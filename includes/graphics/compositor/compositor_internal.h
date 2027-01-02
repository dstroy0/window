// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// compositor_internal.h: what the sources of the compositor share. That is the gate of the vector blend and the
// vectors of four pixels, and the draw of a region into a tile. The compositor's own sources alone include this
// (compositor.c, compositor_blend.c, compositor_capsule.c, compositor_sprite.c, compositor_lamp.c)
#ifndef COMPOSITOR_INTERNAL_H
#define COMPOSITOR_INTERNAL_H
#include "compositor.h"

#include "embed_compiler_directives.h"

// the pixels of a tile
#define COMPOSITOR_TILE_PIXELS (COMPOSITOR_TILE * COMPOSITOR_TILE)

// The side of the work of a lit tile: the tile and the reach of a texel of the light on each side of it. A light render
// scale of 1/16 or more puts less than 32 pixels between two texel centers. The pixels of that work follow
#define COMPOSITOR_LAMP_WORK (COMPOSITOR_TILE * 2u)
#define COMPOSITOR_LAMP_WORK_PIXELS (COMPOSITOR_LAMP_WORK * COMPOSITOR_LAMP_WORK)

// The side of the texels of the light that a tile reads, and their count. A tile of 64 pixels blends 65 texels at
// most along a side, at a scale below 1
#define COMPOSITOR_LAMP_TEXELS (COMPOSITOR_TILE + 2u)
#define COMPOSITOR_LAMP_TEXELS_ALL (COMPOSITOR_LAMP_TEXELS * COMPOSITOR_LAMP_TEXELS)

// The lamps of a tile of a layer that can keep their light, and the floats of a light tile. A light tile holds three
// floats for each pixel of a tile, or for each texel that a tile reads, the greater count
#define COMPOSITOR_KEPT_LAMPS 8u
#define COMPOSITOR_KEPT_FLOATS (COMPOSITOR_LAMP_TEXELS_ALL * 3ULL)

// the `count` bytes at `bytes` that a digest takes, and the digest that it goes on from
typedef struct
{
    embed_u64 seed;
    const void *bytes;
    embed_u64 count;
} CompositorDigestCfg;

// The light at the place `place` of the table, for the digest `digest`. `empty_out` takes 1 where the light tile is new
// and all 0. The caller then adds the light of the lamp to it
typedef struct
{
    Compositor *compositor;
    embed_u32 place;
    embed_u64 digest;
    int *empty_out;
} CompositorKeptCfg;

// The falloff curve of a strength (compositor_curve.c), over 2^31. A share is (1 + m) 2^-(k + 1). `mantissa` holds the
// part of the power for m, at even places from 0 to 1. `octave` holds the part for k, for each k that a float has
#define COMPOSITOR_CURVE_PLACE_BITS 8u
#define COMPOSITOR_CURVE_PLACES (1u << COMPOSITOR_CURVE_PLACE_BITS)
#define COMPOSITOR_CURVE_OCTAVES 128u
struct CompositorCurve
{
    embed_u32 mantissa[COMPOSITOR_CURVE_PLACES + 1u];
    embed_u32 octave[COMPOSITOR_CURVE_OCTAVES];
};

// the curves of a lamp: that of its falloff, and that of the edge of its shadows
#define COMPOSITOR_CURVES 2u

// the curve of the falloff strength `strength`, 0 to 1
void compositor_curve_make(CompositorCurve *curve, float strength);

// `share` on the curve, 0 for a share of 0 or less, and 1 for a share of 1 or more
EMBED_INLINE float compositor_curve_read(const CompositorCurve *curve, float share)
{
    if (!(share > 0.0f))
    {
        return 0.0f;
    }
    if (share >= 1.0f)
    {
        return 1.0f;
    }
    // a float holds its share as 23 bits of m and an exponent, which is 126 - k below 1
    EMBED_RAW_TYPE(embed_u32, CurveBitsRaw);
    const embed_u32 bits = *(const CurveBitsRaw *)&share;
    const embed_u32 rest_bits = 23u - COMPOSITOR_CURVE_PLACE_BITS;
    const embed_u32 place = (bits >> rest_bits) & (COMPOSITOR_CURVE_PLACES - 1u);
    const embed_u64 rest = bits & ((1u << rest_bits) - 1u);
    const embed_u64 low = curve->mantissa[place];
    const embed_u64 way = curve->mantissa[place + 1u] - low;
    const embed_u64 between = low + (((way * rest) + (1ULL << (rest_bits - 1u))) >> rest_bits);
    // the product is over 2^62, and the power of two leaves the bits of the float as they are
    return (float)(between * curve->octave[126u - (bits >> 23u)]) * 0x1p-62f;
}

// a digest of 64 bits of the bytes given (compositor_kept.c)
embed_u64 compositor_kept_digest(const CompositorDigestCfg *args);
// the first place of the lamps of the tile `rect` of `surface`, on the layer `layer`
embed_u32 compositor_kept_place(const Compositor *compositor, const CompositorSurface *surface,
                                const CompositorRect *rect, embed_u32 layer);
// The light tile that keeps the light of the digest, or EMBED_NULL where the lamp lights the tile straight. A digest
// new to the place gives EMBED_NULL, and a pool with no light tile left does too
float *compositor_kept_light(const CompositorKeptCfg *args);

// The texels of the light along a side of `side` pixels at the light render scale `scale`. Unity sizes a light texture
// so: the whole part of the product, and 1 at least
EMBED_INLINE embed_u32 compositor_lamp_texels(embed_u32 side, float scale)
{
    // a side is below the limits and the scale is 1 at most. The product is far inside a word, and not negative
    const embed_u32 texels = (embed_u32)((float)side * scale);
    return (texels == 0u) ? 1u : texels;
}

// The most pixels from a pixel to the center of a texel whose light it blends. The side has `side` pixels, and the
// light render scale is `scale`. It is 0 where the scale is 1, and the light is whole
EMBED_INLINE embed_i32 compositor_lamp_reach(embed_u32 side, float scale)
{
    if (scale >= 1.0f)
    {
        return 0;
    }
    const embed_u32 texels = compositor_lamp_texels(side, scale);
    // the pixels of a texel, rounded up, are below 32 for a scale of 1/16 or more
    return (embed_i32)((side + texels - 1u) / texels);
}

// whether the build has the vector blend, which needs a target with vectors alone. C casts each lane to another width
#define COMPOSITOR_VECTOR EMBED_HAS_VECTOR_SIZE

// whether the compiler has the square root, the max and the min that act on each lane of a vector and on a scalar
#if EMBED_HAS_BUILTIN(__builtin_elementwise_sqrt) && EMBED_HAS_BUILTIN(__builtin_elementwise_max) &&                   \
    EMBED_HAS_BUILTIN(__builtin_elementwise_min)
#define COMPOSITOR_ELEMENTWISE 1
#else
#define COMPOSITOR_ELEMENTWISE 0
#endif

#if COMPOSITOR_VECTOR
// four pixels as sixteen bytes, and as sixteen lanes of 16 bits for the products
typedef unsigned char CompositorBytes EMBED_VECTOR(16);
typedef unsigned short CompositorWide EMBED_VECTOR(32);
typedef embed_u32 CompositorWords EMBED_VECTOR(16);

// each byte of `bytes` in a lane of 16 bits
EMBED_INLINE CompositorWide compositor_lanes_wide(CompositorBytes bytes)
{
    return (CompositorWide){bytes[0], bytes[1], bytes[2],  bytes[3],  bytes[4],  bytes[5],  bytes[6],  bytes[7],
                            bytes[8], bytes[9], bytes[10], bytes[11], bytes[12], bytes[13], bytes[14], bytes[15]};
}

// each lane of `wide`, 255 at most, as a byte
EMBED_INLINE CompositorBytes compositor_lanes_bytes(CompositorWide wide)
{
    // a lane is 255 at most, and each cast keeps it
    return (CompositorBytes){
        (unsigned char)wide[0],  (unsigned char)wide[1],  (unsigned char)wide[2],  (unsigned char)wide[3],
        (unsigned char)wide[4],  (unsigned char)wide[5],  (unsigned char)wide[6],  (unsigned char)wide[7],
        (unsigned char)wide[8],  (unsigned char)wide[9],  (unsigned char)wide[10], (unsigned char)wide[11],
        (unsigned char)wide[12], (unsigned char)wide[13], (unsigned char)wide[14], (unsigned char)wide[15]};
}

// the alpha of each of four pixels, in each lane of its pixel
EMBED_INLINE CompositorWide compositor_lanes_alpha(CompositorBytes pixels)
{
    return (CompositorWide){pixels[3],  pixels[3],  pixels[3],  pixels[3],  pixels[7],  pixels[7],
                            pixels[7],  pixels[7],  pixels[11], pixels[11], pixels[11], pixels[11],
                            pixels[15], pixels[15], pixels[15], pixels[15]};
}
#endif

// A product of two channels of 255, 65025 at most, as a channel of 255: rounded to the nearest, as a divide by 255
// rounds it. The add of 128 and the shifts give the exact quotient for each product in that range (Blinn, "Three Wrongs
// Make a Right")
EMBED_INLINE embed_u32 compositor_rounded(embed_u32 product)
{
    const embed_u32 lifted = product + 128u;
    return (lifted + (lifted >> 8u)) >> 8u;
}

// one channel of `target` kept by `retain` of 255, rounded, as the vector rounds it
EMBED_INLINE embed_u32 compositor_scaled(embed_u32 value, embed_u32 retain)
{
    return compositor_rounded(value * retain);
}

// The channels of `pixel` each kept by `retain` of 255, as compositor_scaled keeps one, in two lanes of 16 bits at
// once. A lane holds 255 times 255 and the round at most, and no lane carries into the next
EMBED_INLINE embed_u32 compositor_scaled_all(embed_u32 pixel, embed_u32 retain)
{
    embed_u32 red_blue = ((pixel & 0x00ff00ffu) * retain) + 0x00800080u;
    embed_u32 alpha_green = (((pixel >> 8u) & 0x00ff00ffu) * retain) + 0x00800080u;
    red_blue = ((red_blue + ((red_blue >> 8u) & 0x00ff00ffu)) >> 8u) & 0x00ff00ffu;
    alpha_green = (alpha_green + ((alpha_green >> 8u) & 0x00ff00ffu)) & 0xff00ff00u;
    return red_blue | alpha_green;
}

// `color` with each channel scaled by `cover` of 256
EMBED_INLINE embed_u32 compositor_covered(embed_u32 color, embed_u32 cover)
{
    if (cover >= 256u)
    {
        return color;
    }
    const embed_u32 red_blue = (((color & 0x00ff00ffu) * cover) >> 8u) & 0x00ff00ffu;
    const embed_u32 alpha_green = ((((color >> 8u) & 0x00ff00ffu) * cover) >> 8u) & 0x00ff00ffu;
    return red_blue | (alpha_green << 8u);
}

// `source` put over `target`, one pixel: each channel the source's plus the target's kept by what the source's alpha
// leaves, clamped to 255
EMBED_INLINE embed_u32 compositor_over_one(embed_u32 target, embed_u32 source)
{
    const embed_u32 retain = 255u - (source >> 24u);
    embed_u32 made = 0u;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        const embed_u32 sum = compositor_scaled((target >> shift) & 0xffu, retain) + ((source >> shift) & 0xffu);
        made |= ((sum > 255u) ? 255u : sum) << shift;
    }
    return made;
}

// 1 where a shadow role, a cutoff and caster layers each lie inside their tables
EMBED_INLINE int compositor_shadow_valid(embed_u32 shadow, embed_u32 cutoff, embed_u32 caster_layers)
{
    return (shadow <= COMPOSITOR_SHADOW_SELF) && (cutoff <= 0xffu) && (caster_layers < (1u << COMPOSITOR_LAYERS));
}

// A deep pixel is four channels of 16 bits in the order of the bytes of a pixel, each a channel of 255 times 256. A
// tile sums its layers in deep pixels, and it rounds to bytes once. A pixel of bytes rounds at each layer.
//
// A layer keeps t - t a / 255 of a channel t, for its alpha a. The product with 257 a over 2^16 gives t a / 255, cut to
// a whole number. A cut leaves less than one 256th of a step
#define COMPOSITOR_DEEP_SHARE 257u
#define COMPOSITOR_DEEP_MOST 0xffffu

// the pixel `pixel` as a deep pixel
EMBED_INLINE embed_u64 compositor_deep(embed_u32 pixel)
{
    embed_u64 made = 0ULL;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        made |= (embed_u64)((pixel >> shift) & 0xffu) << ((2u * shift) + 8u);
    }
    return made;
}

// the deep pixel `deep` rounded to bytes, each at 255 at most
EMBED_INLINE embed_u32 compositor_deep_rounded(embed_u64 deep)
{
    embed_u32 made = 0u;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        // a channel is 16 bits
        const embed_u32 channel = (embed_u32)(deep >> (2u * shift)) & 0xffffu;
        const embed_u32 byte = (channel + 128u) >> 8u;
        made |= ((byte > 255u) ? 255u : byte) << shift;
    }
    return made;
}

// `source` put over the deep pixel `target`, as compositor_over_one puts it over a pixel of bytes
EMBED_INLINE embed_u64 compositor_deep_over_one(embed_u64 target, embed_u32 source)
{
    const embed_u32 lost = (source >> 24u) * COMPOSITOR_DEEP_SHARE;
    embed_u64 made = 0ULL;
    for (embed_u32 shift = 0u; shift < 32u; shift += 8u)
    {
        // a channel is 16 bits, and its product with 16 bits fits the word
        const embed_u32 had = (embed_u32)(target >> (2u * shift)) & 0xffffu;
        const embed_u32 sum = (had - ((had * lost) >> 16u)) + (((source >> shift) & 0xffu) << 8u);
        made |= (embed_u64)((sum > COMPOSITOR_DEEP_MOST) ? COMPOSITOR_DEEP_MOST : sum) << (2u * shift);
    }
    return made;
}

#if COMPOSITOR_VECTOR
// two deep pixels, and their eight channels as words for the products
typedef unsigned char CompositorPair EMBED_VECTOR(8);
typedef unsigned short CompositorDeeps EMBED_VECTOR(16);
typedef embed_u32 CompositorProducts EMBED_VECTOR(32);

// the high 16 bits of the product of each lane
EMBED_INLINE CompositorDeeps compositor_deep_high(CompositorDeeps one, CompositorDeeps other)
{
    const CompositorProducts left =
        (CompositorProducts){one[0], one[1], one[2], one[3], one[4], one[5], one[6], one[7]};
    const CompositorProducts right =
        (CompositorProducts){other[0], other[1], other[2], other[3], other[4], other[5], other[6], other[7]};
    const CompositorProducts high = (left * right) >> 16u;
    // the high half of a product of 32 bits fits 16 bits
    return (CompositorDeeps){(unsigned short)high[0], (unsigned short)high[1], (unsigned short)high[2],
                             (unsigned short)high[3], (unsigned short)high[4], (unsigned short)high[5],
                             (unsigned short)high[6], (unsigned short)high[7]};
}

// each byte of `pair` in a lane of 16 bits
EMBED_INLINE CompositorDeeps compositor_deep_wide(CompositorPair pair)
{
    return (CompositorDeeps){pair[0], pair[1], pair[2], pair[3], pair[4], pair[5], pair[6], pair[7]};
}

// the sum of each lane, at 65535 at most. The compare is all ones in a lane that wrapped
EMBED_INLINE CompositorDeeps compositor_deep_held(CompositorDeeps one, CompositorDeeps other)
{
    const CompositorDeeps sum = one + other;
    return sum | (CompositorDeeps)(sum < one);
}

// two pixels of `source` blended over two deep ones by `mode`, as the scalar blend of a row blends one
EMBED_INLINE CompositorDeeps compositor_deep_two(CompositorDeeps target, CompositorPair source, embed_u32 mode)
{
    const CompositorDeeps put = compositor_deep_wide(source);
    const CompositorDeeps alpha = (CompositorDeeps){put[3], put[3], put[3], put[3], put[7], put[7], put[7], put[7]};
    const CompositorDeeps lifted = put << (unsigned short)8u;
    if (mode == COMPOSITOR_ADDITIVE)
    {
        return compositor_deep_held(target, lifted);
    }
    if (mode == COMPOSITOR_SCREEN)
    {
        return compositor_deep_held(target - compositor_deep_high(target, put * (unsigned short)COMPOSITOR_DEEP_SHARE),
                                    lifted);
    }
    const CompositorDeeps kept = target - compositor_deep_high(target, alpha * (unsigned short)COMPOSITOR_DEEP_SHARE);
    if (mode == COMPOSITOR_MULTIPLY)
    {
        static const CompositorDeeps s_alpha_lanes = {0u, 0u, 0u, 0xffffu, 0u, 0u, 0u, 0xffffu};
        const CompositorDeeps shared = compositor_deep_high(target, put * (unsigned short)COMPOSITOR_DEEP_SHARE);
        return compositor_deep_held(kept, (shared & ~s_alpha_lanes) | (lifted & s_alpha_lanes));
    }
    return compositor_deep_held(kept, lifted);
}
#endif

// a row of pixels blended over a deep one: as CompositorBlendCfg, with the deep pixels in `deep`
typedef struct
{
    embed_u64 *deep;
    const embed_u32 *source;
    embed_u32 count;
    embed_u32 light;
    embed_u32 dark;
    embed_u32 mode;
} CompositorDeepCfg;

// `count` pixels of `source` through the tint and the mode of the call, blended over `deep`
void compositor_deep_row(const CompositorDeepCfg *args);
// What a blend leaves of the deep pixel `deep` below an opaque one. It is 1 in each channel that is not 0, as the
// product drops its part below a whole number
EMBED_INLINE embed_u64 compositor_deep_left(embed_u64 deep)
{
    // the top bit of each 16 bits is 1 where they are not 0
    const embed_u64 some = deep | ((deep & 0x7fff7fff7fff7fffULL) + 0x7fff7fff7fff7fffULL);
    return (some >> 15u) & 0x0001000100010001ULL;
}

// `count` opaque pixels of `source` into `deep`, as a blend of them over the one deep pixel `below` makes them
void compositor_deep_opaque(embed_u64 *deep, const embed_u32 *source, embed_u64 below, embed_u32 count);
// `count` deep pixels of `deep` with the color `color` over each, and `count` of them rounded into `pixels`
void compositor_deep_color(embed_u64 *deep, embed_u32 color, embed_u32 count);
void compositor_deep_row_rounded(const embed_u64 *deep, embed_u32 *pixels, embed_u32 count);

typedef struct CompositorDrawCfg CompositorDrawCfg;
typedef struct CompositorPartCfg CompositorPartCfg;

// the steps of a pixel in a place of a corner, and the half of a pixel, where the middle of a pixel is
#define COMPOSITOR_CORNER_STEPS 256LL
#define COMPOSITOR_CORNER_HALF 128LL

// a corner of a triangle in steps
typedef struct
{
    embed_i64 x;
    embed_i64 y;
} CompositorCorner;

// The ways on the surface of a texel of the sprite or the triangle `command`, into `column`. They are x and y of the
// way across the image, then x and y of the way down. Each pair has a scale above 0 of its own, as the caller wants its
// direction alone. A triangle whose texels lie in one line gives 0 in each (compositor_sprite.c)
void compositor_sprite_columns(const CompositorCommand *command, embed_i64 column[4]);

// A side of a triangle along one row. It has its weight at the pixel in column 0, and the step of the weight from a
// pixel to the next. Last comes the least weight of a pixel in the triangle
typedef struct
{
    embed_i64 weight;
    embed_i64 step;
    embed_i64 least;
} CompositorSide;

// Twice the area of the triangle `from`, `to`, and the place `x`, `y`, in steps squared. It is above 0 where the place
// lies to the side of the line where the triangle lies
EMBED_INLINE embed_i64 compositor_side_weight(const CompositorCorner *from, const CompositorCorner *to, embed_i64 x,
                                              embed_i64 y)
{
    return ((to->x - from->x) * (y - from->y)) - ((to->y - from->y) * (x - from->x));
}

// The side `from`, `to` along the row whose pixel in column 0 has its middle at `x`, `y`. Two triangles that share a
// side go along it in opposite ways. Thus one of them alone takes a pixel on it, as the top-left rule of a GPU has it
EMBED_INLINE CompositorSide compositor_side(const CompositorCorner *from, const CompositorCorner *to, embed_i64 x,
                                            embed_i64 y)
{
    const embed_i64 down = to->y - from->y;
    const int takes = (down > 0LL) || ((down == 0LL) && (to->x < from->x));
    return (CompositorSide){.weight = compositor_side_weight(from, to, x, y),
                            .step = -down * COMPOSITOR_CORNER_STEPS,
                            // a pixel on a side that its triangle does not take needs a weight above 0
                            .least = takes ? 0LL : 1LL};
}

// The columns `span[0]` to `span[1]` of a row less those outside of the side. A weight goes up or down by one step a
// pixel. Thus one divide gives the first or the last column inside, and no pixel of the row needs a test
EMBED_INLINE void compositor_side_cut(const CompositorSide *side, embed_i64 *span)
{
    const embed_i64 lack = side->least - side->weight;
    if (side->step > 0LL)
    {
        const embed_i64 first = (lack <= 0LL) ? 0LL : ((lack + side->step - 1LL) / side->step);
        span[0] = (first > span[0]) ? first : span[0];
        return;
    }
    // a weight that does not go up is under its least value from here on, or on the whole row
    const embed_i64 last = (lack > 0LL) ? -1LL : ((side->step == 0LL) ? span[1] : (lack / side->step));
    span[1] = (last < span[1]) ? last : span[1];
}

// whether a command of the type `type_` takes its texels through a matrix
#define COMPOSITOR_MATRIXED(type_) (((type_) == COMPOSITOR_SPRITE) || ((type_) == COMPOSITOR_TRIANGLE))

// The place of a row of a draw: its pixels of bytes, or its deep pixels, EMBED_NULL for the other
typedef struct
{
    embed_u32 *pixels;
    embed_u64 *deep;
} CompositorPlace;

// a row of `source` blended at `place`, in the pixels that the place has
EMBED_INLINE void compositor_place_row(const CompositorPlace *place, const CompositorBlendCfg *row)
{
    if (place->deep != EMBED_NULL)
    {
        EMBED_CALL(compositor_deep_row, CompositorDeepCfg, .deep = place->deep, .source = row->source,
                   .count = row->count, .light = row->light, .dark = row->dark, .mode = row->mode);
        return;
    }
    EMBED_CALL(compositor_blend_row, CompositorBlendCfg, .target = place->pixels, .source = row->source,
               .count = row->count, .light = row->light, .dark = row->dark, .mode = row->mode);
}

// The region `command` drawn into the target. The pixels `left` to `right` across and `top` to `bottom` down are the
// part that it draws, both ends in. The top left of the target is the pixel at the x and y of `rect`, `stride` pixels
// a row. A row of the part is a tile's at most. Where `lamps` is 1, the lamps light the region later, and the lights
// of the surface do not light it
void compositor_region_draw(const CompositorDrawCfg *args);
// The capsule `command` drawn into the target, its part `left` to `right` and `top` to `bottom`, as a region draws
// (compositor_capsule.c)
void compositor_capsule_draw(const CompositorDrawCfg *args);
// The sprite `command` drawn into the target, its part `left` to `right` and `top` to `bottom`, as a region draws. The
// lights of the surface do not light it (compositor_sprite.c)
void compositor_sprite_draw(const CompositorDrawCfg *args);
// The texel of the image `image` under the pixel `column`, `row` of the sprite `command`, through its matrix and its
// filter. The image has the layout of the image of the sprite. The answer is 0 for a pixel outside the reach of the
// sprite (compositor_sprite.c)
embed_u32 compositor_sprite_texel(const CompositorCommand *command, const CompositorImage *image, embed_i32 column,
                                  embed_i32 row);
// The command, put last on the recorded list of the layer, with its tiles found from its place and size in 16.16. The
// result is 1, or 0 where the layer does not record or its list is full. A command off the surface records nothing
// and is 1 (compositor.c)
int compositor_record(Compositor *compositor, embed_u32 surface_index, embed_u32 layer_index,
                      const CompositorCommand *command);
// The pixels of the tile `rect` that the command `command` covers, into `part_out`. 1, or 0 where it misses the tile
// (compositor.c)
int compositor_part_box(const CompositorPartCfg *args);
// The command `command` of the layer `layer_read` drawn into the target, cut to the tile `rect`, as a compose draws it.
// `part_out` takes the pixels that it covers, both ends in. The result is 1, or 0 where it misses the tile and draws
// nothing (compositor.c)
int compositor_part_draw(const CompositorPartCfg *args);
// The COMPOSITOR_STYLES blend styles of `styles` put in `style`. Where `styles` is EMBED_NULL, the styles are those of
// a new 2D renderer of Unity. They are multiply, additive, and each of the two with the red mask (compositor_lamp.c)
void compositor_lamp_styles(CompositorStyle *style, const CompositorStyle *styles);
// The layer `layer` of `surface_read` drawn over the tile `rect` of the target in the light of the lamps of the
// surface. Then each lamp whose top layer it is adds its light in empty space. The call works in the lane `lane`
// (compositor_lamp.c)
void compositor_lamp_layer(const CompositorPartCfg *args);

struct CompositorDrawCfg
{
    const Compositor *compositor_read;
    const CompositorSurface *surface_read;
    const CompositorCommand *command;
    embed_u32 *target;
    embed_u64 *deep;
    embed_u32 stride;
    CompositorRect rect;
    embed_i32 left;
    embed_i32 top;
    embed_i32 right;
    embed_i32 bottom;
    int lamps;
};

struct CompositorPartCfg
{
    Compositor *compositor;
    const CompositorSurface *surface_read;
    const CompositorLayer *layer_read;
    CompositorLane *lane;
    embed_u32 layer;
    const CompositorCommand *command;
    embed_u32 *target;
    embed_u64 *deep;
    embed_u32 stride;
    CompositorRect rect;
    int lamps;
    CompositorRect *part_out;
};

// The place of the pixel `column`, `row` in the target of a draw. A draw into deep pixels has them in `deep`, and one
// into bytes has them in `target`. The pixel lies inside the target
EMBED_INLINE CompositorPlace compositor_place(const CompositorDrawCfg *args, embed_i32 column, embed_i32 row)
{
    const embed_u64 at =
        ((embed_u64)(embed_u32)(row - args->rect.y) * args->stride) + (embed_u32)(column - args->rect.x);
    return (args->deep != EMBED_NULL) ? (CompositorPlace){.deep = args->deep + at}
                                      : (CompositorPlace){.pixels = args->target + at};
}

// The read of a row of a region. It holds the command and the image that it reads. `source_row` is the row of the
// rectangle that it reads, or the column of the rectangle for a region that turns across its diagonal. Then come the
// first pixel of the part from the left of the region, and how many pixels. A region that turns over across or across
// its diagonal reads into `turned`
typedef struct
{
    const CompositorCommand *command;
    const CompositorImage *image;
    embed_u32 source_row;
    embed_u32 across;
    embed_u32 count;
    embed_u32 *turned;
} RegionCtx;

// The `count` pixels of a row of the region in the image, from `across` on, in the order that the region draws them.
// A region turned over across reads its row from the end into `turned`. A region that turns across its diagonal reads a
// column of its rectangle into `turned`
EMBED_INLINE const embed_u32 *region_row(const RegionCtx *args)
{
    const CompositorCommand *const command = args->command;
    // the region's width is a whole pixel count, not negative
    const embed_u32 wide = (embed_u32)COMPOSITOR_PIXEL(command->width);
    const int over = (command->flip & COMPOSITOR_FLIP_ACROSS) != 0u;
    if ((command->flip & COMPOSITOR_FLIP_DIAGONAL) != 0u)
    {
        const embed_u32 *const column = args->image->pixels + ((embed_u64)command->source_y * args->image->width) +
                                        command->source_x + args->source_row;
        for (embed_u32 at = 0u; at < args->count; at += 1u)
        {
            const embed_u32 step = args->across + at;
            const embed_u32 down = over ? (wide - 1u - step) : step;
            args->turned[at] = column[(embed_u64)down * args->image->width];
        }
        return args->turned;
    }
    const embed_u32 *const from = args->image->pixels +
                                  ((embed_u64)(command->source_y + args->source_row) * args->image->width) +
                                  command->source_x;
    if (!over)
    {
        return from + args->across;
    }
    const embed_u32 *const end = from + wide - 1u - args->across;
    for (embed_u32 at = 0u; at < args->count; at += 1u)
    {
        args->turned[at] = *(end - at);
    }
    return args->turned;
}

#endif
