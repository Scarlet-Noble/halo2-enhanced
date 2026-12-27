/* 60 pictures a second in a level, where the console draws 30: HALO2_PORT_FRAME_RATE=60.

   The game's world goes on in 30 steps a second. Each turn of the main loop draws one picture, and
   the console's game waits for two refreshes of the display a turn. With the setting it waits for
   one, and every second turn has no step of the world (game_time_compute_frame_ticks keeps the half
   that is left over). port/compat/docs/picture_and_clock.md lists what that changes.

   Without the setting, and in a game over a network, this does what main_time_advance_frame in
   src/main_frame_timing.cpp does.

   This file uses the game's build flags. port/link/doubled_known.tsv selects this definition. */

#include "vertical_blank_counts.h"
#include "render_device_settings.h"
#include "base_definitions.h"
#include "globals.h"
#include "game_loop.h"
#include <xtl.h>
#include "main_frame_timing.h"
#include "render_device.h"
#include "game_state_module_callbacks.h"
#include "window_manager_events.h"
#include "window_manager_variables.h"

/* the game's records, whose wholes are in main_frame_timing.cpp */
struct s_frame_timing
{
	short frame_interval;
	short requested_interval;
	bool frame_due;
};
union u_tick_count
{
	__int64 value;
	struct
	{
		dword low;
		dword high;
	} parts;
};

extern s_frame_timing g_frame_timing;
extern u_tick_count g_main_time_last_tick_count;
extern __int64 g_main_time_wait_end_vblank_count;
extern long g_main_time_last_game_time;
extern __int64 g_main_time_last_update_vblank_count;

/* graphics_device.c: 30 or 60 */
extern "C" int __cdecl port_frame_rate(void);

#define VBLANK_COUNT (*(__int64 volatile *)&g_vertical_blank_counts.current)
#define LAST_FRAME_VBLANK_COUNT (*(__int64 *)&g_main_time_last_frame_vblank_count)
#define k_maximum_frame_seconds 10.0f

/* the refreshes that a picture of a running level stays, at the least */
static short least_interval(void)
{
	return port_frame_rate() == 60 && !game_mode_uses_network() ? 1 : 2;
}

/* The picture's interval. The console's two are for a level, the main menu and the Press Start screen;
   the screens behind the main menu have the display's own */
static short wanted_interval(void)
{
	short const display = g_runtime_device_configuration.interval;
	short const least = least_interval();
	if (g_current_game->is_running &&
		(g_current_game->game_type != _game_loop_state_main_menu || window_manager_main_menu_focused()) && display < least)
		return least;
	return display;
}

/* The menus' clock takes the whole milliseconds of each picture (window_manager_update) and loses the rest: 1 in 100 at 30
   pictures a second and 4 in 100 at 60. This gives back what is lost at 60 */
static void keep_menu_clock(real seconds)
{
	static real lost;
	real const milliseconds = seconds * 1000.0f;
	lost += milliseconds - (real)(long)milliseconds;
	if (lost >= 1.0f)
	{
		lost -= 1.0f;
		g_window_manager_time_ms++;
	}
}

real main_time_advance_frame(void)
{
	__int64 target = LAST_FRAME_VBLANK_COUNT > g_main_time_wait_end_vblank_count ?
		LAST_FRAME_VBLANK_COUNT : g_main_time_wait_end_vblank_count;
	long const game_time = g_current_game && g_current_game->is_running ? g_game_time_globals->game_time : 0;
	dword const now = GetTickCount();
	long const rate = g_video_refresh_rate > 0 ? g_video_refresh_rate : k_default_video_refresh_rate;
	real seconds;

	if (main_time_is_synced_to_vblank())
	{
		g_frame_timing.requested_interval = wanted_interval();
		g_frame_timing.frame_interval = g_frame_timing.requested_interval;
		target += g_frame_timing.frame_interval;
	}
	/* a display past the target already: its count is the time */
	if (VBLANK_COUNT > target)
		target = VBLANK_COUNT;
	seconds = (real)(target - LAST_FRAME_VBLANK_COUNT) / (real)rate;
	seconds = seconds < 0.0f ? 0.0f : seconds > k_maximum_frame_seconds ? k_maximum_frame_seconds : seconds;

	g_main_time_last_game_time = game_time;
	LAST_FRAME_VBLANK_COUNT = target;
	/* the millisecond clock starts again from 0 after 49 days: the high half counts that */
	if (now < g_main_time_last_tick_count.parts.low)
		g_main_time_last_tick_count.parts.high++;
	g_main_time_last_tick_count.parts.low = now;
	g_main_time_last_update_vblank_count = VBLANK_COUNT;
	if (port_frame_rate() == 60)
		keep_menu_clock(seconds);
	return seconds;
}
