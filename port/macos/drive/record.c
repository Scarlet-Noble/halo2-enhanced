/* port/macos/drive/record.c samples the game's thread for frames.py. With --record, driven.py loads this library
   into the loader with DYLD_INSERT_LIBRARIES. At load time begin() starts the sampler on a separate thread.
   HALO2_PORT_MACOS_RECORD names the binary file of uptime and thread CPU time in nanoseconds and up to DEEP
   addresses per sample. FILE.map lists images at startup. FILE.names collects library symbols during the run. */
#include <mach/mach.h>
#include <mach/mach_vm.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <stdint.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "../pass/guest_bias.h"

#define DEEP 28 /* frames.py has the same number */

struct row {
    uint64_t wall, worked, at[DEEP];
};

static thread_t game;
static FILE *names;

/* Read the previous frame pointer and saved return address. A short read also counts as failure. */
static int frame_read(uint64_t address, uint64_t frame[2])
{
    mach_vm_size_t got = 0;
    return mach_vm_read_overwrite(mach_task_self(), address, 16, (mach_vm_address_t)frame, &got) == KERN_SUCCESS && got == 16;
}

/* While the thread is suspended, avoid any lock it might hold. Only a failed suspend ends sampling here. */
static int sample_stack(uint64_t at[DEEP])
{
    arm_thread_state64_t state;
    mach_msg_type_number_t count = ARM_THREAD_STATE64_COUNT;
    int n = 0;
    if (thread_suspend(game))
        return 0;
    /* If the registers are unavailable, keep the time sample with its addresses still zero. */
    if (!thread_get_state(game, ARM_THREAD_STATE64, (thread_state_t)&state, &count)) {
        uint64_t frame = arm_thread_state64_get_fp(state), next[2];
        at[n++] = arm_thread_state64_get_pc(state);
        /* A function may still have its return address only in the link register. */
        at[n++] = arm_thread_state64_get_lr(state);
        while (n < DEEP && frame && !(frame & 7) && frame_read(frame, next)) {
            at[n++] = next[1] & 0x7fffffffffffull; /* without the signature of a return address */
            /* Older frames must be higher on this downward-growing stack. */
            if (next[0] <= frame)
                break;
            frame = next[0];
        }
    }
    thread_resume(game);
    return 1;
}

/* Look up library symbols as they appear, since libraries can load after startup.
   Wait until the game resumes because dladdr may take a lock. */
static void write_new_symbols(const uint64_t at[DEEP], FILE *names)
{
    static uint64_t seen[1 << 16]; /* Stop at 60,000 addresses so a search can always reach an empty slot. */
    static int count;
    for (int i = 0; i < DEEP && at[i]; i++) {
        uint64_t place = (at[i] >> 2) * 0x9e3779b97f4a7c15ull >> 48;
        Dl_info info;
        if (at[i] >= GUEST_BIAS && at[i] < GUEST_BIAS + (1ull << 32))
            continue; /* the game's own code, which game.elf names */
        while (seen[place] && seen[place] != at[i])
            place = (place + 1) & 0xffff;
        if (seen[place] || count >= 60000)
            continue;
        seen[place] = at[i];
        count++;
        /* Skip image zero. frames.py reads the loader's own symbols separately. */
        if (dladdr((void *)at[i], &info) && info.dli_sname && info.dli_fbase != _dyld_get_image_header(0))
            fprintf(names, "%llx %s\n", (unsigned long long)at[i], info.dli_sname);
    }
}

static void *record(void *file)
{
    /* Request priority 47 above the game's optional 45 so the sampler can resume the game promptly. */
    struct sched_param rank = {.sched_priority = 47};
    pthread_setschedparam(pthread_self(), SCHED_RR, &rank);
    for (;;) {
        struct row row = {0};
        thread_extended_info_data_t info;
        mach_msg_type_number_t count = THREAD_EXTENDED_INFO_COUNT;
        /* The work between samples adds to the requested sleep of 900 microseconds. */
        usleep(900);
        if (thread_info(game, THREAD_EXTENDED_INFO, (thread_info_t)&info, &count))
            return NULL;
        row.worked = info.pth_user_time + info.pth_system_time;
        row.wall = clock_gettime_nsec_np(CLOCK_UPTIME_RAW);
        if (!sample_stack(row.at))
            return NULL;
        fwrite(&row, sizeof(row), 1, file);
        write_new_symbols(row.at, names);
    }
}

__attribute__((constructor)) static void begin(void)
{
    const char *path = getenv("HALO2_PORT_MACOS_RECORD");
    char side_path[1100];
    pthread_t thread;
    FILE *file, *images;
    if (!path || !*path)
        return;
    /* The 'e' requests close-on-exec in case host/window.c restarts the loader. */
    snprintf(side_path, sizeof(side_path), "%s.map", path);
    file = fopen(path, "wbe");
    images = fopen(side_path, "we");
    snprintf(side_path, sizeof(side_path), "%s.names", path);
    names = fopen(side_path, "we");
    if (!file || !images || !names)
        return;
    setvbuf(names, NULL, _IOLBF, 0); /* Flush each name because the driver can kill the game without a final flush. */
    for (uint32_t i = 0; i < _dyld_image_count(); i++)
        fprintf(images, "%lx %lx %s\n", (unsigned long)_dyld_get_image_header(i), (unsigned long)_dyld_get_image_vmaddr_slide(i),
                _dyld_get_image_name(i));
    fclose(images);
    /* The loader runs the game on this first thread (loader/loader.c). */
    game = mach_thread_self();
    if (!pthread_create(&thread, NULL, record, file))
        pthread_detach(thread);
}
