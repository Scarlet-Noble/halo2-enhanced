/* 60 or 120 pictures a second in a level, where the console draws 30: HALO2_PORT_FRAME_RATE=60 or 120.

   The game's world goes on in 30 steps a second. Each turn of the main loop draws one picture, and
   the console's game waits for two refreshes of the display a turn. With the setting it waits for
   one, and every second turn has no step of the world (game_time_compute_frame_ticks keeps the half
   that is left over). port/compat/docs/picture_and_clock.md lists what that changes.

   With 120 a picture stays half a blank, and one in four has a step. The game's count of blanks goes on at 60 a second: its
   steps, its network and its films are made from that. The halves are counted beside it (graphics_device.c), and the time a
   picture ends is kept here in halves and told to the game in whole blanks. The menus stay at 60.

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
#include "frame_rate.h"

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

extern __int64 g_main_time_wait_begin_vblank_count;

/* graphics_device.c */
extern "C" __int64 __cdecl port_half_blanks(void);
extern "C" void __cdecl port_half_blank_wait(__int64 until);
extern "C" void __cdecl port_half_blank_pace(int half);

#define VBLANK_COUNT (*(__int64 volatile *)&g_vertical_blank_counts.current)
#define LAST_FRAME_VBLANK_COUNT (*(__int64 *)&g_main_time_last_frame_target_vblank)
#define k_maximum_frame_seconds 10.0f

/* the refreshes that a picture of a running level stays, at the least */
static short least_interval(void)
{
	return port_frame_rate() > 30 && !game_simulation_uses_network() ? 1 : 2;
}

/* The picture's interval. The console's two are for a level, the main menu and the Press Start screen;
   the screens behind the main menu have the display's own */
static short wanted_interval(void)
{
	short const display = g_runtime_device_configuration.interval;
	short const least = least_interval();
	if (g_current_game->is_running &&
		(g_current_game->game_mode != _game_mode_main_menu || window_manager_main_menu_focused()) && display < least)
		return least;
	return display;
}

/* The menus' clock takes the whole milliseconds of each picture (window_manager_update) and loses the rest: 1 in 100 at 30
   pictures a second and 4 in 100 at 60. This gives back what is lost with more than 30 */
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

/* ---- halves of a blank, for 120 pictures a second ---- */

static bool g_by_halves;
static __int64 g_half_target;   /* where the picture ends */
static __int64 g_half_wait_end; /* the first half after the last wait */
static __int64 g_target_told;   /* the same end as the game was told it. Another value there: the game began its clock anew */

static real g_picture_seconds = 1.0f / 30.0f; /* how long a picture is to stay */
static double g_picture_clock;

float port_picture_share(void)
{
	real const share = g_picture_seconds * (real)g_game_time_globals->ticks_per_second;
	return share < 1.0f ? share : 1.0f;
}

double port_picture_clock(void)
{
	return g_picture_clock;
}

static bool wants_halves(void)
{
	return port_frame_rate() == 120 && main_time_is_synced_to_vblank() && g_runtime_device_configuration.interval == 1 &&
		g_current_game->game_mode != _game_mode_main_menu && !game_simulation_uses_network();
}

bool port_wait_by_halves(void)
{
	if (!g_by_halves || LAST_FRAME_VBLANK_COUNT != g_target_told)
		return false;
	g_main_time_wait_begin_vblank_count = VBLANK_COUNT + 1;
	port_half_blank_wait(g_half_target - 1);
	g_half_wait_end = port_half_blanks() + 1;
	g_main_time_wait_end_vblank_count = VBLANK_COUNT + 1;
	g_frame_timing.frame_due = g_half_wait_end <= g_half_target;
	return true;
}

void port_pace_by_halves(bool begin)
{
	port_half_blank_pace(begin && g_by_halves);
}

/* the seconds of the picture that begins, and its end */
static real advance_by_halves(long rate)
{
	__int64 const now = port_half_blanks();
	if (!g_by_halves || LAST_FRAME_VBLANK_COUNT != g_target_told)
	{
		g_half_target = now + (LAST_FRAME_VBLANK_COUNT - VBLANK_COUNT) * 2;
		g_half_wait_end = g_half_target;
	}
	__int64 target = (g_half_wait_end > g_half_target ? g_half_wait_end : g_half_target) + 1;
	if (now > target)
		target = now;
	real const seconds = (real)(target - g_half_target) / (real)(rate * 2);
	__int64 const told = VBLANK_COUNT + (target - now + 1) / 2;
	g_half_target = target;
	if (told > LAST_FRAME_VBLANK_COUNT)
		LAST_FRAME_VBLANK_COUNT = told;
	g_target_told = LAST_FRAME_VBLANK_COUNT;
	g_frame_timing.requested_interval = 1;
	g_frame_timing.frame_interval = 1;
	g_picture_seconds = 0.5f / (real)rate;
	return seconds;
}

/* the same by whole blanks */
static real advance_by_blanks(long rate)
{
	__int64 target = LAST_FRAME_VBLANK_COUNT > g_main_time_wait_end_vblank_count ?
		LAST_FRAME_VBLANK_COUNT : g_main_time_wait_end_vblank_count;
	if (main_time_is_synced_to_vblank())
	{
		g_frame_timing.requested_interval = wanted_interval();
		g_frame_timing.frame_interval = g_frame_timing.requested_interval;
		target += g_frame_timing.frame_interval;
		g_picture_seconds = (real)g_frame_timing.frame_interval / (real)rate;
	}
	/* a display past the target already: its count is the time */
	if (VBLANK_COUNT > target)
		target = VBLANK_COUNT;
	real const seconds = (real)(target - LAST_FRAME_VBLANK_COUNT) / (real)rate;
	LAST_FRAME_VBLANK_COUNT = target;
	return seconds;
}

real main_time_advance_frame(void)
{
	long const game_time = g_current_game && g_current_game->is_running ? g_game_time_globals->game_time : 0;
	dword const now = GetTickCount();
	long const rate = g_video_refresh_rate > 0 ? g_video_refresh_rate : k_default_video_refresh_rate;
	bool const by_halves = wants_halves();
	real seconds = by_halves ? advance_by_halves(rate) : advance_by_blanks(rate);
	g_by_halves = by_halves;
	seconds = seconds < 0.0f ? 0.0f : seconds > k_maximum_frame_seconds ? k_maximum_frame_seconds : seconds;

	g_picture_clock += seconds;

	g_main_time_last_game_time = game_time;
	/* the millisecond clock starts again from 0 after 49 days: the high half counts that */
	if (now < g_main_time_last_tick_count.parts.low)
		g_main_time_last_tick_count.parts.high++;
	g_main_time_last_tick_count.parts.low = now;
	g_main_time_last_update_vblank_count = VBLANK_COUNT;
	if (port_frame_rate() > 30)
		keep_menu_clock(seconds);
	return seconds;
}
