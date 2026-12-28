/* port/macos/host/display.c: when the Mac's display shows its pictures, for the game's clock of 60 or 120 blanks a second
   (graphics_device.c's port_vblank_main).

   By a clock of its own a picture comes now shortly before a refresh and now shortly after one. On a display with 120
   refreshes a second some then stay for one refresh and the next for three, and a view that turns evenly shakes. So the
   clock is moved, by a ten-thousandth of a second a blank at most, until each blank comes shortly after a refresh.

   CoreVideo is opened by name, so that a Mac without this call only goes on by the clock. */
#include <CoreGraphics/CoreGraphics.h>
#include <CoreVideo/CVDisplayLink.h>
#include <dlfcn.h>
#include <mach/mach_time.h>
#include <stdint.h>
#include <time.h>

#define MOST_A_BLANK 100000.0  /* nanoseconds */
#define SHARE_A_BLANK 0.1      /* of what is left */
#define AFTER_REFRESH 0.15     /* of a refresh: where the blank is to be */

static uint64_t seen_refresh; /* the time of one, in nanoseconds of the clock that stops in sleep; 0: none yet */
static uint64_t seen_period;
static mach_timebase_info_data_t base;

static CVReturn on_refresh(CVDisplayLinkRef link, const CVTimeStamp *now, const CVTimeStamp *shown, CVOptionFlags in,
                           CVOptionFlags *out, void *unused)
{
    (void)link, (void)now, (void)in, (void)out, (void)unused;
    if ((shown->flags & kCVTimeStampHostTimeValid) && (shown->flags & kCVTimeStampVideoRefreshPeriodValid) &&
        shown->videoTimeScale > 0) {
        __atomic_store_n(&seen_period, (uint64_t)(1e9 * shown->videoRefreshPeriod / shown->videoTimeScale), __ATOMIC_RELAXED);
        __atomic_store_n(&seen_refresh, shown->hostTime * base.numer / base.denom, __ATOMIC_RELEASE);
    }
    return kCVReturnSuccess;
}

void port_mac_display_begin(void)
{
    static CVDisplayLinkRef link;
    void *video = link ? NULL : dlopen("/System/Library/Frameworks/CoreVideo.framework/CoreVideo", RTLD_NOW);
    if (!video)
        return;
    __typeof__(&CVDisplayLinkCreateWithActiveCGDisplays) make = dlsym(video, "CVDisplayLinkCreateWithActiveCGDisplays");
    __typeof__(&CVDisplayLinkSetOutputCallback) tell = dlsym(video, "CVDisplayLinkSetOutputCallback");
    __typeof__(&CVDisplayLinkStart) start = dlsym(video, "CVDisplayLinkStart");
    mach_timebase_info(&base);
    if (make && tell && start && make(&link) == kCVReturnSuccess && tell(link, on_refresh, NULL) == kCVReturnSuccess)
        start(link);
}

/* the most pictures a second that the main display shows, 0 when it does not say */
int port_mac_display_rate(void)
{
    void *graphics = dlopen("/System/Library/Frameworks/CoreGraphics.framework/CoreGraphics", RTLD_NOW);
    if (!graphics)
        return 0;
    __typeof__(&CGMainDisplayID) display = dlsym(graphics, "CGMainDisplayID");
    __typeof__(&CGDisplayCopyDisplayMode) mode_of = dlsym(graphics, "CGDisplayCopyDisplayMode");
    __typeof__(&CGDisplayModeGetRefreshRate) rate_of = dlsym(graphics, "CGDisplayModeGetRefreshRate");
    __typeof__(&CGDisplayModeRelease) release = dlsym(graphics, "CGDisplayModeRelease");
    CGDisplayModeRef const mode = display && mode_of && rate_of && release ? mode_of(display()) : NULL;
    if (!mode)
        return 0;
    double const rate = rate_of(mode);
    release(mode);
    return (int)(rate + 0.5);
}

/* how far the blank at NEXT (CLOCK_MONOTONIC) is to be moved, in nanoseconds. PERIOD is the time between two. 0 for a
   display whose refreshes do not go into it a whole number of times */
long port_mac_display_nudge(const struct timespec *next, long period)
{
    uint64_t const refresh = __atomic_load_n(&seen_refresh, __ATOMIC_ACQUIRE);
    double const step = (double)__atomic_load_n(&seen_period, __ATOMIC_RELAXED);
    struct timespec now;
    if (!refresh || step < 1e6)
        return 0;
    double const times = (double)period / step;
    long const whole = (long)(times + 0.5);
    if (whole < 1 || times - (double)whole > 0.01 * times || (double)whole - times > 0.01 * times)
        return 0;
    /* the two clocks differ by the time the Mac has slept */
    clock_gettime(CLOCK_MONOTONIC, &now);
    double const left = (double)(next->tv_sec - now.tv_sec) * 1e9 + (double)(next->tv_nsec - now.tv_nsec);
    double const at = (double)(int64_t)(clock_gettime_nsec_np(CLOCK_UPTIME_RAW) - refresh) + left;
    double off = at / step - AFTER_REFRESH;
    off -= (double)(int64_t)off;
    if (off > 0.5)
        off -= 1.0;
    else if (off < -0.5)
        off += 1.0;
    double move = -off * step * SHARE_A_BLANK;
    return (long)(move > MOST_A_BLANK ? MOST_A_BLANK : move < -MOST_A_BLANK ? -MOST_A_BLANK : move);
}
