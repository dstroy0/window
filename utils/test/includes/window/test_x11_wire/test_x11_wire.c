// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// test_x11_wire.c: the check of the client of the X protocol. The suite is the server, at the other end of a pair of
// sockets. It reads each request and compares its opcode and its length with its bytes. It writes each answer before
// the call that waits for it. The client is a part of Linux, and the cases have nothing to check on another system
#include "../../window_check.h"
#include "base/system_calls/system_calls.h"
#include "platform/posix/linux/x11_wire_internal.h"

#if defined(__linux__)

// the opcode that the suite gives each extension, and two ids of resources
#define EXTENSION 140u
#define FIRST_ID 0x200001u
#define SECOND_ID 0x200002u

static X11Wire s_wire;
static int s_server;
// what the client sent since the last look
static unsigned char s_sent[1u << 20u];
static unsigned int s_sent_bytes;

static void put16_at(unsigned char *at, unsigned int value)
{
    at[0] = (unsigned char)(value & 0xffu);
    at[1] = (unsigned char)((value >> 8u) & 0xffu);
}

static void put32_at(unsigned char *at, embed_u32 value)
{
    put16_at(at, value & 0xffffu);
    put16_at(at + 2, value >> 16u);
}

static unsigned int get16_at(const unsigned char *at)
{
    return (unsigned int)at[0] | ((unsigned int)at[1] << 8u);
}

static embed_u32 get32_at(const unsigned char *at)
{
    return get16_at(at) | (get16_at(at + 2) << 16u);
}

// a connection with its setup done, to the server of the suite
static void joined(void)
{
    int ends[2] = {-1, -1};
    memor.set(&(MemoriaCfg){.dst = &s_wire, .val = 0, .bytes = EMBED_SIZEOF(s_wire)});
    cli_check(kernel_socketpair(KERNEL_AF_UNIX, KERNEL_SOCK_STREAM, 0, ends) == 0, "the pair of sockets is there");
    s_wire.taken = 1;
    s_wire.descriptor = ends[0];
    s_wire.max_request = 0xffffu;
    s_wire.bitmap_pad = 32u;
    s_wire.min_keycode = 8u;
    s_wire.max_keycode = 15u;
    s_wire.id_base = 0x200000u;
    s_wire.id_inc = 1u;
    s_wire.id_max = 3u;
    s_wire.format_count = 2u;
    s_wire.formats[0] = (X11Format){1u, 1u, 32u};
    s_wire.formats[1] = (X11Format){24u, 32u, 32u};
    s_wire.screen.root = 0x50u;
    s_server = ends[1];
}

static void parted(void)
{
    x11_wire_close(&s_wire);
    // a second close has nothing to close
    x11_wire_close(&s_wire);
    x11_wire_close(EMBED_NULL);
    (void)kernel_close(s_server);
}

static void served(const void *bytes, unsigned int count)
{
    cli_check(kernel_send(s_server, bytes, count, KERNEL_MSG_NOSIGNAL) == (kernel_ssize)count, "the server answers");
}

// The answer to the request `ahead` requests from now: its byte of data, its 24 bytes at `fields`, and its tail
static void answered(unsigned int ahead, unsigned int data, const unsigned char fields[24], const void *tail,
                     unsigned int tail_bytes)
{
    unsigned char head[32] = {1u};
    head[1] = (unsigned char)data;
    put16_at(head + 2, (unsigned int)(s_wire.sent + ahead) & 0xffffu);
    put32_at(head + 4, tail_bytes / 4u);
    memor.cpy(&(MemoriaCfg){.dst = head + 8, .src = fields, .bytes = 24u});
    served(head, 32u);
    if (tail_bytes != 0u)
    {
        served(tail, tail_bytes);
    }
}

// an error as the answer to the next request
static void refused(void)
{
    unsigned char head[32] = {0u, 3u};
    put16_at(head + 2, (unsigned int)(s_wire.sent + 1ULL) & 0xffffu);
    served(head, 32u);
}

// the bytes that the client sent since the last look, into s_sent
static void looked(void)
{
    s_sent_bytes = 0u;
    (void)x11_wire_flush(&s_wire);
    KernelWait one = {s_server, KERNEL_POLLIN, 0};
    while ((s_sent_bytes < EMBED_SIZEOF(s_sent)) && (kernel_poll(&one, 1u, 0) > 0))
    {
        const kernel_ssize got = kernel_recv(s_server, s_sent + s_sent_bytes, EMBED_SIZEOF(s_sent) - s_sent_bytes, 0);
        if (got <= 0)
        {
            return;
        }
        s_sent_bytes += (unsigned int)got;
    }
}

// The requests that the client sent are whole, each of `opcode`, and the length in each header is that of its bytes.
// The answer is their count
static unsigned int requests_of(unsigned int opcode, const char *what)
{
    looked();
    unsigned int at = 0u;
    unsigned int count = 0u;
    int whole = s_sent_bytes >= 4u;
    while (whole && (at < s_sent_bytes))
    {
        const unsigned int bytes = 4u * get16_at(s_sent + at + 2u);
        whole = (s_sent[at] == opcode) && (bytes >= 4u) && ((at + bytes) <= s_sent_bytes);
        at += bytes;
        count += 1u;
    }
    cli_check(whole, what);
    return count;
}

static void one_request(unsigned int opcode, unsigned int units, const char *what)
{
    cli_check((requests_of(opcode, what) == 1u) && (s_sent_bytes == (4u * units)), what);
}

static const X11Attributes s_every_value = {.value_mask = 0xffffffffu,
                                            .background_pixmap = 1u,
                                            .background_pixel = 2u,
                                            .border_pixel = 3u,
                                            .override_redirect = 1u,
                                            .event_mask = X11_EXPOSURE_MASK,
                                            .colormap = 4u,
                                            .cursor = 5u};

// each call that sends a request and waits for no answer
static void sent_each(void)
{
    static const embed_u32 s_data[5] = {1u, 2u, 3u, 4u, 5u};
    static const unsigned char s_event[32] = {X11_CLIENT_MESSAGE};
    static const X11Rectangle s_rectangles[2] = {{-1, -2, 3u, 4u}, {5, 6, 7u, 8u}};
    x11_create_window(&s_wire, &(X11WindowCfg){.window = FIRST_ID, .parent = 0x50u, .attributes = s_every_value});
    one_request(1u, 15u, "CreateWindow has its seven values");
    x11_change_attributes(&s_wire, FIRST_ID, &(X11Attributes){.value_mask = X11_CW_CURSOR, .cursor = 9u});
    one_request(2u, 4u, "ChangeWindowAttributes has its one value");
    x11_destroy_window(&s_wire, FIRST_ID);
    one_request(4u, 2u, "DestroyWindow");
    x11_map_window(&s_wire, FIRST_ID);
    one_request(8u, 2u, "MapWindow");
    x11_unmap_window(&s_wire, FIRST_ID);
    one_request(10u, 2u, "UnmapWindow");
    x11_configure_window(&s_wire, FIRST_ID, 0xffffu, -3, 4, 5u, 6u);
    one_request(12u, 8u, "ConfigureWindow has its five values");
    x11_configure_window(&s_wire, FIRST_ID, 0u, 0, 0, 0u, 0u);
    one_request(12u, 3u, "ConfigureWindow of no value");
    x11_client_message(&s_wire, 0x50u, X11_SUBSTRUCTURE_NOTIFY_MASK, FIRST_ID, 7u, s_data);
    one_request(25u, 11u, "SendEvent of a message");
    x11_send_event(&s_wire, 0x50u, 0u, s_event);
    one_request(25u, 11u, "SendEvent of the bytes of an event");
    x11_ungrab_pointer(&s_wire);
    one_request(27u, 2u, "UngrabPointer");
    x11_warp_pointer(&s_wire, FIRST_ID, 10, 20);
    one_request(41u, 6u, "WarpPointer");
    x11_create_pixmap(&s_wire, SECOND_ID, FIRST_ID, 24u, 32u, 16u);
    one_request(53u, 4u, "CreatePixmap");
    x11_free_pixmap(&s_wire, SECOND_ID);
    one_request(54u, 2u, "FreePixmap");
    x11_create_gc(&s_wire, SECOND_ID, FIRST_ID);
    one_request(55u, 4u, "CreateGC");
    x11_change_gc_foreground(&s_wire, SECOND_ID, 0xffffffu);
    one_request(56u, 4u, "ChangeGC of the foreground");
    x11_change_gc_function(&s_wire, SECOND_ID, X11_GX_OR);
    one_request(56u, 4u, "ChangeGC of the function");
    x11_change_gc_graphics_exposures(&s_wire, SECOND_ID, 5u);
    one_request(56u, 4u, "ChangeGC of the exposures");
    x11_free_gc(&s_wire, SECOND_ID);
    one_request(60u, 2u, "FreeGC");
    x11_clear_area(&s_wire, FIRST_ID, 1, 2, 3u, 4u);
    one_request(61u, 4u, "ClearArea");
    x11_copy_area(&s_wire, &(X11AreaCfg){.src = FIRST_ID, .dst = SECOND_ID, .width = 2u, .height = 2u});
    one_request(62u, 7u, "CopyArea");
    x11_poly_fill_rectangle(&s_wire, FIRST_ID, SECOND_ID, s_rectangles, 2u);
    one_request(70u, 7u, "PolyFillRectangle");
    x11_put_bitmap_cleared(&s_wire, FIRST_ID, SECOND_ID, 33u, 2u);
    one_request(72u, 10u, "PutImage of a bitmap");
    x11_create_colormap(&s_wire, FIRST_ID, 0x50u, 0x21u);
    one_request(78u, 4u, "CreateColormap");
    x11_free_colormap(&s_wire, FIRST_ID);
    one_request(79u, 2u, "FreeColormap");
    x11_create_cursor(&s_wire, FIRST_ID, SECOND_ID, SECOND_ID);
    one_request(93u, 8u, "CreateCursor");
    x11_free_cursor(&s_wire, FIRST_ID);
    one_request(95u, 2u, "FreeCursor");
    x11_render_picture(&s_wire, EXTENSION, FIRST_ID, SECOND_ID, 0x30u);
    one_request(EXTENSION, 5u, "CreatePicture of RENDER");
    x11_render_picture_free(&s_wire, EXTENSION, FIRST_ID);
    one_request(EXTENSION, 2u, "FreePicture of RENDER");
    x11_render_over(&s_wire, EXTENSION,
                    &(X11AreaCfg){.src = FIRST_ID,
                                  .dst = SECOND_ID,
                                  .src_x = 3,
                                  .src_y = 4,
                                  .dst_x = -5,
                                  .dst_y = 6,
                                  .width = 7u,
                                  .height = 8u});
    one_request(EXTENSION, 9u, "Composite of RENDER");
    cli_check((s_sent[1] == 8u) && (s_sent[4] == 3u) && (get32_at(s_sent + 8) == FIRST_ID) &&
                  (get32_at(s_sent + 12) == X11_NONE) && (get32_at(s_sent + 16) == SECOND_ID),
              "Composite goes Over, from the source to the destination with no mask");
    cli_check((get16_at(s_sent + 20) == 3u) && (get16_at(s_sent + 22) == 4u) && (get16_at(s_sent + 28) == 0xfffbu) &&
                  (get16_at(s_sent + 30) == 6u) && (get16_at(s_sent + 32) == 7u) && (get16_at(s_sent + 34) == 8u),
              "Composite has the places and the sides of the area");
    x11_render_cursor(&s_wire, EXTENSION, FIRST_ID, SECOND_ID, 1u, 2u);
    one_request(EXTENSION, 4u, "CreateCursor of RENDER");
    x11_xi_select_events(&s_wire, EXTENSION, 0x50u, X11_XI_ALL_MASTER_DEVICES, 1u << X11_XI_RAW_MOTION);
    one_request(EXTENSION, 5u, "XISelectEvents");
    x11_shape_cleared(&s_wire, EXTENSION, FIRST_ID, X11_SHAPE_INPUT);
    one_request(EXTENSION, 4u, "Rectangles of SHAPE with none");
    x11_shape_rectangles(&s_wire, EXTENSION, FIRST_ID, X11_SHAPE_BOUNDING, X11_SHAPE_UNSORTED, s_rectangles, 2u);
    one_request(EXTENSION, 8u, "Rectangles of SHAPE");
    x11_shape_removed(&s_wire, EXTENSION, FIRST_ID, X11_SHAPE_BOUNDING);
    one_request(EXTENSION, 5u, "Mask of SHAPE");
}

// Each call that waits for an answer, on a connection that gives none. The count is that of the calls that said so
static unsigned int unanswered_each(void)
{
    unsigned int one = 0u;
    unsigned int two = 0u;
    unsigned int three = 0u;
    int x = 0;
    int y = 0;
    unsigned char bytes[8];
    X11Rectangle monitors[2];
    X11Property property = {.out = bytes, .capacity = EMBED_SIZEOF(bytes)};
    unsigned int count = 0u;
    count += (x11_intern_atom(&s_wire, "NAME", 0) == X11_NONE) ? 1u : 0u;
    count += (x11_get_geometry(&s_wire, FIRST_ID, &one, &two) == 0) ? 1u : 0u;
    count += (x11_get_property(&s_wire, FIRST_ID, 1u, X11_NONE, &property) == 0) ? 1u : 0u;
    count += (x11_get_selection_owner(&s_wire, 1u) == X11_NONE) ? 1u : 0u;
    count += (x11_grab_pointer(&s_wire, FIRST_ID, 1, 0u, X11_NONE) == -1) ? 1u : 0u;
    count += (x11_translate(&s_wire, FIRST_ID, 0x50u, 0, 0, &x, &y) == 0) ? 1u : 0u;
    count += (x11_query_pointer(&s_wire, 0x50u, &x, &y, &one) == 0) ? 1u : 0u;
    count += (x11_query_extension(&s_wire, "RENDER", &one, &two, &three) == 0) ? 1u : 0u;
    count += (x11_render_formats(&s_wire, EXTENSION).argb == X11_NONE) ? 1u : 0u;
    count += (x11_xi_query_version(&s_wire, EXTENSION, 2u, 0u, &one, &two) == 0) ? 1u : 0u;
    count += (x11_randr_monitors(&s_wire, EXTENSION, 0x50u, monitors, 2u) == 0u) ? 1u : 0u;
    count += (x11_xi_device(&s_wire, EXTENSION, "xwayland") == 0u) ? 1u : 0u;
    count += (x11_wire_sync(&s_wire) == 0) ? 1u : 0u;
    return count;
}

// each call of unanswered_each
#define ANSWERED_CALLS 13u

// the pixels of the image of a case, 8 across and 4 down
static void image_put(unsigned int depth, unsigned int width, unsigned int height)
{
    static const embed_u32 s_pixels[32] = {0x11223344u};
    cli_check(x11_put_image(&s_wire, &(X11ImageCfg){.drawable = FIRST_ID,
                                                    .gc = SECOND_ID,
                                                    .depth = depth,
                                                    .pixels = s_pixels,
                                                    .row_pixels = 8u,
                                                    .width = width,
                                                    .height = height}) == (depth == 24u),
              "a depth of 32 bits a pixel takes an image");
}

static void event_served(unsigned int code, const unsigned char fields[28])
{
    unsigned char record[32] = {0u};
    record[0] = (unsigned char)code;
    record[1] = 32u;
    put16_at(record + 2, (unsigned int)s_wire.sent & 0xffffu);
    memor.cpy(&(MemoriaCfg){.dst = record + 4, .src = fields, .bytes = 28u});
    served(record, 32u);
}

// ---- the display of the last case ----

// the server that listens for the last case, the setup that it answers, and the first bytes of what came to it
typedef struct
{
    int listener;
    const unsigned char *setup;
    unsigned int setup_bytes;
    unsigned char came[256];
    kernel_ssize came_bytes;
    int done;
} Listener;

static Listener s_listener;
static Thread s_listener_thread;

static void listener_run(void *context)
{
    Listener *const listener = (Listener *)context;
    const int one = kernel_accept(listener->listener, EMBED_NULL, EMBED_NULL);
    listener->came_bytes = kernel_recv(one, listener->came, EMBED_SIZEOF(listener->came), 0);
    (void)kernel_send(one, listener->setup, listener->setup_bytes, KERNEL_MSG_NOSIGNAL);
    // the client closes first, and the end of its bytes says so
    unsigned char rest[64];
    while (kernel_recv(one, rest, EMBED_SIZEOF(rest), 0) > 0)
    {
    }
    (void)kernel_close(one);
    __atomic_store_n(&listener->done, 1, __ATOMIC_RELEASE);
}

// a wait until the server ends, as a thread has no join
static void listener_waited(void)
{
    while (__atomic_load_n(&s_listener.done, __ATOMIC_ACQUIRE) == 0)
    {
        (void)kernel_poll(EMBED_NULL, 0u, 1);
    }
}

// The connection that DISPLAY names as `display` while the server answers with `bytes` bytes of `setup`
static X11Wire *opened(const char *display, const unsigned char *setup, unsigned int bytes)
{
    s_listener.setup = setup;
    s_listener.setup_bytes = bytes;
    s_listener.done = 0;
    s_listener_thread = (Thread){.run = listener_run, .context = &s_listener};
    cli_check(EMBED_CALL(thread_internal.thread_start, ThreadCtx, .thread = &s_listener_thread), "the server starts");
    (void)kernel_setenv("DISPLAY", display);
    X11Wire *const wire = x11_wire_open();
    if (wire == EMBED_NULL)
    {
        listener_waited();
    }
    return wire;
}

static void closed(X11Wire *wire)
{
    x11_wire_close(wire);
    listener_waited();
}

// a setup of one format and two screens, the second with a visual of 32 bits. The answer is its bytes
static unsigned int setup_made(unsigned char setup[512])
{
    memor.set(&(MemoriaCfg){.dst = setup, .val = 0, .bytes = 512u});
    unsigned int at = 40u;
    setup[0] = 1u;
    put32_at(setup + 12, 0x400000u);
    put32_at(setup + 16, 0x1fffffu);
    put16_at(setup + 24, 5u);
    put16_at(setup + 26, 0xffffu);
    setup[28] = 2u;
    setup[29] = 1u;
    setup[33] = 32u;
    setup[34] = 8u;
    setup[35] = 255u;
    at += 8u;
    setup[at] = 24u;
    setup[at + 1u] = 32u;
    setup[at + 2u] = 32u;
    at += 8u;
    for (unsigned int screen = 0u; screen < 2u; screen += 1u)
    {
        put32_at(setup + at, 0x50u + screen);
        put16_at(setup + at + 20u, 1920u);
        put16_at(setup + at + 22u, 1080u);
        setup[at + 38u] = 24u;
        setup[at + 39u] = 1u;
        at += 40u;
        setup[at] = 32u;
        put16_at(setup + at + 2u, 1u);
        at += 8u;
        put32_at(setup + at, 0x60u + screen);
        setup[at + 4u] = X11_TRUE_COLOR;
        at += 24u;
    }
    put16_at(setup + 6, (at - 8u) / 4u);
    return at;
}

// a field of an entry of authorization, its length first, at `at` of `file`. The answer is the place after it
static unsigned int auth_field(unsigned char *file, unsigned int at, const char *text)
{
    const unsigned int length = (unsigned int)CLI_UNITY_LENGTH(text);
    file[at] = 0u;
    file[at + 1u] = (unsigned char)length;
    memor.cpy(&(MemoriaCfg){.dst = file + at + 2u, .src = text, .bytes = length});
    return at + 2u + length;
}

// a file of authorization at `path` with an entry of another name and then the cookie for each display
static void auth_written(const char *path)
{
    unsigned char file[256];
    unsigned int at = 0u;
    for (unsigned int entry = 0u; entry < 2u; entry += 1u)
    {
        file[at] = 0xffu;
        file[at + 1u] = 0xffu;
        at = auth_field(file, at + 2u, "");
        at = auth_field(file, at, "");
        at = auth_field(file, at, (entry == 0u) ? "ANOTHER-NAME" : X11_COOKIE_NAME);
        at = auth_field(file, at, "0123456789abcdef");
    }
    const int descriptor = kernel_open(path, KERNEL_O_WRONLY | KERNEL_O_CREAT | KERNEL_O_TRUNC, 0600u);
    cli_check(kernel_write(descriptor, file, at) == (kernel_ssize)at, "the file of authorization is there");
    (void)kernel_close(descriptor);
}

// `first` and then `second` into `out`
static void joined_text(char *out, const char *first, const char *second)
{
    const embed_word length = CLI_UNITY_LENGTH(first);
    memor.cpy(&(MemoriaCfg){.dst = out, .src = first, .bytes = length});
    memor.cpy(&(MemoriaCfg){.dst = out + length, .src = second, .bytes = CLI_UNITY_LENGTH(second) + 1u});
}
#endif

void setUp(void)
{
    // each case counts its own checks
    s_window_checks = 0u;
    s_window_failed = 0u;
}

void tearDown(void)
{
}

void test_x11_wire_requests(void)
{
#if defined(__linux__)
    joined();
    sent_each();
    x11_poly_fill_rectangle(&s_wire, FIRST_ID, SECOND_ID, EMBED_NULL, 0u);
    looked();
    cli_check(s_sent_bytes == 0u, "a fill of no rectangle sends nothing");
    // each format of a property, with the pad to a whole unit
    static const unsigned char s_bytes[5] = {1u, 2u, 3u, 4u, 5u};
    static const embed_u16 s_halves[3] = {0x0102u, 0x0304u, 0x0506u};
    static const embed_u32 s_words[2] = {0x01020304u, 0x05060708u};
    x11_change_property(&s_wire, FIRST_ID, 1u, X11_ATOM_STRING, 8u, s_bytes, 5ULL);
    one_request(18u, 8u, "ChangeProperty of bytes");
    x11_change_property(&s_wire, FIRST_ID, 1u, X11_ATOM_CARDINAL, 16u, s_halves, 3ULL);
    one_request(18u, 8u, "ChangeProperty of units of 16 bits");
    cli_check(get16_at(s_sent + 28) == 0x0506u, "a unit of 16 bits goes least significant first");
    x11_change_property(&s_wire, FIRST_ID, 1u, X11_ATOM_CARDINAL, 32u, s_words, 2ULL);
    one_request(18u, 8u, "ChangeProperty of words");
    x11_change_property(&s_wire, FIRST_ID, 1u, X11_ATOM_CARDINAL, 7u, s_words, 2ULL);
    looked();
    cli_check(s_sent_bytes == 0u, "a format of 7 bits sends nothing");
    // the ids go up from the base to the end of the mask, and then no id is there
    cli_check((x11_wire_id(&s_wire) == 0x200000u) && (x11_wire_id(&s_wire) == 0x200001u), "the ids go up");
    cli_check((x11_wire_id(&s_wire) == 0x200002u) && (x11_wire_id(&s_wire) == 0x200003u), "the ids go to the mask");
    cli_check(x11_wire_id(&s_wire) == X11_NONE, "the range of the ids ends");
    cli_check((x11_wire_screen(&s_wire)->root == 0x50u) && (x11_wire_descriptor(&s_wire) == s_wire.descriptor) &&
                  !x11_wire_broken(&s_wire) && (x11_wire_dropped(&s_wire) == 0ULL),
              "the connection gives its facts");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_images(void)
{
#if defined(__linux__)
    joined();
    image_put(24u, 8u, 4u);
    one_request(72u, 6u + 32u, "an image goes in one request");
    cli_check(get32_at(s_sent + 24) == 0x11223344u, "a pixel keeps its bytes");
    image_put(24u, 0u, 4u);
    image_put(16u, 8u, 4u);
    looked();
    cli_check(s_sent_bytes == 0u, "an image of no pixel and one of another depth send nothing");
    // a server that takes the high byte first
    s_wire.image_msb_first = 1u;
    image_put(24u, 8u, 1u);
    one_request(72u, 6u + 8u, "an image for a server of the other order");
    cli_check(get32_at(s_sent + 24) == 0x44332211u, "a pixel goes with its bytes turned");
    s_wire.image_msb_first = 0u;
    // 16 units hold ten pixels past the header, thus one row a request
    s_wire.max_request = 16u;
    image_put(24u, 8u, 4u);
    cli_check(requests_of(72u, "the rows go apart") == 4u, "a small server takes a row at once");
    // 10 units hold four pixels, thus half a row a request
    s_wire.max_request = 10u;
    image_put(24u, 8u, 2u);
    cli_check(requests_of(72u, "the parts of a row go apart") == 4u, "a smaller server takes a part of a row at once");
    // no request is longer than the server takes
    static const unsigned char s_long[64] = {0u};
    x11_change_property(&s_wire, FIRST_ID, 1u, X11_ATOM_STRING, 8u, s_long, 64ULL);
    looked();
    cli_check(s_sent_bytes == 0u, "a request that the server does not take stays");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_answers(void)
{
#if defined(__linux__)
    joined();
    unsigned char fields[24] = {0u};
    put32_at(fields, 0x123u);
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    cli_check(x11_intern_atom(&s_wire, "WM_STATE", 1) == 0x123u, "InternAtom gives the atom");
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    cli_check(x11_get_selection_owner(&s_wire, 1u) == 0x123u, "GetSelectionOwner gives the window");
    unsigned int width = 0u;
    unsigned int height = 0u;
    put16_at(fields + 8, 640u);
    put16_at(fields + 10, 480u);
    answered(1u, 24u, fields, EMBED_NULL, 0u);
    cli_check(x11_get_geometry(&s_wire, FIRST_ID, &width, &height) && (width == 640u) && (height == 480u),
              "GetGeometry gives the sides");
    int x = 0;
    int y = 0;
    unsigned int sequence = 0u;
    put16_at(fields + 8, 0xfffeu);
    put16_at(fields + 10, 7u);
    answered(1u, 1u, fields, EMBED_NULL, 0u);
    cli_check(x11_query_pointer(&s_wire, 0x50u, &x, &y, &sequence) && (x == -2) && (y == 7) &&
                  (sequence == (unsigned int)s_wire.sent),
              "QueryPointer gives a place left of the root");
    put16_at(fields + 4, 30u);
    put16_at(fields + 6, 0xffffu);
    answered(1u, 1u, fields, EMBED_NULL, 0u);
    cli_check(x11_translate(&s_wire, FIRST_ID, 0x50u, 1, 2, &x, &y) && (x == 30) && (y == -1),
              "TranslateCoordinates gives the place");
    answered(1u, X11_GRAB_SUCCESS, fields, EMBED_NULL, 0u);
    cli_check(x11_grab_pointer(&s_wire, FIRST_ID, 1, X11_POINTER_MOTION_MASK, FIRST_ID) == 0, "the grab takes");
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    cli_check(x11_wire_sync(&s_wire), "the sync comes back");
    unsigned int opcode = 0u;
    unsigned int event = 0u;
    unsigned int error = 0u;
    static const unsigned char s_there[24] = {1u, EXTENSION, 90u, 150u};
    static const unsigned char s_absent[24] = {0u};
    answered(1u, 0u, s_there, EMBED_NULL, 0u);
    cli_check(x11_query_extension(&s_wire, "SHAPE", &opcode, &event, &error) && (opcode == EXTENSION) &&
                  (event == 90u) && (error == 150u),
              "QueryExtension gives the numbers");
    answered(1u, 0u, s_absent, EMBED_NULL, 0u);
    cli_check(!x11_query_extension(&s_wire, "ABSENT", &opcode, &event, &error), "an extension that is not there");
    // each call gives its none where the server sends an error, and where the server went
    refused();
    cli_check(x11_intern_atom(&s_wire, "WM_STATE", 0) == X11_NONE, "an error gives no atom");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_properties(void)
{
#if defined(__linux__)
    joined();
    unsigned char value[12] = {0u};
    unsigned char out[8] = {0u};
    unsigned char fields[24] = {0u};
    X11Property property = {.out = out, .capacity = EMBED_SIZEOF(out)};
    put32_at(fields, X11_ATOM_CARDINAL);
    put32_at(fields + 4, 9u);
    put32_at(value, 0xa1b2c3d4u);
    put32_at(value + 4, 0x01020304u);
    put32_at(fields + 8, 2u);
    answered(1u, 32u, fields, value, 8u);
    cli_check(x11_get_property(&s_wire, FIRST_ID, 1u, X11_NONE, &property), "a property of words");
    embed_u32 word = 0u;
    memor.cpy(&(MemoriaCfg){.dst = &word, .src = out, .bytes = 4u});
    cli_check((word == 0xa1b2c3d4u) && (property.bytes == 8ULL) && (property.after == 9ULL) &&
                  (property.type == X11_ATOM_CARDINAL) && (property.format == 32u),
              "the words and the facts of the property");
    // more units of 16 bits than the room has. The rest of the answer passes over, and the next call has its own
    put32_at(fields + 8, 6u);
    answered(1u, 16u, fields, value, 12u);
    cli_check(x11_get_property(&s_wire, FIRST_ID, 1u, X11_ATOM_CARDINAL, &property) && (property.bytes == 8ULL),
              "a property longer than its room");
    put32_at(fields + 8, 3u);
    answered(1u, 8u, fields, value, 4u);
    cli_check(x11_get_property(&s_wire, FIRST_ID, 1u, X11_ATOM_STRING, &property) && (property.bytes == 3ULL),
              "a property of bytes");
    property.capacity = 3ULL;
    cli_check(!x11_get_property(&s_wire, FIRST_ID, 1u, X11_NONE, &property), "a room of 3 bytes takes no property");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_extensions(void)
{
#if defined(__linux__)
    joined();
    unsigned char fields[24] = {0u};
    // RENDER 0.4 has no cursor of a picture
    put32_at(fields + 4, 4u);
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    X11RenderFormats found_formats = x11_render_formats(&s_wire, EXTENSION);
    cli_check((found_formats.argb == X11_NONE) && (found_formats.rgb == X11_NONE), "an old RENDER has no format");
    // a format of 24 bits, and then the one of 32 bits with alpha
    unsigned char formats[56] = {0u};
    put32_at(formats, 0x31u);
    formats[4] = 1u;
    formats[5] = 24u;
    put32_at(formats + 28, 0x32u);
    formats[32] = 1u;
    formats[33] = 32u;
    static const unsigned int s_channels[8] = {16u, 0xffu, 8u, 0xffu, 0u, 0xffu, 24u, 0xffu};
    for (unsigned int at = 0u; at < 8u; at += 1u)
    {
        put16_at(formats + 36u + (2u * at), s_channels[at]);
        put16_at(formats + 8u + (2u * at), (at < 6u) ? s_channels[at] : 0u);
    }
    put32_at(fields + 4, 11u);
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    put32_at(fields, 2u);
    answered(2u, 0u, fields, formats, 56u);
    found_formats = x11_render_formats(&s_wire, EXTENSION);
    cli_check((found_formats.argb == 0x32u) && (found_formats.rgb == 0x31u),
              "the format with alpha and the one without");
    // a list that ends before its count says
    put32_at(fields, 0u);
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    put32_at(fields, 2u);
    answered(2u, 0u, fields, formats, 28u);
    found_formats = x11_render_formats(&s_wire, EXTENSION);
    cli_check((found_formats.argb == X11_NONE) && (found_formats.rgb == 0x31u), "a list with no format with alpha");
    // 24 bits with a mask for alpha is not the format of a screen
    put16_at(formats + 22u, 0xffu);
    put32_at(fields, 0u);
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    put32_at(fields, 2u);
    answered(2u, 0u, fields, formats, 56u);
    found_formats = x11_render_formats(&s_wire, EXTENSION);
    cli_check((found_formats.argb == 0x32u) && (found_formats.rgb == X11_NONE),
              "24 bits with alpha are no such format");
    unsigned int major = 0u;
    unsigned int minor = 0u;
    memor.set(&(MemoriaCfg){.dst = fields, .val = 0, .bytes = 24u});
    put16_at(fields, 2u);
    put16_at(fields + 2, 3u);
    answered(1u, 0u, fields, EMBED_NULL, 0u);
    cli_check(x11_xi_query_version(&s_wire, EXTENSION, 2u, 0u, &major, &minor) && (major == 2u) && (minor == 3u),
              "the version of XI");
    // two monitors with one output each, the second the primary. A third has no room
    unsigned char monitors[84] = {0u};
    for (unsigned int at = 0u; at < 3u; at += 1u)
    {
        unsigned char *const one = monitors + (28u * at);
        one[4] = (at == 1u) ? 1u : 0u;
        put16_at(one + 6, 1u);
        put16_at(one + 8, (at == 0u) ? 0xff00u : (100u * at));
        put16_at(one + 12, 800u + at);
        put16_at(one + 14, 600u);
    }
    X11Rectangle found[2];
    memor.set(&(MemoriaCfg){.dst = fields, .val = 0, .bytes = 24u});
    put32_at(fields + 4, 3u);
    answered(1u, 0u, fields, monitors, 84u);
    cli_check(x11_randr_monitors(&s_wire, EXTENSION, 0x50u, found, 2u) == 2u, "as many monitors as the room has");
    cli_check((found[0].width == 801u) && (found[1].x == -256) && (found[1].width == 800u), "the primary goes first");
    answered(1u, 0u, fields, monitors, 28u);
    cli_check(x11_randr_monitors(&s_wire, EXTENSION, 0x50u, found, 2u) == 1u, "a list of monitors that ends early");
    // a device of one class, and then the one with the name
    unsigned char devices[56] = {0u};
    put16_at(devices, 2u);
    put16_at(devices + 6, 1u);
    put16_at(devices + 8, 5u);
    memor.cpy(&(MemoriaCfg){.dst = devices + 12, .src = "other", .bytes = 5u});
    put16_at(devices + 22, 3u);
    put16_at(devices + 32, 6u);
    put16_at(devices + 40, 10u);
    memor.cpy(&(MemoriaCfg){.dst = devices + 44, .src = "xwayland-p", .bytes = 10u});
    memor.set(&(MemoriaCfg){.dst = fields, .val = 0, .bytes = 24u});
    put16_at(fields, 2u);
    answered(1u, 0u, fields, devices, 56u);
    cli_check(x11_xi_device(&s_wire, EXTENSION, "xwayland") == 6u, "the device by the start of its name");
    answered(1u, 0u, fields, devices, 56u);
    cli_check(x11_xi_device(&s_wire, EXTENSION, "absent") == 0u, "a device that is not there");
    answered(1u, 0u, fields, devices, 24u);
    cli_check(x11_xi_device(&s_wire, EXTENSION, "xwayland") == 0u, "a list of devices that ends early");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_raw_motion(void)
{
#if defined(__linux__)
    // the axes 0 and 2, each with the value of the acceleration and then the raw one
    unsigned char record[68] = {X11_GENERIC_EVENT};
    put16_at(record + 10, 11u);
    put16_at(record + 22, 1u);
    record[32] = 5u;
    put32_at(record + 36, 1u);
    put32_at(record + 44, 2u);
    put32_at(record + 48, 0x80000000u);
    put32_at(record + 52, 3u);
    put32_at(record + 60, 0xfffffffcu);
    X11Event event = {.code = X11_GENERIC_EVENT, .record = record, .record_length = 68u};
    embed_i64 value = 0;
    cli_check(x11_xi_raw_device(&event) == 11u, "the device of the motion");
    cli_check(x11_xi_raw_axis(&event, 0u, 0, &value) && (value == (3 * X11_FP3232_ONE)),
              "the raw value of the first axis");
    cli_check(x11_xi_raw_axis(&event, 2u, 0, &value) && (value == (-4 * X11_FP3232_ONE)),
              "the raw value of the last axis");
    cli_check(x11_xi_raw_axis(&event, 2u, 1, &value) && (value == ((5 * X11_FP3232_ONE) / 2)),
              "the value with the acceleration");
    cli_check(!x11_xi_raw_axis(&event, 1u, 0, &value), "an axis that did not move");
    // a value of 62 bits, which a double of 53 bits rounds
    put32_at(record + 52, 0x3fffffffu);
    put32_at(record + 56, 0xffffffffu);
    cli_check(x11_xi_raw_axis(&event, 0u, 0, &value) && (value == 0x3fffffffffffffffLL), "each bit of a raw value");
    embed_i64 rest = 0;
    int whole = x11_fp3232_whole(&rest, X11_FP3232_ONE / 2);
    cli_check((whole == 0) && (rest == (X11_FP3232_ONE / 2)), "a report of half a count waits for the next one");
    whole += x11_fp3232_whole(&rest, X11_FP3232_ONE / 2);
    cli_check((whole == 1) && (rest == 0), "two reports of half a count are one count");
    whole = 0;
    for (unsigned int report = 0u; report < 8u; report += 1u)
    {
        whole += x11_fp3232_whole(&rest, X11_FP3232_ONE / 4);
    }
    cli_check((whole == 2) && (rest == 0), "eight reports of a quarter of a count are two counts");
    whole = x11_fp3232_whole(&rest, (-3 * X11_FP3232_ONE) / 2) + x11_fp3232_whole(&rest, -X11_FP3232_ONE / 2);
    cli_check((whole == -2) && (rest == 0), "the parts of a motion back add up too");
    cli_check(!x11_xi_raw_axis(&event, 40u, 0, &value), "an axis past the mask");
    event.record_length = 60u;
    cli_check(!x11_xi_raw_axis(&event, 2u, 0, &value), "a record that ends before the value");
    event.record_length = 34u;
    cli_check(!x11_xi_raw_axis(&event, 0u, 0, &value), "a record that ends before the mask");
    event.code = X11_EXPOSE;
    cli_check(!x11_xi_raw_axis(&event, 0u, 0, &value), "another event has no axis");
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_events(void)
{
#if defined(__linux__)
    joined();
    unsigned char fields[28] = {0u};
    put32_at(fields, FIRST_ID);
    put32_at(fields + 4, 0x77u);
    put32_at(fields + 8, SECOND_ID);
    put16_at(fields + 12, 100u);
    put16_at(fields + 16, 0xffffu);
    put16_at(fields + 18, 50u);
    X11Event event;
    event_served(X11_MOTION_NOTIFY, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.code == X11_MOTION_NOTIFY) && (event.time == FIRST_ID) &&
                  (event.window == SECOND_ID) && (event.root_x == -1) && (event.root_y == 50),
              "a motion gives its time and its place");
    event_served(X11_FOCUS_IN, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.window == FIRST_ID) && (event.mode == 0x77u), "a focus");
    event_served(X11_EXPOSE, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.window == FIRST_ID) && (event.x == 0x77) &&
                  (event.count == 100u),
              "an exposure");
    event_served(X11_MAP_NOTIFY, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.window == FIRST_ID), "a map");
    event_served(X11_CONFIGURE_NOTIFY, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.x == 100) && (event.width == 0xffffu) && (event.height == 50u),
              "a configure");
    event_served(X11_PROPERTY_NOTIFY, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.atom == 0x77u) && (event.state == 100u), "a property");
    // the top bit is that of an event that SendEvent made
    event_served(X11_CLIENT_MESSAGE | 0x80u, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.code == X11_CLIENT_MESSAGE) && (event.format == 32u) &&
                  (event.atom == 0x77u) && (event.data[0] == SECOND_ID),
              "a message");
    event_served(X11_KEYMAP_NOTIFY, fields);
    cli_check(x11_wire_next(&s_wire, &event) && (event.code == X11_KEYMAP_NOTIFY),
              "an event with no fields of its own");
    // a map of the keys that changed takes away the one that the client has, and a map of the buttons does not
    s_wire.keys.loaded = 1;
    unsigned char mapping[28] = {2u};
    event_served(X11_MAPPING_NOTIFY, mapping);
    cli_check((x11_wire_pending(&s_wire) == 0u) && s_wire.keys.loaded, "a map of the buttons keeps the keys");
    mapping[0] = 1u;
    event_served(X11_MAPPING_NOTIFY, mapping);
    cli_check((x11_wire_pending(&s_wire) == 0u) && !s_wire.keys.loaded, "a map of the keys takes them away");
    // an event with a tail longer than a record keeps the start of it
    unsigned char tail[400] = {42u};
    put32_at(fields, 100u);
    put16_at(fields + 4, X11_XI_RAW_MOTION);
    event_served(X11_GENERIC_EVENT, fields);
    served(tail, 400u);
    cli_check(x11_wire_next(&s_wire, &event) && (event.evtype == X11_XI_RAW_MOTION) && (event.extension == 32u) &&
                  (event.body_length == (X11_EVENT_BYTES - 32u)) && (event.body[0] == 42u),
              "a generic event");
    // an error and an answer that no call waits for
    refused();
    static const unsigned char s_none[24] = {0u};
    answered(2u, 0u, s_none, tail, 8u);
    cli_check((x11_wire_pending(&s_wire) == 0u) && (x11_wire_errors(&s_wire) == 1ULL), "an error counts");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_event_ring(void)
{
#if defined(__linux__)
    joined();
    // more events than the ring holds, before an answer. The answer still comes, and the rest of the events count
    static unsigned char s_records[(X11_EVENTS + 3u) * 32u];
    for (unsigned int at = 0u; at < (X11_EVENTS + 3u); at += 1u)
    {
        s_records[at * 32u] = X11_MAP_NOTIFY;
        put32_at(s_records + (at * 32u) + 4u, at);
    }
    served(s_records, EMBED_SIZEOF(s_records));
    static const unsigned char s_fields[24] = {0u};
    answered(1u, 0u, s_fields, EMBED_NULL, 0u);
    cli_check(x11_wire_sync(&s_wire), "an answer comes after a full ring");
    cli_check((x11_wire_pending(&s_wire) == X11_EVENTS) && (x11_wire_dropped(&s_wire) == 3ULL), "the ring is full");
    X11Event event;
    int in_order = 1;
    for (unsigned int at = 0u; at < X11_EVENTS; at += 1u)
    {
        in_order = in_order && x11_wire_next(&s_wire, &event) && (event.window == at);
    }
    cli_check(in_order, "the events come in their order");
    // an answer longer than the buffer of what came, which no call waits for
    static unsigned char s_long[X11_IN_BYTES + 4096u];
    answered(1u, 0u, s_fields, s_long, EMBED_SIZEOF(s_long));
    cli_check(x11_wire_pending(&s_wire) == 0u, "a long answer passes over");
    // the sequence of the wire has 16 bits, and the client counts on past them
    s_wire.sent = 0xffffULL;
    s_wire.read = 0xffffULL;
    answered(1u, 0u, s_fields, EMBED_NULL, 0u);
    cli_check(x11_wire_sync(&s_wire) && (s_wire.read == 0x10000ULL), "the sequence goes past 16 bits");
    // a sequence past the awaited one says that the answer does not come
    answered(2u, 0u, s_fields, EMBED_NULL, 0u);
    cli_check(!x11_wire_sync(&s_wire), "a later answer ends the wait");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_broken(void)
{
#if defined(__linux__)
    joined();
    // the server sends an error to each call, and each call gives its none
    static const char s_name[] = "NAME";
    refused();
    cli_check(x11_get_selection_owner(&s_wire, 1u) == X11_NONE, "an error gives no owner");
    // the server goes while a call waits
    (void)kernel_shutdown(s_server, 1);
    cli_check(x11_intern_atom(&s_wire, s_name, 0) == X11_NONE, "a server that goes gives no atom");
    cli_check(x11_wire_broken(&s_wire), "the connection is broken");
    cli_check(unanswered_each() == ANSWERED_CALLS, "each call gives its none after that");
    X11Event event;
    cli_check(!x11_wire_next(&s_wire, &event) && (x11_wire_pending(&s_wire) == 0u), "no event comes");
    embed_u32 sym = 1u;
    char text[4];
    cli_check((x11_key_lookup(&s_wire, 10u, 0u, &sym, text, 4u) == 0u) && (sym == X11_NO_SYMBOL),
              "no key has a symbol");
    looked();
    // no request goes to a broken connection
    s_wire.out_used = 0u;
    x11_create_window(&s_wire, &(X11WindowCfg){.window = FIRST_ID, .attributes = s_every_value});
    x11_change_attributes(&s_wire, FIRST_ID, &s_every_value);
    x11_destroy_window(&s_wire, FIRST_ID);
    x11_configure_window(&s_wire, FIRST_ID, 0xffffu, 0, 0, 1u, 1u);
    x11_change_property(&s_wire, FIRST_ID, 1u, 1u, 8u, s_name, 4ULL);
    x11_client_message(&s_wire, FIRST_ID, 0u, FIRST_ID, 1u, (const embed_u32[5]){0u});
    x11_send_event(&s_wire, FIRST_ID, 0u, (const unsigned char[32]){0u});
    x11_ungrab_pointer(&s_wire);
    x11_warp_pointer(&s_wire, FIRST_ID, 0, 0);
    x11_create_pixmap(&s_wire, FIRST_ID, FIRST_ID, 24u, 1u, 1u);
    x11_free_pixmap(&s_wire, FIRST_ID);
    x11_create_gc(&s_wire, FIRST_ID, FIRST_ID);
    x11_change_gc_foreground(&s_wire, FIRST_ID, 0u);
    x11_clear_area(&s_wire, FIRST_ID, 0, 0, 1u, 1u);
    x11_copy_area(&s_wire, &(X11AreaCfg){.src = FIRST_ID});
    x11_poly_fill_rectangle(&s_wire, FIRST_ID, FIRST_ID, &(X11Rectangle){0, 0, 1u, 1u}, 1u);
    x11_put_bitmap_cleared(&s_wire, FIRST_ID, FIRST_ID, 1u, 1u);
    image_put(24u, 1u, 1u);
    x11_create_colormap(&s_wire, FIRST_ID, FIRST_ID, 1u);
    x11_create_cursor(&s_wire, FIRST_ID, FIRST_ID, FIRST_ID);
    x11_render_picture(&s_wire, EXTENSION, FIRST_ID, FIRST_ID, 1u);
    x11_render_picture_free(&s_wire, EXTENSION, FIRST_ID);
    x11_render_cursor(&s_wire, EXTENSION, FIRST_ID, FIRST_ID, 0u, 0u);
    x11_xi_select_events(&s_wire, EXTENSION, FIRST_ID, 1u, 0u);
    x11_shape_cleared(&s_wire, EXTENSION, FIRST_ID, 0u);
    x11_shape_rectangles(&s_wire, EXTENSION, FIRST_ID, 0u, 0u, EMBED_NULL, 0u);
    x11_shape_removed(&s_wire, EXTENSION, FIRST_ID, 0u);
    cli_check(s_wire.out_used == 0u, "a broken connection takes no request");
    parted();
    // each call that waits sends its request, and the end of the server is its answer
    for (unsigned int at = 0u; at < 2u; at += 1u)
    {
        joined();
        (void)kernel_shutdown(s_server, 1);
        s_wire.max_request = (at == 0u) ? 0xffffu : 1u;
        cli_check(unanswered_each() == ANSWERED_CALLS, "no answer of a server that went");
        parted();
    }
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_keys(void)
{
#if defined(__linux__)
    joined();
    // the symbols of the keycodes 8 to 15, four each: a letter, a digit, a key of the keypad and the modifiers
    static const embed_u32 s_symbols[8][4] = {{'a', 0u, 0u, 0u},     {'2', '@', 0xa4u, 0u},  {0xff9cu, 0xffb1u, 0u, 0u},
                                              {0xffe5u, 0u, 0u, 0u}, {0xff7fu, 0u, 0u, 0u},  {0xff7eu, 0u, 0u, 0u},
                                              {0x6c6u, 0u, 0u, 0u},  {0xffffffu, 0u, 0u, 0u}};
    unsigned char symbols[128];
    for (unsigned int at = 0u; at < 32u; at += 1u)
    {
        put32_at(symbols + (4u * at), s_symbols[at / 4u][at % 4u]);
    }
    // one key for each modifier: Lock has 11, Mod2 has 12 and Mod5 has 13
    static const unsigned char s_modifiers[8] = {0u, 11u, 0u, 0u, 12u, 0u, 0u, 13u};
    static const unsigned char s_fields[24] = {0u};
    answered(1u, 4u, s_fields, symbols, 128u);
    answered(2u, 1u, s_fields, s_modifiers, 8u);
    embed_u32 sym = 0u;
    char text[4] = {0};
    cli_check((x11_key_lookup(&s_wire, 8u, 0u, &sym, text, 4u) == 1u) && (sym == 'a') && (text[0] == 'a'),
              "a letter with the map of the server");
    looked();
    const X11Keys *const keys = &s_wire.keys;
    cli_check((keys->num_lock == (1u << 4u)) && (keys->mode_switch == (1u << 7u)) && (keys->lock_meaning == 0xffe5u),
              "the meanings of the modifiers");
    (void)x11_key_lookup(&s_wire, 8u, X11_SHIFT_MASK, &sym, text, 4u);
    cli_check(sym == 'A', "Shift gives the upper case");
    (void)x11_key_lookup(&s_wire, 8u, X11_LOCK_MASK, &sym, text, 4u);
    cli_check(sym == 'A', "Caps Lock gives the upper case");
    (void)x11_key_lookup(&s_wire, 9u, X11_LOCK_MASK, &sym, text, 4u);
    cli_check(sym == '2', "Caps Lock leaves a digit");
    (void)x11_key_lookup(&s_wire, 9u, X11_LOCK_MASK | X11_SHIFT_MASK, &sym, text, 4u);
    cli_check(sym == '@', "Shift with Caps Lock gives the second symbol");
    (void)x11_key_lookup(&s_wire, 9u, 1u << 7u, &sym, text, 4u);
    cli_check(sym == 0xa4u, "Mode switch gives the third symbol");
    (void)x11_key_lookup(&s_wire, 10u, 1u << 4u, &sym, text, 4u);
    cli_check((sym == 0xffb1u) && (text[0] == '1'), "Num Lock gives the digit of the keypad");
    (void)x11_key_lookup(&s_wire, 10u, (1u << 4u) | X11_SHIFT_MASK, &sym, text, 4u);
    cli_check(sym == 0xff9cu, "Shift takes Num Lock away");
    (void)x11_key_lookup(&s_wire, 14u, X11_SHIFT_MASK, &sym, text, 4u);
    cli_check(sym == 0x6e6u, "a letter of Cyrillic has its upper case");
    cli_check((x11_key_lookup(&s_wire, 15u, 0u, &sym, text, 4u) == 0u) && (sym == X11_NO_SYMBOL), "a key of no symbol");
    cli_check((x11_key_lookup(&s_wire, 200u, 0u, &sym, text, 4u) == 0u) && (sym == X11_NO_SYMBOL),
              "a key past the keyboard");
    cli_check(x11_key_lookup(&s_wire, 8u, 0u, &sym, text, 0u) == 0u, "a text with no room");
    // Shift Lock in the place of Caps Lock
    s_wire.keys.lock_meaning = 0xffe6u;
    (void)x11_key_lookup(&s_wire, 9u, X11_LOCK_MASK, &sym, text, 4u);
    cli_check(sym == '@', "Shift Lock gives the second symbol");
    (void)x11_key_lookup(&s_wire, 10u, (1u << 4u) | X11_LOCK_MASK, &sym, text, 4u);
    cli_check(sym == 0xff9cu, "Shift Lock takes Num Lock away");
    parted();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_control(void)
{
#if defined(__linux__)
    // what Control makes of a symbol of Latin-1 and of the keypad
    static const struct
    {
        embed_u32 sym;
        int text;
    } s_rows[] = {{'c', 3},        {' ', 0},        {'2', 0},      {'3', 0x1b},   {'8', 0x7f},   {'/', 0x1f},
                  {'0', '0'},      {'9', '9'},      {0xff08u, 8},  {0xff0du, 13}, {0xff1bu, 27}, {0xff80u, 0},
                  {0xffb5u, 0x1d}, {0xffffu, 0x7f}, {0xff50u, -1}, {0x6c6u, -1}};
    static X11Keys s_keys;
    s_keys = (X11Keys){.loaded = 1, .min_keycode = 8u, .max_keycode = 8u, .keysyms_per = 1u};
    for (unsigned int at = 0u; at < (EMBED_SIZEOF(s_rows) / EMBED_SIZEOF(s_rows[0])); at += 1u)
    {
        s_keys.keysyms[0] = s_rows[at].sym;
        embed_u32 sym = 0u;
        char text[2] = {0};
        const unsigned int bytes = x11_keys_lookup(&s_keys, 8u, X11_CONTROL_MASK, &sym, text, 2u);
        cli_check((sym == s_rows[at].sym) && (bytes == ((s_rows[at].text < 0) ? 0u : 1u)) &&
                      ((bytes == 0u) || (text[0] == (char)s_rows[at].text)),
                  "the text of a key with Control");
    }
    // the cases of a symbol: sharp s, a letter of Unicode, one of Latin-1 by its code point, and a symbol of none
    embed_u32 lower = 0u;
    embed_u32 upper = 0u;
    x11_keysym_case(0xdfu, &lower, &upper);
    cli_check((lower == 0xdfu) && (upper == 0x1001e9eu), "sharp s");
    x11_keysym_case(0x1000431u, &lower, &upper);
    cli_check((lower == 0x1000431u) && (upper == 0x1000411u), "a letter by its code point");
    x11_keysym_case(0xffu, &lower, &upper);
    cli_check((lower == 0xffu) && (upper == 0x13beu), "the upper case of y with a diaeresis is past Latin-1");
    x11_keysym_case(0xff0du, &lower, &upper);
    cli_check((lower == 0xff0du) && (upper == 0xff0du), "a key of a function has no case");
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

void test_x11_wire_open(void)
{
#if defined(__linux__)
    char folder[PATH_MAX_LEN];
    char path[PATH_MAX_LEN];
    char named[PATH_MAX_LEN];
    char auth[PATH_MAX_LEN];
    cli_check_folder("x11_wire", folder);
    joined_text(path, folder, "/server");
    joined_text(auth, folder, "/authority");
    auth_written(auth);
    (void)kernel_setenv("XAUTHORITY", auth);
    KernelAddressLocal local = {.sun_family = KERNEL_AF_UNIX};
    cli_check(CLI_UNITY_LENGTH(path) < EMBED_SIZEOF(local.sun_path), "the name of the socket has room");
    memor.cpy(&(MemoriaCfg){.dst = local.sun_path, .src = path, .bytes = CLI_UNITY_LENGTH(path)});
    s_listener.listener = kernel_socket(KERNEL_AF_UNIX, KERNEL_SOCK_STREAM, 0);
    cli_check((kernel_bind(s_listener.listener, &local, EMBED_SIZEOF(local)) == 0) &&
                  (kernel_listen(s_listener.listener, 4) == 0),
              "the server listens");
    unsigned char setup[512];
    const unsigned int bytes = setup_made(setup);
    X11Wire *wire = opened(path, setup, bytes);
    cli_check(wire != EMBED_NULL, "the path of a socket opens");
    if (wire != EMBED_NULL)
    {
        const X11Screen *const screen = x11_wire_screen(wire);
        cli_check((screen->root == 0x50u) && (screen->width == 1920u) && (screen->visual_32 == 0x60u),
                  "the first screen");
        cli_check((s_listener.came[0] == 0x6cu) && (get16_at(s_listener.came + 6) == X11_COOKIE_NAME_BYTES) &&
                      (get16_at(s_listener.came + 8) == 16u) && (s_listener.came[32] == '0'),
                  "the setup has the cookie of the file");
        closed(wire);
    }
    // the screen after a dot at the end of the path
    joined_text(named, "unix:", path);
    joined_text(named + CLI_UNITY_LENGTH(named), ".1", "");
    wire = opened(named, setup, bytes);
    cli_check((wire != EMBED_NULL) && (x11_wire_screen(wire)->root == 0x51u), "the second screen");
    if (wire != EMBED_NULL)
    {
        closed(wire);
    }
    // a screen that the server does not have, and a setup that ends early at each of its parts
    joined_text(named, path, ".7");
    cli_check(opened(named, setup, bytes) == EMBED_NULL, "a screen that is not there");
    static const unsigned int s_ends[6] = {8u, 40u, 48u, 56u, 96u, 104u};
    for (unsigned int at = 0u; at < 6u; at += 1u)
    {
        put16_at(setup + 6, (s_ends[at] - 8u) / 4u);
        cli_check(opened(path, setup, s_ends[at]) == EMBED_NULL, "a setup that ends early");
    }
    (void)setup_made(setup);
    setup[0] = 0u;
    cli_check(opened(path, setup, bytes) == EMBED_NULL, "a server that refuses");
    (void)kernel_close(s_listener.listener);
    cli_check(x11_wire_open() == EMBED_NULL, "a server that went");
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}

#if defined(__linux__)
// The port of the display 59000, and the server that closes each connection to it. A network can drop a connection to
// a closed port and give no refusal. The mirrored network of WSL does so, and the client then waits until the kernel
// gives up. Thus the suite has a server of its own at the port. `ends` are its sockets, one of each family, and -1 for
// a family that the host does not have. A connection of such a family ends at once
#define CLOSER_PORT (6000u + 59000u)

typedef struct
{
    int ends[2];
    int stops;
    int done;
} Closer;

static Closer s_closer;
static Thread s_closer_thread;

static void closer_run(void *context)
{
    Closer *const closer = (Closer *)context;
    while (__atomic_load_n(&closer->stops, __ATOMIC_ACQUIRE) == 0)
    {
        // the kernel passes over an end of -1
        KernelWait waits[2] = {{closer->ends[0], KERNEL_POLLIN, 0}, {closer->ends[1], KERNEL_POLLIN, 0}};
        (void)kernel_poll(waits, 2u, 5);
        for (unsigned int at = 0u; at < 2u; at += 1u)
        {
            if ((waits[at].revents & KERNEL_POLLIN) != 0)
            {
                (void)kernel_close(kernel_accept(closer->ends[at], EMBED_NULL, EMBED_NULL));
            }
        }
    }
    __atomic_store_n(&closer->done, 1, __ATOMIC_RELEASE);
}

// a server at `address` of `family`: its socket, or -1
static int closer_end(int family, const void *address, kernel_socklen length)
{
    const int end = kernel_socket(family, KERNEL_SOCK_STREAM, 0);
    const int on = 1;
    if (end < 0)
    {
        return -1;
    }
    (void)kernel_setsockopt(end, KERNEL_SOL_SOCKET, KERNEL_SO_REUSEADDR, &on, EMBED_SIZEOF(on));
    if ((kernel_bind(end, address, length) != 0) || (kernel_listen(end, 16) != 0))
    {
        (void)kernel_close(end);
        return -1;
    }
    return end;
}

static void closer_begun(void)
{
    KernelAddressIp four = {.sin_family = KERNEL_AF_INET, .sin_port = kernel_htons((unsigned short)CLOSER_PORT)};
    four.sin_addr.s_addr = kernel_htonl(0x7f000001u);
    KernelAddressIp6 six = {.sin6_family = KERNEL_AF_INET6, .sin6_port = kernel_htons((unsigned short)CLOSER_PORT)};
    six.sin6_addr[15] = 1u;
    s_closer = (Closer){.ends = {closer_end(KERNEL_AF_INET, &four, EMBED_SIZEOF(four)),
                                 closer_end(KERNEL_AF_INET6, &six, EMBED_SIZEOF(six))}};
    cli_check(s_closer.ends[0] >= 0, "the server of the port listens");
    s_closer_thread = (Thread){.run = closer_run, .context = &s_closer};
    cli_check(EMBED_CALL(thread_internal.thread_start, ThreadCtx, .thread = &s_closer_thread), "the server starts");
}

static void closer_ended(void)
{
    __atomic_store_n(&s_closer.stops, 1, __ATOMIC_RELEASE);
    while (__atomic_load_n(&s_closer.done, __ATOMIC_ACQUIRE) == 0)
    {
        (void)kernel_poll(EMBED_NULL, 0u, 1);
    }
    for (unsigned int at = 0u; at < 2u; at += 1u)
    {
        if (s_closer.ends[at] >= 0)
        {
            (void)kernel_close(s_closer.ends[at]);
        }
    }
}
#endif

void test_x11_wire_display_names(void)
{
#if defined(__linux__)
    // No display answers at these. A name with no display in it opens no socket, and the others are the loopback alone
    static const char *const s_names[] = {"",
                                          "none",
                                          "/no/such/socket",
                                          "/no/such/socket.1",
                                          "unix:/no/such/socket",
                                          ":x",
                                          ":",
                                          ":0x",
                                          ":0.x",
                                          ":99999999999",
                                          "a-protocol-of-many-letters/host:0",
                                          "odd/:59000",
                                          "odd/127.0.0.1:59000",
                                          "unix/:59000",
                                          ":59000",
                                          "tcp/127.0.0.1:59000",
                                          "inet/127.0.0.1:59000",
                                          "inet6/[::1]:59000",
                                          "[0::1]:59000",
                                          "[0:0:0:0:0:0:0:1]:59000",
                                          "[::ffff:127.0.0.1]:59000",
                                          "[::FFFF:7f00:1]:59000"};
    closer_begun();
    for (unsigned int at = 0u; at < (EMBED_SIZEOF(s_names) / EMBED_SIZEOF(s_names[0])); at += 1u)
    {
        (void)kernel_setenv("DISPLAY", s_names[at]);
        cli_check(x11_wire_open() == EMBED_NULL, s_names[at]);
    }
    closer_ended();
#else
    cli_check(1, "the client is a part of Linux");
#endif
    window_checks_ended();
}
