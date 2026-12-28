// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_keymap.c: the text of an XKB keymap read into the keyboard of the core protocol. Its grammar comes from
// libxkbcommon's "The XKB keymap text format, V1 and V2". A compositor writes it through xkb_keymap_get_as_string.
// Thus each section is whole, with no include.
//
// The reader walks the tokens once. It keeps the names of the keycodes and their aliases, then the keysyms of each key
// and the modifier map. Every other section and field it passes over by its brackets.
//
// The core map lays each key as XkbUpdateCoreDescription of the X server lays it. The first group's two levels come
// first, then the second group's two, then the first group's levels past the second. Thus a key reads as XWayland
// gives it to an X client, and the window's reading of a key holds on both
#if defined(__linux__)
#include "wayland_keymap.h"
#include "keysym_names.h"

// the keycodes that a keymap names at most, and the bytes of a key's name that the reader keeps. A name of XKB is
// four characters in the X server, and libxkbcommon takes longer ones, such as <I372>
#define KEYMAP_NAMES 1024u
#define KEYMAP_NAME_BYTES 16u
#define KEYMAP_ALIASES 256u
// The groups and the levels of a key that the reader keeps. The core map has room for two groups. The first group's
// levels past the second follow them
#define KEYMAP_GROUPS 2u
#define KEYMAP_LEVELS 8u
// the bytes of a token's text that the reader keeps, past which a word matches no name
#define KEYMAP_TOKEN_BYTES 64u
// the first and the last keycode of the core protocol
#define KEYMAP_CORE_FIRST 8u
#define KEYMAP_CORE_LAST 255u
// the rows of the modifier map and the keycodes of one row at most
#define KEYMAP_MODIFIERS 8u
#define KEYMAP_PER_MODIFIER 32u
// keysymdef.h's Mode_switch, NoSymbol and VoidSymbol
#define KEYMAP_XK_MODE_SWITCH 0xff7eu
#define KEYMAP_XK_VOID 0xffffffu

// the kinds of a token
#define TOKEN_END 0
#define TOKEN_WORD 1
#define TOKEN_KEY 2
#define TOKEN_STRING 3
#define TOKEN_MARK 4

typedef struct
{
    int kind;
    // the token's text: a word, a key's name without its brackets, a string without its quotes, or one mark
    char text[KEYMAP_TOKEN_BYTES];
    unsigned int length;
} KeymapToken;

typedef struct
{
    char name[KEYMAP_NAME_BYTES];
    unsigned int code;
} KeymapName;

typedef struct
{
    char alias[KEYMAP_NAME_BYTES];
    char real[KEYMAP_NAME_BYTES];
} KeymapAlias;

// The reader's state: the text and the place in it, and the token in hand. Then the names and the aliases. Last, the
// keysyms of each keycode of the core range, their groups' widths, and the modifier map
typedef struct
{
    const char *text;
    embed_word bytes;
    embed_word at;
    KeymapToken token;
    KeymapName names[KEYMAP_NAMES];
    unsigned int name_count;
    KeymapAlias aliases[KEYMAP_ALIASES];
    unsigned int alias_count;
    embed_u32 syms[KEYMAP_CORE_LAST + 1u][KEYMAP_GROUPS][KEYMAP_LEVELS];
    unsigned int widths[KEYMAP_CORE_LAST + 1u][KEYMAP_GROUPS];
    unsigned char map[KEYMAP_MODIFIERS][KEYMAP_PER_MODIFIER];
    unsigned int map_count[KEYMAP_MODIFIERS];
    int keycodes_read;
    int symbols_read;
} KeymapReader;

// the reader of the one keymap at a time: the window reads a keymap on its own thread, as the compositor sends it
static KeymapReader s_reader;

// whether two texts of at most KEYMAP_NAME_BYTES or KEYMAP_TOKEN_BYTES bytes hold the same bytes up to their ends
static int keymap_same(const char *one, const char *two)
{
    unsigned int at = 0u;
    while ((one[at] != '\0') && (one[at] == two[at]))
    {
        at += 1u;
    }
    return one[at] == two[at];
}

// `src` copied into `dst` of `capacity` bytes, cut to fit, and ended
static void keymap_copy(char *dst, const char *src, unsigned int capacity)
{
    unsigned int at = 0u;
    while ((src[at] != '\0') && (at + 1u < capacity))
    {
        dst[at] = src[at];
        at += 1u;
    }
    dst[at] = '\0';
}

static int keymap_space(char ch)
{
    return (ch == ' ') || (ch == '\t') || (ch == '\n') || (ch == '\r') || (ch == '\f') || (ch == '\v');
}

static int keymap_word_char(char ch)
{
    return ((ch >= 'a') && (ch <= 'z')) || ((ch >= 'A') && (ch <= 'Z')) || ((ch >= '0') && (ch <= '9')) || (ch == '_');
}

// the reader past spaces and comments: "//" and "#" to the line's end, and "/*" to "*/"
static void keymap_skip(KeymapReader *reader)
{
    while (reader->at < reader->bytes)
    {
        const char ch = reader->text[reader->at];
        const char next = (reader->at + 1u < reader->bytes) ? reader->text[reader->at + 1u] : '\0';
        if (keymap_space(ch))
        {
            reader->at += 1u;
        }
        else if ((ch == '#') || ((ch == '/') && (next == '/')))
        {
            while ((reader->at < reader->bytes) && (reader->text[reader->at] != '\n'))
            {
                reader->at += 1u;
            }
        }
        else if ((ch == '/') && (next == '*'))
        {
            reader->at += 2u;
            while ((reader->at + 1u < reader->bytes) &&
                   !((reader->text[reader->at] == '*') && (reader->text[reader->at + 1u] == '/')))
            {
                reader->at += 1u;
            }
            reader->at += 2u;
        }
        else
        {
            return;
        }
    }
}

// the text from the place up to `close`, kept in the token, and the place past `close`
static void keymap_until(KeymapReader *reader, char close)
{
    reader->at += 1u;
    while ((reader->at < reader->bytes) && (reader->text[reader->at] != close))
    {
        if (reader->token.length + 1u < KEYMAP_TOKEN_BYTES)
        {
            reader->token.text[reader->token.length] = reader->text[reader->at];
            reader->token.length += 1u;
        }
        reader->at += 1u;
    }
    reader->at += 1u;
}

// the next token taken into the reader's hand
static void keymap_next(KeymapReader *reader)
{
    KeymapToken *const token = &reader->token;
    token->length = 0u;
    keymap_skip(reader);
    if (reader->at >= reader->bytes)
    {
        token->kind = TOKEN_END;
        token->text[0] = '\0';
        return;
    }
    const char ch = reader->text[reader->at];
    if (ch == '<')
    {
        token->kind = TOKEN_KEY;
        keymap_until(reader, '>');
    }
    else if (ch == '"')
    {
        // a string's escapes stay as they are: no string of a keymap is a name that the reader compares
        token->kind = TOKEN_STRING;
        keymap_until(reader, '"');
    }
    else if (keymap_word_char(ch))
    {
        token->kind = TOKEN_WORD;
        while ((reader->at < reader->bytes) && keymap_word_char(reader->text[reader->at]))
        {
            if (token->length + 1u < KEYMAP_TOKEN_BYTES)
            {
                token->text[token->length] = reader->text[reader->at];
                token->length += 1u;
            }
            reader->at += 1u;
        }
    }
    else
    {
        token->kind = TOKEN_MARK;
        token->text[0] = ch;
        token->length = 1u;
        reader->at += 1u;
    }
    token->text[token->length] = '\0';
}

static int keymap_mark(const KeymapReader *reader, char mark)
{
    return (reader->token.kind == TOKEN_MARK) && (reader->token.text[0] == mark);
}

static int keymap_word(const KeymapReader *reader, const char *word)
{
    return (reader->token.kind == TOKEN_WORD) && keymap_same(reader->token.text, word);
}

// The reader past the rest of a statement: up to the ';' or the closing bracket at the depth where it started. A
// closing bracket stays in hand, and the call takes a ';'
static void keymap_statement_skip(KeymapReader *reader)
{
    unsigned int depth = 0u;
    while (reader->token.kind != TOKEN_END)
    {
        if (keymap_mark(reader, '{') || keymap_mark(reader, '[') || keymap_mark(reader, '('))
        {
            depth += 1u;
        }
        else if (keymap_mark(reader, '}') || keymap_mark(reader, ']') || keymap_mark(reader, ')'))
        {
            if (depth == 0u)
            {
                return;
            }
            depth -= 1u;
        }
        else if (keymap_mark(reader, ';') && (depth == 0u))
        {
            keymap_next(reader);
            return;
        }
        keymap_next(reader);
    }
}

// The value of a word of digits: decimal, or hexadecimal after "0x". The answer is 1, or 0 for a word of other
// characters
static int keymap_number(const char *text, embed_u32 *value)
{
    embed_u32 total = 0u;
    unsigned int at = 0u;
    const int hex = (text[0] == '0') && ((text[1] == 'x') || (text[1] == 'X'));
    at = hex ? 2u : 0u;
    if (text[at] == '\0')
    {
        return 0;
    }
    for (; text[at] != '\0'; at += 1u)
    {
        const char ch = text[at];
        unsigned int digit = 0u;
        if ((ch >= '0') && (ch <= '9'))
        {
            digit = (unsigned int)(ch - '0');
        }
        else if (hex && (ch >= 'a') && (ch <= 'f'))
        {
            digit = (unsigned int)(ch - 'a') + 10u;
        }
        else if (hex && (ch >= 'A') && (ch <= 'F'))
        {
            digit = (unsigned int)(ch - 'A') + 10u;
        }
        else
        {
            return 0;
        }
        total = (total * (hex ? 16u : 10u)) + digit;
    }
    *value = total;
    return 1;
}

// The keysym of a name of the keymap, as xkb_keysym_from_name reads it. It tries a name of keysymdef.h, then "U"
// and the hex of a code point, then a number. A code point of printable ASCII or of Latin-1 is its own keysym, and any
// other has the Unicode keysym. The answer is NoSymbol for a name that none of these reads
static embed_u32 keymap_keysym(const char *name)
{
    unsigned int low = 0u;
    unsigned int high = KEYSYM_NAMES_COUNT;
    while (low < high)
    {
        const unsigned int middle = low + ((high - low) / 2u);
        const char *const listed = KEYSYM_NAMES[middle].name;
        unsigned int at = 0u;
        while ((listed[at] != '\0') && (listed[at] == name[at]))
        {
            at += 1u;
        }
        // Explicit casts compare the bytes as unsigned, in the order of the table's sort
        if ((unsigned char)listed[at] < (unsigned char)name[at])
        {
            low = middle + 1u;
        }
        else if ((unsigned char)listed[at] > (unsigned char)name[at])
        {
            high = middle;
        }
        else
        {
            return KEYSYM_NAMES[middle].keysym;
        }
    }
    if ((name[0] == 'U') && (name[1] != '\0'))
    {
        char hexed[KEYMAP_TOKEN_BYTES];
        hexed[0] = '0';
        hexed[1] = 'x';
        keymap_copy(hexed + 2, name + 1, KEYMAP_TOKEN_BYTES - 2u);
        embed_u32 point = 0u;
        if (keymap_number(hexed, &point) && (point <= 0x10ffffu))
        {
            const int own = ((point >= 0x20u) && (point <= 0x7eu)) || ((point >= 0xa0u) && (point <= 0xffu));
            return own ? point : (0x01000000u | point);
        }
        return X11_NO_SYMBOL;
    }
    embed_u32 value = 0u;
    return keymap_number(name, &value) ? value : X11_NO_SYMBOL;
}

// the keycode of a key's name, through its alias where it has one: 0 for a name of no keycode
static unsigned int keymap_code(const KeymapReader *reader, const char *name)
{
    const char *real = name;
    for (unsigned int at = 0u; at < reader->alias_count; at += 1u)
    {
        if (keymap_same(reader->aliases[at].alias, name))
        {
            real = reader->aliases[at].real;
            break;
        }
    }
    for (unsigned int at = 0u; at < reader->name_count; at += 1u)
    {
        if (keymap_same(reader->names[at].name, real))
        {
            return reader->names[at].code;
        }
    }
    return 0u;
}

// One statement of xkb_keycodes: "<NAME> = code;" or "alias <A> = <B>;". The reader passes over any other, such as
// minimum, maximum and indicator
static void keymap_keycodes_statement(KeymapReader *reader)
{
    if (reader->token.kind == TOKEN_KEY)
    {
        char name[KEYMAP_NAME_BYTES];
        keymap_copy(name, reader->token.text, KEYMAP_NAME_BYTES);
        keymap_next(reader);
        embed_u32 code = 0u;
        if (keymap_mark(reader, '='))
        {
            keymap_next(reader);
            if ((reader->token.kind == TOKEN_WORD) && keymap_number(reader->token.text, &code) &&
                (reader->name_count < KEYMAP_NAMES))
            {
                keymap_copy(reader->names[reader->name_count].name, name, KEYMAP_NAME_BYTES);
                reader->names[reader->name_count].code = code;
                reader->name_count += 1u;
            }
        }
    }
    else if (keymap_word(reader, "alias"))
    {
        keymap_next(reader);
        if (reader->token.kind == TOKEN_KEY)
        {
            char alias[KEYMAP_NAME_BYTES];
            keymap_copy(alias, reader->token.text, KEYMAP_NAME_BYTES);
            keymap_next(reader);
            if (keymap_mark(reader, '='))
            {
                keymap_next(reader);
                if ((reader->token.kind == TOKEN_KEY) && (reader->alias_count < KEYMAP_ALIASES))
                {
                    keymap_copy(reader->aliases[reader->alias_count].alias, alias, KEYMAP_NAME_BYTES);
                    keymap_copy(reader->aliases[reader->alias_count].real, reader->token.text, KEYMAP_NAME_BYTES);
                    reader->alias_count += 1u;
                }
            }
        }
    }
    keymap_statement_skip(reader);
}

// One list of keysyms in square brackets, with the '[' in hand, into the group `group` of `code`. A level of more
// than one keysym, "{ a, b }" in format v2, keeps its first, as the core map has room for one. The call takes the ']'
static void keymap_levels(KeymapReader *reader, unsigned int code, unsigned int group)
{
    unsigned int level = 0u;
    keymap_next(reader);
    while ((reader->token.kind != TOKEN_END) && !keymap_mark(reader, ']'))
    {
        embed_u32 sym = X11_NO_SYMBOL;
        int taken = 0;
        if (keymap_mark(reader, '{'))
        {
            keymap_next(reader);
            while ((reader->token.kind != TOKEN_END) && !keymap_mark(reader, '}'))
            {
                if ((reader->token.kind == TOKEN_WORD) && !taken)
                {
                    sym = keymap_keysym(reader->token.text);
                    taken = 1;
                }
                keymap_next(reader);
            }
            keymap_next(reader);
        }
        else if (reader->token.kind == TOKEN_WORD)
        {
            sym = keymap_keysym(reader->token.text);
            keymap_next(reader);
        }
        else
        {
            keymap_next(reader);
            continue;
        }
        // VoidSymbol is a level of no keysym, as the core map writes it
        sym = (sym == KEYMAP_XK_VOID) ? X11_NO_SYMBOL : sym;
        if ((code != 0u) && (group < KEYMAP_GROUPS) && (level < KEYMAP_LEVELS))
        {
            reader->syms[code][group][level] = sym;
        }
        level += 1u;
        if (keymap_mark(reader, ','))
        {
            keymap_next(reader);
        }
    }
    keymap_next(reader);
    if ((code != 0u) && (group < KEYMAP_GROUPS))
    {
        const unsigned int kept = (level < KEYMAP_LEVELS) ? level : KEYMAP_LEVELS;
        reader->widths[code][group] = (kept > reader->widths[code][group]) ? kept : reader->widths[code][group];
    }
}

// The body of one key of xkb_symbols, with the '{' in hand. A list in square brackets is the next group's, and
// "symbols[N] = [...]" is the group N's. Any other field, such as type, actions or virtualMods, the reader passes
// over. The call takes the '}'
static void keymap_key_body(KeymapReader *reader, unsigned int code)
{
    unsigned int group = 0u;
    keymap_next(reader);
    while ((reader->token.kind != TOKEN_END) && !keymap_mark(reader, '}'))
    {
        if (keymap_mark(reader, '['))
        {
            keymap_levels(reader, code, group);
            group += 1u;
        }
        else if (keymap_word(reader, "symbols"))
        {
            keymap_next(reader);
            embed_u32 named = 1u;
            if (keymap_mark(reader, '['))
            {
                // the group as a number, or as Group and its number, as xkbcomp writes it
                keymap_next(reader);
                const char *const index = reader->token.text;
                const int spelled = (index[0] == 'G') && (index[1] == 'r') && (index[2] == 'o') && (index[3] == 'u') &&
                                    (index[4] == 'p');
                (void)keymap_number(spelled ? (index + 5) : index, &named);
                keymap_next(reader);
                keymap_next(reader);
            }
            if (keymap_mark(reader, '='))
            {
                keymap_next(reader);
            }
            if (keymap_mark(reader, '['))
            {
                // the groups count from 1
                keymap_levels(reader, code, (named > 0u) ? (named - 1u) : 0u);
            }
        }
        else
        {
            // a field passed over: up to the ',' or the '}' at its own depth
            unsigned int depth = 0u;
            while ((reader->token.kind != TOKEN_END) &&
                   !((depth == 0u) && (keymap_mark(reader, ',') || keymap_mark(reader, '}'))))
            {
                if (keymap_mark(reader, '{') || keymap_mark(reader, '[') || keymap_mark(reader, '('))
                {
                    depth += 1u;
                }
                else if ((depth > 0u) &&
                         (keymap_mark(reader, '}') || keymap_mark(reader, ']') || keymap_mark(reader, ')')))
                {
                    depth -= 1u;
                }
                keymap_next(reader);
            }
        }
        if (keymap_mark(reader, ','))
        {
            keymap_next(reader);
        }
    }
    keymap_next(reader);
}

// the row of the modifier map that a modifier's name holds, 0 to 7, or -1 for a name of no real modifier
static int keymap_modifier_row(const char *name)
{
    static const char *const s_rows[KEYMAP_MODIFIERS] = {"Shift", "Lock", "Control", "Mod1",
                                                         "Mod2",  "Mod3", "Mod4",    "Mod5"};
    for (unsigned int row = 0u; row < KEYMAP_MODIFIERS; row += 1u)
    {
        if (keymap_same(s_rows[row], name))
        {
            return (int)row;
        }
    }
    return -1;
}

// the keycode `code` added to the row `row` of the modifier map, where it fits the core map and the row has room
static void keymap_map_add(KeymapReader *reader, int row, unsigned int code)
{
    if ((row < 0) || (code < KEYMAP_CORE_FIRST) || (code > KEYMAP_CORE_LAST) ||
        (reader->map_count[row] >= KEYMAP_PER_MODIFIER))
    {
        return;
    }
    reader->map[row][reader->map_count[row]] = (unsigned char)code;
    reader->map_count[row] += 1u;
}

// "modifier_map Name { <KEY>, Keysym, ... };", with the word modifier_map in hand. A keysym's entry stands for each
// keycode whose first group's first level holds it, as xkbcomp reads it
static void keymap_modifier_map(KeymapReader *reader)
{
    keymap_next(reader);
    const int row = (reader->token.kind == TOKEN_WORD) ? keymap_modifier_row(reader->token.text) : -1;
    keymap_next(reader);
    if (!keymap_mark(reader, '{'))
    {
        keymap_statement_skip(reader);
        return;
    }
    keymap_next(reader);
    while ((reader->token.kind != TOKEN_END) && !keymap_mark(reader, '}'))
    {
        if (reader->token.kind == TOKEN_KEY)
        {
            keymap_map_add(reader, row, keymap_code(reader, reader->token.text));
        }
        else if (reader->token.kind == TOKEN_WORD)
        {
            const embed_u32 sym = keymap_keysym(reader->token.text);
            for (unsigned int code = KEYMAP_CORE_FIRST; (sym != X11_NO_SYMBOL) && (code <= KEYMAP_CORE_LAST);
                 code += 1u)
            {
                if (reader->syms[code][0][0] == sym)
                {
                    keymap_map_add(reader, row, code);
                }
            }
        }
        keymap_next(reader);
    }
    // the list's '}' taken, and then the statement's ';'
    keymap_next(reader);
    keymap_statement_skip(reader);
}

// One statement of xkb_symbols: a key, a modifier map, or another that the reader passes over, such as name[1]
static void keymap_symbols_statement(KeymapReader *reader)
{
    if (keymap_word(reader, "key"))
    {
        keymap_next(reader);
        unsigned int code = 0u;
        if (reader->token.kind == TOKEN_KEY)
        {
            code = keymap_code(reader, reader->token.text);
            code = ((code >= KEYMAP_CORE_FIRST) && (code <= KEYMAP_CORE_LAST)) ? code : 0u;
            keymap_next(reader);
        }
        if (keymap_mark(reader, '{'))
        {
            keymap_key_body(reader, code);
        }
        keymap_statement_skip(reader);
    }
    else if (keymap_word(reader, "modifier_map") || keymap_word(reader, "modmap") || keymap_word(reader, "mod_map"))
    {
        keymap_modifier_map(reader);
    }
    else
    {
        keymap_statement_skip(reader);
    }
}

// One section, with its kind's word in hand: its name's string, then its body in braces, then its ';'. The body of
// xkb_keycodes and of xkb_symbols goes statement by statement, and any other's the reader passes over
static void keymap_section(KeymapReader *reader)
{
    const int keycodes = keymap_word(reader, "xkb_keycodes");
    const int symbols = keymap_word(reader, "xkb_symbols");
    keymap_next(reader);
    if (reader->token.kind == TOKEN_STRING)
    {
        keymap_next(reader);
    }
    if (!keymap_mark(reader, '{'))
    {
        keymap_statement_skip(reader);
        return;
    }
    if (!keycodes && !symbols)
    {
        keymap_statement_skip(reader);
        return;
    }
    keymap_next(reader);
    while ((reader->token.kind != TOKEN_END) && !keymap_mark(reader, '}'))
    {
        const embed_word before = reader->at;
        if (keycodes)
        {
            keymap_keycodes_statement(reader);
        }
        else
        {
            keymap_symbols_statement(reader);
        }
        // a stray closing bracket of the wrong kind would hold the place: the reader steps past it
        if ((reader->at == before) && (reader->token.kind != TOKEN_END) && !keymap_mark(reader, '}'))
        {
            keymap_next(reader);
        }
    }
    reader->keycodes_read = reader->keycodes_read || keycodes;
    reader->symbols_read = reader->symbols_read || symbols;
    keymap_next(reader);
    if (keymap_mark(reader, ';'))
    {
        keymap_next(reader);
    }
}

// the keysym of the column `column` of `code` in the core map, as XkbUpdateCoreDescription lays the columns
static embed_u32 keymap_column(const KeymapReader *reader, unsigned int code, unsigned int column)
{
    if (column < 2u)
    {
        return (column < reader->widths[code][0]) ? reader->syms[code][0][column] : X11_NO_SYMBOL;
    }
    if (column < 4u)
    {
        // a key of one group holds it again in the second group's columns, as the X server lays it
        const unsigned int group = (reader->widths[code][1] > 0u) ? 1u : 0u;
        return ((column - 2u) < reader->widths[code][group]) ? reader->syms[code][group][column - 2u] : X11_NO_SYMBOL;
    }
    const unsigned int level = column - 2u;
    return (level < reader->widths[code][0]) ? reader->syms[code][0][level] : X11_NO_SYMBOL;
}

int wayland_keymap_read(X11Keys *keys, const char *text, embed_word bytes)
{
    KeymapReader *const reader = &s_reader;
    unsigned char *const cleared = (unsigned char *)reader;
    for (embed_word at = 0u; at < EMBED_SIZEOF(*reader); at += 1u)
    {
        cleared[at] = 0u;
    }
    reader->text = text;
    reader->bytes = bytes;
    keys->loaded = 0;
    keymap_next(reader);
    while (reader->token.kind != TOKEN_END)
    {
        if (keymap_word(reader, "xkb_keymap"))
        {
            // the keymap's own braces hold the sections, which the loop reads in turn
            keymap_next(reader);
            if (reader->token.kind == TOKEN_STRING)
            {
                keymap_next(reader);
            }
            if (keymap_mark(reader, '{'))
            {
                keymap_next(reader);
            }
        }
        else if ((reader->token.kind == TOKEN_WORD) && (reader->token.text[0] == 'x') &&
                 (reader->token.text[1] == 'k') && (reader->token.text[2] == 'b') && (reader->token.text[3] == '_'))
        {
            keymap_section(reader);
        }
        else
        {
            keymap_next(reader);
        }
    }
    if (!reader->keycodes_read || !reader->symbols_read)
    {
        return 0;
    }
    // the range of the keycodes that the keymap names, inside the core range
    unsigned int first = KEYMAP_CORE_LAST;
    unsigned int last = KEYMAP_CORE_FIRST;
    unsigned int columns = 2u;
    for (unsigned int at = 0u; at < reader->name_count; at += 1u)
    {
        const unsigned int code = reader->names[at].code;
        if ((code < KEYMAP_CORE_FIRST) || (code > KEYMAP_CORE_LAST))
        {
            continue;
        }
        first = (code < first) ? code : first;
        last = (code > last) ? code : last;
        // two columns for each group, then the first group's levels past the second
        const unsigned int wide = (reader->widths[code][0] > 2u) ? (reader->widths[code][0] + 2u)
                                                                 : ((reader->widths[code][1] > 0u) ? 4u : 2u);
        columns = (wide > columns) ? wide : columns;
    }
    if (first > last)
    {
        return 0;
    }
    keys->min_keycode = first;
    keys->max_keycode = last;
    keys->keysyms_per = columns;
    for (unsigned int code = first; code <= last; code += 1u)
    {
        for (unsigned int column = 0u; column < columns; column += 1u)
        {
            keys->keysyms[((code - first) * columns) + column] = keymap_column(reader, code, column);
        }
    }
    unsigned int per_modifier = 1u;
    for (unsigned int row = 0u; row < KEYMAP_MODIFIERS; row += 1u)
    {
        per_modifier = (reader->map_count[row] > per_modifier) ? reader->map_count[row] : per_modifier;
    }
    unsigned char map[KEYMAP_MODIFIERS * KEYMAP_PER_MODIFIER];
    for (unsigned int row = 0u; row < KEYMAP_MODIFIERS; row += 1u)
    {
        for (unsigned int at = 0u; at < per_modifier; at += 1u)
        {
            map[(row * per_modifier) + at] = (at < reader->map_count[row]) ? reader->map[row][at] : 0u;
        }
    }
    x11_keys_modifiers(keys, map, per_modifier);
    // A key of two groups shifts to its second pair where the group is not the first. The compositor tells the group
    // apart from the modifiers, and the state's own bit stands for it
    keys->mode_switch |= WAYLAND_KEYMAP_GROUP_BIT;
    keys->loaded = 1;
    return 1;
}

unsigned int wayland_keymap_state(embed_u32 depressed, embed_u32 latched, embed_u32 locked, embed_u32 group)
{
    return ((depressed | latched | locked) & 0xffu) | ((group != 0u) ? WAYLAND_KEYMAP_GROUP_BIT : 0u);
}

#endif
