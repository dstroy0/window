// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// ios_pad.c: the pads of iOS and iPadOS (ios_pad.h). GameController gives each pad with the same named controls. This
// file puts them in a raw state in the order of the standard pad, and one mapping takes each to its own place.
//
// The raw axes are the two of the left stick, the two of the right stick, then the left and the right trigger. The main
// thread owns every record here
#if defined(__APPLE__)
#include "ios_pad.h"
#include "ios_runtime.h"
#include "memoria_operor/memoria_operor.h"

#define IOS_PAD_AXIS_LEFT_TRIGGER 4u
#define IOS_PAD_AXIS_RIGHT_TRIGGER 5u

// A button of the standard pad: its place and the control of GameController that has it. A button of the d-pad names
// its part of that control, and any other has EMBED_NULL there
typedef struct
{
    unsigned int place;
    const char *control;
    const char *part;
} IosPadButton;

#define IOS_PAD_BUTTONS 15u
static const IosPadButton s_buttons[IOS_PAD_BUTTONS] = {
    {GAMEPAD_SOUTH, "buttonA", EMBED_NULL},
    {GAMEPAD_EAST, "buttonB", EMBED_NULL},
    {GAMEPAD_WEST, "buttonX", EMBED_NULL},
    {GAMEPAD_NORTH, "buttonY", EMBED_NULL},
    {GAMEPAD_LEFT_SHOULDER, "leftShoulder", EMBED_NULL},
    {GAMEPAD_RIGHT_SHOULDER, "rightShoulder", EMBED_NULL},
    {GAMEPAD_BACK, "buttonOptions", EMBED_NULL},
    {GAMEPAD_START, "buttonMenu", EMBED_NULL},
    {GAMEPAD_LEFT_STICK, "leftThumbstickButton", EMBED_NULL},
    {GAMEPAD_RIGHT_STICK, "rightThumbstickButton", EMBED_NULL},
    {GAMEPAD_UP, "dpad", "up"},
    {GAMEPAD_DOWN, "dpad", "down"},
    {GAMEPAD_LEFT, "dpad", "left"},
    {GAMEPAD_RIGHT, "dpad", "right"},
    {GAMEPAD_HOME, "buttonHome", EMBED_NULL},
};

// The pads of the system, 1 where the window reads them, and the mapping of each pad
typedef struct
{
    int on;
    Gamepads pads;
    GamepadMapping mapping;
} IosPads;
static IosPads s_pads;

// The value `value` of a control, from -1 to 1, as a raw axis from -32768 to 32767
static int ios_pad_axis(float value)
{
    const float bounded = (value < -1.0F) ? -1.0F : ((value > 1.0F) ? 1.0F : value);
    // a product from -32767 to 32767 is inside an int
    return (int)(bounded * (float)GAMEPAD_FULL);
}

static float ios_pad_value(id control)
{
    return ((float (*)(id, SEL))objc_msgSend)(control, ios_selector("value"));
}

// The state of the controls `controls` of a pad into `raw`. A pad with no such control gives none, and its button is
// up. GameController counts a stick up where positive, and the standard pad counts it down
static void ios_pad_raw(id controls, GamepadRaw *raw)
{
    raw->buttons = 0u;
    for (unsigned int at = 0u; at < IOS_PAD_BUTTONS; at += 1u)
    {
        const id control = ios_send(controls, s_buttons[at].control);
        const id button = (s_buttons[at].part != EMBED_NULL) ? ios_send(control, s_buttons[at].part) : control;
        raw->buttons |= ios_bool(button, "isPressed") ? ((embed_u64)1u << s_buttons[at].place) : 0u;
    }
    const id left = ios_send(controls, "leftThumbstick");
    const id right = ios_send(controls, "rightThumbstick");
    raw->axes[GAMEPAD_LEFT_X] = ios_pad_axis(ios_pad_value(ios_send(left, "xAxis")));
    raw->axes[GAMEPAD_LEFT_Y] = ios_pad_axis(-ios_pad_value(ios_send(left, "yAxis")));
    raw->axes[GAMEPAD_RIGHT_X] = ios_pad_axis(ios_pad_value(ios_send(right, "xAxis")));
    raw->axes[GAMEPAD_RIGHT_Y] = ios_pad_axis(-ios_pad_value(ios_send(right, "yAxis")));
    // a trigger goes from 0 to 1, and its raw half of an axis goes from the middle out
    raw->axes[IOS_PAD_AXIS_LEFT_TRIGGER] = ios_pad_axis(ios_pad_value(ios_send(controls, "leftTrigger")));
    raw->axes[IOS_PAD_AXIS_RIGHT_TRIGGER] = ios_pad_axis(ios_pad_value(ios_send(controls, "rightTrigger")));
}

// the pad `controller` joined, with a retain of it that its place holds. The answer is its pad, or GAMEPADS for none
// free
static unsigned int ios_pad_joined(id controller)
{
    const id given = ios_send(controller, "vendorName");
    const char *const name =
        (given != EMBED_NULL) ? ((const char *(*)(id, SEL))objc_msgSend)(given, ios_selector("UTF8String")) : "";
    const unsigned int pad = EMBED_CALL(gamepads.joined, GamepadsCfg, .pads = &s_pads.pads,
                                        .handle = (embed_address)controller, .name = name, .mapping = &s_pads.mapping);
    if (pad != GAMEPADS)
    {
        (void)ios_send(controller, "retain");
    }
    return pad;
}

// the pad in the place `pad` gone, and its controller let go
static void ios_pad_left(unsigned int pad)
{
    const embed_address handle = s_pads.pads.slots[pad].handle;
    EMBED_CALL(gamepads.left, GamepadsCfg, .pads = &s_pads.pads, .handle = handle);
    // Explicit cast takes the handle as the controller that the join put there
    (void)ios_send((id)handle, "release");
}

int ios_pads_on(const IosPadsCfg *args)
{
    const SystemPadsCfg *const given = args->pads;
    if (EMBED_CALL(gamepads.begun, GamepadsCfg, .pads = &s_pads.pads, .platform = "iOS", .mappings = given->mappings,
                   .mappings_count = given->mappings_count, .each = args->each, .context = args->context,
                   .owner = given->owner) != GAMEPAD_READ)
    {
        return 0;
    }
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_pads.mapping, .val = 0, .bytes = EMBED_SIZEOF(s_pads.mapping));
    for (unsigned int at = 0u; at < IOS_PAD_BUTTONS; at += 1u)
    {
        // the place of a button is below GAMEPAD_BUTTONS, inside a byte
        s_pads.mapping.buttons[s_buttons[at].place] =
            (GamepadSource){.kind = GAMEPAD_BUTTON, .index = (unsigned char)s_buttons[at].place};
    }
    s_pads.mapping.buttons[GAMEPAD_LEFT_TRIGGER] =
        (GamepadSource){.kind = GAMEPAD_AXIS, .index = IOS_PAD_AXIS_LEFT_TRIGGER, .part = GAMEPAD_ABOVE};
    s_pads.mapping.buttons[GAMEPAD_RIGHT_TRIGGER] =
        (GamepadSource){.kind = GAMEPAD_AXIS, .index = IOS_PAD_AXIS_RIGHT_TRIGGER, .part = GAMEPAD_ABOVE};
    for (unsigned int axis = 0u; axis < GAMEPAD_AXES; axis += 1u)
    {
        // the place of an axis is below GAMEPAD_AXES, inside a byte
        s_pads.mapping.axes[axis][0] = (GamepadSource){.kind = GAMEPAD_AXIS, .index = (unsigned char)axis};
    }
    s_pads.on = 1;
    return 1;
}

void ios_pads_read(void)
{
    if (s_pads.on == 0)
    {
        return;
    }
    unsigned int there[GAMEPADS] = {0u};
    const id controllers = ios_send(ios_class("GCController"), "controllers");
    const unsigned long count = ios_unsigned(controllers, "count");
    for (unsigned long at = 0UL; at < count; at += 1UL)
    {
        const id controller = ios_at(controllers, at);
        const id controls = ios_send(controller, "extendedGamepad");
        // a remote has no sticks and no such controls, and it is no pad
        if (controls == EMBED_NULL)
        {
            continue;
        }
        const unsigned int found =
            EMBED_CALL(gamepads.found, GamepadsCfg, .pads = &s_pads.pads, .handle = (embed_address)controller);
        const unsigned int pad = (found != GAMEPADS) ? found : ios_pad_joined(controller);
        if (pad != GAMEPADS)
        {
            there[pad] = 1u;
            ios_pad_raw(controls, &s_pads.pads.slots[pad].raw);
            EMBED_CALL(gamepads.raw_given, GamepadsCfg, .pads = &s_pads.pads, .pad = pad);
        }
    }
    for (unsigned int pad = 0u; pad < GAMEPADS; pad += 1u)
    {
        if ((s_pads.pads.slots[pad].joined == 1u) && (there[pad] == 0u))
        {
            ios_pad_left(pad);
        }
    }
}

void ios_pads_off(void)
{
    for (unsigned int pad = 0u; (s_pads.on == 1) && (pad < GAMEPADS); pad += 1u)
    {
        if (s_pads.pads.slots[pad].joined == 1u)
        {
            ios_pad_left(pad);
        }
    }
    s_pads.on = 0;
}
#endif
