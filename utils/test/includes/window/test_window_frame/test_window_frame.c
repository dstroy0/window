// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_window_frame.c: the check of the frame that the system draws, on real windows. The client keeps its size and its
// place as the frame goes on and off. A place that the window gives back opens a window of the same size. A window with
// no picture comes in sight at the end of its bound. The suite has the body of the window on Windows in it, and
// the cases have nothing to check on another system
#if defined(_WIN32)
#include "../../../../../includes/platform/windows/windows_window.c"
#include "../../../../../includes/platform/windows/windows_pad.c"
#endif
#include "../../window_check.h"

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

#if defined(_WIN32)
#pragma comment(lib, "gdi32")
#pragma comment(lib, "dwmapi")
#pragma comment(lib, "d3d12")
#pragma comment(lib, "dxgi")
#pragma comment(lib, "dxguid")
#pragma comment(lib, "hid")

// The sides of the window of the check, less than the least size of a drag. Then the most milliseconds that a window
// without a picture takes to come in sight
#define WIDE 600
#define TALL 400
#define SIGHT_MS 10000ULL

static System *s_storm;
static EachWidthHeightScaleCfg s_size;

static void each_sized(const EachWidthHeightScaleCfg *args)
{
    s_size = *args;
}

static void each_input(const EachInputCfg *args)
{
    (void)args;
}

static void each_context(void *context)
{
    (void)context;
}

// a window that asks for its next wake in each wake, as one that draws without an end does
static void each_woken(void *context)
{
    (void)context;
    if (s_storm != EMBED_NULL)
    {
        system_wake(&(SystemCfg){.system = s_storm});
    }
}

static unsigned int each_hit(const EachInputCfg *args)
{
    (void)args;
    return HIT_CLIENT;
}

static void each_displayed(const CallbackCfgEachDisplayedCfg *args)
{
    (void)args;
}

static WindowArea main_area(void)
{
    WindowArea areas[MONITORS] = {{0, 0, 0u, 0u}};
    system_display_max(&(SystemWidthCfg){.width = &(unsigned int){0u}, .height = &(unsigned int){0u}});
    unsigned int count = 0u;
    count = platform_system_areas(&(SystemAreasCfg){.areas = areas, .max = MONITORS, .count_out = &count});
    cli_check(count > 0u, "the system has a monitor");
    return areas[0];
}

static const SystemEvents s_events = {each_sized, each_input,     each_woken,  each_context,
                                      each_hit,   each_displayed, each_context};

static WindowPosition place_of(const System *system)
{
    WindowPosition place = {0, 0, 0u, 0u, 0};
    system_on_position(&(SystemPositionCfg){.system_read = system, .position_out = &place});
    return place;
}

static System *opened(const WindowPosition *place, int decorated)
{
    static char s_why[256];
    VerbaLinea why = {s_why, EMBED_SIZEOF(s_why), 0ULL};
    System *const system = system_open(&(SystemPositionTitleCfg){
        .place = place, .title = "frame", .events = &s_events, .err_msg = &why, .decorated = decorated});
    cli_check(system != EMBED_NULL, "the window opens");
    return system;
}

// a second window in front of `owner`, modal where `modal` is 1
static System *owned_opened(System *owner, int modal)
{
    static char s_why[256];
    VerbaLinea why = {s_why, EMBED_SIZEOF(s_why), 0ULL};
    const WindowPosition place = {place_of(owner).x + 40, place_of(owner).y + 40, 300u, 200u, 0};
    System *const system = system_owner_open(&(SystemPositionTitleCfg){
        .place = &place, .title = "owned", .events = &s_events, .err_msg = &why, .owner = owner, .modal = modal});
    cli_check(system != EMBED_NULL, "the owned window opens");
    return system;
}

static void closed(System *system)
{
    system_close(&(SystemCfg){.system = system});
    MSG message;
    while (PeekMessageW(&message, EMBED_NULL, 0u, 0u, PM_REMOVE))
    {
        DispatchMessageW(&message);
    }
    system_free(&(SystemCfg){.system = system});
}

static void acted(System *system, unsigned int act)
{
    system_act(&(SystemCfg){.system = system, .act = act});
    system_pumped(&(SystemCfg){.system = system});
}

// the client on the screen, as the system gives it
static WindowPosition client_of(const System *system)
{
    RECT client;
    POINT at = {0, 0};
    GetClientRect(system->window, &client);
    ClientToScreen(system->window, &at);
    return (WindowPosition){at.x, at.y, (unsigned int)client.right, (unsigned int)client.bottom, 0};
}

static int same(WindowPosition one, WindowPosition other)
{
    return (one.x == other.x) && (one.y == other.y) && (one.width == other.width) && (one.height == other.height);
}

static int in_sight(const System *system)
{
    DWORD cloaked = 0u;
    return SUCCEEDED(DwmGetWindowAttribute(system->window, DWMWA_CLOAKED, &cloaked, EMBED_SIZEOF(cloaked))) &&
           (cloaked == 0u);
}

// 1 where the window comes in sight before the end of the bound of the check
static int sight_waited(System *system)
{
    const unsigned long long end = GetTickCount64() + SIGHT_MS;
    while (!in_sight(system) && (GetTickCount64() < end))
    {
        // one message at a time, as the loop of the window takes them: a storm of wakes never leaves the queue empty
        MSG message;
        if (PeekMessageW(&message, EMBED_NULL, 0u, 0u, PM_REMOVE))
        {
            DispatchMessageW(&message);
        }
        else
        {
            Sleep(1u);
        }
    }
    return in_sight(system);
}
#endif

void test_the_client_keeps_its_size_and_place(void)
{
#if defined(_WIN32)
    const WindowArea area = main_area();
    const WindowPosition place = {area.x + 100, area.y + 100, WIDE, TALL, 0};
    System *const framed = opened(&place, 1);
    system_pumped(&(SystemCfg){.system = framed});
    cli_check(same(client_of(framed), place), "a window opened with the frame has the client asked for");
    cli_check((s_size.width == WIDE) && (s_size.height == TALL), "the window hears of that size");
    acted(framed, ACT_UNDECORATED);
    cli_check(same(client_of(framed), place), "the frame goes off and the client stays");
    closed(framed);

    System *const plain = opened(&place, 0);
    system_pumped(&(SystemCfg){.system = plain});
    cli_check(same(client_of(plain), place), "a window with no frame is all client");
    unsigned int right = 0u;
    for (unsigned int turn = 0u; turn < 3u; turn += 1u)
    {
        acted(plain, ACT_DECORATED);
        right += same(client_of(plain), place) ? 1u : 0u;
        // the same act once more changes nothing
        acted(plain, ACT_DECORATED);
        right += same(client_of(plain), place) ? 1u : 0u;
        acted(plain, ACT_UNDECORATED);
        right += same(client_of(plain), place) ? 1u : 0u;
    }
    cli_check(right == 9u, "the client stays through each change of the frame");
    closed(plain);
#else
    cli_check(1, "the body in the suite is a part of Windows");
#endif
    window_checks_ended();
}

void test_a_place_given_back_opens_the_same_window(void)
{
#if defined(_WIN32)
    const WindowArea area = main_area();
    const WindowPosition first = {area.x + 100, area.y + 100, WIDE, TALL, 0};
    for (int decorated = 0; decorated < 2; decorated += 1)
    {
        WindowPosition place = first;
        for (unsigned int turn = 0u; turn < 3u; turn += 1u)
        {
            System *const system = opened(&place, decorated);
            system_pumped(&(SystemCfg){.system = system});
            place = place_of(system);
            closed(system);
        }
        cli_check(same(place, first), decorated ? "a window with the frame keeps its place through three starts"
                                                : "a window with no frame keeps its place through three starts");
    }
#else
    cli_check(1, "the body in the suite is a part of Windows");
#endif
    window_checks_ended();
}

void test_the_caption_stays_in_the_area(void)
{
#if defined(_WIN32)
    const WindowArea area = main_area();
    System *const top = opened(&(WindowPosition){area.x, area.y, WIDE, TALL, 0}, 1);
    RECT outer;
    GetWindowRect(top->window, &outer);
    WindowPosition client = client_of(top);
    cli_check(outer.top >= area.y, "the caption of a window at the top is in the area");
    cli_check((client.width == WIDE) && (client.height == TALL), "and its client keeps its size");
    closed(top);

    System *const whole = opened(&(WindowPosition){area.x, area.y, area.width, area.height, 0}, 0);
    acted(whole, ACT_DECORATED);
    GetWindowRect(whole->window, &outer);
    client = client_of(whole);
    cli_check(outer.top >= area.y, "the caption of a window as large as the area is in it");
    cli_check((client.width == area.width) && ((client.y + (int)client.height) == (area.y + (int)area.height)),
              "and its client ends where the area does");
    closed(whole);
#else
    cli_check(1, "the body in the suite is a part of Windows");
#endif
    window_checks_ended();
}

void test_a_window_off_its_normal_place_keeps_its_client(void)
{
#if defined(_WIN32)
    const WindowArea area = main_area();
    const WindowPosition place = {area.x + 100, area.y + 100, WIDE, TALL, 0};
    static const unsigned int s_acts[2] = {ACT_MAXIMIZE, ACT_MINIMIZE};
    for (unsigned int at = 0u; at < 2u; at += 1u)
    {
        System *const system = opened(&place, 0);
        acted(system, s_acts[at]);
        const int apart = (at == 0u) ? IsZoomed(system->window) : IsIconic(system->window);
        acted(system, ACT_DECORATED);
        cli_check(apart && ((at == 0u) ? IsZoomed(system->window) : IsIconic(system->window)),
                  (at == 0u) ? "the frame leaves a maximized window maximized"
                             : "the frame leaves a minimized window minimized");
        cli_check(same(place_of(system), place), "the place that it goes back to has the same client");
        acted(system, ACT_UNDECORATED);
        cli_check(same(place_of(system), place), "and has it with the frame off again");
        closed(system);
    }
    // The system holds a window that it restores to the least size of a drag, and this one has that size
    const int scale = (int)(((GetDpiForSystem() * 100u) + 48u) / 96u);
    const WindowPosition least = {area.x + 20, area.y + 40, (POSITION_MIN_WIDTH * (unsigned int)scale) / 100u,
                                  (POSITION_MIN_HEIGHT * (unsigned int)scale) / 100u, 0};
    System *const back = opened(&least, 0);
    acted(back, ACT_MAXIMIZE);
    acted(back, ACT_DECORATED);
    acted(back, ACT_MAXIMIZE);
    cli_check(!IsZoomed(back->window) && same(client_of(back), least), "a window goes back to its client in the frame");
    closed(back);
    System *const full = opened(&(WindowPosition){place.x, place.y, WIDE, TALL, 1}, 1);
    cli_check(IsZoomed(full->window) && same(place_of(full), place), "a window opens maximized over its place");
    closed(full);
#else
    cli_check(1, "the body in the suite is a part of Windows");
#endif
    window_checks_ended();
}

void test_the_client_scales_alone_to_another_monitor(void)
{
#if defined(_WIN32)
    const WindowArea area = main_area();
    System *const system = opened(&(WindowPosition){area.x + 100, area.y + 100, WIDE, TALL, 0}, 1);
    const int dots = (int)GetDpiForWindow(system->window);
    unsigned int right = 0u;
    for (int next = 96; next <= 288; next += 24)
    {
        // the system asks for the size on a monitor of `next` dots an inch
        SIZE size = {0, 0};
        const LRESULT given = SendMessageW(system->window, WM_GETDPISCALEDSIZE, (WPARAM)next, (LPARAM)&size);
        RECT outer = {0, 0, MulDiv(WIDE, next, dots), MulDiv(TALL, next, dots)};
        AdjustWindowRectExForDpi(&outer, WS_OVERLAPPEDWINDOW, FALSE, 0u, (UINT)next);
        right +=
            (given && (size.cx == (outer.right - outer.left)) && (size.cy == (outer.bottom - outer.top))) ? 1u : 0u;
    }
    cli_check(right == 9u, "the client has its size at each scale, and the frame of that scale is outside it");
    closed(system);
#else
    cli_check(1, "the body in the suite is a part of Windows");
#endif
    window_checks_ended();
}

void test_an_owner_waits_for_each_modal_window(void)
{
#if defined(_WIN32)
    const WindowArea area = main_area();
    System *const owner = opened(&(WindowPosition){area.x + 100, area.y + 100, WIDE, TALL, 0}, 0);
    System *const beside = owned_opened(owner, 0);
    cli_check(IsWindowEnabled(owner->window), "a window that is not modal leaves its owner its input");
    System *const first = owned_opened(owner, 1);
    cli_check(!IsWindowEnabled(owner->window), "a modal window takes the input of its owner");
    closed(beside);
    cli_check(!IsWindowEnabled(owner->window), "the close of a window that is not modal changes nothing");
    System *const second = owned_opened(owner, 1);
    closed(second);
    cli_check(!IsWindowEnabled(owner->window), "the owner has no input while one modal window is open");
    closed(first);
    cli_check(IsWindowEnabled(owner->window), "the close of the last one gives the owner its input");
    closed(owner);
#else
    cli_check(1, "the body in the suite is a part of Windows");
#endif
    window_checks_ended();
}

void test_a_window_comes_in_sight(void)
{
#if defined(_WIN32)
    const WindowArea area = main_area();
    const WindowPosition place = {area.x + 100, area.y + 100, WIDE, TALL, 0};
    static Color s_pixels[WIDE * TALL];
    System *const drawn = opened(&place, 0);
    cli_check(!in_sight(drawn), "a window with no picture yet is out of sight");
    system_present(
        &(SystemRasterCfg){.system = drawn, .raster = &(Raster){WIDE, TALL, s_pixels, EMBED_NULL, 0ULL, 0ULL}});
    cli_check(in_sight(drawn), "its first picture puts it in sight");
    closed(drawn);

    System *const idle = opened(&place, 1);
    cli_check(sight_waited(idle), "a window that gets no picture comes in sight");
    HDC context = GetDC(idle->window);
    cli_check(GetPixel(context, WIDE / 2, TALL / 2) == RGB(0x13, 0x13, 0x31), "and shows the color of the ground");
    ReleaseDC(idle->window, context);
    closed(idle);

    s_storm = opened(&place, 0);
    system_wake(&(SystemCfg){.system = s_storm});
    cli_check(sight_waited(s_storm), "a window whose wakes never end comes in sight too");
    System *const storm = s_storm;
    s_storm = EMBED_NULL;
    closed(storm);
#else
    cli_check(1, "the body in the suite is a part of Windows");
#endif
    window_checks_ended();
}
