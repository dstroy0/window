// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// ios_runtime.h: the calls of the runtime of Objective-C that the files of this folder share. A C file cannot read
// the headers of UIKit and of GameController, which are Objective-C
#ifndef IOS_RUNTIME_H
#define IOS_RUNTIME_H
// The headers of the system have a type Rect of their own. They read it here as SystemRect, and Rect stays the type of
// raster.h
#define Rect SystemRect
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <crt_externs.h>
#include <objc/message.h>
#include <objc/runtime.h>
#undef Rect

// The messages of the runtime, one for each shape of arguments and answer that the window sends. Each casts
// objc_msgSend to the exact type of the method, as the runtime asks of a call from C
static inline SEL ios_selector(const char *name)
{
    return sel_registerName(name);
}

static inline id ios_send(id receiver, const char *name)
{
    return ((id (*)(id, SEL))objc_msgSend)(receiver, ios_selector(name));
}

static inline id ios_send_id(id receiver, const char *name, id argument)
{
    return ((id (*)(id, SEL, id))objc_msgSend)(receiver, ios_selector(name), argument);
}

static inline long ios_long(id receiver, const char *name)
{
    return ((long (*)(id, SEL))objc_msgSend)(receiver, ios_selector(name));
}

static inline unsigned long ios_unsigned(id receiver, const char *name)
{
    return ((unsigned long (*)(id, SEL))objc_msgSend)(receiver, ios_selector(name));
}

static inline double ios_double(id receiver, const char *name)
{
    return ((double (*)(id, SEL))objc_msgSend)(receiver, ios_selector(name));
}

static inline id ios_class(const char *name)
{
    // Explicit cast takes a class as the object that receives its class methods
    return (id)objc_getClass(name);
}

static inline id ios_made(const char *name)
{
    return ios_send(ios_send(ios_class(name), "alloc"), "init");
}

static inline id ios_string(const char *text)
{
    return ((id (*)(id, SEL, const char *))objc_msgSend)(ios_class("NSString"), ios_selector("stringWithUTF8String:"),
                                                         text);
}

static inline BOOL ios_bool(id receiver, const char *name)
{
    return ((BOOL (*)(id, SEL))objc_msgSend)(receiver, ios_selector(name));
}

// the object of the array `array` at the place `at`
static inline id ios_at(id array, unsigned long at)
{
    return ((id (*)(id, SEL, unsigned long))objc_msgSend)(array, ios_selector("objectAtIndex:"), at);
}

#endif
