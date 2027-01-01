/* port/macos/host/compat.c: the calls that compat.h puts in the place of Linux's and of the heap's, for the port's C files
   on the Mac. This file is built without that header: here the names are the system's own. Begin with the list in
   compat.h. */
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/thread_policy.h>
#endif
#include <mach/mach_time.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <string.h>
#include <sys/event.h>
#include <sys/socket.h>
#include <sys/uio.h>
#include <time.h>
#include <unistd.h>

#include "../pass/guest_bias.h"
#include "sockets.h"
#include "window.h"

/* ---- waits until a time of a chosen clock ---- */

/* how long it is until then, 0 once it has passed: the Mac's calls wait for a time from now */
static struct timespec left(clockid_t clock, const struct timespec *until)
{
    struct timespec now, rest;
    clock_gettime(clock, &now);
    rest.tv_sec = until->tv_sec - now.tv_sec;
    rest.tv_nsec = until->tv_nsec - now.tv_nsec;
    if (rest.tv_nsec < 0) {
        rest.tv_nsec += 1000000000;
        rest.tv_sec -= 1;
    }
    if (rest.tv_sec < 0)
        rest.tv_sec = rest.tv_nsec = 0;
    return rest;
}

int port_mac_cond_clockwait(pthread_cond_t *cond, pthread_mutex_t *mutex, clockid_t clock, const struct timespec *until)
{
    struct timespec rest = left(clock, until);
    return pthread_cond_timedwait_relative_np(cond, mutex, &rest);
}

/* Try to acquire the mutex until the deadline on the given clock.
   Return 0 on success, ETIMEDOUT if the mutex is still busy at the deadline, or another lock error.
   The Mac has no timed mutex lock, so retry every half millisecond. */
int port_mac_mutex_clocklock(pthread_mutex_t *mutex, clockid_t clock, const struct timespec *until)
{
    for (;;) {
        int status = pthread_mutex_trylock(mutex);
        if (status != EBUSY)
            return status;
        struct timespec rest = left(clock, until);
        if (!rest.tv_sec && !rest.tv_nsec)
            return ETIMEDOUT;
        usleep(500);
    }
}

/* Sleep for the requested interval, or until the requested time on the given clock if flags is nonzero.
   Return 0 on success or an error number on failure. If the queue wait is interrupted during a relative
   sleep, it reports the full interval in *unslept when supplied. The fallback uses nanosleep.
   This call times the game's vertical blank. macOS groups ordinary wake-ups, which makes frames uneven.
   The measured delay has a median of 3 ms and a maximum of 4 ms. A kqueue timer marked critical has a
   measured maximum delay of 0.05 ms. Each thread creates and keeps a queue from its first successful setup. */
int port_mac_clock_nanosleep(clockid_t clock, int flags, const struct timespec *asked, struct timespec *unslept)
{
    struct timespec rest = flags ? left(clock, asked) : *asked;
    static __thread int queue = -1;
    static mach_timebase_info_data_t base;
    if (queue < 0) {
        mach_timebase_info(&base);
        queue = kqueue();
    }
    uint64_t ns = (uint64_t)rest.tv_sec * 1000000000u + (uint64_t)rest.tv_nsec;
    if (queue >= 0 && ns) {
        struct kevent64_s timer, fired;
        EV_SET64(&timer, 1, EVFILT_TIMER, EV_ADD | EV_ONESHOT,
                 NOTE_ABSOLUTE | NOTE_MACHTIME | NOTE_CRITICAL | NOTE_LEEWAY,
                 mach_absolute_time() + ns * base.denom / base.numer, 0, 0, 0);
        if (kevent64(queue, &timer, 1, &fired, 1, 0, NULL) == 1 && !(fired.flags & EV_ERROR))
            return 0;
        if (errno == EINTR) {
            if (unslept && !flags)
                *unslept = rest;
            return EINTR;
        }
    }
    return nanosleep(&rest, unslept) ? errno : 0;
}

/* ---- the threads that every picture waits for ---- */

#ifdef __APPLE__ /* test/on_linux_test.py builds this file too */
/* A picture that is done in time still comes late when macOS wakes the game late from its wait for the display. In a
   program with the game's pattern, on a busy M3 Pro, the game's thread woke up to 5 ms late with no rank asked for, 1.1 ms
   as QOS_CLASS_USER_INTERACTIVE and 0.07 ms with the two below. HALO2_PORT_MACOS_RANKS=0 leaves both as they are. */
static int ranks_wanted(void)
{
    const char *asked = getenv("HALO2_PORT_MACOS_RANKS");
    return !(asked && !strcmp(asked, "0"));
}

/* The calling thread, which runs the game or reads its files while it waits, gets a fixed place above ordinary work: one that does not sink while it works,
   as a class's does. 45 is below the system's own window drawing and sound. */
void port_mac_rank_game(void)
{
    struct sched_param rank = {.sched_priority = 45};
    if (ranks_wanted())
        pthread_setschedparam(pthread_self(), SCHED_RR, &rank);
}

/* sched_yield for a thread that asks again and again whether something is done, as the game does for a file. macOS puts a
   thread that yields behind all others for up to 10 ms, and on a busy Mac the game saw a file that late. Here it goes on
   asking for 1 ms, and then sleeps 50 microseconds at a time: 0.3 ms late at most in the same test. */
int port_mac_yield(void)
{
    static __thread uint64_t begun, last;
    static mach_timebase_info_data_t base;
    if (!base.denom)
        mach_timebase_info(&base);
    uint64_t const now = mach_absolute_time(), us = 1000ull * base.denom / base.numer;
    if (now - last > 1000 * us)
        begun = now; /* a new wait */
    if (now - begun < 1000 * us)
        __asm__ volatile("isb"); /* a short rest for the processor, in which the thread keeps its turn */
    else
        mach_wait_until(now + 50 * us);
    last = mach_absolute_time();
    return 0;
}

/* The calling thread, which counts the display's blanks, is woken on time before all others: it says that it works for
   0.3 ms at most every sixtieth of a second, and has to be through within 1 ms. */
void port_mac_rank_clock(void)
{
    mach_timebase_info_data_t base;
    if (!ranks_wanted())
        return;
    mach_timebase_info(&base);
    double const ms = 1e6 * base.denom / base.numer;
    thread_time_constraint_policy_data_t often = {
        .period = (uint32_t)(1000.0 / 60 * ms), .computation = (uint32_t)(0.3 * ms), .constraint = (uint32_t)ms, .preemptible = 1};
    thread_policy_set(pthread_mach_thread_np(pthread_self()), THREAD_TIME_CONSTRAINT_POLICY, (thread_policy_t)&often,
                      THREAD_TIME_CONSTRAINT_POLICY_COUNT);
}
#endif

/* ---- what the Mac has not, and the callers do without ---- */

/* Reports that the Mac cannot supply a clock ID for another thread's CPU time. */
int port_mac_getcpuclockid(pthread_t thread, clockid_t *clock)
{
    (void)thread, (void)clock;
    return ENOTSUP;
}

/* Reports that reserving disk space is unsupported here. The caller has already set the file's length. */
int port_mac_fallocate(int file, int mode, long long at, long long size)
{
    (void)file, (void)mode, (void)at, (void)size;
    errno = EOPNOTSUPP;
    return -1;
}

/* ---- sockets (port/online/online_host_posix.c) ---- */

#ifdef __APPLE__ /* test/on_linux_test.py builds this file too */
int port_mac_socket(int family, int kind, int protocol)
{
    int s = socket(family, kind & ~PORT_MAC_SOCK_CLOEXEC, protocol), on = 1;
    if (s >= 0) {
        if (kind & PORT_MAC_SOCK_CLOEXEC)
            fcntl(s, F_SETFD, FD_CLOEXEC);
        setsockopt(s, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof(on));
    }
    return s;
}

/* MESSAGE as the system can read it. The compiler pass moves an address that is handed to a system call into the window,
   not one that lies in memory the call reads, and the system refuses the game's low ones (EFAULT). So PARTS gets the
   message's parts with the addresses moved. The header returned points into PARTS, which the caller keeps until the call
   is over. */
#define PARTS_MOST 2

static struct msghdr message_with_host_addresses(const struct msghdr *message, struct iovec *parts)
{
    struct msghdr copy = *message;
    if (copy.msg_iovlen > PARTS_MOST) /* port/online sends two: the header and the game's bytes */
        abort();
    for (int i = 0; i < copy.msg_iovlen; ++i) {
        parts[i] = message->msg_iov[i];
        uint64_t at = (uint64_t)parts[i].iov_base;
        if (at && at < 0x100000000ULL)
            parts[i].iov_base = (void *)(GUEST_BIAS | at);
    }
    copy.msg_iov = parts;
    return copy;
}

ssize_t port_mac_sendmsg(int s, const struct msghdr *message, int flags)
{
    struct iovec parts[PARTS_MOST];
    struct msghdr copy = message_with_host_addresses(message, parts);
    return sendmsg(s, &copy, flags);
}

ssize_t port_mac_recvmsg(int s, struct msghdr *message, int flags)
{
    struct iovec parts[PARTS_MOST];
    struct msghdr copy = message_with_host_addresses(message, parts);
    ssize_t read = recvmsg(s, &copy, flags);
    message->msg_namelen = copy.msg_namelen;
    message->msg_flags = copy.msg_flags;
    return read;
}
#endif

/* ---- threads, whose stacks lie in the window ---- */

/* The threads that somebody will wait for, with their stacks. Only when the wait is over has a thread surely left its
   stack, so only then is one given back: each film has a thread for its sound (port/library/movie.c), and the main menu
   plays its film again and again. Detached threads keep their stacks. */
#define JOINABLE_MOST 32
static struct { pthread_t thread; void *stack; } joinable[JOINABLE_MOST]; /* stack NULL: a free place */
static pthread_mutex_t joinable_lock = PTHREAD_MUTEX_INITIALIZER;

/* keeps the stack for the thread's join. With all places taken it is not kept, and so never given back */
static void stack_note(pthread_t thread, void *stack)
{
    pthread_mutex_lock(&joinable_lock);
    for (int i = 0; i < JOINABLE_MOST; ++i)
        if (!joinable[i].stack) {
            joinable[i].thread = thread;
            joinable[i].stack = stack;
            break;
        }
    pthread_mutex_unlock(&joinable_lock);
}

/* the thread's stack, out of the list; NULL when it is not there */
static void *stack_take(pthread_t thread)
{
    void *stack = NULL;
    pthread_mutex_lock(&joinable_lock);
    for (int i = 0; i < JOINABLE_MOST && !stack; ++i)
        if (joinable[i].stack && pthread_equal(joinable[i].thread, thread)) {
            stack = joinable[i].stack;
            joinable[i].stack = NULL;
        }
    pthread_mutex_unlock(&joinable_lock);
    return stack;
}

uint64_t window_round_up(uint64_t size); /* window.c, in whole Mac pages */

/* Starts a thread on a stack in the window, as the game keeps 4 bytes of the address of a variable there too. Of what
   is asked, only the stack's size (1 MB at least) and whether the thread is detached count. */
int port_mac_thread_create(pthread_t *thread, const pthread_attr_t *asked, void *(*start)(void *), void *argument)
{
    size_t size = 0;
    int detached = PTHREAD_CREATE_JOINABLE;
    if (asked) {
        pthread_attr_getstacksize(asked, &size);
        pthread_attr_getdetachstate(asked, &detached);
    }
    const size_t minimum = 1024 * 1024;
    size = window_round_up(size < minimum ? minimum : size);
    void *stack = window_pages(size, 0);
    if (!stack)
        return EAGAIN;
    pthread_attr_t attributes;
    pthread_attr_init(&attributes);
    pthread_attr_setstack(&attributes, stack, size);
    pthread_attr_setdetachstate(&attributes, detached);
    int status = pthread_create(thread, &attributes, start, argument);
    pthread_attr_destroy(&attributes);
    if (status)
        window_release(stack);
    else if (detached == PTHREAD_CREATE_JOINABLE)
        stack_note(*thread, stack);
    return status;
}

int port_mac_thread_join(pthread_t thread, void **result)
{
    /* before the wait: after it the system may give the thread's number to a new one */
    void *stack = stack_take(thread);
    int status = pthread_join(thread, result);
    if (!status && stack)
        window_release(stack);
    return status;
}

int port_mac_thread_detach(pthread_t thread)
{
    stack_take(thread); /* nobody will know when it has left its stack */
    return pthread_detach(thread);
}

/* ---- the heap's calls (window.c) ---- */

void *port_mac_malloc(size_t size) { return window_alloc(size, 0); }
void *port_mac_calloc(size_t count, size_t size) { return window_alloc(count * size, 1); }

char *port_mac_strdup(const char *text)
{
    size_t size = strlen(text) + 1;
    char *copy = window_alloc(size, 0);
    if (copy)
        memcpy(copy, text, size);
    return copy;
}

/* ---- libraries by the names Linux has for them ---- */

void port_mac_metal_inline(void); /* metal_source.c */

/* Opens a library on the Mac, translating Linux's names for Vulkan and FFmpeg. The Vulkan loader becomes MoltenVK
   unless HALO2_PORT_MACOS_VULKAN names another library. For films and music, libavX.so.N becomes libavX.N.dylib
   in the folder HALO2_PORT_MACOS_LIBRARIES names (the application's, port/macos/bundle.py) or Homebrew's by default. */
void *port_mac_dlopen(const char *name, int how)
{
    char library[1200];
    const char *so = name && !strncmp(name, "libav", 5) && !strchr(name, '/') ? strstr(name, ".so.") : NULL;
    if (so) {
        const char *folder = getenv("HALO2_PORT_MACOS_LIBRARIES");
        snprintf(library, sizeof(library), "%s/%.*s.%s.dylib", folder && *folder ? folder : "/opt/homebrew/lib",
                 (int)(so - name), name, so + 4);
        name = library;
    }
    if (name && !strcmp(name, "libvulkan.so.1")) {
        const char *other = getenv("HALO2_PORT_MACOS_VULKAN");
        name = other && *other ? other : "/opt/homebrew/lib/libMoltenVK.dylib";
        /* MoltenVK reads this when it is opened. 1: the Metal source in its cache is compressed (LZFSE), a fifth of the
           bytes to write and read. A value the player has set stays */
        setenv("MVK_CONFIG_SHADER_COMPRESSION_ALGORITHM", "1", 0);
        port_mac_metal_inline();
    }
    return dlopen(name, how);
}
