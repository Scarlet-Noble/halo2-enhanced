/* Linux calls for the drawing and window tests on macOS. In build.py, CC
   includes this header for both builds. The Vulkan probe runs without it.
   The game's own build uses port/macos/host/compat.h instead.
   Start with port_mac_time_left for the waits and port_mac_dlopen for Vulkan. */
#ifndef PORT_MACOS_GRAPHICS_COMPAT_H
#define PORT_MACOS_GRAPHICS_COMPAT_H

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifndef TIMER_ABSTIME
#define TIMER_ABSTIME 1
#endif

/* Store the difference between UNTIL and the current time on CLOCK in LEFT.
   Return true if the deadline is still ahead. */
static inline int port_mac_time_left(clockid_t clock, const struct timespec *until, struct timespec *left)
{
	struct timespec now;
	clock_gettime(clock, &now);
	left->tv_sec = until->tv_sec - now.tv_sec;
	left->tv_nsec = until->tv_nsec - now.tv_nsec;
	if (left->tv_nsec < 0)
	{
		left->tv_sec--;
		left->tv_nsec += 1000000000;
	}
	return left->tv_sec >= 0 && (left->tv_sec > 0 || left->tv_nsec > 0);
}

/* Sleep for the given duration. For TIMER_ABSTIME, compute it once from the deadline on CLOCK.
   Return zero on success or the error number on failure, as Linux does. */
static inline int clock_nanosleep(clockid_t clock, int flags, const struct timespec *until, struct timespec *rest)
{
	struct timespec left = *until;
	if (flags & TIMER_ABSTIME && !port_mac_time_left(clock, until, &left))
		return 0;
	return nanosleep(&left, rest) ? errno : 0;
}

/* The Mac's relative wait takes the time left, so the caller can use its own clock. */
static inline int pthread_cond_clockwait(pthread_cond_t *cond, pthread_mutex_t *mutex, clockid_t clock,
	const struct timespec *until)
{
	struct timespec left;
	if (!port_mac_time_left(clock, until, &left))
		return ETIMEDOUT;
	return pthread_cond_timedwait_relative_np(cond, mutex, &left);
}

/* Try to lock the mutex and return the result of the first attempt that does not report it busy.
   Only a busy result tests the deadline. Return ETIMEDOUT if it has been reached,
   otherwise ask for 50 microseconds of sleep before trying again. */
static inline int pthread_mutex_clocklock(pthread_mutex_t *mutex, clockid_t clock, const struct timespec *until)
{
	struct timespec left, nap = { 0, 50000 };
	int result;
	while ((result = pthread_mutex_trylock(mutex)) == EBUSY)
	{
		if (!port_mac_time_left(clock, until, &left))
			return ETIMEDOUT;
		nanosleep(&nap, NULL);
	}
	return result;
}

/* Return ENOSYS because this host has no clock ID for another thread's processor time.
   In graphics_threads.c, port_pipe_worker_cpu_ns then reports zero to the code that
   adjusts the number of drawing threads. */
static inline int pthread_getcpuclockid(pthread_t thread, clockid_t *clock)
{
	(void)thread;
	(void)clock;
	return ENOSYS;
}

/* The Vulkan backend asks glibc to release unused heap pages. This stub releases none. */
static inline int malloc_trim(size_t keep)
{
	(void)keep;
	return 0;
}

#define PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP PTHREAD_RECURSIVE_MUTEX_INITIALIZER

/* Open MoltenVK directly for the backend's "libvulkan.so.1" request. Homebrew's loader hides
   MoltenVK from a program that does not ask for portability drivers, and graphics_vulkan.c does not.
   A nonempty HALO2_PORT_MACOS_VULKAN overrides the path when running a test
   by hand. build.py removes that setting from the test environment. */
static inline void *port_mac_dlopen(const char *name, int flags)
{
	if (name && strcmp(name, "libvulkan.so.1") == 0)
	{
		const char *path = getenv("HALO2_PORT_MACOS_VULKAN");
		name = path && *path ? path : "/opt/homebrew/lib/libMoltenVK.dylib";
	}
	return dlopen(name, flags);
}
#define dlopen(name, how) port_mac_dlopen(name, how)

#endif
