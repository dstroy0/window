// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_wire.h: a client of the Wayland protocol's wire, with no C library and no libwayland (wayland_wire.c). The
// protocol is in "Wayland Protocol and Model of Operation", chapter 4 of the Wayland book. The client speaks it over
// the socket of the compositor. A message is words of 32 bits in the order of the host. The id of the object is first,
// then the size in bytes and the opcode in one word, then the arguments. A descriptor goes beside the bytes as a right
// of SCM_RIGHTS.
//
// The client keeps the ids of its objects and the bytes that wait for a send. It also keeps the bytes and the
// descriptors that it read. It handles the events of wl_display itself: an error breaks the connection, and delete_id
// frees the id for the next object. The caller hears of a delete_id too, before the next event. Each other event goes
// to the caller, who reads its arguments in the order of the protocol's XML
#ifndef WAYLAND_WIRE_H
#define WAYLAND_WIRE_H

#include "embed_types.h"

// The connections open at once, the bytes of the two buffers of a connection, and the most descriptors that wait on it.
// A message of the protocol is 4096 bytes at most, as libwayland bounds it
#define WAYLAND_WIRES 2u
#define WAYLAND_OUT_BYTES 65536u
#define WAYLAND_IN_BYTES 65536u
#define WAYLAND_FDS 32u
#define WAYLAND_MESSAGE_MAX 4096u
// The most ids that the client frees and takes again. The frame callbacks come and go each frame, and their ids return
// to the pool
#define WAYLAND_FREE_IDS 256u

// the id of the display, which every connection has from its start
#define WAYLAND_DISPLAY_ID 1u

// the opcodes of wl_display
#define WL_DISPLAY_SYNC 0u
#define WL_DISPLAY_GET_REGISTRY 1u
#define WL_DISPLAY_ERROR 0u
#define WL_DISPLAY_DELETE_ID 1u

typedef embed_u32 WaylandId;
typedef struct WaylandWire WaylandWire;

// One event read: the object that sent it, its opcode, and its arguments' bytes. `at` is the place of the next
// argument that the reader takes
typedef struct
{
    WaylandId object;
    unsigned int opcode;
    const unsigned char *body;
    unsigned int bytes;
    unsigned int at;
} WaylandEvent;

// A connection to the compositor of the environment. It goes to the socket of WAYLAND_SOCKET where that names one, else
// to WAYLAND_DISPLAY in XDG_RUNTIME_DIR. The name is wayland-0 where WAYLAND_DISPLAY has no value, and a whole path
// goes as it is. EMBED_NULL where none answers
WaylandWire *wayland_wire_open(void);
// the connection closed, with every descriptor that waits on it
void wayland_wire_close(WaylandWire *wire);
// the socket's descriptor, for a wait
int wayland_wire_descriptor(const WaylandWire *wire);
// 1 once the compositor sent an error or the socket failed, after which the connection sends nothing
int wayland_wire_broken(const WaylandWire *wire);
// The id of the protocol error that broke the connection, its object and code. 0 for each where none came
void wayland_wire_error(const WaylandWire *wire, WaylandId *object, embed_u32 *code);
// a new id for an object that the client makes: a freed one first, else the next. 0 where the client has no more
WaylandId wayland_wire_id(WaylandWire *wire);

// A request begun on `object` with `opcode`: each put after it adds an argument, and wayland_request_end ends it.
// The answer is 1, or 0 where the connection is broken or the buffer has no room even after a flush
int wayland_request(WaylandWire *wire, WaylandId object, unsigned int opcode);
void wayland_put_u32(WaylandWire *wire, embed_u32 value);
void wayland_put_i32(WaylandWire *wire, embed_i32 value);
// a string with its length, which counts its end. The bytes and the end follow, padded to a word. EMBED_NULL is the
// null string of length 0
void wayland_put_string(WaylandWire *wire, const char *text);
// an array with its length in bytes, then the bytes, padded to a word
void wayland_put_array(WaylandWire *wire, const void *bytes, unsigned int count);
// A descriptor sent beside the request. The connection sends it with the request's bytes at the next flush. The
// caller keeps its descriptor open until that flush, and closes it after, as the compositor holds its own
void wayland_put_fd(WaylandWire *wire, int descriptor);
// the size of the request begun last written into its header
void wayland_request_end(WaylandWire *wire);
// every byte and descriptor not yet sent, sent: 1, or 0 where the socket failed
int wayland_wire_flush(WaylandWire *wire);

// The bytes and the descriptors that wait on the socket read into the buffer, once. The caller calls it where a wait
// finds the socket readable, as the read waits for bytes otherwise. 1, or 0 where the compositor closed or broke it
int wayland_wire_read(WaylandWire *wire);
// The next whole event of the buffer into `event`, past the events of wl_display, which the connection handles. 1,
// or 0 where the buffer holds no whole event. The event's bytes hold until the next read
int wayland_wire_next(WaylandWire *wire, WaylandEvent *event);
// the descriptor that came first of those not yet taken, which the caller then owns. -1 where none waits
int wayland_wire_fd(WaylandWire *wire);

// the next argument of `event` as an unsigned word, a signed word, or a fixed number of 24.8 as its raw word. 0
// where the event has no more words
embed_u32 wayland_take_u32(WaylandEvent *event);
embed_i32 wayland_take_i32(WaylandEvent *event);
// the next argument of `event` as a string: its bytes, ended, and their count without the end in `length`.
// EMBED_NULL for a null string or a string past the event's end
const char *wayland_take_string(WaylandEvent *event, unsigned int *length);
// the next argument of `event` as an array: its bytes and their count in `length`. EMBED_NULL past the event's end
const unsigned char *wayland_take_array(WaylandEvent *event, unsigned int *length);

#endif
