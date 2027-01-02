// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_wayland_system.c: the check of a window on Wayland. The suite is the compositor, at the other end of a pair of
// sockets. It writes the events, and it reads each request with its descriptors. The ids of the client go up by one
// from 2, and thus the suite can write the answers of the setup before the client asks. The window is a part of Linux,
// and the cases have nothing to check on another system
#include "../../window_check.h"
#include "base/system_calls/system_calls.h"
#include "platform/posix/linux/wayland_window_internal.h"
#include "platform/posix/posix_systems.h"

#if defined(__linux__)

// the ids that the client gives its objects in the setup, in the order that the suite names the globals
#define REGISTRY 2u
#define FIRST_SYNC 3u
#define SEAT 4u
#define OUTPUT 5u
// the first id of the objects that the compositor makes, and three offers of the clipboard
#define OFFER 0xff000000u
#define NEXT_OFFER 0xff000001u
#define LAST_OFFER 0xff000002u
// the modifiers of the core protocol as XKB numbers them, and the codes of evdev of the keys of the check
#define XKB_SHIFT 1u
#define XKB_CONTROL 4u
#define XKB_ALT 8u
#define KEY_CODE_A 30u
#define KEY_CODE_SHIFT 42u
#define KEY_CODE_CONTROL 29u
#define KEY_CODE_ALT 56u
#define KEY_CODE_CAPS 58u
#define KEY_CODE_VOID 17u

#define WIDE 400u
#define TALL 300u
#define INPUTS 128u
#define DESCRIPTORS 32u
#define COPY_BYTES 300000u
// the most bytes of a text in one message, without its end
#define TEXT_ROOM (WAYLAND_MESSAGE_MAX - 16u)

static int s_server = -1;
static embed_u32 s_batch[8192];
static unsigned int s_batch_words;
static unsigned int s_event_at;
static embed_u32 s_asked[1u << 16u];
static unsigned int s_asked_words;
static int s_given[DESCRIPTORS];
static unsigned int s_given_count;
static embed_u32 s_next_id;
static Color s_pixels[1200u * 900u];
static char s_copy[COPY_BYTES];
static char s_pasted[COPY_BYTES + 1u];
static char s_why[512];

// what the window told its view: each input with its name, and the count of the other events
typedef struct
{
    Input input[INPUTS];
    char name[INPUTS][48];
    unsigned int inputs;
    unsigned int sized;
    EachWidthHeightScaleCfg size;
    unsigned int woken;
    unsigned int closing;
    unsigned int displayed;
    unsigned int hit;
    // the window that closes at its closing event, and the count of the key inputs that close it
    WaylandSystem *closes;
    unsigned int closes_after;
} Seen;
static Seen s_seen;

static void seen_sized(const EachWidthHeightScaleCfg *args)
{
    s_seen.sized += 1u;
    s_seen.size = *args;
}

static void seen_input(const EachInputCfg *args)
{
    const unsigned int at = s_seen.inputs % INPUTS;
    const char *const text = (args->input->text != EMBED_NULL) ? args->input->text : args->input->name;
    s_seen.input[at] = *args->input;
    s_seen.name[at][0] = '\0';
    for (unsigned int one = 0u; (text != EMBED_NULL) && (one < 47u) && (text[one] != '\0'); one += 1u)
    {
        s_seen.name[at][one] = text[one];
        s_seen.name[at][one + 1u] = '\0';
    }
    s_seen.inputs += 1u;
    if ((s_seen.closes != EMBED_NULL) && (s_seen.closes_after != 0u) && (s_seen.inputs >= s_seen.closes_after))
    {
        wayland_system_close(s_seen.closes);
        s_seen.closes = EMBED_NULL;
    }
}

static void seen_woken(void *context)
{
    (void)context;
    s_seen.woken += 1u;
}

static void seen_closing(void *context)
{
    (void)context;
    s_seen.closing += 1u;
    if (s_seen.closes != EMBED_NULL)
    {
        wayland_system_close(s_seen.closes);
        s_seen.closes = EMBED_NULL;
    }
}

static unsigned int seen_hit(const EachInputCfg *args)
{
    (void)args;
    return s_seen.hit;
}

static void seen_displayed(const CallbackCfgEachDisplayedCfg *args)
{
    s_seen.displayed += (args->displayed == 1) ? 1u : 0u;
}

static void seen_motion(void *context)
{
    (void)context;
}

static const SystemEvents s_events = {.sized = seen_sized,
                                      .input = seen_input,
                                      .woken = seen_woken,
                                      .closing = seen_closing,
                                      .hit = seen_hit,
                                      .displayed = seen_displayed,
                                      .motion = seen_motion};

static void seen_cleared(void)
{
    memor.set(&(MemoriaCfg){.dst = &s_seen, .val = 0, .bytes = EMBED_SIZEOF(s_seen)});
}

// whether the input `at` is of `type` with the name or the text `name`
static int input_is(unsigned int at, unsigned int type, const char *name)
{
    return (at < s_seen.inputs) && (s_seen.input[at].type == type) && wayland_same(s_seen.name[at], name);
}

// ---- the events that the suite writes ----

static void word(embed_u32 value)
{
    s_batch[s_batch_words] = value;
    s_batch_words += 1u;
}

static void event_begun(embed_u32 object, unsigned int opcode)
{
    s_event_at = s_batch_words;
    word(object);
    word(opcode);
}

static void event_ended(void)
{
    s_batch[s_event_at + 1u] |= ((s_batch_words - s_event_at) * 4u) << 16u;
}

static void event_text(const char *text)
{
    const unsigned int bytes = (unsigned int)CLI_UNITY_LENGTH(text) + 1u;
    word(bytes);
    const unsigned int words = (bytes + 3u) / 4u;
    s_batch[s_batch_words + words - 1u] = 0u;
    memor.cpy(&(MemoriaCfg){.dst = &s_batch[s_batch_words], .src = text, .bytes = bytes});
    s_batch_words += words;
}

// an event of `count` words
static void event(embed_u32 object, unsigned int opcode, const embed_u32 *words, unsigned int count)
{
    event_begun(object, opcode);
    for (unsigned int at = 0u; at < count; at += 1u)
    {
        word(words[at]);
    }
    event_ended();
}

#define EVENT(object_, opcode_, ...)                                                                                   \
    event((object_), (opcode_), (const embed_u32[]){__VA_ARGS__},                                                      \
          (unsigned int)(sizeof((const embed_u32[]){__VA_ARGS__}) / 4u))

// The events so far sent to the client, with `descriptor` beside them where it is one. A read of a socket stops after
// the bytes that have a descriptor. Thus the client reads the next batch in a read of its own
static void sent_with(int descriptor)
{
    const embed_word bytes = (embed_word)s_batch_words * 4u;
    const kernel_ssize sent = kernel_send_descriptors(s_server, s_batch, bytes, &descriptor,
                                                      (descriptor >= 0) ? 1u : 0u, KERNEL_MSG_NOSIGNAL);
    cli_check(sent == (kernel_ssize)bytes, "the compositor sends its events");
    s_batch_words = 0u;
}

// the events so far read and given out by the client
static void taken_with(WaylandSystem *system, int descriptor)
{
    sent_with(descriptor);
    cli_check(wayland_wire_read(system->display->wire) == 1, "the client reads the events");
    wayland_system_pumped(system);
}

static void taken(WaylandSystem *system)
{
    taken_with(system, -1);
}

// ---- the requests that the suite reads ----

static void given_closed(void)
{
    for (unsigned int at = 0u; at < s_given_count; at += 1u)
    {
        if (s_given[at] >= 0)
        {
            (void)kernel_close(s_given[at]);
        }
    }
    s_given_count = 0u;
}

// every request sent since the last look, with its descriptors
static void looked(void)
{
    given_closed();
    unsigned int bytes = 0u;
    KernelWait one = {s_server, KERNEL_POLLIN, 0};
    while ((bytes < EMBED_SIZEOF(s_asked)) && (kernel_poll(&one, 1u, 0) > 0))
    {
        unsigned int received = 0u;
        const kernel_ssize got =
            kernel_receive_descriptors(s_server, (unsigned char *)s_asked + bytes, EMBED_SIZEOF(s_asked) - bytes,
                                       s_given + s_given_count, DESCRIPTORS - s_given_count, &received);
        s_given_count += received;
        if (got <= 0)
        {
            break;
        }
        bytes += (unsigned int)got;
    }
    s_asked_words = bytes / 4u;
}

// The arguments of the request `skip` of those with `opcode` on `object` since the last look, or EMBED_NULL. An object
// of 0 is any object
static const embed_u32 *request(embed_u32 object, unsigned int opcode, unsigned int skip)
{
    unsigned int left = skip;
    unsigned int at = 0u;
    while ((at + 2u) <= s_asked_words)
    {
        const unsigned int size = s_asked[at + 1u] >> 16u;
        if ((size < 8u) || ((at + (size / 4u)) > s_asked_words))
        {
            cli_check(0, "each request is whole");
            return EMBED_NULL;
        }
        if (((object == 0u) || (s_asked[at] == object)) && ((s_asked[at + 1u] & 0xffffu) == opcode))
        {
            if (left == 0u)
            {
                return &s_asked[at + 2u];
            }
            left -= 1u;
        }
        at += size / 4u;
    }
    return EMBED_NULL;
}

static int requested(embed_u32 object, unsigned int opcode)
{
    return (object != 0u) && (request(object, opcode, 0u) != EMBED_NULL);
}

// whether the request came with these first two arguments
static int requested_with(embed_u32 object, unsigned int opcode, embed_u32 first, embed_u32 second)
{
    const embed_u32 *const words = request(object, opcode, 0u);
    return (object != 0u) && (words != EMBED_NULL) && (words[0] == first) && (words[1] == second);
}

// the text of an argument at `words`, which its length comes before
static const char *text_at(const embed_u32 *words)
{
    return (const char *)(words + 1);
}

// ---- the setup of a connection ----

static const char s_keymap[] =
    "xkb_keymap \"check\" {\n"
    "xkb_keycodes \"check\" {\n"
    "  minimum = 8; maximum = 255;\n"
    "  <AC01> = 38; <LFSH> = 50; <RTSH> = 62; <LCTL> = 37; <LALT> = 64; <CAPS> = 66; <VOID> = 25;\n"
    "  <LEFT> = 113; <FK05> = 71; <AE01> = 10; <DOT> = 60; <KPAD> = 86; <TAB> = 23; <SPCE> = 65;\n"
    "};\n"
    "xkb_symbols \"check\" {\n"
    "  key <AC01> { [ a, A ] };\n"
    "  key <LFSH> { [ Shift_L ] };\n"
    "  key <RTSH> { [ Shift_R ] };\n"
    "  key <LCTL> { [ Control_L ] };\n"
    "  key <LALT> { [ Alt_L ] };\n"
    "  key <CAPS> { [ Caps_Lock ] };\n"
    "  key <VOID> { [ VoidSymbol ] };\n"
    "  key <LEFT> { [ Left ] };\n"
    "  key <FK05> { [ F5 ] };\n"
    "  key <AE01> { [ 1, exclam ] };\n"
    "  key <DOT> { [ period, greater ] };\n"
    "  key <KPAD> { [ KP_Add ] };\n"
    "  key <TAB> { [ Tab, ISO_Left_Tab ] };\n"
    "  key <SPCE> { [ space ] };\n"
    "  modifier_map Shift { Shift_L, Shift_R };\n"
    "  modifier_map Control { Control_L };\n"
    "  modifier_map Lock { Caps_Lock };\n"
    "  modifier_map Mod1 { Alt_L };\n"
    "};\n"
    "};\n";

static void global(const char *interface, embed_u32 version)
{
    event_begun(REGISTRY, WL_REGISTRY_GLOBAL);
    // the name of a global is the id that its bind gives, plus 100
    word(s_next_id + 100u);
    event_text(interface);
    word(version);
    event_ended();
    s_next_id += 1u;
}

// The environment that names the client's end of a new pair of sockets
static void paired(void)
{
    int ends[2] = {-1, -1};
    cli_check(kernel_socketpair(KERNEL_AF_UNIX, KERNEL_SOCK_STREAM, 0, ends) == 0, "the pair of sockets is there");
    s_server = ends[1];
    char number[16];
    VerbaLinea line = mmgr_line_over(number, EMBED_SIZEOF(number));
    mmgr_line_decimal(&line, (unsigned long long)ends[0], 1u);
    (void)mmgr_line_finish(&line);
    (void)kernel_setenv("WAYLAND_SOCKET", number);
    s_next_id = SEAT;
    s_batch_words = 0u;
}

// The answers of the setup, written before the client asks. A full compositor has every global that the window knows. A
// plain one has the least, at the versions of an old compositor
static void answered(int full)
{
    global("wl_seat", full ? 9u : 4u);
    global("wl_output", 4u);
    if (full)
    {
        global("zxdg_output_manager_v1", 3u);
        // the description of the output takes an id of its own
        s_next_id += 1u;
        global("wl_compositor", 6u);
        global("wl_subcompositor", 1u);
        global("wl_shm", 1u);
        global("xdg_wm_base", 6u);
        global("zxdg_decoration_manager_v1", 1u);
        global("wp_viewporter", 1u);
        global("wp_fractional_scale_manager_v1", 1u);
        global("zwp_relative_pointer_manager_v1", 1u);
        global("zwp_pointer_constraints_v1", 1u);
        global("xdg_toplevel_icon_manager_v1", 1u);
        global("xdg_wm_dialog_v1", 1u);
        global("wl_data_device_manager", 3u);
    }
    else
    {
        global("wl_compositor", 3u);
        global("wl_shm", 1u);
        global("xdg_wm_base", 1u);
    }
    // a global that the window does not know takes no id
    event_begun(REGISTRY, WL_REGISTRY_GLOBAL);
    word(9999u);
    event_text("wl_fixes");
    word(1u);
    event_ended();
    EVENT(FIRST_SYNC, WL_CALLBACK_DONE, 0u);
    const int keymap = kernel_memfd_create("check-keymap", KERNEL_MFD_CLOEXEC);
    cli_check(kernel_write(keymap, s_keymap, EMBED_SIZEOF(s_keymap)) == (kernel_ssize)EMBED_SIZEOF(s_keymap),
              "the keymap is in its memory");
    sent_with(keymap);
    (void)kernel_close(keymap);
    // the second sync has the next id, and the pointer and the keyboard have the two after it
    const embed_u32 sync = s_next_id;
    EVENT(SEAT, 1u, 0u);
    EVENT(SEAT, WL_SEAT_CAPABILITIES, WL_SEAT_POINTER | WL_SEAT_KEYBOARD);
    EVENT(sync + 2u, WL_KEYBOARD_KEYMAP, WL_KEYBOARD_KEYMAP_XKB_V1, (embed_u32)EMBED_SIZEOF(s_keymap));
    EVENT(sync + 2u, WL_KEYBOARD_REPEAT_INFO, 0u, 0u);
    EVENT(OUTPUT, WL_OUTPUT_GEOMETRY, 0u, 0u, 500u, 300u, 0u);
    // the second mode is not the current one
    EVENT(OUTPUT, WL_OUTPUT_MODE, WL_OUTPUT_MODE_CURRENT, 1920u, 1080u, 60000u);
    EVENT(OUTPUT, WL_OUTPUT_MODE, 0u, 640u, 480u, 60000u);
    EVENT(OUTPUT, WL_OUTPUT_SCALE, full ? 2u : 1u);
    EVENT(OUTPUT, WL_OUTPUT_DONE, 0u);
    if (full)
    {
        EVENT(OUTPUT + 2u, ZXDG_OUTPUT_LOGICAL_POSITION, 0u, 0u);
        EVENT(OUTPUT + 2u, ZXDG_OUTPUT_LOGICAL_SIZE, 1280u, 720u);
        EVENT(11u, XDG_WM_BASE_PING, 77u);
    }
    EVENT(sync, WL_CALLBACK_DONE, 0u);
    sent_with(-1);
}

static WaylandSystem *opened_with(const SystemPositionTitleCfg *more, WaylandSystem *owner)
{
    VerbaLinea why = mmgr_line_over(s_why, EMBED_SIZEOF(s_why));
    SystemPositionTitleCfg args = *more;
    args.title = "check";
    args.events = &s_events;
    args.context = &s_seen;
    args.err_msg = &why;
    WaylandSystem *const system =
        (owner != EMBED_NULL) ? wayland_system_owner_open(&args, owner) : wayland_system_open(&args);
    (void)mmgr_line_finish(&why);
    return system;
}

// a window on a new connection, full or plain
static WaylandSystem *opened(int full)
{
    seen_cleared();
    paired();
    answered(full);
    WaylandSystem *const system =
        opened_with(&(SystemPositionTitleCfg){.place = &(WindowPosition){.width = WIDE, .height = TALL}}, EMBED_NULL);
    cli_check(system != EMBED_NULL, "the window opens");
    looked();
    return system;
}

static void closed(WaylandSystem *system)
{
    wayland_system_close(system);
    wayland_system_free(system);
    cli_check(wayland_display_current() == EMBED_NULL, "the connection closes with its last window");
    given_closed();
    (void)kernel_close(s_server);
    (void)kernel_setenv("WAYLAND_SOCKET", "");
}

// the configure of the window with one state, 0 for none
static void configured(WaylandSystem *system, embed_u32 width, embed_u32 height, embed_u32 state, embed_u32 serial)
{
    if (state != 0u)
    {
        EVENT(system->toplevel, XDG_TOPLEVEL_CONFIGURE, width, height, 4u, state);
    }
    else
    {
        EVENT(system->toplevel, XDG_TOPLEVEL_CONFIGURE, width, height, 0u);
    }
    EVENT(system->xdg_surface, XDG_SURFACE_CONFIGURE, serial);
    taken(system);
    looked();
}

// a frame of one color at the window's size shown, or the part of it
static void presented(WaylandSystem *system, Color color, const Rect *part)
{
    const unsigned int count = system->width * system->height;
    cli_check(count <= (EMBED_SIZEOF(s_pixels) / EMBED_SIZEOF(s_pixels[0])), "the window is inside the raster");
    for (unsigned int at = 0u; at < count; at += 1u)
    {
        s_pixels[at] = color;
    }
    const Raster raster = {.width = system->width, .height = system->height, .pixels = s_pixels};
    SystemRasterCfg args = {.raster = &raster, .border_active = 0x00ff00u, .border_inactive = 0x808080u};
    if (part != EMBED_NULL)
    {
        args.part = *part;
        wayland_system_present_part(system, &args);
    }
    else
    {
        wayland_system_present(system, &args);
    }
    looked();
}

// the pixel at `x`, `y` of the buffer `id`, read through the descriptor `pool` that the compositor has
static Color buffer_pixel(const WaylandSystem *system, int pool, embed_u32 id, unsigned int x, unsigned int y)
{
    Color color = 0u;
    void *const mapped = kernel_mmap(EMBED_NULL, system->pool_bytes, KERNEL_PROT_READ, KERNEL_MAP_SHARED, pool, 0);
    cli_check(mapped != KERNEL_MAP_FAILED, "the compositor maps the pool");
    for (unsigned int at = 0u; (mapped != KERNEL_MAP_FAILED) && (at < WAYLAND_BUFFERS); at += 1u)
    {
        if (system->buffers[at].id == id)
        {
            const unsigned char *const buffer = (const unsigned char *)mapped + system->buffers[at].offset;
            memor.cpy(&(MemoriaCfg){
                .dst = &color, .src = buffer + ((((embed_word)y * system->frame_width) + x) * 4u), .bytes = 4u});
        }
    }
    if (mapped != KERNEL_MAP_FAILED)
    {
        (void)kernel_munmap(mapped, system->pool_bytes);
    }
    return color;
}

static void key(const WaylandSystem *system, embed_u32 code, embed_u32 state)
{
    EVENT(system->display->keyboard, WL_KEYBOARD_KEY, 50u, 0u, code, state);
}

static void modifiers(const WaylandSystem *system, embed_u32 depressed)
{
    EVENT(system->display->keyboard, WL_KEYBOARD_MODIFIERS, 51u, depressed, 0u, 0u, 0u);
}

static void button(const WaylandSystem *system, embed_u32 code, embed_u32 state)
{
    EVENT(system->display->pointer, WL_POINTER_BUTTON, 60u + state, 0u, code, state);
}

// a place or a count of the wire in 256ths
static embed_u32 fixed(int units)
{
    return (embed_u32)(units * 256);
}

// ---- the clipboard ----

// a paste on a thread of its own, as a program pastes while its window runs
typedef struct
{
    unsigned int form;
    int answer;
    int done;
} Paste;
static Paste s_paste;
static Thread s_paste_thread;

static int pasted(unsigned int form)
{
    memor.set(&(MemoriaCfg){.dst = s_pasted, .val = 0, .bytes = 256u});
    VerbaLinea line = mmgr_line_over(s_pasted, EMBED_SIZEOF(s_pasted));
    const int answer = clipboard_window()->read(&(ClipboardWindowCtx){.form = form, .out = &line});
    (void)mmgr_line_finish(&line);
    return answer;
}

static void paste_run(void *context)
{
    Paste *const paste = (Paste *)context;
    paste->answer = pasted(paste->form);
    __atomic_store_n(&paste->done, 1, __ATOMIC_RELEASE);
}

// Pastes on threads of their own while the clipboard changes. Each copy has one letter alone, and the letter gives its
// length. Thus a paste of two copies at once, or of pages that went, shows
#define SHARERS 3u
#define SHARED_CHANGES 6000u
#define SHARED_ROOM 4096u
typedef struct
{
    char text[SHARED_ROOM];
    unsigned int whole;
    unsigned int torn;
    int done;
} Sharer;
static Sharer s_sharers[SHARERS];
static Thread s_sharer_threads[SHARERS];
static int s_sharing;

static unsigned int shared_bytes(unsigned int letter)
{
    return 64u + (letter * 100u);
}

static void sharer_run(void *context)
{
    Sharer *const sharer = (Sharer *)context;
    while (__atomic_load_n(&s_sharing, __ATOMIC_ACQUIRE) != 0)
    {
        sharer->text[0] = 0;
        VerbaLinea line = mmgr_line_over(sharer->text, SHARED_ROOM);
        const int answer = clipboard_window()->read(&(ClipboardWindowCtx){.form = CLIPBOARD_FORM_TEXT, .out = &line});
        (void)mmgr_line_finish(&line);
        if (answer != 1)
        {
            // the clipboard is clear
            continue;
        }
        const unsigned int bytes = shared_bytes((unsigned int)(unsigned char)sharer->text[0] - 97u);
        unsigned int same = 0u;
        while ((same < (SHARED_ROOM - 1u)) && (sharer->text[same] == sharer->text[0]))
        {
            same += 1u;
        }
        const int is_whole = (same == bytes) && (sharer->text[same] == 0);
        __atomic_fetch_add(&sharer->whole, is_whole ? 1u : 0u, __ATOMIC_RELAXED);
        sharer->torn += is_whole ? 0u : 1u;
    }
    __atomic_store_n(&sharer->done, 1, __ATOMIC_RELEASE);
}

static int copied(const char *text, unsigned int bytes)
{
    return clipboard_window()->put(
        &(ClipboardWindowCtx){.bytes = {[CLIPBOARD_FORM_TEXT] = text}, .size = {[CLIPBOARD_FORM_TEXT] = bytes}});
}

// the copy `text` told to the compositor. The answer is the id of its source
static embed_u32 source_of(WaylandSystem *system, const char *text, unsigned int bytes)
{
    cli_check(copied(text, bytes) == 1, "the program copies");
    wayland_system_pumped(system);
    looked();
    const embed_u32 *const made = request(system->display->data_devices, 0u, 0u);
    cli_check(made != EMBED_NULL, "a copy makes a source");
    return (made != EMBED_NULL) ? made[0] : 0u;
}

// an offer of the compositor with one type, as the selection of the seat
static void selected(WaylandSystem *system, embed_u32 id, const char *type)
{
    EVENT(system->display->data_device, 0u, id);
    event_begun(id, 0u);
    event_text(type);
    event_ended();
    EVENT(system->display->data_device, 5u, id);
    taken(system);
    looked();
}

// a program that asks for the source `source` as `type`. The answer is the end of the pipe that it reads
static int asked_for(WaylandSystem *system, embed_u32 source, const char *type)
{
    int ends[2] = {-1, -1};
    cli_check(kernel_pipe2(ends, KERNEL_O_CLOEXEC | KERNEL_O_NONBLOCK) == 0, "the pipe is there");
    event_begun(source, 1u);
    event_text(type);
    event_ended();
    taken_with(system, ends[1]);
    (void)kernel_close(ends[1]);
    return ends[0];
}
#endif

void setUp(void)
{
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

// the globals bound, the ping answered, and the outputs read
void test_wayland_system_setup(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    WaylandDisplay *const display = system->display;
    static const struct
    {
        const char *name;
        embed_u32 version;
    } s_bound[] = {{"wl_seat", 8u},       {"wl_output", 2u},        {"zxdg_output_manager_v1", 2u},
                   {"wl_compositor", 6u}, {"wl_subcompositor", 1u}, {"wl_shm", 1u},
                   {"xdg_wm_base", 1u}};
    for (unsigned int at = 0u; at < (EMBED_SIZEOF(s_bound) / EMBED_SIZEOF(s_bound[0])); at += 1u)
    {
        const embed_u32 *const bind = request(REGISTRY, WL_REGISTRY_BIND, at);
        const int named = (bind != EMBED_NULL) && wayland_same(text_at(bind + 1), s_bound[at].name);
        const unsigned int words = named ? ((bind[1] + 3u) / 4u) : 0u;
        cli_check(named && (bind[2u + words] == s_bound[at].version) && (bind[0] == (bind[3u + words] + 100u)),
                  s_bound[at].name);
    }
    const embed_u32 *const pong = request(display->wm_base, XDG_WM_BASE_PONG, 0u);
    cli_check((pong != EMBED_NULL) && (pong[0] == 77u), "a ping gets its pong");
    const embed_u32 *const title = request(system->toplevel, XDG_TOPLEVEL_SET_TITLE, 0u);
    cli_check((title != EMBED_NULL) && wayland_same(text_at(title), "check"), "the window has its title");
    const embed_u32 *const name = request(system->toplevel, XDG_TOPLEVEL_SET_APP_ID, 0u);
    cli_check((name != EMBED_NULL) && (name[0] > 1u), "the window has the name of its program");
    const embed_u32 *const mode = request(system->decoration, ZXDG_TOPLEVEL_DECORATION_SET_MODE, 0u);
    cli_check((mode != EMBED_NULL) && (mode[0] == ZXDG_DECORATION_CLIENT_SIDE), "the window draws its own border");
    cli_check(requested(system->surface, WL_SURFACE_COMMIT), "a commit asks for the first configure");

    WindowArea areas[2];
    unsigned int width = 0u;
    unsigned int height = 0u;
    cli_check((wayland_system_areas(&(SystemAreasCfg){.areas = areas, .max = 2u}) == 1u) && (areas[0].width == 1280u) &&
                  (areas[0].height == 720u),
              "an output has its size in units");
    cli_check(wayland_system_areas(&(SystemAreasCfg){.areas = areas, .max = 0u}) == 0u, "no room gives no area");
    wayland_system_display_max(&(SystemWidthCfg){.width = &width, .height = &height});
    cli_check((width == 1920u) && (height == 1080u), "the most pixels of a window are those of the output");
    cli_check((wayland_system_scaled() == 1) && (wayland_system_ready() == 1), "the output has a scale over 1");
    cli_check((wayland_system_refresh_wait() == 0) && (wayland_system_motion_reduce(system) == 0) &&
                  (wayland_system_scheme_light(system) == 0) && (wayland_system_native(system) != EMBED_NULL),
              "the calls that Wayland has no part for give their none");

    // a second output comes, and goes
    s_next_id = 0u;
    global("wl_output", 4u);
    taken(system);
    looked();
    cli_check((display->output_count == 2u) && (display->outputs[1].described != 0u), "an output that comes is there");
    EVENT(REGISTRY, WL_REGISTRY_GLOBAL_REMOVE, 100u);
    EVENT(REGISTRY, WL_REGISTRY_GLOBAL_REMOVE, 12345u);
    taken(system);
    cli_check(display->output_count == 1u, "an output that goes leaves no slot");
    EVENT(REGISTRY, WL_REGISTRY_GLOBAL_REMOVE, OUTPUT + 100u);
    taken(system);
    looked();
    cli_check((display->output_count == 0u) && requested(OUTPUT + 2u, ZXDG_OUTPUT_DESTROY),
              "the description of an output goes with it");
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// each way that a connection does not come to a window
void test_wayland_system_refused(void)
{
#if defined(__linux__)
    static const char *const s_sockets[] = {"", "12x", "999999999999"};
    (void)kernel_setenv("WAYLAND_DISPLAY", "");
    (void)kernel_setenv("WAYLAND_SOCKET", "");
    cli_check(wayland_system_ready() == 0, "an environment with no compositor has none");
    cli_check(wayland_system_scaled() == 0, "no compositor has no scale");
    (void)kernel_setenv("XDG_RUNTIME_DIR", "/no/such/folder");
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        (void)kernel_setenv("WAYLAND_SOCKET", s_sockets[at]);
        cli_check(wayland_wire_open() == EMBED_NULL, "a number that is none opens nothing");
    }
    (void)kernel_setenv("WAYLAND_SOCKET", "");
    (void)kernel_setenv("WAYLAND_DISPLAY", "/no/such/socket");
    cli_check(wayland_wire_open() == EMBED_NULL, "a whole path with no socket opens nothing");
    (void)kernel_setenv("XDG_RUNTIME_DIR", "");
    (void)kernel_setenv("WAYLAND_DISPLAY", "wayland-0");
    cli_check(wayland_wire_open() == EMBED_NULL, "a name with no folder opens nothing");
    static char s_long[256];
    memor.set(&(MemoriaCfg){.dst = s_long, .val = 'a', .bytes = 200u});
    (void)kernel_setenv("XDG_RUNTIME_DIR", s_long);
    cli_check(wayland_wire_open() == EMBED_NULL, "a path past the room of an address opens nothing");
    unsigned int width = 1u;
    unsigned int height = 1u;
    WindowArea area;
    wayland_system_display_max(&(SystemWidthCfg){.width = &width, .height = &height});
    cli_check((width == 0u) && (height == 0u) &&
                  (wayland_system_areas(&(SystemAreasCfg){.areas = &area, .max = 1u}) == 0u),
              "no compositor has no area");

    // a compositor with no wl_compositor, and one that goes at once
    seen_cleared();
    paired();
    EVENT(FIRST_SYNC, WL_CALLBACK_DONE, 0u);
    const int one = kernel_memfd_create("check", KERNEL_MFD_CLOEXEC);
    sent_with(one);
    (void)kernel_close(one);
    EVENT(FIRST_SYNC + 1u, WL_CALLBACK_DONE, 0u);
    sent_with(-1);
    const SystemPositionTitleCfg args = {.place = &(WindowPosition){.width = WIDE, .height = TALL}};
    cli_check((opened_with(&args, EMBED_NULL) == EMBED_NULL) && (s_why[0] != '\0'),
              "a compositor that lacks its parts gives no window, with why");
    (void)kernel_close(s_server);
    paired();
    (void)kernel_close(s_server);
    cli_check(opened_with(&args, EMBED_NULL) == EMBED_NULL, "a compositor that went gives no window");
    (void)kernel_setenv("WAYLAND_SOCKET", "");
    (void)kernel_setenv("WAYLAND_DISPLAY", "");
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// the frames of a window: its sizes, its buffers and its pixels
void test_wayland_system_frames(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    presented(system, 0x102030u, EMBED_NULL);
    cli_check(!requested(system->surface, WL_SURFACE_ATTACH), "no frame goes before the first size");
    configured(system, 0u, 0u, XDG_TOPLEVEL_STATE_ACTIVATED, 7u);
    cli_check((s_seen.sized == 1u) && (s_seen.size.width == WIDE) && (s_seen.size.height == TALL) &&
                  (s_seen.size.scale == 100),
              "a configure of no size leaves the window its own");
    cli_check((s_seen.displayed == 1u) && input_is(0u, INPUT_FOCUS, ""), "the window shows, with the focus");
    cli_check(request(system->xdg_surface, XDG_SURFACE_ACK_CONFIGURE, 0u)[0] == 7u, "the configure gets its ack");

    presented(system, 0x102030u, EMBED_NULL);
    const embed_u32 *attach = request(system->surface, WL_SURFACE_ATTACH, 0u);
    cli_check((attach != EMBED_NULL) && (s_given_count == 1u), "a frame attaches a buffer of the pool");
    cli_check(requested(system->surface, WL_SURFACE_DAMAGE_BUFFER) && requested(system->surface, WL_SURFACE_COMMIT) &&
                  requested_with(system->viewport, WP_VIEWPORT_SET_DESTINATION, WIDE, TALL),
              "the frame has its damage, its size in units and its commit");
    const int pool = s_given[0];
    s_given[0] = -1;
    const embed_u32 first = (attach != EMBED_NULL) ? attach[0] : 0u;
    cli_check(buffer_pixel(system, pool, first, WIDE / 2u, TALL / 2u) == 0xff102030u, "the frame has its pixels");
    cli_check(buffer_pixel(system, pool, first, 0u, 0u) != 0xff102030u, "the corner of the window is cut");

    // a part of a frame, and a part that has nothing
    presented(system, 0x405060u, &(Rect){100, 100, 50, 40});
    attach = request(system->surface, WL_SURFACE_ATTACH, 0u);
    const embed_u32 second = (attach != EMBED_NULL) ? attach[0] : 0u;
    cli_check((buffer_pixel(system, pool, second, 120u, 120u) == 0xff405060u) &&
                  (buffer_pixel(system, pool, second, 200u, 120u) == 0xff102030u),
              "a part changes its own pixels alone");
    presented(system, 0x405060u, &(Rect){0, 0, 0, 0});
    cli_check(!requested(system->surface, WL_SURFACE_ATTACH), "a part with no pixel sends no frame");

    // the third buffer goes too, and the next frame waits for a release
    presented(system, 0x708090u, &(Rect){-5, 10, 50, 5000});
    cli_check(requested(system->surface, WL_SURFACE_ATTACH), "the last free buffer goes");
    presented(system, 0xa0b0c0u, EMBED_NULL);
    cli_check(!requested(system->surface, WL_SURFACE_ATTACH), "with each buffer busy the frame waits");
    EVENT(first, WL_BUFFER_RELEASE, 0u);
    taken(system);
    looked();
    attach = request(system->surface, WL_SURFACE_ATTACH, 0u);
    cli_check((attach != EMBED_NULL) && (attach[0] == first) &&
                  (buffer_pixel(system, pool, first, WIDE / 2u, TALL / 2u) == 0xffa0b0c0u),
              "a release sends the frame that waits");
    (void)kernel_close(pool);

    // a scale of 1.5 grows the pixels, and the size in units stays
    EVENT(system->fractional, WP_FRACTIONAL_SCALE_PREFERRED_SCALE, 180u);
    taken(system);
    cli_check((s_seen.size.width == 600u) && (s_seen.size.height == 450u) && (wayland_system_scale(system) == 150),
              "a fraction of a scale grows the pixels");
    presented(system, 0x102030u, EMBED_NULL);
    cli_check(requested_with(system->viewport, WP_VIEWPORT_SET_DESTINATION, WIDE, TALL), "the units stay");
    WindowPosition place = {0};
    wayland_system_on_position(system, &place);
    cli_check((place.width == 600u) && (place.height == 450u) && (place.maximized == 0), "the window gives its pixels");

    // the edges and the focus
    configured(system, 640u, 360u, XDG_TOPLEVEL_STATE_MAXIMIZED, 8u);
    cli_check((system->maximized == 1) && (s_seen.size.width == 960u) && input_is(1u, INPUT_BLUR, ""),
              "a window that fills its output has no corner, and the focus went");
    presented(system, 0x102030u, EMBED_NULL);
    configured(system, 640u, 360u, XDG_TOPLEVEL_STATE_TILED_LEFT, 9u);
    cli_check((system->tiled == 1) && (system->maximized == 0), "a window at an edge is tiled");
    configured(system, 640u, 360u, XDG_TOPLEVEL_STATE_TILED_LEFT, 10u);
    cli_check(requested(system->surface, WL_SURFACE_COMMIT) && !requested(system->surface, WL_SURFACE_ATTACH),
              "a configure with no change has a commit alone");
    EVENT(system->decoration, ZXDG_TOPLEVEL_DECORATION_CONFIGURE, ZXDG_DECORATION_SERVER_SIDE);
    EVENT(system->surface, WL_SURFACE_ENTER, OUTPUT);
    taken(system);
    cli_check((system->decorated == 1) && (system->display->outputs[0].entered == system->slot_bit),
              "the compositor draws the border, and the window is on its output");
    EVENT(system->surface, WL_SURFACE_LEAVE, OUTPUT);
    taken(system);
    cli_check(system->display->outputs[0].entered == 0u, "the window left its output");
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// a window that gets no picture comes in sight on its background at the end of its wait, and a picture then covers it
void test_wayland_system_ground(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    cli_check(wayland_ground_due(system) == -1, "a window with no first size waits for nothing");
    configured(system, 0u, 0u, XDG_TOPLEVEL_STATE_ACTIVATED, 7u);
    const int left = wayland_ground_due(system);
    looked();
    cli_check((left > 0) && (left <= (int)WAYLAND_GROUND_MS) && !requested(system->surface, WL_SURFACE_ATTACH),
              "a window waits for its first picture out of sight");

    system->ground_at = 0LL;
    cli_check(wayland_ground_due(system) == -1, "the wait ends one time");
    looked();
    const embed_u32 *attach = request(system->surface, WL_SURFACE_ATTACH, 0u);
    cli_check((attach != EMBED_NULL) && (s_given_count == 1u) && requested(system->surface, WL_SURFACE_COMMIT) &&
                  (buffer_pixel(system, s_given[0], (attach != EMBED_NULL) ? attach[0] : 0u, WIDE / 2u, TALL / 2u) ==
                   WAYLAND_BACKGROUND),
              "a window with no picture shows its background");
    (void)wayland_ground_due(system);
    looked();
    cli_check(!requested(system->surface, WL_SURFACE_ATTACH), "the background goes one time");

    configured(system, 640u, 360u, XDG_TOPLEVEL_STATE_ACTIVATED, 8u);
    (void)wayland_ground_due(system);
    looked();
    cli_check(requested(system->surface, WL_SURFACE_ATTACH) && (system->frame_width == 640u) &&
                  (system->frame_height == 360u),
              "the background takes a new size of the window");

    presented(system, 0x102030u, &(Rect){100, 100, 50, 40});
    attach = request(system->surface, WL_SURFACE_ATTACH, 0u);
    cli_check((attach != EMBED_NULL) && (s_given_count == 1u) &&
                  (buffer_pixel(system, s_given[0], (attach != EMBED_NULL) ? attach[0] : 0u, 300u, 40u) == 0xff102030u),
              "the first picture goes whole");
    system->ground_at = 0LL;
    cli_check(wayland_ground_due(system) == -1, "a window with a picture has no background to show");

    WaylandSystem *const first = opened_with(&(SystemPositionTitleCfg){.place = &(WindowPosition){0}}, system);
    WaylandSystem *const last = opened_with(&(SystemPositionTitleCfg){.place = &(WindowPosition){0}}, system);
    wayland_system_close(last);
    wayland_system_free(last);
    configured(first, 0u, 0u, XDG_TOPLEVEL_STATE_ACTIVATED, 9u);
    first->ground_at = 0LL;
    (void)wayland_ground_due(system);
    looked();
    cli_check(requested(first->surface, WL_SURFACE_ATTACH),
              "a window owned stays with its owner as another one closes");
    wayland_system_close(first);
    wayland_system_free(first);
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// a compositor with the least parts: whole scales, damage in units, and each scroll an event of its own
void test_wayland_system_plain(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(0);
    cli_check((system->viewport == 0u) && (system->fractional == 0u) && (system->decoration == 0u) &&
                  (system->display->data_device == 0u),
              "a plain compositor gives none of the parts");
    EVENT(OUTPUT, WL_OUTPUT_SCALE, 2u);
    EVENT(system->surface, WL_SURFACE_ENTER, OUTPUT);
    taken(system);
    configured(system, 300u, 200u, 0u, 3u);
    cli_check((s_seen.size.width == 600u) && (s_seen.size.scale == 200) && (s_seen.size.frame_ms == 17u),
              "the scale of the output is the scale of the window");
    presented(system, 0x102030u, EMBED_NULL);
    const embed_u32 *const scale = request(system->surface, WL_SURFACE_SET_BUFFER_SCALE, 0u);
    const embed_u32 *const damage = request(system->surface, 2u, 0u);
    cli_check((scale != EMBED_NULL) && (scale[0] == 2u), "the buffer has its whole scale");
    cli_check((damage != EMBED_NULL) && (damage[2] == 0x7fffffffu), "the whole buffer is damaged");

    EVENT(system->display->pointer, WL_POINTER_ENTER, 5u, system->surface, fixed(10), fixed(20));
    EVENT(system->display->pointer, WL_POINTER_AXIS, 0u, 0u, fixed(15));
    taken(system);
    cli_check((s_seen.inputs == 2u) && (s_seen.input[0].x == 20) && (s_seen.input[0].y == 40) &&
                  (s_seen.input[1].wheel_down == WAYLAND_NOTCH) && (s_seen.input[1].rows == WHEEL_ROWS),
              "a scroll of an old seat needs no frame");
    looked();
    wayland_system_act(system, ACT_RAW_ON);
    wayland_system_act(system, ACT_LOCK_ON);
    wayland_system_act(system, ACT_DECORATED);
    const Raster icon = {.width = 16u, .height = 16u, .pixels = s_pixels};
    wayland_system_icon(system, &(SystemTitleIconCfg){.title_icon = &icon, .taskbar_icon = &icon});
    looked();
    cli_check((system->raw == 0) && (system->locked == 0u) && (s_asked_words == 0u),
              "a part that is not there is not asked");
    // the output goes with no leave, and the scale goes with it
    EVENT(REGISTRY, WL_REGISTRY_GLOBAL_REMOVE, OUTPUT + 100u);
    taken(system);
    cli_check(s_seen.size.width == 300u, "a window with no output has the scale 1");
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// the keys: their names, their text and the modifiers
void test_wayland_system_keys(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    key(system, KEY_CODE_A, 1u);
    taken(system);
    cli_check(s_seen.inputs == 0u, "a key with no focus goes nowhere");
    EVENT(system->display->keyboard, WL_KEYBOARD_ENTER, 40u, system->surface, 0u);
    key(system, KEY_CODE_A, 1u);
    key(system, KEY_CODE_A, 0u);
    taken(system);
    cli_check((s_seen.inputs == 4u) && input_is(0u, INPUT_KEY_PRESSED, "A") && input_is(1u, INPUT_KEY, "A") &&
                  input_is(2u, INPUT_TEXT, "a") && input_is(3u, INPUT_KEY_RELEASED, "A"),
              "a letter goes as a key, as its name and as its text");
    cli_check(system->display->input_serial == 50u, "the serial of the last input stays");

    seen_cleared();
    modifiers(system, XKB_SHIFT);
    key(system, KEY_CODE_A, 1u);
    key(system, KEY_CODE_A, 2u);
    key(system, KEY_CODE_A, 0u);
    modifiers(system, XKB_CONTROL | XKB_ALT);
    key(system, KEY_CODE_A, 1u);
    key(system, KEY_CODE_A, 0u);
    modifiers(system, 0u);
    taken(system);
    cli_check(input_is(1u, INPUT_KEY, "Shift+A") && input_is(2u, INPUT_TEXT, "A") && (s_seen.input[1].repeat == 0u),
              "shift gives the capital");
    cli_check(input_is(4u, INPUT_KEY, "Shift+A") && (s_seen.input[4].repeat == 1u), "a repeat says that it is one");
    cli_check(input_is(8u, INPUT_KEY, "Mod+Alt+A") && (s_seen.inputs == 10u), "a key with control has no text");

    // each other sort of name
    static const struct
    {
        embed_u32 code;
        const char *name;
    } s_keys[] = {{105u, "Left"}, {63u, "F5"}, {2u, "1"}, {52u, "."}, {78u, "+"}, {15u, "Tab"}, {57u, "Space"}};
    for (unsigned int at = 0u; at < (EMBED_SIZEOF(s_keys) / EMBED_SIZEOF(s_keys[0])); at += 1u)
    {
        seen_cleared();
        key(system, s_keys[at].code, 1u);
        key(system, s_keys[at].code, 0u);
        taken(system);
        cli_check(input_is(0u, INPUT_KEY_PRESSED, s_keys[at].name) && input_is(1u, INPUT_KEY, s_keys[at].name),
                  s_keys[at].name);
    }
    seen_cleared();
    key(system, KEY_CODE_VOID, 1u);
    key(system, KEY_CODE_VOID, 0u);
    key(system, KEY_CODE_CAPS, 1u);
    key(system, KEY_CODE_CAPS, 0u);
    taken(system);
    cli_check(s_seen.inputs == 0u, "a key with no name goes nowhere");

    // a tap of shift, and the same with a key inside it
    key(system, KEY_CODE_SHIFT, 1u);
    key(system, KEY_CODE_SHIFT, 0u);
    taken(system);
    cli_check((s_seen.inputs == 3u) && input_is(0u, INPUT_KEY_PRESSED, "Shift") &&
                  input_is(1u, INPUT_KEY_RELEASED, "Shift") && input_is(2u, INPUT_KEY, "Shift"),
              "a tap of shift is a key");
    seen_cleared();
    key(system, KEY_CODE_SHIFT, 1u);
    key(system, KEY_CODE_A, 1u);
    key(system, KEY_CODE_A, 0u);
    key(system, KEY_CODE_SHIFT, 0u);
    key(system, KEY_CODE_CONTROL, 1u);
    key(system, KEY_CODE_CONTROL, 0u);
    key(system, KEY_CODE_ALT, 1u);
    key(system, KEY_CODE_ALT, 0u);
    taken(system);
    cli_check(input_is(5u, INPUT_KEY_RELEASED, "Shift") && input_is(6u, INPUT_KEY_PRESSED, "Control") &&
                  input_is(8u, INPUT_KEY_PRESSED, "Alt"),
              "a shift that holds over a key is no tap");
    EVENT(system->display->keyboard, WL_KEYBOARD_LEAVE, 41u, system->surface);
    EVENT(SEAT, WL_SEAT_CAPABILITIES, 0u);
    taken(system);
    looked();
    cli_check((system->display->keyboard == 0u) && (system->display->pointer == 0u), "the seat has no input left");
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// the pointer: its place, its buttons, its wheel, and the drags that the compositor makes
void test_wayland_system_pointer(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    const WaylandDisplay *const display = system->display;
    button(system, WAYLAND_BTN_LEFT, 1u);
    EVENT(display->pointer, WL_POINTER_LEAVE, 5u, system->surface);
    taken(system);
    cli_check(s_seen.inputs == 0u, "a pointer on no window gives no input");
    EVENT(display->pointer, WL_POINTER_ENTER, 6u, system->surface, fixed(10), fixed(20));
    EVENT(display->pointer, WL_POINTER_MOTION, 0u, fixed(30), fixed(40));
    taken(system);
    looked();
    cli_check((s_seen.input[0].x == 10) && (s_seen.input[1].x == 30) && (s_seen.input[1].y == 40), "the pointer moves");
    cli_check(requested_with(display->pointer, WL_POINTER_SET_CURSOR, 6u, 0u), "the compositor's cursor goes");

    seen_cleared();
    static const embed_u32 s_buttons[4] = {WAYLAND_BTN_LEFT, WAYLAND_BTN_MIDDLE, WAYLAND_BTN_RIGHT, 0x113u};
    for (unsigned int at = 0u; at < 4u; at += 1u)
    {
        button(system, s_buttons[at], 1u);
        button(system, s_buttons[at], 0u);
    }
    taken(system);
    cli_check((s_seen.inputs == 7u) && (s_seen.input[0].type == INPUT_DOWN) && (s_seen.input[1].type == INPUT_UP) &&
                  (s_seen.input[2].button == BUTTON_MIDDLE) && (s_seen.input[3].button == BUTTON_MIDDLE) &&
                  (s_seen.input[4].button == BUTTON_RIGHT) && (s_seen.input[5].type == INPUT_MENU) &&
                  (s_seen.input[6].button == BUTTON_RIGHT),
              "each button goes down and up, and the right one asks for the menu");

    // a press on the caption moves the window, and one on a border resizes it by the edge under it
    seen_cleared();
    s_seen.hit = 1u;
    button(system, WAYLAND_BTN_LEFT, 1u);
    taken(system);
    looked();
    cli_check(requested_with(system->toplevel, XDG_TOPLEVEL_MOVE, SEAT, 61u) && (s_seen.inputs == 0u),
              "a press on the caption moves the window");
    s_seen.hit = 2u;
    button(system, WAYLAND_BTN_LEFT, 1u);
    taken(system);
    looked();
    const embed_u32 *const resize = request(system->toplevel, XDG_TOPLEVEL_RESIZE, 0u);
    cli_check((resize != EMBED_NULL) && (resize[2] == 4u), "a press on the left border resizes by the left edge");

    // the wheel by its parts of a notch, by its notches and by its units
    seen_cleared();
    EVENT(display->pointer, WL_POINTER_AXIS_VALUE120, 0u, 60u);
    EVENT(display->pointer, WL_POINTER_FRAME);
    EVENT(display->pointer, WL_POINTER_AXIS_DISCRETE, 1u, (embed_u32)-1);
    EVENT(display->pointer, WL_POINTER_FRAME);
    EVENT(display->pointer, WL_POINTER_AXIS, 0u, 0u, fixed(15));
    EVENT(display->pointer, WL_POINTER_FRAME);
    EVENT(display->pointer, WL_POINTER_FRAME);
    taken(system);
    cli_check((s_seen.inputs == 3u) && (s_seen.input[0].wheel_down == 60) &&
                  (s_seen.input[1].wheel_across == -WAYLAND_NOTCH) && (s_seen.input[2].wheel_down == WAYLAND_NOTCH),
              "each sort of scroll comes to the same units");

    // the raw motion and the lock
    seen_cleared();
    configured(system, 0u, 0u, XDG_TOPLEVEL_STATE_ACTIVATED, 7u);
    wayland_system_act(system, ACT_RAW_ON);
    wayland_system_act(system, ACT_LOCK_ON);
    looked();
    cli_check((system->relative != 0u) && (system->locked != 0u) &&
                  requested(display->relative, ZWP_RELATIVE_POINTER_MANAGER_GET_RELATIVE_POINTER) &&
                  requested(display->constraints, ZWP_POINTER_CONSTRAINTS_LOCK_POINTER),
              "the window has raw motion and a lock");
    EVENT(system->relative, ZWP_RELATIVE_POINTER_RELATIVE_MOTION, 0u, 0u, 0u, 0u, fixed(3), fixed(-2) + 128u);
    EVENT(system->relative, ZWP_RELATIVE_POINTER_RELATIVE_MOTION, 0u, 0u, 0u, 0u, 0u, (embed_u32)-128);
    EVENT(display->pointer, WL_POINTER_MOTION, 0u, fixed(1), fixed(1));
    EVENT(system->locked, 0u, 0u);
    taken(system);
    cli_check((s_seen.inputs == 3u) && (s_seen.input[1].type == INPUT_RELATIVE) && (s_seen.input[1].x == 3) &&
                  (s_seen.input[1].y == -1) && (s_seen.input[2].y == -1),
              "a part of a count waits for the next motion, and a locked pointer does not move");
    EVENT(SEAT, WL_SEAT_CAPABILITIES, WL_SEAT_KEYBOARD);
    taken(system);
    cli_check((system->relative == 0u) && (system->locked == 0u) && (system->raw == 0), "both go with the pointer");
    EVENT(SEAT, WL_SEAT_CAPABILITIES, WL_SEAT_KEYBOARD | WL_SEAT_POINTER);
    taken(system);
    cli_check((system->relative != 0u) && (system->locked != 0u) && (system->raw == 1), "both come back with it");
    wayland_system_act(system, ACT_RAW_OFF);
    wayland_system_act(system, ACT_LOCK_OFF);
    cli_check((system->relative == 0u) && (system->locked == 0u), "both go where the window asks");
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// what the window asks of the compositor, its icon, and a second window in front of it
void test_wayland_system_acts(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    configured(system, 0u, 0u, XDG_TOPLEVEL_STATE_ACTIVATED, 7u);
    wayland_system_act(system, ACT_MINIMIZE);
    wayland_system_act(system, ACT_MAXIMIZE);
    wayland_system_act(system, ACT_DISPLAY_NEXT);
    wayland_system_act(system, ACT_DECORATED);
    looked();
    cli_check(
        requested(system->toplevel, XDG_TOPLEVEL_SET_MINIMIZED) &&
            requested(system->toplevel, XDG_TOPLEVEL_SET_MAXIMIZED) &&
            (request(system->decoration, ZXDG_TOPLEVEL_DECORATION_SET_MODE, 0u)[0] == ZXDG_DECORATION_SERVER_SIDE),
        "each act asks the compositor");
    configured(system, 640u, 360u, XDG_TOPLEVEL_STATE_FULLSCREEN, 8u);
    wayland_system_act(system, ACT_MAXIMIZE);
    looked();
    cli_check(requested(system->toplevel, XDG_TOPLEVEL_UNSET_MAXIMIZED), "a window that fills its output is restored");
    wayland_system_act(system, ACT_CLOSE);
    EVENT(system->toplevel, XDG_TOPLEVEL_CLOSE);
    taken(system);
    cli_check(s_seen.closing == 2u, "the window hears of a close from the act and from the compositor");

    const Raster icon = {.width = 16u, .height = 16u, .pixels = s_pixels};
    const Raster odd = {.width = 16u, .height = 8u, .pixels = s_pixels};
    looked();
    wayland_system_icon(system, &(SystemTitleIconCfg){.title_icon = &icon, .taskbar_icon = &odd});
    looked();
    cli_check(s_asked_words == 0u, "an icon that is not square goes nowhere");
    wayland_system_icon(system, &(SystemTitleIconCfg){.title_icon = &icon, .taskbar_icon = &icon});
    looked();
    const embed_u32 *const set = request(system->display->icons, XDG_TOPLEVEL_ICON_MANAGER_SET_ICON, 0u);
    cli_check((set != EMBED_NULL) && (set[0] == system->toplevel) && requested(set[1], XDG_TOPLEVEL_ICON_ADD_BUFFER),
              "the icon goes to the window");

    WaylandSystem *const second = opened_with(
        &(SystemPositionTitleCfg){
            .place = &(WindowPosition){.width = 5000u, .height = 5000u, .maximized = 1}, .modal = 1, .decorated = 1},
        system);
    looked();
    cli_check((second != EMBED_NULL) && (second->logical_width == 1280u) && (second->logical_height == 720u),
              "a second window is inside the output");
    cli_check(request(second->toplevel, XDG_TOPLEVEL_SET_PARENT, 0u)[0] == system->toplevel, "it has its owner");
    cli_check(requested(second->dialog, XDG_DIALOG_SET_MODAL) &&
                  requested(second->toplevel, XDG_TOPLEVEL_SET_MAXIMIZED),
              "it is modal, and it opens filling its output");
    WaylandSystem *const third = opened_with(&(SystemPositionTitleCfg){.place = &(WindowPosition){0}}, second);
    cli_check((third != EMBED_NULL) && (third->logical_width == POSITION_MIN_WIDTH), "no size gives the least size");
    cli_check((opened_with(&(SystemPositionTitleCfg){.place = &(WindowPosition){0}}, second) == EMBED_NULL) &&
                  (s_why[0] != '\0'),
              "a fourth window has no record");
    cli_check(opened_with(&(SystemPositionTitleCfg){.place = &(WindowPosition){0}}, EMBED_NULL) == EMBED_NULL,
              "nor has a fourth window with no owner");
    EVENT(system->display->keyboard, WL_KEYBOARD_ENTER, 40u, second->surface, 0u);
    EVENT(system->display->pointer, WL_POINTER_ENTER, 6u, second->surface, fixed(1), fixed(1));
    taken(system);
    cli_check((system->display->keyboard_focus == second) && (system->display->pointer_focus == second),
              "the input goes to the window under it");
    wayland_system_close(third);
    wayland_system_free(third);
    wayland_system_close(second);
    cli_check((system->display->keyboard_focus == EMBED_NULL) && (system->display->pointer_focus == EMBED_NULL),
              "a window that closes leaves the input");
    wayland_system_free(second);
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// the loop: a wake, a key that repeats until its count closes the window, and a compositor that goes
void test_wayland_system_loop(void)
{
#if defined(__linux__)
    WaylandSystem *system = opened(1);
    EVENT(system->display->keyboard, WL_KEYBOARD_REPEAT_INFO, 500u, 1u);
    EVENT(system->display->keyboard, WL_KEYBOARD_ENTER, 40u, system->surface, 0u);
    key(system, KEY_CODE_SHIFT, 1u);
    key(system, KEY_CODE_SHIFT, 0u);
    key(system, KEY_CODE_A, 1u);
    sent_with(-1);
    s_seen.closes = system;
    // the tap of shift is three inputs, and each press of the letter is three more
    s_seen.closes_after = 12u;
    wayland_system_wake(system);
    wayland_system_run(system);
    cli_check((s_seen.woken == 1u) && (s_seen.inputs == 12u), "the loop wakes, and the key repeats until the close");
    cli_check(input_is(10u, INPUT_KEY, "A") && (s_seen.input[10].repeat == 1u), "the last press is a repeat");
    closed(system);

    system = opened(1);
    s_seen.closes = system;
    (void)kernel_shutdown(s_server, KERNEL_SHUT_WR);
    wayland_system_run(system);
    cli_check(s_seen.closing == 1u, "a compositor that goes closes the window");
    closed(system);

    // an error of the protocol breaks the connection, and the loop ends
    system = opened(1);
    event_begun(WAYLAND_DISPLAY_ID, WL_DISPLAY_ERROR);
    word(system->surface);
    word(3u);
    event_text("a check");
    event_ended();
    sent_with(-1);
    wayland_system_run(system);
    WaylandId object = 0u;
    embed_u32 code = 0u;
    wayland_wire_error(system->display->wire, &object, &code);
    cli_check((object == system->surface) && (code == 3u) && (wayland_wire_broken(system->display->wire) == 1),
              "the connection keeps the error that broke it");
    cli_check((wayland_request(system->display->wire, 1u, 0u) == 0) &&
                  (wayland_wire_read(system->display->wire) == 0) && (wayland_wire_flush(system->display->wire) == 0),
              "a broken connection sends nothing");
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// a copy of this program: offered, pasted by another program, replaced and withdrawn
void test_wayland_system_copy(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    WaylandDisplay *const display = system->display;
    cli_check(clipboard_window() != EMBED_NULL, "the window has the clipboard");
    display->input_serial = 1u;
    for (unsigned int at = 0u; at < COPY_BYTES; at += 1u)
    {
        s_copy[at] = (char)('a' + (char)(at % 26u));
    }
    embed_u32 source = source_of(system, s_copy, COPY_BYTES);
    cli_check(requested_with(display->data_device, 1u, source, 1u), "the copy is the selection, with its serial");
    char mark[64] = {0};
    for (unsigned int at = 0u; request(source, 0u, at) != EMBED_NULL; at += 1u)
    {
        const char *const type = text_at(request(source, 0u, at));
        // the last type is the mark of the program
        memor.cpy(&(MemoriaCfg){.dst = mark, .src = type, .bytes = CLI_UNITY_LENGTH(type) + 1u});
    }
    cli_check(mark[0] == 'a', "the copy has the mark of its program");

    // a program that reads slowly: the pipe fills, and the loop writes the rest as it drains
    const int reader = asked_for(system, source, "text/plain;charset=utf-8");
    KernelWait waits[WAYLAND_SERVED];
    unsigned int read = 0u;
    unsigned int turns = 0u;
    kernel_ssize got = 1;
    cli_check(wayland_clipboard_waits(waits) == 1u, "a long copy waits for its reader");
    while ((got != 0) && (turns < 100000u))
    {
        got = kernel_read(reader, s_pasted + read, EMBED_SIZEOF(s_pasted) - read);
        read += (got > 0) ? (unsigned int)got : 0u;
        const unsigned int count = wayland_clipboard_waits(waits);
        (void)kernel_poll(waits, count, 0);
        wayland_clipboard_ready(waits, count);
        turns += 1u;
    }
    cli_check((read == COPY_BYTES) &&
                  (memor.cmp(&(MemoriaCfg){.src = s_pasted, .other = s_copy, .bytes = COPY_BYTES}) == 0),
              "the other program gets the whole copy");
    (void)kernel_close(reader);
    const int none = asked_for(system, source, "image/png");
    char one = '\0';
    cli_check(kernel_read(none, &one, 1u) == 0, "a type that the copy lacks ends the pipe");
    (void)kernel_close(none);
    const int stopped = asked_for(system, source, "STRING");
    (void)kernel_close(stopped);
    (void)kernel_poll(waits, wayland_clipboard_waits(waits), 0);
    wayland_clipboard_ready(waits, 1u);
    cli_check(wayland_clipboard_waits(waits) == 0u, "a program that stops its paste goes");

    // the compositor gives the copy back as the selection, and it stays the program's own
    selected(system, OFFER, mark);
    source = source_of(system, "one", 3u);
    selected(system, NEXT_OFFER, mark);
    cli_check(requested(OFFER, 2u) && (pasted(CLIPBOARD_FORM_TEXT) == 1) && wayland_same(s_pasted, "one"),
              "the program pastes its own copy");
    cli_check(pasted(CLIPBOARD_FORM_URIS) == 0, "a form that the copy lacks gives none");

    // a second copy with no input between withdraws the first, whose id comes back
    const embed_u32 next = source_of(system, "two", 3u);
    cli_check(requested(source, 1u), "the copy with the same serial is withdrawn");
    EVENT(source, 2u);
    EVENT(WAYLAND_DISPLAY_ID, WL_DISPLAY_DELETE_ID, source);
    taken(system);
    EVENT(next, 2u);
    taken(system);
    cli_check(pasted(CLIPBOARD_FORM_TEXT) == 0, "a copy that the compositor cancels goes");

    // more copies than the compositor can hold at once
    for (unsigned int at = 0u; at < 10u; at += 1u)
    {
        display->input_serial = 10u + at;
        source = source_of(system, "many", 4u);
    }
    cli_check((pasted(CLIPBOARD_FORM_TEXT) == 1) && wayland_same(s_pasted, "many"), "the last copy is there");
    clipboard_window()->clear();
    wayland_system_pumped(system);
    looked();
    cli_check(requested_with(display->data_device, 1u, 0u, 19u) && (pasted(CLIPBOARD_FORM_TEXT) == 0),
              "a clear leaves no selection");
    cli_check(copied("kept", 4u) == 1, "a copy that no loop takes");
    closed(system);
    cli_check(clipboard_window() == EMBED_NULL, "the clipboard goes with the window");
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// a paste from another program, on a thread of its own, and a drag that the window does not take
void test_wayland_system_paste(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    cli_check(copied("mine", 4u) == 1, "the program copies");
    wayland_system_pumped(system);
    selected(system, OFFER, "text/plain");
    s_paste = (Paste){.form = CLIPBOARD_FORM_TEXT};
    s_paste_thread = (Thread){.run = paste_run, .context = &s_paste};
    // the wakes of the copy go first, and the next one is of the paste
    char drained[64];
    (void)kernel_read(system->wake_pipe[0], drained, EMBED_SIZEOF(drained));
    cli_check(EMBED_CALL(thread_internal.thread_start, ThreadCtx, .thread = &s_paste_thread), "the paste starts");
    KernelWait woken = {system->wake_pipe[0], KERNEL_POLLIN, 0};
    cli_check(kernel_poll(&woken, 1u, 2000) == 1, "the paste wakes the window");
    wayland_system_pumped(system);
    looked();
    const embed_u32 *const receive = request(OFFER, 1u, 0u);
    cli_check((receive != EMBED_NULL) && wayland_same(text_at(receive), "text/plain") && (s_given_count == 1u),
              "the window asks the other program");
    if (s_given_count == 1u)
    {
        (void)kernel_write(s_given[0], "theirs", 6u);
    }
    given_closed();
    while (__atomic_load_n(&s_paste.done, __ATOMIC_ACQUIRE) == 0)
    {
        (void)kernel_poll(EMBED_NULL, 0u, 1);
    }
    cli_check((s_paste.answer == 1) && wayland_same(s_pasted, "theirs"), "the paste has the other program's text");
    cli_check(pasted(CLIPBOARD_FORM_COPIED) == 0, "a form that the other program lacks gives none");

    // a drag over the window, whose offer goes as it leaves
    EVENT(system->display->data_device, 0u, LAST_OFFER);
    EVENT(system->display->data_device, 1u, 70u, system->surface, 0u, 0u, LAST_OFFER);
    EVENT(system->display->data_device, 2u);
    EVENT(system->display->data_device, 5u, 0u);
    taken(system);
    looked();
    cli_check(requested(LAST_OFFER, 2u) && requested(OFFER, 2u), "each offer that ends is given back");
    cli_check(pasted(CLIPBOARD_FORM_TEXT) == 0, "no selection gives no paste");
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// pastes on three threads while the window copies and clears, many times over
void test_wayland_system_shared(void)
{
#if defined(__linux__)
    WaylandSystem *const system = opened(1);
    system->display->input_serial = 1u;
    s_sharing = 1;
    for (unsigned int at = 0u; at < SHARERS; at += 1u)
    {
        s_sharer_threads[at] = (Thread){.run = sharer_run, .context = &s_sharers[at]};
        cli_check(EMBED_CALL(thread_internal.thread_start, ThreadCtx, .thread = &s_sharer_threads[at]),
                  "a thread that pastes starts");
    }
    static char text[SHARED_ROOM];
    unsigned int refused = 0u;
    for (unsigned int change = 0u; change < SHARED_CHANGES; change += 1u)
    {
        const unsigned int letter = change % 26u;
        memor.set(&(MemoriaCfg){.dst = text, .val = (int)(97u + letter), .bytes = shared_bytes(letter)});
        refused += (copied(text, shared_bytes(letter)) == 1) ? 0u : 1u;
        if ((change % 7u) == 6u)
        {
            clipboard_window()->clear();
        }
        if ((change % 200u) == 199u)
        {
            // the compositor hears of the copy, and its source holds it too
            wayland_system_pumped(system);
            looked();
        }
    }
    cli_check(refused == 0u, "each copy goes in");
    // the last copy stays until each thread pasted it
    for (unsigned int at = 0u; at < SHARERS; at += 1u)
    {
        const unsigned int before = __atomic_load_n(&s_sharers[at].whole, __ATOMIC_RELAXED);
        for (unsigned int wait = 0u;
             (wait < 5000u) && (__atomic_load_n(&s_sharers[at].whole, __ATOMIC_RELAXED) == before); wait += 1u)
        {
            (void)kernel_poll(EMBED_NULL, 0u, 1);
        }
        cli_check(__atomic_load_n(&s_sharers[at].whole, __ATOMIC_RELAXED) > before, "each thread pastes to the end");
    }
    __atomic_store_n(&s_sharing, 0, __ATOMIC_RELEASE);
    for (unsigned int at = 0u; at < SHARERS; at += 1u)
    {
        while (__atomic_load_n(&s_sharers[at].done, __ATOMIC_ACQUIRE) == 0)
        {
            (void)kernel_poll(EMBED_NULL, 0u, 1);
        }
        cli_check(s_sharers[at].torn == 0u, "each paste is one copy, whole");
    }
    closed(system);
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}

// the wire alone: the socket of a name, the room of the buffer, and the messages that are not whole
void test_wayland_system_wire(void)
{
#if defined(__linux__)
    KernelAddressLocal local;
    memor.set(&(MemoriaCfg){.dst = &local, .val = 0, .bytes = EMBED_SIZEOF(local)});
    local.sun_family = KERNEL_AF_UNIX;
    memor.cpy(&(MemoriaCfg){.dst = local.sun_path, .src = "./check-wayland", .bytes = 16u});
    (void)kernel_unlink("./check-wayland");
    const int listener = kernel_socket(KERNEL_AF_UNIX, KERNEL_SOCK_STREAM | KERNEL_SOCK_CLOEXEC, 0);
    cli_check((kernel_bind(listener, &local, EMBED_SIZEOF(local)) == 0) && (kernel_listen(listener, 4) == 0),
              "the compositor listens");
    (void)kernel_setenv("WAYLAND_SOCKET", "");
    (void)kernel_setenv("XDG_RUNTIME_DIR", ".");
    (void)kernel_setenv("WAYLAND_DISPLAY", "check-wayland");
    WaylandWire *const wire = wayland_wire_open();
    WaylandWire *const other = wayland_wire_open();
    cli_check((wire != EMBED_NULL) && (other != EMBED_NULL) && (wayland_wire_open() == EMBED_NULL),
              "two connections open, and a third has no record");
    s_server = kernel_accept(listener, EMBED_NULL, EMBED_NULL);
    (void)kernel_unlink("./check-wayland");

    // more requests than the buffer holds go in more than one piece
    unsigned int whole = 0u;
    for (unsigned int at = 0u; at < 6000u; at += 1u)
    {
        whole += (unsigned int)wayland_request(wire, 5u, 1u);
        wayland_put_array(wire, "abc", 3u);
        wayland_put_string(wire, EMBED_NULL);
        wayland_request_end(wire);
        if ((at % 1000u) == 999u)
        {
            (void)wayland_wire_flush(wire);
            looked();
            cli_check(request(5u, 1u, 0u)[0] == 3u, "an array has its length");
        }
    }
    cli_check(whole == 6000u, "each request has its room");

    // a text past the room of a message ends after its last whole character, of two, three and four bytes
    static const char *const s_characters[3] = {"\xc3\xa9", "\xe2\x82\xac", "\xf0\x9f\x98\x80"};
    unsigned int right = 0u;
    for (unsigned int bytes = 2u; bytes <= 4u; bytes += 1u)
    {
        // the character goes past the room by all of its bytes but one, and by one less each time until it ends there
        for (unsigned int past = 0u; past < bytes; past += 1u)
        {
            const unsigned int before = (TEXT_ROOM + past) - bytes;
            memor.set(&(MemoriaCfg){.dst = s_copy, .val = (unsigned char)'a', .bytes = before});
            memor.cpy(&(MemoriaCfg){.dst = s_copy + before, .src = s_characters[bytes - 2u], .bytes = bytes + 1u});
            (void)wayland_request(wire, 6u, bytes);
            wayland_put_string(wire, s_copy);
            wayland_request_end(wire);
            (void)wayland_wire_flush(wire);
            looked();
            const unsigned int given = (past == 0u) ? TEXT_ROOM : before;
            right += (request(6u, bytes, 0u)[0] == (given + 1u)) ? 1u : 0u;
        }
    }
    cli_check(right == 9u, "a long text ends after a whole character");

    // an event in two parts, a text with no end, and an array past the event
    WaylandEvent got;
    EVENT(9u, 2u, 4u, 0x61616161u);
    s_batch_words = 3u;
    sent_with(-1);
    (void)wayland_wire_read(wire);
    cli_check(wayland_wire_next(wire, &got) == 0, "half an event waits");
    word(0x61616161u);
    EVENT(9u, 3u, 400u);
    sent_with(-1);
    (void)wayland_wire_read(wire);
    unsigned int length = 7u;
    cli_check((wayland_wire_next(wire, &got) == 1) && (got.opcode == 2u) &&
                  (wayland_take_string(&got, &length) == EMBED_NULL) && (length == 0u),
              "a text with no end is none");
    cli_check((wayland_wire_next(wire, &got) == 1) && (wayland_take_array(&got, &length) == EMBED_NULL) &&
                  (wayland_take_u32(&got) == 0u),
              "an array past its event is none");
    word(9u);
    word(4u << 16u);
    sent_with(-1);
    (void)wayland_wire_read(wire);
    cli_check((wayland_wire_next(wire, &got) == 0) && (wayland_wire_broken(wire) == 1),
              "a size that is none breaks it");
    wayland_wire_close(wire);
    wayland_wire_close(other);
    wayland_wire_close(EMBED_NULL);
    (void)kernel_close(s_server);
    (void)kernel_close(listener);
    (void)kernel_setenv("WAYLAND_DISPLAY", "");
#else
    cli_check(1, "the window is a part of Linux");
#endif
    window_checks_ended();
}
