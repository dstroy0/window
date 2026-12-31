// window - Copyright (C) 2026 Douglas Quigg (dstroy0) <dquigg123@gmail.com>
// SPDX-License-Identifier: AGPL-3.0-or-later WITH AdditionRef-Game-exception OR LicenseRef-Commercial OR LicenseRef-Educational
// sanitize_main.c: the entry of a suite that a sanitizer runs on Linux. The runtime of the sanitizer needs the C
// library, and so the start of the C library runs first. Its _start takes the place of the _start of the platform.
// This main reads what the _start of the platform reads, and then enters the suite as that _start does. Only
// sanitized_library.sh compiles this file, and no program links it.
//
// The C library lays the storage of each thread, and the sanitizer follows only the threads that the C library starts.
// Thus a thread starts here through pthread_create, in the place of the clone of the platform. This object comes first
// in the link, and so its kernel_thread_started and kernel_thread_joined stay. The record of a thread has pages of its
// own, as the record of the platform has (linux_process_calls.c).
//
// The pages of a program go through mmap and munmap of the C library here, in the place of the calls to the kernel. The
// sanitizer follows those two, and thus it knows that the pages of an address are new. It then does not compare a use
// of them with a use of the pages before them
//
// A child process comes from fork of the C library here, and not from the clone of the platform. The sanitizer has
// locks of its own, and its handlers of fork take them before the child begins and free them after. With a bare clone,
// the child has a copy of a lock that another thread took. No thread of the child frees it, and the child waits with no
// end
#include <errno.h>
#include <pthread.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <unistd.h>

#include "platform/posix/linux/linux_runtime.h"
#include "platform/posix/posix_kernel.h"

// a thread that pthread_create started: what it runs, and whether it gives this record back at its end
struct KernelThread
{
    pthread_t thread;
    void (*run)(void *context);
    void *context;
    int detached;
};

// the least stack of a thread here: the checks of the sanitizer take more stack than the frames of the plain build
#define SANITIZE_STACK_BYTES (4u << 20u)

void *kernel_mmap(void *address, embed_word bytes, int protection, int flags, int descriptor, kernel_offset offset)
{
    void *const area = mmap(address, bytes, protection, flags, descriptor, offset);
    // the platform reads the error from its own word
    return (area == MAP_FAILED) ? (linux_answered(-(long)errno), KERNEL_MAP_FAILED) : area;
}

int kernel_munmap(void *address, embed_word bytes)
{
    return (munmap(address, bytes) == 0) ? 0 : linux_answered_int(-(long)errno);
}

kernel_pid kernel_fork(void)
{
    const pid_t child = fork();
    // the platform reads the error from its own word
    return (child < 0) ? (kernel_pid)linux_answered_int(-(long)errno) : (kernel_pid)child;
}

// gives back the pages of the record of a thread
static void sanitize_record_released(KernelThread *thread)
{
    (void)kernel_munmap(thread, EMBED_SIZEOF(*thread));
}

static void *sanitize_thread_began(void *record)
{
    KernelThread *const thread = record;
    // the thread that joins can give the record back at once, but only after this function returns
    thread->run(thread->context);
    if (thread->detached)
    {
        sanitize_record_released(thread);
    }
    return EMBED_NULL;
}

int kernel_thread_started(KernelThread **thread, void (*run)(void *context), void *context, embed_word stack_bytes,
                          int detached)
{
    void *const area = kernel_mmap(EMBED_NULL, EMBED_SIZEOF(KernelThread), KERNEL_PROT_READ | KERNEL_PROT_WRITE,
                                   KERNEL_MAP_PRIVATE | KERNEL_MAP_ANONYMOUS, -1, 0);
    if (area == KERNEL_MAP_FAILED)
    {
        return -1;
    }
    KernelThread *const record = area;
    record->run = run;
    record->context = context;
    record->detached = (detached != 0);
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstacksize(&attributes, (stack_bytes > SANITIZE_STACK_BYTES) ? stack_bytes : SANITIZE_STACK_BYTES);
    if (detached != 0)
    {
        pthread_attr_setdetachstate(&attributes, PTHREAD_CREATE_DETACHED);
    }
    pthread_t made;
    const int started = pthread_create(&made, &attributes, sanitize_thread_began, record);
    pthread_attr_destroy(&attributes);
    if (started != 0)
    {
        sanitize_record_released(record);
        return -1;
    }
    // a detached thread can end before this line and give its record back. No thread joins it, and none reads its
    // record
    if (detached == 0)
    {
        record->thread = made;
    }
    *thread = record;
    return 0;
}

void kernel_thread_joined(KernelThread *thread)
{
    pthread_join(thread->thread, EMBED_NULL);
    sanitize_record_released(thread);
}

int main(int count, char **words, char **environment)
{
    LinuxStart start = {0};
    start.count = count;
    start.words = words;
    start.environment = environment;
    // the vector of the kernel follows the environment, as the _start of the platform reads it
    char **after = environment;
    while (*after != EMBED_NULL)
    {
        after += 1;
    }
    start.vector = (const unsigned long *)(after + 1);
    start.segments = (const void *)getauxval(AT_PHDR);
    start.segment_count = getauxval(AT_PHNUM);
    start.page_bytes = getauxval(AT_PAGESZ);
    start.hardware_caps = getauxval(AT_HWCAP);
    start.random = (const unsigned char *)getauxval(AT_RANDOM);
    start.vdso = (const void *)getauxval(AT_SYSINFO_EHDR);
    linux_start_set(&start);
    return linux_program_run(count, words);
}
