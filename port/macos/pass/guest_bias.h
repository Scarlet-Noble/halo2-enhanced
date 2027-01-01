/* port/macos/pass/guest_bias.h gives the base of the game's 4 GB window. See reserve in host/window.c.
   The low 32 bits are clear so OR leaves the game's address intact. port/macos/memory.s has the same number. */
#define GUEST_BIAS 0x10000000000ULL
