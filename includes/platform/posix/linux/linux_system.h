// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// linux_system.h: the window of Linux on one of two bodies, picked as the program runs (linux_system.c). The body of
// Wayland speaks to the compositor itself (wayland_window.c). The body of X11 speaks to an X server, which is XWayland
// under a Wayland desktop and Xorg under any other (x11_window.c). One program thus runs on either desktop.
//
// The record of a window that the program holds names the body's own record. Each body gives the same calls on its
// own record, and linux_system.c gives the calls of system.h on top of them
#ifndef LINUX_SYSTEM_H
#define LINUX_SYSTEM_H
#include "../../../window/system.h"

typedef struct X11System X11System;
typedef struct WaylandSystem WaylandSystem;

// The record of one window. It names the record of its body, and the other one is EMBED_NULL. `taken` is 1 while a
// window is on it
struct System
{
    int taken;
    X11System *x11;
    WaylandSystem *wayland;
};

// The calls of the body of X11. Each takes its own record, and does what the call of system.h of the same name does
// 1 where an X server answers. The connection stays open for the first window, and the second call closes it where the
// program opens no window of X11
int x11_system_ready(void);
void x11_system_ready_end(void);
X11System *x11_system_open(const SystemPositionTitleCfg *args);
X11System *x11_system_owner_open(const SystemPositionTitleCfg *args, X11System *owner);
void x11_system_run(X11System *system);
void x11_system_pumped(X11System *system);
void x11_system_close(X11System *system);
void x11_system_free(X11System *system);
void x11_system_wake(X11System *system);
void x11_system_act(X11System *system, unsigned int act);
void x11_system_present(X11System *system, const SystemRasterCfg *args);
void x11_system_present_part(X11System *system, const SystemRasterCfg *args);
void x11_system_icon(X11System *system, const SystemTitleIconCfg *args);
void x11_system_on_position(const X11System *system, WindowPosition *position);
int x11_system_scale(const X11System *system);
int x11_system_motion_reduce(const X11System *system);
int x11_system_scheme_light(const X11System *system);
void *x11_system_native(const X11System *system);
int x11_system_pads(X11System *system, const SystemPadsCfg *args);
void x11_system_pointer_put(const X11System *system, const SystemPointerCfg *args);
void x11_system_pointer_close(void);
void x11_system_display_max(const SystemWidthCfg *args);
unsigned int x11_system_areas(const SystemAreasCfg *args);
int x11_system_refresh_wait(void);

// The bytes of the name of a program, with its end
#define LINUX_PROGRAM_NAME_BYTES 256u
// The file name of the program put into `name`, with its end, and its length. The answer is 0, and `name` is empty,
// where the system gives no path. Each window has it as its WM_CLASS or as its app id. A desktop finds the entry of the
// program by that name, and thus the icon that a taskbar shows
embed_word linux_program_name(char name[LINUX_PROGRAM_NAME_BYTES]);

// The calls of the body of Wayland, on its own record, as above. The first call gives 1 where a compositor answers on
// the socket of the environment, which picks the body
int wayland_system_ready(void);
// Whether a compositor answers and one of its outputs has a scale over 1. The connection stays open for the window
// where it is 1, and closes where it is 0
int wayland_system_scaled(void);
WaylandSystem *wayland_system_open(const SystemPositionTitleCfg *args);
WaylandSystem *wayland_system_owner_open(const SystemPositionTitleCfg *args, WaylandSystem *owner);
void wayland_system_run(WaylandSystem *system);
void wayland_system_pumped(WaylandSystem *system);
void wayland_system_close(WaylandSystem *system);
void wayland_system_free(WaylandSystem *system);
void wayland_system_wake(WaylandSystem *system);
void wayland_system_act(WaylandSystem *system, unsigned int act);
void wayland_system_present(WaylandSystem *system, const SystemRasterCfg *args);
void wayland_system_present_part(WaylandSystem *system, const SystemRasterCfg *args);
void wayland_system_icon(WaylandSystem *system, const SystemTitleIconCfg *args);
void wayland_system_on_position(const WaylandSystem *system, WindowPosition *position);
int wayland_system_scale(const WaylandSystem *system);
int wayland_system_motion_reduce(const WaylandSystem *system);
int wayland_system_scheme_light(const WaylandSystem *system);
void *wayland_system_native(const WaylandSystem *system);
int wayland_system_pads(WaylandSystem *system, const SystemPadsCfg *args);
void wayland_system_pointer_put(const WaylandSystem *system, const SystemPointerCfg *args);
void wayland_system_pointer_close(void);
void wayland_system_display_max(const SystemWidthCfg *args);
unsigned int wayland_system_areas(const SystemAreasCfg *args);
int wayland_system_refresh_wait(void);

#endif
