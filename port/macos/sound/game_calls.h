/* port/macos/sound/game_calls.h adapts the game's 4-byte addresses to Mac pointers.
   See IDirectSoundBuffer_Release in buffer.c for object comparisons and set_methods in stream.c for calls. */
#ifndef PORT_MACOS_SOUND_GAME_CALLS_H
#define PORT_MACOS_SOUND_GAME_CALLS_H
#include <stdint.h>
#include "../pass/guest_bias.h"

/* PORT_MAC_OBJECT restores the full address of an object so it compares equal to the pointer in the port's lists.
   The game hands back only 4 bytes. The macro adds the window's base to a nonzero pointer with a zero upper half.
   Subtracting 1 makes zero wrap around, so one unsigned test accepts exactly 1 through 0xffffffff.
   NULL and full host pointers stay unchanged. host_bias.cpp already handles access through the pointer. */
#define PORT_MAC_OBJECT(p) \
    ((__typeof__(p))((uintptr_t)(p) - 1 < 0xffffffffu ? GUEST_BIAS | (uintptr_t)(p) : (uintptr_t)(p)))

/* PORT_MAC_SLOT makes a wrapper for the game's method table. The wrapper calls the original method through a
   pointer initialized to that method. The pointer is volatile to keep the call indirect.
   The game enters the wrapper through the program's second mapping (mirror in window.c). A method running there
   would see a second address for a directly named lock. The system would treat it as a different lock from the
   one the other threads use. The indirect call also lets host_bias.cpp restore the full addresses of the game's
   pointer arguments. */
#define PORT_MAC_SLOT(result, name, parameters, arguments)          \
    static result (METHOD *volatile name##_original) parameters = name; \
    static result METHOD name##_slot parameters                     \
    {                                                               \
        return name##_original arguments;                           \
    }
#endif
