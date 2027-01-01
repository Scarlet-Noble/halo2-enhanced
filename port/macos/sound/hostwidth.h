/* port/macos/sound/hostwidth.h: lets build.py's sound tests store game pointers
   at the Mac's own pointer width so they can run without a game image.
   See HOSTWIDTH in build.py. It suppresses game_address.h so the definitions below take its place.
   The game's build never includes this. */
#define PORT_MACOS_HOSTWIDTH
#define PORT_ADDRESS(type) type
#define PORT_STORE(pointer) (pointer)
#define PORT_LOAD(type, address) (address)
typedef unsigned char *port_game_address;

/* Read system_types.h first so DWORD and LONG stay 4 bytes. After the system headers,
   hide __aarch64__ so stream.c, decoder.c and state.h use full pointers in method tables. */
#include "system_types.h"
#include <dirent.h>
#include <dlfcn.h>
#include <float.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <time.h>
#undef __aarch64__
