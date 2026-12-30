// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_keymap.h: the keymap that a Wayland compositor gives its client, read into the keyboard of the core protocol
// (wayland_keymap.c). The compositor sends the keymap as the text of XKB, format v1, and libxkbcommon is no part of the
// tree. The reader takes the names of the keycodes, the keysyms of the first two groups of each key, and the modifier
// map. It builds the map of the core protocol from them, as XWayland builds it for its X clients. Thus the window
// reads a key on Wayland as it reads one through XWayland
#ifndef WAYLAND_KEYMAP_H
#define WAYLAND_KEYMAP_H

#if defined(__linux__)
#include "embed_types.h"
#include "x11_wire.h"

// The state bit that stands for a group other than the first. The core protocol has no group in its state. A key
// of two groups shifts to its second pair of columns where a modifier of Mode_switch is down. The bit lies past the 8
// modifiers and the 5 buttons, where no modifier of the compositor's mask reaches
#define WAYLAND_KEYMAP_GROUP_BIT (1u << 13u)

// The keymap of `bytes` bytes of `text` read into `keys`. The answer is 1, or 0 where the text holds no keycodes or no
// symbols. A key past keycode 255 has no place in the core map, and the reader leaves it out
int wayland_keymap_read(X11Keys *keys, const char *text, embed_word bytes);

// The state of the core protocol for the modifier masks that wl_keyboard.modifiers gives, and its group. The masks
// index the keymap's modifiers, and the first 8 are the real ones in their order: Shift, Lock, Control, then Mod1 to
// Mod5
unsigned int wayland_keymap_state(embed_u32 depressed, embed_u32 latched, embed_u32 locked, embed_u32 group);

#endif

#endif
