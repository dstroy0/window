# window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
# SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
"""Writes the table of keysym names that the Wayland client reads a keymap's symbols with, from five headers.

    python3 -I utils/maint/engine/keysym_names.py [--sources FOLDER] [--out PATH]

A Wayland compositor gives its client the keymap as the text of XKB, and the text names each keysym. The X server gives
the values instead, so the X11 client needs no names. The sources are the headers of keysyms of xorgproto at the commit
that ucs_case_tables.py reads, the five that libxkbcommon's makekeys reads: keysymdef.h, XF86keysym.h, Sunkeysym.h,
DECkeysym.h and HPkeysym.h. keysymdef.h has the same SHA-256 as in ucs_case_tables.py.

Each "#define PrefixXK_rest value" line gives the name Prefix and rest, with the first "XK_" taken out, as makekeys
names it. Thus XK_a is "a", XF86XK_AudioMute is "XF86AudioMute" and SunXK_Front is "SunFront". The value is a hex
number, or _EVDEVK(0xvalue) of XF86keysym.h, which is 0x10081000 plus the value, as that header defines the macro. A
line that defines a guard of its header, or the macro itself, names no keysym.

Without --sources, the script fetches each header into build/. Each file must have the SHA-256 below, else the script
stops. The table holds the names in the order of their bytes, as a binary search compares them.

A name that an earlier header gives keeps the earlier value, as libxkbcommon keeps it. Thus keysymdef.h's Ydiaeresis
stands, and HPkeysym.h's older value of it does not.

The script stops before it writes anything in two cases:
- a line that defines a keysym in no form that the script reads
- one name with two values in one header
"""

import hashlib
import os
import re
import sys
import urllib.request

KEYSYMS_COMMIT = "4c07fe5426193546b3cadbb64ccaf15a148fb745"
RAW = "https://gitlab.freedesktop.org/xorg/proto/xorgproto/-/raw/" + KEYSYMS_COMMIT + "/include/X11/"
# each header and its SHA-256, in the order that makekeys reads them
HEADERS = (
    ("keysymdef.h", "292e94a8493c78d32d32f9c56c2db803a214189313093e57aebd7506ebf0cc47"),
    ("XF86keysym.h", "881131794e8611a6d704723b16eec48c150225bf7efbb1da5124b126ca6f31b8"),
    ("Sunkeysym.h", "eb20cdc24a3fb9d8f43d18e50615ed44fc37006d704a42a4da1d2a7c2cfeb035"),
    ("DECkeysym.h", "9610df489e4dc4082ab74b0b5007309fb1ed7286e47634f039272bbf4a99b720"),
    ("HPkeysym.h", "cd157ef21f5bd6833f4b82937de93504fecc1e368ded3e4a908244817b785ea5"),
)
# the base of the keysyms that XF86keysym.h's macro _EVDEVK adds the kernel's code of a key to
EVDEVK_BASE = 0x10081000
TOP = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
SOURCES = os.path.join(TOP, "build", "xorgproto", KEYSYMS_COMMIT)
OUT = os.path.join(TOP, "includes", "platform", "posix", "linux", "keysym_names.h")
KEYSYM = re.compile(r"^#define ([a-zA-Z0-9]*)XK_([a-zA-Z_0-9]+)\s+(0x[0-9a-fA-F]+|_EVDEVK\(0x[0-9a-fA-F]+\))")
# a guard of a header, or the macro _EVDEVK itself: a define whose name starts with an underscore
GUARD = re.compile(r"^#define _[a-zA-Z_0-9]+\b")


def source_read(folder, name, sha256, fetch):
    """The bytes of the header `name` in `folder`. The script fetches it first where `fetch` is set and it is absent."""
    path = os.path.join(folder, name)
    if fetch and not os.path.exists(path):
        os.makedirs(folder, exist_ok=True)
        with urllib.request.urlopen(RAW + name) as answer:
            fetched = answer.read()
        with open(path, "wb") as handle:
            handle.write(fetched)
    with open(path, "rb") as handle:
        data = handle.read()
    found = hashlib.sha256(data).hexdigest()
    if found != sha256:
        sys.exit("stopped: %s has SHA-256 %s, and %s of xorgproto %s has %s" % (
            path, found, name, KEYSYMS_COMMIT[:9], sha256))
    return data


def value_read(text):
    """The keysym of a value's text: a hex number, or _EVDEVK of one."""
    if text.startswith("_EVDEVK("):
        return EVDEVK_BASE + int(text[len("_EVDEVK("):-1], 16)
    return int(text, 16)


def names(data, header, found):
    """Each keysym name of `data`, the header `header`, added to `found` where no earlier header gave it. The answer
    is the count of the names that an earlier header gave another value."""
    own = {}
    kept = 0
    for line in data.decode("utf-8").splitlines():
        if not line.startswith("#define") or GUARD.match(line):
            continue
        keysym = KEYSYM.match(line)
        if keysym is None:
            sys.exit("stopped: a line of %s that no form reads: %r" % (header, line[:80]))
        name = keysym.group(1) + keysym.group(2)
        value = value_read(keysym.group(3))
        if (name in own) and (own[name] != value):
            sys.exit("stopped: the name %s has the values 0x%x and 0x%x in %s" % (name, own[name], value, header))
        own[name] = value
    for name, value in own.items():
        if name not in found:
            found[name] = value
        elif found[name] != value:
            kept += 1
    return kept


def main():
    folder = SOURCES
    out = OUT
    arguments = sys.argv[1:]
    while arguments:
        word = arguments.pop(0)
        if word == "--sources" and arguments:
            folder = arguments.pop(0)
        elif word == "--out" and arguments:
            out = arguments.pop(0)
        else:
            sys.exit("stopped: no such argument: %s" % word)
    found = {}
    kept = 0
    for header, sha256 in HEADERS:
        kept += names(source_read(folder, header, sha256, folder == SOURCES), header, found)
    ordered = sorted(found.items(), key=lambda item: item[0].encode("ascii"))
    lines = [
        "// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>",
        "// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational",
        "// keysym_names.h: each keysym name and its value, from the headers of keysyms of xorgproto %s, with these"
        % KEYSYMS_COMMIT[:9],
        "// SHA-256:",
    ]
    for header, sha256 in HEADERS:
        lines.append("// %s %s" % (header, sha256))
    lines += [
        "// utils/maint/engine/keysym_names.py writes this file. Do not edit it by hand",
        "#ifndef KEYSYM_NAMES_H",
        "#define KEYSYM_NAMES_H",
        "",
        "#include \"embed_types.h\"",
        "",
        "// a keysym's name, as the text of an XKB keymap writes it, and its value",
        "typedef struct",
        "{",
        "    const char *name;",
        "    embed_u32 keysym;",
        "} KeysymName;",
        "",
        "// each name, in the order of its bytes",
        "static const KeysymName KEYSYM_NAMES[] = {",
    ]
    for name, value in ordered:
        lines.append("    {\"%s\", 0x%08Xu}," % (name, value))
    lines += ["};", "#define KEYSYM_NAMES_COUNT %du" % len(ordered), "", "#endif", ""]
    with open(out, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines))
    print("wrote %s: %d keysym names, %d of a later header that kept an earlier value" % (
        os.path.relpath(out, TOP), len(ordered), kept))


main()
