/* Runtime calls for the macOS graphics and window tests.
   The plain build cannot map video memory at 0x83145000 because macOS arm64
   reserves the low 4 GB. Start at port_host_map_twin to see where the
   lp64+bias build requests the two views of the same bytes. */
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <unistd.h>

#include "../../runtime/host_faults.h"
#include "../../runtime/host_memory.h"

/* build.py compiles this file without the LLVM pass. In the biased build,
   PORT_MACOS_BASE must match the base host_bias.cpp uses for device accesses. */
#ifndef PORT_MACOS_BASE
#define PORT_MACOS_BASE 0ull
#endif

/* Aligns a video memory view to the Mac's pages and applies the build's base address.
   On 16 KB pages both video addresses fall 4 KB into a page. Include those first
   4 KB so the mapping reaches the end of the view. */
static void *port_mac_view(void *address, size_t *length)
{
	uintptr_t const page = (uintptr_t)getpagesize(), at = (uintptr_t)address;
	*length += at & (page - 1);
	return (void *)((uintptr_t)PORT_MACOS_BASE | (at & ~(page - 1)));
}

/* Map one shared block at both video addresses. Return 0 only if both mappings land
   at the requested page boundaries. Otherwise remove any views we mapped and return
   PORT_HOST_TWIN_TAKEN. Return -1 if we cannot create or size the shared block.

   graphics_memory.c retries with NULL for the second address to get one view.
   This test implementation still requests a second mapping at PORT_MACOS_BASE. */
int PORT_HOST_CALL port_host_map_twin(void *first, void *second, size_t length)
{
	char name[32];
	size_t first_length = length, second_length = length;
	void *first_page = port_mac_view(first, &first_length);
	void *second_page = port_mac_view(second, &second_length);
	void *first_view, *second_view;
	int file;
	/* Both views start at offset zero in the same shared memory object. */
	snprintf(name, sizeof(name), "/halo2-twin-%d", (int)getpid());
	shm_unlink(name);
	file = shm_open(name, O_RDWR | O_CREAT | O_EXCL, 0600);
	if (file < 0)
		return -1;
	/* The open descriptor keeps the block alive after its name is gone. */
	shm_unlink(name);
	if (ftruncate(file, (off_t)first_length) != 0)
	{
		close(file);
		return -1;
	}

	/* MAP_FIXED could overwrite an existing mapping. Check the returned addresses instead. */
	first_view = mmap(first_page, first_length, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
	second_view = mmap(second_page, second_length, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0);
	close(file);
	if (first_view == first_page && second_view == second_page)
		return 0;
	/* Undo even a successful first mapping if the second missed its address. */
	if (first_view != MAP_FAILED)
		munmap(first_view, first_length);
	if (second_view != MAP_FAILED)
		munmap(second_view, second_length);
	return PORT_HOST_TWIN_TAKEN;
}

/* The tests discard the callback for changes to physical memory. */
void PORT_HOST_CALL port_host_physical_protect_call(port_host_physical_protected call)
{
	(void)call;
}

/* This stub reports that it installed no alternate stack for crash reports. */
int PORT_HOST_CALL port_host_fault_stack(void)
{
	return 0;
}

/* A window close request leaves the test running so it can report its result. */
void PORT_HOST_CALL port_host_interrupt(void)
{
}

/* The window needs these gamepad and player calls even though the graphics
   tests supply no gamepad input and save no player settings. */
#include "../../runtime/host_input.h"
#include "../../runtime/host_player.h"
#include "../../runtime/runtime.h"

void PORT_HOST_CALL port_gamepad_connect(int port) { (void)port; }
int PORT_HOST_CALL port_gamepad_claim(void) { return -1; }
void PORT_HOST_CALL port_gamepad_set_state(int port, unsigned short buttons, const unsigned char analog[8],
	short left_x, short left_y, short right_x, short right_y)
{
	(void)port, (void)buttons, (void)analog, (void)left_x, (void)left_y, (void)right_x, (void)right_y;
}

int PORT_HOST_CALL port_gamepad_state_read(int port)
{
	(void)port;
	return 0;
}

unsigned PORT_HOST_CALL port_gamepad_forgotten(void) { return 0; }

void PORT_HOST_CALL port_gamepad_port_calls(int port, void (PORT_HOST_CALL *before_read)(int port))
{
	(void)port, (void)before_read;
}
void PORT_HOST_CALL port_gamepad_beside(int port, unsigned short buttons, const unsigned char analog[8],
	short left_x, short left_y, short right_x, short right_y)
{
	port_gamepad_set_state(port, buttons, analog, left_x, left_y, right_x, right_y);
}

int PORT_HOST_CALL port_gamepad_beside_there(int port)
{
	(void)port;
	return 0;
}
void PORT_HOST_CALL port_gamepad_away(unsigned ports) { (void)ports; }
int PORT_HOST_CALL port_gamepad_seat(int port) { return port; }
int PORT_HOST_CALL port_gamepad_lend(int port, unsigned short buttons, const unsigned char analog[8],
	short left_x, short left_y, short right_x, short right_y)
{
	port_gamepad_set_state(port, buttons, analog, left_x, left_y, right_x, right_y);
	return 0;
}
int PORT_HOST_CALL port_gamepad_script_port(void) { return -1; }
void PORT_HOST_CALL port_host_player_no_window(const char *why) { fprintf(stderr, "no window: %s\n", why); }

/* Copies the tests' root folder from HALO2_PORT_ROOT alone. Returns 0 if it is set and fits in the buffer.
   An empty value fits in one byte, so port_own_file then builds a path starting with '/'. */
int port_root_folder(char *folder, size_t size)
{
	const char *value = getenv("HALO2_PORT_ROOT");
	return !(value && snprintf(folder, size, "%s", value) < (int)size);
}
