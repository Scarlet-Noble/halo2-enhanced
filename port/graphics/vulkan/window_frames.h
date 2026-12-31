/* port/graphics/vulkan/window_frames.h submits each frame and supplies its pixels to the window.
   Start at port_vulkan_present, which can record a copy for the window.
   port_vulkan_window_frame returns 1 when it supplies a frame. The pixels stay valid
   until the caller calls port_vulkan_window_shown, which must follow each success.
   Part of graphics_vulkan.c. */

/* ---- when the window can take a frame ----

   With the window on (port/window), or when the frame file's writer thread wants the frame, the present's
   own commands try to copy the image into a buffer of host memory. The frame is handed on
   once the card has finished it. At a present the window gets the newest earlier frame it has not had yet (its submission
   waited for if need be), and otherwise this present's own frame if that one is known finished.
   So the window is usually a frame behind while presents go without a wait, at once while they
   wait. Frames reach it in order, and any older copies left are dropped.
   Each copy keeps the number of the submission that carries it (port_vk_submitted), so it is
   known finished once port_vk_finished reaches it. */
#ifdef PORT_MACOS_COMPAT_H
/* (the Mac's window reads a frame where it lies, and for two or three more pictures: port/macos/host/shown.c) */
#define PORT_VULKAN_WINDOW_COPIES 6
#else
#define PORT_VULKAN_WINDOW_COPIES 3
#endif
struct port_vk_window_copy
{
	VkBuffer buffer;
	VkDeviceMemory memory;
	unsigned char *bytes;
	VkDeviceSize size;
	int filled;              /* a frame copied here, not handed on yet */
	uint64_t number;         /* the submission that carries the copy */
	unsigned long frame;     /* the frame's number */
	DWORD width, height, format;
};
static struct port_vk_window_copy port_vk_window_copies[PORT_VULKAN_WINDOW_COPIES];

/* waits for the submission numbered NUMBER (and everything before it) if
   it is not known finished; 1 when finished, 0 when it is not given to the
   card yet or the wait failed */
static int port_vk_wait_number(uint64_t number)
{
	int k, wait = -1;
	if (number <= port_vk_finished)
		return 1;
	/* A fence signals that its submission and all earlier ones finished.
	   Pick the earliest pending submission that covers the requested number. */
	for (k = 0; k < PORT_VULKAN_SUBMITS; k++)
		if (port_vk_pending[k] && port_vk_numbers[k] >= number &&
			(wait < 0 || port_vk_numbers[k] < port_vk_numbers[wait]))
			wait = k;
	if (wait < 0)
		return 0;   /* not given yet (still being recorded) */
	return port_vk_wait_submission(wait, "something in an earlier picture");
}

/* whether there are copies not handed on yet and all are finished: taking one
   (port_vulkan_window_frame) then waits for nothing */
int port_vulkan_window_ready(void)
{
	int k, ready = 0;
	pthread_mutex_lock(&port_vulkan_lock);
	if (port_vulkan_state > 0)
	{
		for (k = 0; k < PORT_VULKAN_WINDOW_COPIES; k++)
			ready |= port_vk_window_copies[k].filled;
		if (ready)
		{
			port_vk_finished_look();
			for (k = 0; k < PORT_VULKAN_WINDOW_COPIES; k++)
				if (port_vk_window_copies[k].filled && port_vk_window_copies[k].number > port_vk_finished)
					ready = 0;
		}
	}
	pthread_mutex_unlock(&port_vulkan_lock);
	return ready;
}

/* the copy of a color image into a free window buffer (made, or made
   larger, when first needed), recorded into the current command buffer;
   1 when recorded */
static struct port_vulkan_image *port_vk_window_image;   /* the picture in the size asked for */

/* a larger picture in the size that was asked for, or itself */
static struct port_vulkan_image *port_vk_window_sized(struct port_vulkan_image *image)
{
	DWORD const lines = port_vk_picture_lines;
	if (port_vk_image_scale(image) == 1 || !lines || lines == image->height * port_vk_image_scale(image))
		return image;
	if (!port_vk_window_image)
		port_vk_window_image = port_vk_copy_image(lines * image->width / image->height, lines, 1);
	return port_vk_window_image && port_vk_begin() && port_vk_scale_copy(image, port_vk_window_image) ?
		port_vk_window_image : image;
}

/* whether the window still reads the frame it was handed from this buffer */
static int port_vk_window_reads(struct port_vk_window_copy const *copy)
{
#ifdef PORT_MACOS_COMPAT_H
	return port_mac_show_reads(copy->bytes);
#else
	(void)copy;
	return 0;
#endif
}

static int port_vk_window_record(struct port_vulkan_image *image, struct port_target const *target, unsigned long frame)
{
	struct port_vk_window_copy *copy = NULL;
	VkDeviceSize size;
	VkBufferImageCopy region;
	int k;
	if (image->depth || image->swizzled)
		return 0;
	image = port_vk_window_sized(image);
	size = (VkDeviceSize)image->width * image->height * 4 * port_vk_image_scale(image) * port_vk_image_scale(image);
	/* a buffer the window has had its frame from, or never used (a copy
	   handed on or passed over was finished, so nothing still writes it);
	   with none, the oldest frame not handed on is let go, once finished */
	for (k = 0; k < PORT_VULKAN_WINDOW_COPIES && !copy; k++)
		if (!port_vk_window_copies[k].filled && !port_vk_window_reads(&port_vk_window_copies[k]))
			copy = &port_vk_window_copies[k];
	if (!copy)
		for (k = 0; k < PORT_VULKAN_WINDOW_COPIES; k++)
			if (!copy || port_vk_window_copies[k].frame < copy->frame)
				copy = &port_vk_window_copies[k];
	if (copy->filled && !port_vk_wait_number(copy->number) && !port_vk_flush(PORT_DRAIN_BUFFER))
		return 0;
	copy->filled = 0;
	for (k = 0; k < 400 && port_vk_window_reads(copy); k++)
	{
		struct timespec const rest = { 0, 250000 };
		nanosleep(&rest, NULL);
	}
	if (copy->size < size)
	{
		if (copy->buffer)
		{
			/* A free slot's last copy has finished. For a filled slot
			   we waited above. No other command uses this buffer, so
			   growing it need not submit and wait for the new picture. */
#ifdef PORT_MACOS_COMPAT_H
			port_mac_show_forget(copy->bytes);
#endif
			vkDestroyBuffer(port_vk_device, copy->buffer, NULL);
			vkFreeMemory(port_vk_device, copy->memory, NULL);
			memset(copy, 0, sizeof(*copy));
		}
		if (!port_vk_host_buffer(size, VK_BUFFER_USAGE_TRANSFER_DST_BIT, PORT_VK_FOR_PROCESSOR, &copy->buffer, &copy->memory, &copy->bytes))
		{
			port_graphics_note("graphics: no buffer for the window's frames: the window's frame is read back with a "
				"wait");
			memset(copy, 0, sizeof(*copy));
			return 0;
		}
		copy->size = size;
	}
	if (!port_vk_begin())
		return 0;
	port_vk_layout(image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
	port_vk_copy_region(image, &region);
	region.bufferRowLength = image->width * port_vk_image_scale(image);
	port_time_count(PORT_COUNT_COPIES);
	port_vk_close_pass();
	vkCmdCopyImageToBuffer(port_vk_commands, image->image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, copy->buffer, 1,
		&region);
	copy->filled = 1;
	copy->number = port_vk_submitted + 1;   /* the submission the current commands go in */
	copy->frame = frame;
	copy->width = image->width * port_vk_image_scale(image);
	copy->height = image->height * port_vk_image_scale(image);
	copy->format = target->format;
	return 1;
}

#ifdef PORT_ANDROID_APP
#define PORT_VK_WINDOW_RENDERER
#include "window_direct.h"
#undef PORT_VK_WINDOW_RENDERER

/* The game thread is borrowing the device. Return 1 for a presented
   picture, 2 if the window skipped it, 0 for ordinary delivery, or -1
   to retry this picture. port_vulkan_present can still submit unfinished
   commands after a failed attempt. */
int port_vulkan_direct(struct port_target const *target, D3DGAMMARAMP const *curve)
{
	int shown = 0;
	pthread_mutex_lock(&port_vulkan_lock);
	if (port_vulkan_state > 0 && port_vk_can_present && !port_vk_window.unavailable && !port_vulkan_check)
	{
		if (port_vk_window.refused)
		{
			struct port_window_device retry = {.operation = PORT_WINDOW_RETRY};
			port_vk_window.refused = !port_window_on_device(&retry, 0, 0);
		}
		struct port_vulkan_image *image = port_vk_window.refused ? NULL : port_vk_image_of(target, 0);
		if (image && image->image_newer && !image->memory_newer && !image->depth && !image->swizzled)
		{
			shown = port_vk_show_direct(image, curve);
			if (!shown)
				shown = -1;
		}
		if (shown > 0)
		{
			port_vk_pipelines_give_back();
			port_vk_corners_frame();
			port_vk_window_frames += shown == 1;
		}
	}
	pthread_mutex_unlock(&port_vulkan_lock);
	return shown;
}

/* Called with the renderer lock, before the fences, device or instance go away. */
static void port_vk_window_release(void)
{
	struct port_window_device job = {.operation = port_vk_hung ? PORT_WINDOW_ABANDON : PORT_WINDOW_RELEASE};
	if (port_vk_can_present)
		port_window_on_device(&job, 0, 0);
	port_vk_can_present = 0;
	port_vk_free_window_resources();
}
#else
static void port_vk_window_release(void)
{
}
#endif

/* Brings the target's image up to date with memory and submits the frame's commands.
   Returns 1 if both succeed, or 0 if they fail or there is no image.
   With copy_frame set it also tries to record a copy of the image for the window or the
   frame file, under the number frame. *copied is 1 if that copy was recorded, else 0.
   Submission waits for the card only when the frame check is on (image->shadow).
   Preparing the image or making room for the copy can also require a wait. */
int port_vulkan_present(struct port_target const *target, int copy_frame, unsigned long frame, int *copied)
{
	struct port_vulkan_image *image;
	int settled = 0;
	*copied = 0;
	pthread_mutex_lock(&port_vulkan_lock);
	image = port_vulkan_state > 0 ? port_vk_image_of(target, 0) : NULL;
	if (image)
	{
		settled = port_vk_bring_memory(image);
		if (settled && copy_frame)
			*copied = port_vk_window_record(image, target, frame);
		/* without the check the frame's commands go to the host device
		   without a wait (the frame file can take the window's copy
		   or read through port_vulkan_sync, which waits) */
		settled = settled && (image->shadow ? port_vk_flush(PORT_DRAIN_PRESENT) : port_vk_give(1));
		if (settled && image->shadow)
		{
			port_time_enter(PORT_TIME_CHECK);
			port_vk_check_frame(image);
			port_time_leave();
		}
		if (settled)
			port_vk_pipelines_give_back();
	}
	port_vk_corners_frame();
	pthread_mutex_unlock(&port_vulkan_lock);
	return settled;
}

/* how many skipped frames had commands to submit (port_vulkan_give), for the notes */
static unsigned long port_vk_given_left_out;

/* Submits the commands recorded for a skipped frame without waiting for the card.
   A skipped frame can still draw (port_target_passed in graphics_target.c).
   Holding that work until the next drawn frame could make the program wait
   for hundreds of frames at once.
   Returns 1 if it submits commands successfully. Returns 0 if there is
   nothing to submit, the backend is inactive or submission fails. */
int port_vulkan_give(void)
{
	int given = 0;
	pthread_mutex_lock(&port_vulkan_lock);
	if (port_vulkan_state > 0 && port_vk_recording)
		given = port_vk_give(1);
	port_vk_given_left_out += given;
	pthread_mutex_unlock(&port_vulkan_lock);
	return given;
}

unsigned long port_vulkan_given_left_out(void)
{
	return port_vk_given_left_out;
}

/* Whether the card finishes within a few milliseconds (4, and 2 with 120 pictures a second). The picture is then still in time for the display's next refresh,
   which comes 7 ms after a blank with 120 a second (port/macos/host/display.c) */
static int port_vk_finished_soon(uint64_t number)
{
	struct timespec const rest = { 0, 250000 };
	int tries;
	for (tries = 0; tries < (port_frame_rate() == 120 ? 8 : 16); tries++)
	{
		port_vk_finished_look();
		if (number <= port_vk_finished)
			return 1;
		nanosleep(&rest, NULL);
	}
	return 0;
}

/* With even pictures: whether the window gets this present's own frame. When the card is late once, the window goes on a
   frame behind, evenly, and the game does not wait. After two seconds with every frame in time it gets its own again */
static int port_vk_own_frame_goes(struct port_vk_window_copy const *own)
{
	static int behind, in_time;
	if (!behind)
	{
		if (port_vk_finished_soon(own->number))
			return 1;
		behind = 1;
		in_time = 0;
		return 0;
	}
	port_vk_finished_look();
	in_time = own->number <= port_vk_finished ? in_time + 1 : 0;
	if (in_time < 2 * port_frame_rate())
		return 0;
	behind = 0;
	return 1;
}

/* Hands on the next copied frame: returns 1 with its pixels (width * 4 bytes a row), size, format
   and number, or 0 if there is none to hand on yet. The section comment at the top says which frame it picks,
   and with own_wanted it may be this present's own (port_vk_own_frame_goes).
   A 1 leaves port_vk_window_lock held, so that the program's end does not free the pixels.
   The caller must then call port_vulkan_window_shown, which releases it. */
int port_vulkan_window_frame(unsigned long present_frame, unsigned long last_taken_frame, int own_wanted,
	unsigned char const **pixels,
	DWORD *width, DWORD *height, DWORD *format, unsigned long *frame)
{
	struct port_vk_window_copy *before = NULL, *own = NULL, *best = NULL;
	int k;
	pthread_mutex_lock(&port_vk_window_lock);
	pthread_mutex_lock(&port_vulkan_lock);
	if (port_vulkan_state > 0)
	{
		/* the newest frame before this present's that the window has not
		   had, and this present's own */
		for (k = 0; k < PORT_VULKAN_WINDOW_COPIES; k++)
		{
			struct port_vk_window_copy *copy = &port_vk_window_copies[k];
			if (copy->filled && copy->frame <= last_taken_frame && copy->number <= port_vk_finished)
				copy->filled = 0;   /* overtaken by a frame read back for the window, and finished */
			if (!copy->filled || copy->frame <= last_taken_frame)
				continue;
			if (copy->frame < present_frame)
			{
				if (!before || copy->frame > before->frame)
					before = copy;
			}
			else if (copy->frame == present_frame)
				own = copy;
		}
		if (own && own_wanted && port_vk_own_frame_goes(own))
			best = own;
		else if (before)
		{
			/* given at least a present ago: waited for if need be */
			if (port_vk_wait_number(before->number))
				best = before;
		}
		else if (own && own->number <= port_vk_finished)
			best = own;   /* known finished at its own present */
		/* this present's frame is not waited for here: a copy not
		   known finished stays for a later present */
		if (best)
		{
			port_vk_to_read(best->memory);
			*pixels = best->bytes;
			*width = best->width;
			*height = best->height;
			*format = best->format;
			*frame = best->frame;
			/* it and any older frame are let go (an older one is finished,
			   being given before it) */
			for (k = 0; k < PORT_VULKAN_WINDOW_COPIES; k++)
				if (port_vk_window_copies[k].filled && port_vk_window_copies[k].frame <= best->frame)
					port_vk_window_copies[k].filled = 0;
			port_vk_window_frames++;
		}
	}
	pthread_mutex_unlock(&port_vulkan_lock);
	port_vk_window_held = best != NULL;
	if (!best)
		pthread_mutex_unlock(&port_vk_window_lock);
	return best != NULL;
}

void port_vulkan_window_shown(void)
{
	port_vk_window_held = 0;
	pthread_mutex_unlock(&port_vk_window_lock);
}
