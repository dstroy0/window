// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_wire.c: the wire of the Wayland protocol over the compositor's socket. The records of the connections are
// this file's own. A program holds one or two at once: the window's, and a short one that reads the outputs
#if defined(__linux__)
#include "wayland_wire.h"
#include "../../../window/text_room.h"
#include "memoria_operor/memoria_operor.h"
#include "platform/posix/posix_kernel.h"

struct WaylandWire
{
    int taken;
    int descriptor;
    int broken;
    // the object and the code of the protocol error that broke the connection
    WaylandId error_object;
    embed_u32 error_code;
    // the bytes to send, the place of the request begun last, and the descriptors to send with them
    unsigned char out[WAYLAND_OUT_BYTES];
    unsigned int out_used;
    unsigned int request_at;
    int out_fds[WAYLAND_FDS];
    unsigned int out_fd_count;
    // The bytes read, words of the host from the place `in_at` to `in_end`. The buffer is words. Thus each event's
    // arguments lie on their own alignment
    embed_u32 in[WAYLAND_IN_BYTES / 4u];
    unsigned int in_at;
    unsigned int in_end;
    // the descriptors read, in the order that they came, from `fd_first` for `fd_count`
    int in_fds[WAYLAND_FDS];
    unsigned int fd_first;
    unsigned int fd_count;
    // the next id never used, and the ids that the compositor freed, from delete_id
    WaylandId next_id;
    WaylandId free_ids[WAYLAND_FREE_IDS];
    unsigned int free_count;
};

static WaylandWire s_wires[WAYLAND_WIRES];

// the first id of the client's range, after the display's
#define WAYLAND_FIRST_ID 2u
// the last id of the client's range: the compositor's ids start at 0xff000000
#define WAYLAND_LAST_ID 0xfeffffffu

// the bytes of `text` up to its end, at most `max`
static unsigned int wayland_length(const char *text, unsigned int max)
{
    unsigned int length = 0u;
    while ((length < max) && (text[length] != '\0'))
    {
        length += 1u;
    }
    return length;
}

// `count` bytes of `bytes` appended to `line` of `capacity` bytes at `*at`. 0 where they do not fit with an end
static int wayland_append(char *line, unsigned int capacity, unsigned int *at, const char *bytes, unsigned int count)
{
    if ((*at + count + 1u) > capacity)
    {
        return 0;
    }
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = line + *at, .src = bytes, .bytes = count);
    *at += count;
    line[*at] = '\0';
    return 1;
}

// the descriptor of WAYLAND_SOCKET, a decimal number, or -1 where it names none
static int wayland_socket_given(void)
{
    const char *const given = kernel_getenv("WAYLAND_SOCKET");
    if ((given == EMBED_NULL) || (given[0] == '\0'))
    {
        return -1;
    }
    int descriptor = 0;
    for (unsigned int at = 0u; given[at] != '\0'; at += 1u)
    {
        if ((given[at] < '0') || (given[at] > '9') || (descriptor > 100000))
        {
            return -1;
        }
        descriptor = (descriptor * 10) + (given[at] - '0');
    }
    return descriptor;
}

// the socket of the compositor connected: WAYLAND_DISPLAY in XDG_RUNTIME_DIR, or a whole path. -1 where none answers
static int wayland_socket_opened(void)
{
    const char *name = kernel_getenv("WAYLAND_DISPLAY");
    name = ((name == EMBED_NULL) || (name[0] == '\0')) ? "wayland-0" : name;
    KernelAddressLocal local;
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &local, .val = 0, .bytes = EMBED_SIZEOF(local));
    unsigned int at = 0u;
    const unsigned int capacity = EMBED_SIZEOF(local.sun_path);
    int fits = 1;
    if (name[0] != '/')
    {
        const char *const runtime = kernel_getenv("XDG_RUNTIME_DIR");
        if ((runtime == EMBED_NULL) || (runtime[0] == '\0'))
        {
            return -1;
        }
        fits = wayland_append(local.sun_path, capacity, &at, runtime, wayland_length(runtime, capacity)) &&
               wayland_append(local.sun_path, capacity, &at, "/", 1u);
    }
    fits = fits && wayland_append(local.sun_path, capacity, &at, name, wayland_length(name, capacity));
    if (!fits)
    {
        return -1;
    }
    local.sun_family = KERNEL_AF_UNIX;
    const int descriptor = kernel_socket(KERNEL_AF_UNIX, KERNEL_SOCK_STREAM | KERNEL_SOCK_CLOEXEC, 0);
    if (descriptor < 0)
    {
        return -1;
    }
    if (kernel_connect(descriptor, &local, EMBED_SIZEOF(local)) != 0)
    {
        (void)kernel_close(descriptor);
        return -1;
    }
    return descriptor;
}

WaylandWire *wayland_wire_open(void)
{
    WaylandWire *wire = EMBED_NULL;
    for (unsigned int at = 0u; (wire == EMBED_NULL) && (at < WAYLAND_WIRES); at += 1u)
    {
        wire = s_wires[at].taken ? EMBED_NULL : &s_wires[at];
    }
    if (wire == EMBED_NULL)
    {
        return EMBED_NULL;
    }
    int descriptor = wayland_socket_given();
    descriptor = (descriptor >= 0) ? descriptor : wayland_socket_opened();
    if (descriptor < 0)
    {
        return EMBED_NULL;
    }
    EMBED_CALL(memor.set, MemoriaCfg, .dst = wire, .val = 0, .bytes = EMBED_SIZEOF(*wire));
    wire->taken = 1;
    wire->descriptor = descriptor;
    wire->next_id = WAYLAND_FIRST_ID;
    return wire;
}

void wayland_wire_close(WaylandWire *wire)
{
    if (wire == EMBED_NULL)
    {
        return;
    }
    (void)kernel_close(wire->descriptor);
    while (wire->fd_count > 0u)
    {
        (void)kernel_close(wayland_wire_fd(wire));
    }
    wire->taken = 0;
}

int wayland_wire_descriptor(const WaylandWire *wire)
{
    return wire->descriptor;
}

int wayland_wire_broken(const WaylandWire *wire)
{
    return wire->broken;
}

void wayland_wire_error(const WaylandWire *wire, WaylandId *object, embed_u32 *code)
{
    *object = wire->error_object;
    *code = wire->error_code;
}

WaylandId wayland_wire_id(WaylandWire *wire)
{
    if (wire->free_count > 0u)
    {
        wire->free_count -= 1u;
        return wire->free_ids[wire->free_count];
    }
    if (wire->next_id > WAYLAND_LAST_ID)
    {
        return 0u;
    }
    const WaylandId made = wire->next_id;
    wire->next_id += 1u;
    return made;
}

int wayland_wire_flush(WaylandWire *wire)
{
    if (wire->broken)
    {
        return 0;
    }
    unsigned int sent = 0u;
    while (sent < wire->out_used)
    {
        // the descriptors go with the first bytes that leave, and the compositor takes them with the message that
        // holds them
        const kernel_ssize wrote = kernel_send_descriptors(wire->descriptor, wire->out + sent, wire->out_used - sent,
                                                           wire->out_fds, (sent == 0u) ? wire->out_fd_count : 0u, 0);
        if (wrote <= 0)
        {
            wire->broken = 1;
            return 0;
        }
        // Explicit cast takes the count of the bytes sent, which is positive and at most the bytes given
        sent += (unsigned int)wrote;
    }
    wire->out_used = 0u;
    wire->out_fd_count = 0u;
    return 1;
}

int wayland_request(WaylandWire *wire, WaylandId object, unsigned int opcode)
{
    if (wire->broken)
    {
        return 0;
    }
    if (((wire->out_used + WAYLAND_MESSAGE_MAX) > WAYLAND_OUT_BYTES) || (wire->out_fd_count >= WAYLAND_FDS))
    {
        if (!wayland_wire_flush(wire))
        {
            return 0;
        }
    }
    wire->request_at = wire->out_used;
    wayland_put_u32(wire, object);
    // the size goes in at the request's end
    wayland_put_u32(wire, opcode & 0xffffu);
    return 1;
}

void wayland_put_u32(WaylandWire *wire, embed_u32 value)
{
    if ((wire->out_used + 4u) > WAYLAND_OUT_BYTES)
    {
        return;
    }
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = wire->out + wire->out_used, .src = &value, .bytes = 4u);
    wire->out_used += 4u;
}

void wayland_put_i32(WaylandWire *wire, embed_i32 value)
{
    // Explicit cast writes the word of the two's complement, as the wire carries an int
    wayland_put_u32(wire, (embed_u32)value);
}

void wayland_put_array(WaylandWire *wire, const void *bytes, unsigned int count)
{
    const unsigned int padded = (count + 3u) & ~3u;
    if ((wire->out_used + 4u + padded) > WAYLAND_OUT_BYTES)
    {
        return;
    }
    wayland_put_u32(wire, count);
    EMBED_CALL(memor.set, MemoriaCfg, .dst = wire->out + wire->out_used, .val = 0, .bytes = padded);
    if (count > 0u)
    {
        EMBED_CALL(memor.cpy, MemoriaCfg, .dst = wire->out + wire->out_used, .src = bytes, .bytes = count);
    }
    wire->out_used += padded;
}

void wayland_put_string(WaylandWire *wire, const char *text)
{
    if (text == EMBED_NULL)
    {
        wayland_put_u32(wire, 0u);
        return;
    }
    // The length counts the end, and the end is among the bytes. A text past the room ends after its last whole
    // character, as a compositor can end the connection over a text that is no UTF-8. The room fits an unsigned int
    const unsigned int length =
        (unsigned int)EMBED_CALL(window_text_room.fits, TextRoomCfg, .text = text, .room = WAYLAND_MESSAGE_MAX - 16u);
    const unsigned int padded = (length + 1u + 3u) & ~3u;
    if ((wire->out_used + 4u + padded) > WAYLAND_OUT_BYTES)
    {
        return;
    }
    wayland_put_u32(wire, length + 1u);
    EMBED_CALL(memor.set, MemoriaCfg, .dst = wire->out + wire->out_used, .val = 0, .bytes = padded);
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = wire->out + wire->out_used, .src = text, .bytes = length);
    wire->out_used += padded;
}

void wayland_put_fd(WaylandWire *wire, int descriptor)
{
    if (wire->out_fd_count < WAYLAND_FDS)
    {
        wire->out_fds[wire->out_fd_count] = descriptor;
        wire->out_fd_count += 1u;
    }
}

void wayland_request_end(WaylandWire *wire)
{
    const unsigned int size = wire->out_used - wire->request_at;
    embed_u32 word = 0u;
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = &word, .src = wire->out + wire->request_at + 4u, .bytes = 4u);
    word = (word & 0xffffu) | ((embed_u32)size << 16u);
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = wire->out + wire->request_at + 4u, .src = &word, .bytes = 4u);
}

int wayland_wire_read(WaylandWire *wire)
{
    if (wire->broken)
    {
        return 0;
    }
    // the bytes not yet taken moved to the buffer's start: the read then has the rest of the room
    if (wire->in_at > 0u)
    {
        const unsigned int left = wire->in_end - wire->in_at;
        unsigned char *const bytes = (unsigned char *)wire->in;
        for (unsigned int at = 0u; at < left; at += 1u)
        {
            bytes[at] = bytes[wire->in_at + at];
        }
        wire->in_at = 0u;
        wire->in_end = left;
    }
    if (wire->in_end >= WAYLAND_IN_BYTES)
    {
        wire->broken = 1;
        return 0;
    }
    int fds[WAYLAND_FDS];
    unsigned int received = 0u;
    const kernel_ssize got = kernel_receive_descriptors(wire->descriptor, (unsigned char *)wire->in + wire->in_end,
                                                        WAYLAND_IN_BYTES - wire->in_end, fds, WAYLAND_FDS, &received);
    for (unsigned int at = 0u; at < received; at += 1u)
    {
        if (wire->fd_count < WAYLAND_FDS)
        {
            wire->in_fds[(wire->fd_first + wire->fd_count) % WAYLAND_FDS] = fds[at];
            wire->fd_count += 1u;
        }
        else
        {
            (void)kernel_close(fds[at]);
        }
    }
    if (got <= 0)
    {
        wire->broken = 1;
        return 0;
    }
    // Explicit cast takes the count of the bytes read, which is positive and at most the room given
    wire->in_end += (unsigned int)got;
    return 1;
}

int wayland_wire_fd(WaylandWire *wire)
{
    if (wire->fd_count == 0u)
    {
        return -1;
    }
    const int descriptor = wire->in_fds[wire->fd_first];
    wire->fd_first = (wire->fd_first + 1u) % WAYLAND_FDS;
    wire->fd_count -= 1u;
    return descriptor;
}

// An event of wl_display handled: an error breaks the connection, and delete_id frees its id. A frame callback's id
// comes back each frame. Thus the freed ids go round, and the wire never gives again an id past the pool's room
static void wayland_display_event(WaylandWire *wire, WaylandEvent *event)
{
    if (event->opcode == WL_DISPLAY_ERROR)
    {
        wire->error_object = wayland_take_u32(event);
        wire->error_code = wayland_take_u32(event);
        wire->broken = 1;
        return;
    }
    if (event->opcode == WL_DISPLAY_DELETE_ID)
    {
        const WaylandId freed = wayland_take_u32(event);
        if ((freed >= WAYLAND_FIRST_ID) && (freed <= WAYLAND_LAST_ID) && (wire->free_count < WAYLAND_FREE_IDS))
        {
            wire->free_ids[wire->free_count] = freed;
            wire->free_count += 1u;
        }
    }
}

int wayland_wire_next(WaylandWire *wire, WaylandEvent *event)
{
    while ((wire->in_end - wire->in_at) >= 8u)
    {
        const unsigned char *const head = (const unsigned char *)wire->in + wire->in_at;
        embed_u32 words[2];
        EMBED_CALL(memor.cpy, MemoriaCfg, .dst = words, .src = head, .bytes = 8u);
        const unsigned int size = words[1] >> 16u;
        if ((size < 8u) || ((size & 3u) != 0u))
        {
            // a size of no message: the stream lost its place, and nothing after it reads
            wire->broken = 1;
            return 0;
        }
        if ((wire->in_end - wire->in_at) < size)
        {
            return 0;
        }
        event->object = words[0];
        event->opcode = words[1] & 0xffffu;
        event->body = head + 8;
        event->bytes = size - 8u;
        event->at = 0u;
        wire->in_at += size;
        if (event->object == WAYLAND_DISPLAY_ID)
        {
            wayland_display_event(wire, event);
            if (event->opcode != WL_DISPLAY_DELETE_ID)
            {
                continue;
            }
            // the caller reads the id too, from the start of the arguments
            event->at = 0u;
        }
        return 1;
    }
    return 0;
}

embed_u32 wayland_take_u32(WaylandEvent *event)
{
    if ((event->at + 4u) > event->bytes)
    {
        event->at = event->bytes;
        return 0u;
    }
    embed_u32 value = 0u;
    EMBED_CALL(memor.cpy, MemoriaCfg, .dst = &value, .src = event->body + event->at, .bytes = 4u);
    event->at += 4u;
    return value;
}

embed_i32 wayland_take_i32(WaylandEvent *event)
{
    // Explicit cast reads the word of the two's complement, as the wire carries an int
    return (embed_i32)wayland_take_u32(event);
}

const unsigned char *wayland_take_array(WaylandEvent *event, unsigned int *length)
{
    const embed_u32 count = wayland_take_u32(event);
    const unsigned int padded = (count + 3u) & ~3u;
    if ((count > event->bytes) || ((event->at + padded) > event->bytes))
    {
        event->at = event->bytes;
        *length = 0u;
        return EMBED_NULL;
    }
    const unsigned char *const bytes = event->body + event->at;
    event->at += padded;
    *length = count;
    return bytes;
}

const char *wayland_take_string(WaylandEvent *event, unsigned int *length)
{
    unsigned int count = 0u;
    const unsigned char *const bytes = wayland_take_array(event, &count);
    // a string's count holds its end, which must be there
    if ((bytes == EMBED_NULL) || (count == 0u) || (bytes[count - 1u] != '\0'))
    {
        *length = 0u;
        return EMBED_NULL;
    }
    *length = count - 1u;
    // Explicit cast reads the bytes of the string as its characters
    return (const char *)bytes;
}

#endif
