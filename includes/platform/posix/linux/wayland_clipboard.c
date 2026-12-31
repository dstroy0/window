// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// wayland_clipboard.c: the clipboard of the program on Wayland, the selection of wl_data_device. The compositor gives
// it to a client that has a window, thus the window speaks for the program (clipboard_window of posix_systems.h).
//
// Any thread copies and pastes, and the thread of the window alone writes to the connection. A copy goes into pages of
// its own, a record that no thread changes after. The window's thread takes the record and offers it to the compositor.
// A program that pastes gets the content through a pipe, and the loop of the window writes to it as it drains. Thus a
// slow program does not stop the window. A paste from another program asks the window's thread for the content, and
// reads it from a pipe on the thread that pastes
#if defined(__linux__)
#include "base/job_ring/job_ring.h"
#include "platform/platform_internal.h"
#include "platform/posix/posix_systems.h"
#include "wayland_window_internal.h"

// wl_data_device_manager, wl_data_device, wl_data_source and wl_data_offer
#define WL_DATA_DEVICE_MANAGER_CREATE_DATA_SOURCE 0u
#define WL_DATA_DEVICE_MANAGER_GET_DATA_DEVICE 1u
#define WL_DATA_DEVICE_SET_SELECTION 1u
#define WL_DATA_DEVICE_DATA_OFFER 0u
#define WL_DATA_DEVICE_ENTER 1u
#define WL_DATA_DEVICE_LEAVE 2u
#define WL_DATA_DEVICE_DROP 4u
#define WL_DATA_DEVICE_SELECTION 5u
#define WL_DATA_SOURCE_OFFER 0u
#define WL_DATA_SOURCE_DESTROY 1u
#define WL_DATA_SOURCE_SEND 1u
#define WL_DATA_SOURCE_CANCELLED 2u
#define WL_DATA_OFFER_RECEIVE 1u
#define WL_DATA_OFFER_DESTROY 2u
#define WL_DATA_OFFER_OFFER 0u

// the copies that the compositor can still ask for at once, and the pastes of this program that wait at once
#define WAYLAND_SOURCES 8u
#define WAYLAND_ASKS 4u
// the milliseconds that a paste waits for the next bytes of the other program, as the X11 clipboard waits
#define WAYLAND_PASTE_WAIT 2000
// The bytes of one read of a paste, and the most that one pass of the loop writes to one program. The pages of a pipe
// hold 65536 bytes, and a pass then goes back to the events
#define WAYLAND_PASTE_PIECE 4096u
#define WAYLAND_SERVED_PASS (1ULL << 20u)

// The types of the content, each with its form, the best of a form first. A copy offers each one that has 1 in
// `given`. X11 programs under XWayland name the text by the old names
typedef struct
{
    const char *name;
    unsigned int form;
    int given;
} WaylandType;
#define WAYLAND_TYPES 8u
static const WaylandType s_types[WAYLAND_TYPES] = {
    {"text/plain;charset=utf-8", CLIPBOARD_FORM_TEXT, 1},
    {"text/plain;charset=UTF-8", CLIPBOARD_FORM_TEXT, 0},
    {"UTF8_STRING", CLIPBOARD_FORM_TEXT, 1},
    {"text/plain", CLIPBOARD_FORM_TEXT, 1},
    {"TEXT", CLIPBOARD_FORM_TEXT, 1},
    {"STRING", CLIPBOARD_FORM_TEXT, 1},
    {"text/uri-list", CLIPBOARD_FORM_URIS, 1},
    {"x-special/gnome-copied-files", CLIPBOARD_FORM_COPIED, 1},
};

// The type that marks this program's own copy, with the id of the window's thread after it. The compositor offers a
// client its own selection too. The mark tells that offer from the offer of another program
#define WAYLAND_OWN_TYPE "application/x-window-own."
#define WAYLAND_OWN_BYTES 48u

// One copy. It has the bytes of its pages, the count of its holders, and the place and size of each form in
// `content`. The content fills the rest of the pages. `held` changes in a job of the ring alone, and the rest never
// changes
typedef struct
{
    unsigned long long pages;
    unsigned int held;
    int has[CLIPBOARD_FORMS];
    unsigned long long at[CLIPBOARD_FORMS];
    unsigned long long size[CLIPBOARD_FORMS];
    char content[];
} WaylandCopied;

// a copy offered to the compositor: its wl_data_source, 0 for a free place, and its record. `withdrawn` is 1 from the
// destroy of the source until the compositor gives its id back. A paste of it can be on its way until then
typedef struct
{
    WaylandId id;
    WaylandCopied *copied;
    int withdrawn;
} WaylandSource;

// a program that pastes a copy of this one: its pipe, the record, the form, and the bytes that it took. No record
// marks a free place
typedef struct
{
    WaylandCopied *copied;
    int descriptor;
    unsigned int form;
    unsigned long long sent;
} WaylandServed;

// a paste that waits for the window's thread: whether it waits, its number, the type that it asks for, and the pipe's
// write end. The number tells the paste from a later one in the same place
typedef struct
{
    int waits;
    unsigned int number;
    unsigned int type;
    int descriptor;
} WaylandAsk;

// The first part goes between the threads, and a job of the ring alone reads and writes it. It holds the window's
// thread and the copy that a paste of this program reads. `changed` is 1 while the compositor waits to hear of a change
// of it. Then come the types of the other program's selection, a bit for each, the pastes that wait, and the count of
// all of them.
//
// The rest is the window thread's own. It holds the copies offered, the last one with its serial, and the programs that
// paste. Then comes the offer that arrives, with its types and its mark. Last are the offer of the selection and the
// offer of a drag, which the window does not take
typedef struct
{
    embed_word thread;
    WaylandCopied *own;
    int changed;
    embed_u32 types;
    WaylandAsk asks[WAYLAND_ASKS];
    unsigned int asked;
    WaylandSource sources[WAYLAND_SOURCES];
    WaylandId source;
    embed_u32 source_serial;
    WaylandServed served[WAYLAND_SERVED];
    WaylandId arriving;
    embed_u32 arriving_types;
    int arriving_own;
    WaylandId selection;
    WaylandId dragged;
    char mark[WAYLAND_OWN_BYTES];
} WaylandClipboardCtx;
static WaylandClipboardCtx s_clipboard;

// The ring of the jobs that read and write the part between the threads. A job covers a few words, and it never calls
// the system or waits for the compositor or a thread. The ring is outside the context, which a window that opens clears
static JobRing s_clipboard_jobs = JOB_RING_INIT(s_clipboard_jobs);

// One job: the copy that goes in and the one that comes out, with the types of the other program. `thread` is the
// caller, as the ring can run a job on another thread. `result` is the answer of the job. Then come the ask of one
// paste, its place and its number, and the asks that the window takes
typedef struct
{
    WaylandCopied *copied;
    WaylandCopied *before;
    embed_word thread;
    embed_u32 types;
    int is_own;
    int result;
    WaylandAsk asked;
    WaylandAsk *ask;
    unsigned int number;
    WaylandAsk asks[WAYLAND_ASKS];
} WaylandClipboardJob;

// ---- the copies ----

// the job of a holder that goes. The result is 1 where it was the last one
static void wayland_copied_let_go_job(void *context)
{
    WaylandClipboardJob *const job = context;
    job->copied->held -= 1u;
    job->result = job->copied->held == 0u;
}

// the job of a holder more
static void wayland_copied_kept_job(void *context)
{
    WaylandClipboardJob *const job = context;
    job->copied->held += 1u;
}

// a record that one holder less keeps, its pages given back where it has no other.
static void wayland_copied_let_go(WaylandCopied *copied)
{
    if (copied == EMBED_NULL)
    {
        return;
    }
    WaylandClipboardJob job = {.copied = copied};
    job_ring_run(&s_clipboard_jobs, wayland_copied_let_go_job, &job);
    if (job.result)
    {
        platform_pages_released(copied, copied->pages);
    }
}

// a record of the forms that `args` gives, which its caller holds. EMBED_NULL where the system gives no pages
static WaylandCopied *wayland_copied_made(const ClipboardWindowCtx *args)
{
    unsigned long long bytes = EMBED_OFFSETOF(WaylandCopied, content);
    for (unsigned int form = 0u; form < CLIPBOARD_FORMS; form += 1u)
    {
        bytes += (args->bytes[form] != EMBED_NULL) ? args->size[form] : 0ULL;
    }
    WaylandCopied *const copied = (WaylandCopied *)platform_pages_mapped(bytes);
    if (copied == EMBED_NULL)
    {
        return EMBED_NULL;
    }
    EMBED_CALL(memor.set, MemoriaCfg, .dst = copied, .val = 0, .bytes = EMBED_OFFSETOF(WaylandCopied, content));
    copied->pages = bytes;
    copied->held = 1u;
    unsigned long long at = 0ULL;
    for (unsigned int form = 0u; form < CLIPBOARD_FORMS; form += 1u)
    {
        if (args->bytes[form] == EMBED_NULL)
        {
            continue;
        }
        copied->has[form] = 1;
        copied->at[form] = at;
        copied->size[form] = args->size[form];
        if (args->size[form] > 0ULL)
        {
            EMBED_CALL(memor.cpy, MemoriaCfg, .dst = copied->content + at, .src = args->bytes[form],
                       .bytes = args->size[form]);
        }
        at += args->size[form];
    }
    return copied;
}

// the first byte of a form of a record
static const char *wayland_copied_bytes(const WaylandCopied *copied, unsigned int form)
{
    return copied->content + copied->at[form];
}

// ---- the calls that any thread makes ----

// the thread of the window woken. Its next pass then tells the compositor of what waits
static void wayland_clipboard_woken(void)
{
    const WaylandSystem *const first = wayland_window_first();
    if (first != EMBED_NULL)
    {
        const char one = 1;
        // a window owned has no pipe of its own, and its owner's loop runs its events
        const WaylandSystem *const running = (first->owner != EMBED_NULL) ? first->owner : first;
        (void)kernel_write(running->wake_pipe[1], &one, 1u);
    }
}

// the job of a change of the copy
static void wayland_own_changed_job(void *context)
{
    WaylandClipboardJob *const job = context;
    job->before = s_clipboard.own;
    s_clipboard.own = job->copied;
    s_clipboard.changed = 1;
    // the selection of the other program ends with this one
    s_clipboard.types = 0u;
}

// `copied` in the place of the copy that a paste reads, or none for a clear. The compositor hears of it from the
// window's thread
static void wayland_own_changed(WaylandCopied *copied)
{
    WaylandClipboardJob job = {.copied = copied};
    job_ring_run(&s_clipboard_jobs, wayland_own_changed_job, &job);
    wayland_copied_let_go(job.before);
    wayland_clipboard_woken();
}

static int wayland_clipboard_put(const ClipboardWindowCtx *args)
{
    WaylandCopied *const copied = wayland_copied_made(args);
    if (copied == EMBED_NULL)
    {
        return 0;
    }
    wayland_own_changed(copied);
    return 1;
}

static void wayland_clipboard_clear(void)
{
    wayland_own_changed(EMBED_NULL);
}

// The bytes that come through `descriptor` given to the read `to`, to the pipe's end. 1 where the other program ended
// it, or 0 where it gave no byte for the length of the wait. A line that is full ends the read too, and its caller
// sees that on the line
static int wayland_paste_read(int descriptor, const ClipboardWindowCtx *to)
{
    char piece[WAYLAND_PASTE_PIECE];
    long long until = wayland_now_ms() + WAYLAND_PASTE_WAIT;
    while ((to->each != EMBED_NULL) || mmgr_line_ok(to->out))
    {
        const long long left = until - wayland_now_ms();
        KernelWait waited = {descriptor, KERNEL_POLLIN, 0};
        // Explicit cast takes the milliseconds left, which the wait bounds
        const int ready = (left > 0LL) ? kernel_poll(&waited, 1u, (int)left) : 0;
        if (ready == 0)
        {
            return 0;
        }
        const kernel_ssize got = (ready > 0) ? kernel_read(descriptor, piece, EMBED_SIZEOF(piece)) : -1;
        if (got == 0)
        {
            return 1;
        }
        if (got > 0)
        {
            // Explicit cast takes the count of the bytes read, which is positive
            if (!clipboard_window_given(to, piece, (embed_word)got))
            {
                return 0;
            }
            until = wayland_now_ms() + WAYLAND_PASTE_WAIT;
        }
        else if (kernel_error_last() != KERNEL_EINTR)
        {
            return 0;
        }
    }
    return 1;
}

// The job of an ask: the ask put in a free place, with its number. The place is EMBED_NULL where none is free. The
// result is 1 where the window's own thread asks
static void wayland_paste_asked_job(void *context)
{
    WaylandClipboardJob *const job = context;
    for (unsigned int at = 0u; (job->ask == EMBED_NULL) && (at < WAYLAND_ASKS); at += 1u)
    {
        job->ask = s_clipboard.asks[at].waits ? EMBED_NULL : &s_clipboard.asks[at];
    }
    if (job->ask != EMBED_NULL)
    {
        s_clipboard.asked += 1u;
        *job->ask = job->asked;
        job->ask->number = s_clipboard.asked;
    }
    job->number = s_clipboard.asked;
    job->result = s_clipboard.thread == job->thread;
}

// the job of an ask that ends. The result is 1 where the window's thread did not take it, and its place is then free
static void wayland_paste_ended_job(void *context)
{
    WaylandClipboardJob *const job = context;
    job->result = job->ask->waits && (job->ask->number == job->number);
    job->ask->waits = job->result ? 0 : job->ask->waits;
}

// the content of the other program's selection as `type`, asked of the window's thread and given to the read `to`
static int wayland_paste_asked(unsigned int type, const ClipboardWindowCtx *to)
{
    int ends[2];
    if (kernel_pipe2(ends, KERNEL_O_CLOEXEC) != 0)
    {
        return 0;
    }
    WaylandClipboardJob job = {.thread = platform_thread_id(), .asked = {1, 0u, type, ends[1]}};
    job_ring_run(&s_clipboard_jobs, wayland_paste_asked_job, &job);
    const int on_window = job.result;
    if (job.ask == EMBED_NULL)
    {
        (void)kernel_close(ends[0]);
        (void)kernel_close(ends[1]);
        return 0;
    }
    WaylandDisplay *const display = wayland_display_current();
    if (on_window && (display != EMBED_NULL))
    {
        // the window's own thread pastes, and no loop runs to take the ask
        wayland_clipboard_turn(display);
    }
    else
    {
        wayland_clipboard_woken();
    }
    const int read = wayland_paste_read(ends[0], to);
    // an ask that the window's thread did not take in the time goes back, with its end of the pipe
    job_ring_run(&s_clipboard_jobs, wayland_paste_ended_job, &job);
    if (job.result)
    {
        (void)kernel_close(ends[1]);
    }
    (void)kernel_close(ends[0]);
    return read;
}

// the job of a paste: the copy, which the paste then holds, and the types of the other program
static void wayland_clipboard_read_job(void *context)
{
    WaylandClipboardJob *const job = context;
    job->copied = s_clipboard.own;
    if (job->copied != EMBED_NULL)
    {
        job->copied->held += 1u;
    }
    job->types = s_clipboard.types;
}

static int wayland_clipboard_read(const ClipboardWindowCtx *args)
{
    WaylandClipboardJob job = {0};
    job_ring_run(&s_clipboard_jobs, wayland_clipboard_read_job, &job);
    WaylandCopied *const own = job.copied;
    const embed_u32 types = job.types;
    if (own != EMBED_NULL)
    {
        // the program's own copy needs no round trip
        const int read = own->has[args->form] &&
                         clipboard_window_given(args, wayland_copied_bytes(own, args->form), own->size[args->form]);
        wayland_copied_let_go(own);
        return read;
    }
    for (unsigned int type = 0u; type < WAYLAND_TYPES; type += 1u)
    {
        if ((s_types[type].form == args->form) && ((types & (1u << type)) != 0u))
        {
            return wayland_paste_asked(type, args);
        }
    }
    return 0;
}

// ---- the compositor, on the window's thread ----

// a type offered on a wl_data_source
static void wayland_source_offered(WaylandWire *wire, WaylandId source, const char *type)
{
    if (wayland_request(wire, source, WL_DATA_SOURCE_OFFER))
    {
        wayland_put_string(wire, type);
        wayland_request_end(wire);
    }
}

// a wl_data_source let go, with its record
static void wayland_source_ended(WaylandWire *wire, WaylandSource *source)
{
    wayland_plain(wire, source->withdrawn ? 0u : source->id, WL_DATA_SOURCE_DESTROY);
    WaylandCopied *const copied = source->copied;
    *source = (WaylandSource){0u, EMBED_NULL, 0};
    wayland_copied_let_go(copied);
}

// The last selection withdrawn where the reader gave no input since. The compositor mutter ignores a selection with the
// serial of the one in force. It sends no cancel of it. With no selection in force it takes the serial again
static void wayland_source_withdraw(WaylandDisplay *display)
{
    for (unsigned int at = 0u; at < WAYLAND_SOURCES; at += 1u)
    {
        WaylandSource *const source = &s_clipboard.sources[at];
        const int last = (source->id != 0u) && (source->id == s_clipboard.source) && !source->withdrawn;
        if (last && (s_clipboard.source_serial == display->input_serial))
        {
            wayland_plain(display->wire, source->id, WL_DATA_SOURCE_DESTROY);
            source->withdrawn = 1;
        }
    }
}

// The place for a new source. The compositor cancels each selection that another replaces, and the place is free then.
// A source that it ignored gets no cancel. Where no place is free, the first one that is not the last selection goes
static WaylandSource *wayland_source_place(WaylandWire *wire)
{
    WaylandSource *place = EMBED_NULL;
    for (unsigned int at = 0u; at < WAYLAND_SOURCES; at += 1u)
    {
        if (s_clipboard.sources[at].id == 0u)
        {
            return &s_clipboard.sources[at];
        }
        if ((place == EMBED_NULL) && (s_clipboard.sources[at].id != s_clipboard.source))
        {
            place = &s_clipboard.sources[at];
        }
    }
    wayland_source_ended(wire, place);
    return place;
}

// The selection set to `copied`, which the source then holds, or to none. The serial is of the reader's last input,
// as the compositor refuses a selection with no input behind it
static void wayland_selection_set(WaylandDisplay *display, WaylandCopied *copied)
{
    WaylandWire *const wire = display->wire;
    wayland_source_withdraw(display);
    // the place goes first, as it keeps the last selection
    WaylandSource *const place = (copied != EMBED_NULL) ? wayland_source_place(wire) : EMBED_NULL;
    s_clipboard.source = 0u;
    if (place != EMBED_NULL)
    {
        place->id = wayland_made(wire, display->data_devices, WL_DATA_DEVICE_MANAGER_CREATE_DATA_SOURCE);
        if (place->id == 0u)
        {
            // the connection broke, or it has no more ids
            wayland_copied_let_go(copied);
            return;
        }
        wayland_request_end(wire);
        place->copied = copied;
        s_clipboard.source = place->id;
        for (unsigned int type = 0u; type < WAYLAND_TYPES; type += 1u)
        {
            if (s_types[type].given && copied->has[s_types[type].form])
            {
                wayland_source_offered(wire, place->id, s_types[type].name);
            }
        }
        wayland_source_offered(wire, place->id, s_clipboard.mark);
    }
    if (wayland_request(wire, display->data_device, WL_DATA_DEVICE_SET_SELECTION))
    {
        wayland_put_u32(wire, s_clipboard.source);
        wayland_put_u32(wire, display->input_serial);
        wayland_request_end(wire);
        s_clipboard.source_serial = display->input_serial;
    }
    (void)wayland_wire_flush(wire);
}

// The job of a pass of the window: the pastes that wait, taken from their places. The result is 1 where the copy
// changed, and the copy is then the one that the source holds
static void wayland_clipboard_turn_job(void *context)
{
    WaylandClipboardJob *const job = context;
    s_clipboard.thread = job->thread;
    job->result = s_clipboard.changed;
    s_clipboard.changed = 0;
    job->copied = s_clipboard.own;
    if (job->result && (job->copied != EMBED_NULL))
    {
        // the source that offers the copy holds it too
        job->copied->held += 1u;
    }
    for (unsigned int at = 0u; at < WAYLAND_ASKS; at += 1u)
    {
        job->asks[at] = s_clipboard.asks[at];
        s_clipboard.asks[at].waits = 0;
    }
}

void wayland_clipboard_turn(WaylandDisplay *display)
{
    if (display->data_device == 0u)
    {
        return;
    }
    WaylandClipboardJob job = {.thread = platform_thread_id()};
    job_ring_run(&s_clipboard_jobs, wayland_clipboard_turn_job, &job);
    const WaylandAsk *const asks = job.asks;
    if (job.result)
    {
        wayland_selection_set(display, job.copied);
    }
    for (unsigned int at = 0u; at < WAYLAND_ASKS; at += 1u)
    {
        if (!asks[at].waits)
        {
            continue;
        }
        if ((s_clipboard.selection != 0u) &&
            wayland_request(display->wire, s_clipboard.selection, WL_DATA_OFFER_RECEIVE))
        {
            wayland_put_string(display->wire, s_types[asks[at].type].name);
            wayland_put_fd(display->wire, asks[at].descriptor);
            wayland_request_end(display->wire);
            // the flush sends the descriptor, and this program's end of it then goes
            (void)wayland_wire_flush(display->wire);
        }
        // with no selection the pipe ends here, and the paste gets nothing
        (void)kernel_close(asks[at].descriptor);
    }
}

// the program of `served` let go: its pipe ends, and its place is free
static void wayland_served_ended(WaylandServed *served)
{
    (void)kernel_close(served->descriptor);
    WaylandCopied *const copied = served->copied;
    *served = (WaylandServed){EMBED_NULL, -1, 0u, 0ULL};
    wayland_copied_let_go(copied);
}

// The bytes that the pipe of `served` takes now, written to it. The program goes at the content's end, or where it
// closed its end
static void wayland_served_written(WaylandServed *served)
{
    const char *const bytes = wayland_copied_bytes(served->copied, served->form);
    const unsigned long long size = served->copied->size[served->form];
    const unsigned long long pass = served->sent + WAYLAND_SERVED_PASS;
    while ((served->sent < size) && (served->sent < pass))
    {
        const kernel_ssize wrote = kernel_write(served->descriptor, bytes + served->sent, size - served->sent);
        if (wrote > 0)
        {
            // Explicit cast takes the count of the bytes written, which is positive
            served->sent += (unsigned long long)wrote;
            continue;
        }
        if ((wrote < 0) && (kernel_error_last() == KERNEL_EINTR))
        {
            continue;
        }
        if ((wrote < 0) && (kernel_error_last() == KERNEL_EAGAIN))
        {
            // the pipe is full, and the loop waits for its room
            return;
        }
        wayland_served_ended(served);
        return;
    }
    if (served->sent >= size)
    {
        wayland_served_ended(served);
    }
}

// a program asks for `source` as `type`: the pipe takes what it holds now, and the loop writes the rest
static void wayland_served_begun(const WaylandSource *source, const char *type, int descriptor)
{
    unsigned int form = CLIPBOARD_FORMS;
    for (unsigned int at = 0u; (type != EMBED_NULL) && (form == CLIPBOARD_FORMS) && (at < WAYLAND_TYPES); at += 1u)
    {
        form = wayland_same(type, s_types[at].name) ? s_types[at].form : form;
    }
    WaylandServed *served = EMBED_NULL;
    for (unsigned int at = 0u; (served == EMBED_NULL) && (at < WAYLAND_SERVED); at += 1u)
    {
        served = (s_clipboard.served[at].copied == EMBED_NULL) ? &s_clipboard.served[at] : EMBED_NULL;
    }
    if ((form == CLIPBOARD_FORMS) || !source->copied->has[form] || (served == EMBED_NULL))
    {
        // the mark has no content, and a program past the places gets none
        (void)kernel_close(descriptor);
        return;
    }
    const int flags = kernel_fcntl(descriptor, KERNEL_F_GETFL, 0L);
    (void)kernel_fcntl(descriptor, KERNEL_F_SETFL, (long)(((flags > 0) ? flags : 0) | KERNEL_O_NONBLOCK));
    WaylandClipboardJob job = {.copied = source->copied};
    job_ring_run(&s_clipboard_jobs, wayland_copied_kept_job, &job);
    *served = (WaylandServed){source->copied, descriptor, form, 0ULL};
    wayland_served_written(served);
}

unsigned int wayland_clipboard_waits(KernelWait *waits)
{
    unsigned int count = 0u;
    for (unsigned int at = 0u; at < WAYLAND_SERVED; at += 1u)
    {
        if (s_clipboard.served[at].copied != EMBED_NULL)
        {
            waits[count] = (KernelWait){s_clipboard.served[at].descriptor, KERNEL_POLLOUT, 0};
            count += 1u;
        }
    }
    return count;
}

void wayland_clipboard_ready(const KernelWait *waits, unsigned int count)
{
    for (unsigned int one = 0u; one < count; one += 1u)
    {
        for (unsigned int at = 0u; (waits[one].revents != 0) && (at < WAYLAND_SERVED); at += 1u)
        {
            WaylandServed *const served = &s_clipboard.served[at];
            if ((served->copied != EMBED_NULL) && (served->descriptor == waits[one].fd))
            {
                wayland_served_written(served);
                break;
            }
        }
    }
}

// ---- the events ----

// The job of a selection of the compositor. `copied` is the copy that the last source offers, and `before` is the copy
// that the selection ends
static void wayland_selection_job(void *context)
{
    WaylandClipboardJob *const job = context;
    // a copy that the compositor does not know of yet replaces this selection in the next pass
    if (s_clipboard.changed)
    {
        return;
    }
    s_clipboard.types = job->types;
    if (!job->is_own)
    {
        job->before = s_clipboard.own;
        s_clipboard.own = EMBED_NULL;
    }
    else if ((s_clipboard.own == EMBED_NULL) && (job->copied != EMBED_NULL))
    {
        // the event of an older selection came between the copy and its own offer, and the copy comes back
        job->copied->held += 1u;
        s_clipboard.own = job->copied;
    }
}

// The selection is now the offer `id`, or none where it is 0. The offer of this program's own copy leaves the copy as
// it is. Any other ends it, as another program copied
static void wayland_selection_event(WaylandDisplay *display, WaylandId id)
{
    wayland_plain(display->wire, s_clipboard.selection, WL_DATA_OFFER_DESTROY);
    s_clipboard.selection = id;
    const int arrived = (id != 0u) && (id == s_clipboard.arriving);
    const int is_own = arrived && s_clipboard.arriving_own;
    const embed_u32 types = (arrived && !is_own) ? s_clipboard.arriving_types : 0u;
    s_clipboard.arriving = arrived ? 0u : s_clipboard.arriving;
    WaylandCopied *offered = EMBED_NULL;
    for (unsigned int at = 0u; is_own && (at < WAYLAND_SOURCES); at += 1u)
    {
        const int last = (s_clipboard.source != 0u) && (s_clipboard.sources[at].id == s_clipboard.source);
        offered = last ? s_clipboard.sources[at].copied : offered;
    }
    WaylandClipboardJob job = {.copied = offered, .types = types, .is_own = is_own};
    job_ring_run(&s_clipboard_jobs, wayland_selection_job, &job);
    wayland_copied_let_go(job.before);
}

// one event of the wl_data_device
static void wayland_device_event(WaylandDisplay *display, WaylandEvent *event)
{
    WaylandWire *const wire = display->wire;
    if (event->opcode == WL_DATA_DEVICE_DATA_OFFER)
    {
        wayland_plain(wire, s_clipboard.arriving, WL_DATA_OFFER_DESTROY);
        s_clipboard.arriving = wayland_take_u32(event);
        s_clipboard.arriving_types = 0u;
        s_clipboard.arriving_own = 0;
    }
    else if (event->opcode == WL_DATA_DEVICE_SELECTION)
    {
        wayland_selection_event(display, wayland_take_u32(event));
    }
    else if (event->opcode == WL_DATA_DEVICE_ENTER)
    {
        (void)wayland_take_u32(event);
        (void)wayland_take_u32(event);
        (void)wayland_take_i32(event);
        (void)wayland_take_i32(event);
        s_clipboard.dragged = wayland_take_u32(event);
        s_clipboard.arriving = (s_clipboard.arriving == s_clipboard.dragged) ? 0u : s_clipboard.arriving;
    }
    else if ((event->opcode == WL_DATA_DEVICE_LEAVE) || (event->opcode == WL_DATA_DEVICE_DROP))
    {
        // the window accepts no type of a drag, and its offer goes
        wayland_plain(wire, s_clipboard.dragged, WL_DATA_OFFER_DESTROY);
        s_clipboard.dragged = 0u;
    }
}

// the job of a cancel of the last selection: the copy `copied` goes, where no later copy waits for the compositor
static void wayland_cancelled_job(void *context)
{
    WaylandClipboardJob *const job = context;
    if (!s_clipboard.changed && (s_clipboard.own == job->copied))
    {
        job->before = s_clipboard.own;
        s_clipboard.own = EMBED_NULL;
    }
}

// one event of a copy that the compositor holds: a program that pastes it, or its end
static void wayland_source_event(WaylandDisplay *display, WaylandSource *source, WaylandEvent *event)
{
    if (event->opcode == WL_DATA_SOURCE_SEND)
    {
        unsigned int length = 0u;
        const char *const type = wayland_take_string(event, &length);
        const int descriptor = wayland_wire_fd(display->wire);
        if (descriptor >= 0)
        {
            wayland_served_begun(source, type, descriptor);
        }
        return;
    }
    if ((event->opcode != WL_DATA_SOURCE_CANCELLED) || source->withdrawn)
    {
        return;
    }
    WaylandClipboardJob job = {.copied = source->copied};
    if (source->id == s_clipboard.source)
    {
        s_clipboard.source = 0u;
        job_ring_run(&s_clipboard_jobs, wayland_cancelled_job, &job);
    }
    wayland_copied_let_go(job.before);
    // a program that pastes this copy still holds its record, and gets the rest of it
    wayland_source_ended(display->wire, source);
}

void wayland_clipboard_id_free(WaylandDisplay *display, WaylandId id)
{
    for (unsigned int at = 0u; at < WAYLAND_SOURCES; at += 1u)
    {
        if (s_clipboard.sources[at].withdrawn && (s_clipboard.sources[at].id == id))
        {
            wayland_source_ended(display->wire, &s_clipboard.sources[at]);
        }
    }
}

int wayland_clipboard_event(WaylandDisplay *display, WaylandEvent *event)
{
    if ((display->data_device == 0u) || (event->object == 0u))
    {
        return 0;
    }
    if (event->object == display->data_device)
    {
        wayland_device_event(display, event);
        return 1;
    }
    if (event->object == s_clipboard.arriving)
    {
        unsigned int length = 0u;
        const char *const type =
            (event->opcode == WL_DATA_OFFER_OFFER) ? wayland_take_string(event, &length) : EMBED_NULL;
        for (unsigned int at = 0u; (type != EMBED_NULL) && (at < WAYLAND_TYPES); at += 1u)
        {
            s_clipboard.arriving_types |= wayland_same(type, s_types[at].name) ? (1u << at) : 0u;
        }
        s_clipboard.arriving_own |= (type != EMBED_NULL) && wayland_same(type, s_clipboard.mark);
        return 1;
    }
    for (unsigned int at = 0u; at < WAYLAND_SOURCES; at += 1u)
    {
        if (event->object == s_clipboard.sources[at].id)
        {
            wayland_source_event(display, &s_clipboard.sources[at], event);
            return 1;
        }
    }
    return 0;
}

// ---- the start and the end ----

static const ClipboardWindow s_clipboard_calls = {wayland_clipboard_put, wayland_clipboard_read,
                                                  wayland_clipboard_clear};

void wayland_clipboard_open(WaylandDisplay *display)
{
    if ((display->data_devices == 0u) || (display->seat == 0u))
    {
        // the program keeps the clipboard of X11
        return;
    }
    EMBED_CALL(memor.set, MemoriaCfg, .dst = &s_clipboard, .val = 0, .bytes = EMBED_SIZEOF(s_clipboard));
    s_clipboard.thread = platform_thread_id();
    VerbaLinea mark = mmgr_line_over(s_clipboard.mark, EMBED_SIZEOF(s_clipboard.mark));
    mmgr_line_put(&mark, WAYLAND_OWN_TYPE);
    mmgr_line_decimal(&mark, s_clipboard.thread, 1u);
    display->data_device = wayland_made(display->wire, display->data_devices, WL_DATA_DEVICE_MANAGER_GET_DATA_DEVICE);
    wayland_put_u32(display->wire, display->seat);
    wayland_request_end(display->wire);
    (void)wayland_wire_flush(display->wire);
    // a write to a program that stopped its paste fails, and does not end this process
    (void)kernel_signal(KERNEL_SIGPIPE, KERNEL_SIG_IGN);
    clipboard_window_set(&s_clipboard_calls);
}

// the job of the close: the copy and the pastes that wait, taken from the part between the threads
static void wayland_clipboard_close_job(void *context)
{
    WaylandClipboardJob *const job = context;
    job->copied = s_clipboard.own;
    s_clipboard.own = EMBED_NULL;
    s_clipboard.types = 0u;
    for (unsigned int at = 0u; at < WAYLAND_ASKS; at += 1u)
    {
        job->asks[at] = s_clipboard.asks[at];
        s_clipboard.asks[at].waits = 0;
    }
}

void wayland_clipboard_close(void)
{
    clipboard_window_set(EMBED_NULL);
    for (unsigned int at = 0u; at < WAYLAND_SERVED; at += 1u)
    {
        if (s_clipboard.served[at].copied != EMBED_NULL)
        {
            wayland_served_ended(&s_clipboard.served[at]);
        }
    }
    for (unsigned int at = 0u; at < WAYLAND_SOURCES; at += 1u)
    {
        wayland_copied_let_go(s_clipboard.sources[at].copied);
        s_clipboard.sources[at] = (WaylandSource){0u, EMBED_NULL, 0};
    }
    WaylandClipboardJob job = {0};
    job_ring_run(&s_clipboard_jobs, wayland_clipboard_close_job, &job);
    wayland_copied_let_go(job.copied);
    for (unsigned int at = 0u; at < WAYLAND_ASKS; at += 1u)
    {
        if (job.asks[at].waits)
        {
            // the paste that waits on the pipe reads its end
            (void)kernel_close(job.asks[at].descriptor);
        }
    }
}

#endif
