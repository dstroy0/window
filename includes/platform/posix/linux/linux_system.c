// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// linux_system.c: the calls of system.h on Linux, each given to the body that the program runs on. The file picks the
// body once, at the first call that needs a desktop. Where WAYLAND_DISPLAY or WAYLAND_SOCKET names a compositor that
// answers with what the window needs, the window speaks Wayland. Else it speaks X11, to XWayland under a Wayland
// desktop or to Xorg under any other. An empty WAYLAND_DISPLAY thus runs the window through XWayland.
//
// A program that sets LINUX_SYSTEM_X11_FIRST to 1 speaks X11 where an X server answers, and Wayland else. A compositor
// of Wayland moves a window itself, puts its own cursor over it, and takes no cursor of the window until the drag ends.
// On X11 the window makes the drag, and its own pointer stays (x11_window.c). Such a program still speaks Wayland where
// an output has a scale over 1. The compositor stretches the pixels of an X11 window there, and its text and its
// pointer go blocky.
//
// A window owned runs on its owner's body. The records of the windows that are at once and the body picked are this
// file's own
#if defined(__linux__)
#include "linux_system.h"
#include "memoria_operor/memoria_operor.h"
#include "platform/platform.h"
#include "text/messages/messages.h"

#if !defined(LINUX_SYSTEM_X11_FIRST)
#define LINUX_SYSTEM_X11_FIRST 0
#endif

// the windows that are at once: the main one, Preferences' and the dialog's
#define LINUX_SYSTEM_WINDOWS 3u
// the bodies: not yet picked, Wayland's, and X11's
#define LINUX_BODY_UNPICKED 0
#define LINUX_BODY_WAYLAND 1
#define LINUX_BODY_X11 2

typedef struct
{
    System systems[LINUX_SYSTEM_WINDOWS];
    int body;
} LinuxSystemCtx;
static LinuxSystemCtx s_linux;

// the body that the program runs on, picked at the first call
static int linux_body(void)
{
    if (s_linux.body == LINUX_BODY_UNPICKED)
    {
        const int x11 = (LINUX_SYSTEM_X11_FIRST != 0) && x11_system_ready() && !wayland_system_scaled();
        s_linux.body = (!x11 && wayland_system_ready()) ? LINUX_BODY_WAYLAND : LINUX_BODY_X11;
        if (s_linux.body == LINUX_BODY_WAYLAND)
        {
            x11_system_ready_end();
        }
    }
    return s_linux.body;
}

embed_word linux_program_name(char name[LINUX_PROGRAM_NAME_BYTES])
{
    char path[PATH_MAX_LEN];
    const embed_word length = platform_program_path(path, EMBED_SIZEOF(path));
    embed_word from = length;
    while ((from > 0u) && (path[from - 1u] != '/'))
    {
        from -= 1u;
    }
    const embed_word bytes = length - from;
    if ((bytes == 0u) || (bytes >= LINUX_PROGRAM_NAME_BYTES))
    {
        name[0] = '\0';
        return 0u;
    }
    memor.cpy(&(MemoriaCfg){.dst = name, .src = &path[from], .bytes = bytes});
    name[bytes] = '\0';
    return bytes;
}

// the first record no window is on, cleared and taken: EMBED_NULL where every one is
static System *linux_record_take(void)
{
    for (unsigned int at = 0u; at < LINUX_SYSTEM_WINDOWS; at += 1u)
    {
        if (!s_linux.systems[at].taken)
        {
            memor.set(&(MemoriaCfg){.dst = &s_linux.systems[at], .val = 0, .bytes = EMBED_SIZEOF(s_linux.systems[at])});
            s_linux.systems[at].taken = 1;
            return &s_linux.systems[at];
        }
    }
    return EMBED_NULL;
}

// the record of a window that its body opened, or EMBED_NULL where the body refused it
static System *linux_record_kept(System *system)
{
    if ((system->x11 == EMBED_NULL) && (system->wayland == EMBED_NULL))
    {
        system->taken = 0;
        return EMBED_NULL;
    }
    return system;
}

System *system_open(const SystemPositionTitleCfg *args)
{
    System *const system = linux_record_take();
    if (system == EMBED_NULL)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
        return EMBED_NULL;
    }
    if (linux_body() == LINUX_BODY_WAYLAND)
    {
        system->wayland = wayland_system_open(args);
    }
    else
    {
        system->x11 = x11_system_open(args);
    }
    return linux_record_kept(system);
}

System *system_owner_open(const SystemPositionTitleCfg *args)
{
    System *const system = linux_record_take();
    if (system == EMBED_NULL)
    {
        mmgr_line_put(args->err_msg, command_line_message("window.all-open"));
        return EMBED_NULL;
    }
    if (args->owner->wayland != EMBED_NULL)
    {
        system->wayland = wayland_system_owner_open(args, args->owner->wayland);
    }
    else
    {
        system->x11 = x11_system_owner_open(args, args->owner->x11);
    }
    return linux_record_kept(system);
}

void system_run(const SystemCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_run(args->system->wayland);
    }
    else
    {
        x11_system_run(args->system->x11);
    }
}

void system_pumped(const SystemCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_pumped(args->system->wayland);
    }
    else
    {
        x11_system_pumped(args->system->x11);
    }
}

void system_close(const SystemCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_close(args->system->wayland);
    }
    else
    {
        x11_system_close(args->system->x11);
    }
}

void system_free(const SystemCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_free(args->system->wayland);
    }
    else
    {
        x11_system_free(args->system->x11);
    }
    args->system->taken = 0;
}

void system_wake(const SystemCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_wake(args->system->wayland);
    }
    else
    {
        x11_system_wake(args->system->x11);
    }
}

void system_act(const SystemCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_act(args->system->wayland, args->act);
    }
    else
    {
        x11_system_act(args->system->x11, args->act);
    }
}

void system_present(const SystemRasterCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_present(args->system->wayland, args);
    }
    else
    {
        x11_system_present(args->system->x11, args);
    }
}

void system_present_part(const SystemRasterCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_present_part(args->system->wayland, args);
    }
    else
    {
        x11_system_present_part(args->system->x11, args);
    }
}

void system_icon(const SystemTitleIconCfg *args)
{
    if (args->system->wayland != EMBED_NULL)
    {
        wayland_system_icon(args->system->wayland, args);
    }
    else
    {
        x11_system_icon(args->system->x11, args);
    }
}

void system_on_position(const SystemPositionCfg *args)
{
    if (args->system_read->wayland != EMBED_NULL)
    {
        wayland_system_on_position(args->system_read->wayland, args->position_out);
    }
    else
    {
        x11_system_on_position(args->system_read->x11, args->position_out);
    }
}

int platform_system_scale(const SystemPositionCfg *args)
{
    return (args->system_read->wayland != EMBED_NULL) ? wayland_system_scale(args->system_read->wayland)
                                                      : x11_system_scale(args->system_read->x11);
}

int system_motion_reduce(const SystemPositionCfg *args)
{
    return (args->system_read->wayland != EMBED_NULL) ? wayland_system_motion_reduce(args->system_read->wayland)
                                                      : x11_system_motion_reduce(args->system_read->x11);
}

int system_scheme_light(const SystemPositionCfg *args)
{
    return (args->system_read->wayland != EMBED_NULL) ? wayland_system_scheme_light(args->system_read->wayland)
                                                      : x11_system_scheme_light(args->system_read->x11);
}

void *system_native(const SystemPositionCfg *args)
{
    return (args->system_read->wayland != EMBED_NULL) ? wayland_system_native(args->system_read->wayland)
                                                      : x11_system_native(args->system_read->x11);
}

int system_pads(const SystemPadsCfg *args)
{
    return (args->system->wayland != EMBED_NULL) ? wayland_system_pads(args->system->wayland, args)
                                                 : x11_system_pads(args->system->x11, args);
}

int system_refresh_wait(void)
{
    return (linux_body() == LINUX_BODY_WAYLAND) ? wayland_system_refresh_wait() : x11_system_refresh_wait();
}

void system_display_max(const SystemWidthCfg *args)
{
    if (linux_body() == LINUX_BODY_WAYLAND)
    {
        wayland_system_display_max(args);
    }
    else
    {
        x11_system_display_max(args);
    }
}

unsigned int platform_system_areas(const SystemAreasCfg *args)
{
    return (linux_body() == LINUX_BODY_WAYLAND) ? wayland_system_areas(args) : x11_system_areas(args);
}

// A pointer of no window goes on the body that the program runs on, as a pointer driven through the door has none
void system_pointer_put(const SystemPointerCfg *args)
{
    if (linux_body() == LINUX_BODY_WAYLAND)
    {
        wayland_system_pointer_put((args->system_read != EMBED_NULL) ? args->system_read->wayland : EMBED_NULL, args);
    }
    else
    {
        x11_system_pointer_put((args->system_read != EMBED_NULL) ? args->system_read->x11 : EMBED_NULL, args);
    }
}

void system_pointer_close(const SystemPointerCfg *args)
{
    (void)args;
    if (linux_body() == LINUX_BODY_WAYLAND)
    {
        wayland_system_pointer_close();
    }
    else
    {
        x11_system_pointer_close();
    }
}

#endif
