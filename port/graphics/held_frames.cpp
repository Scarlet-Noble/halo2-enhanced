/* Shows the first picture after a cut without the pause before it.

   After a cut, a return to a checkpoint or a new part of a level the game draws two pictures it
   does not show, so that their textures and geometry are asked for, and waits for them in the third.
   The console's gave each of the three its two blanks, a tenth of a second in all. Here all three
   come in the same turn of the main loop, and those not shown go without their draws to the screen.
   The third still waits until everything is read, so the picture shown is as complete as the
   console's.

   The console's tenth of a second hid something else too. The lights that a script sets for the new shot, and some of the
   characters in it, are there from the game's next step on. So the old picture stays until that step is made, a thirtieth
   of a second at most. At 60 and 120 pictures a second the same goes for the cuts of a cutscene that the game does not wait
   after (port_poses_cut): the console showed one picture of the new shot in the old light there, a flash on every visor.

   HALO2_PORT_QUICK_CUTS chooses (port_quick_cuts, graphics_device.c); without it this does what
   render_draw_and_present_frame in src/render_frame_views.cpp does.

   This file uses the game's build flags. port/link/doubled_known.tsv selects this definition. */

#include "base_definitions.h"
#include "globals.h"
#include "game_time.h"
#include "main_frame_timing.h"
#include "main_requests.h"
#include "render_device.h"
#include "render_frame_views.h"
#include "simulation_world_and_updates.h"
#include "frame_rate.h"
#include "frame_rate_poses.h"
#include "field_of_view.h"
#include "lean.h"

extern long g_geometry_cache_wait_frame_count;

void render_draw_game_views(void);           /* render_frame_views.cpp */

/* graphics_device.c; graphics_present.c */
extern "C" int __cdecl port_quick_cuts(void);
extern "C" void __cdecl port_cut_picture(int shown);
extern "C" void __cdecl port_cut_drawn(void);

/* the game's waits begin at 3 (resource_requests.cpp, geometry_cache_blocks.cpp): the three, and one more for a wait
   that begins anew meanwhile */
enum { k_most_pictures_of_a_turn = 4 };

static inline bool picture_is_held(void)
{
	return g_texture_cache_wait_frame_count > 0 || g_geometry_cache_wait_frame_count > 0;
}

/* render_draw_game_views takes one from each count, and the picture is shown once both have come to 0 */
static inline bool next_picture_is_held(void)
{
	return g_texture_cache_wait_frame_count > 1 || g_geometry_cache_wait_frame_count > 1;
}

/* The step in which a cut came, until the next one. Where the game stands still none comes: then a moment is enough */
enum { k_longest_cut = 60, k_least_shot = 300 };                 /* thousandths of a second */
static bool g_cut_waits;
static long g_cut_step;
static dword g_cut_began;

static void cut_begin(void)
{
	if (g_cut_waits || !g_game_time_globals)
		return;
	g_cut_waits = true;
	g_cut_step = g_game_time_globals->game_time;
	g_cut_began = GetTickCount();
}

static bool cut_is_early(void)
{
	if (!g_cut_waits || !g_game_time_globals)
		return false;
	g_cut_waits = g_game_time_globals->game_time == g_cut_step && GetTickCount() - g_cut_began < k_longest_cut;
	return g_cut_waits;
}

void render_draw_and_present_frame(void)
{
	bool early = false;
	if (g_current_game && g_current_game->is_running &&
		g_current_game->active_bsp_index != NONE && !simulation_is_waiting_to_run())
	{
		port_poses_begin();
		port_field_of_view_begin();
		port_lean_tilt_begin();
		if (picture_is_held() && port_quick_cuts())
		{
			cut_begin();
			early = cut_is_early();
			/* a picture that is not shown is only for the game's requests for textures and geometry */
			for (long i = 0; i < k_most_pictures_of_a_turn && picture_is_held(); i++)
			{
				port_cut_picture(!early && !next_picture_is_held());
				render_draw_game_views();
			}
			port_cut_picture(1);
			/* a request made while drawing may have begun the wait anew: then the next turn goes on */
			port_cut_drawn();
		}
		else
		{
			/* (a camera that flies further in each step than a cut is no reason to stop the picture again and again) */
			if (port_poses_cut() && GetTickCount() - g_cut_began > k_least_shot)
				cut_begin();
			early = cut_is_early();
			port_cut_picture(!early);
			render_draw_game_views();
			port_cut_picture(1);
		}
		port_lean_tilt_end();
		port_field_of_view_end();
		port_poses_end();
	}
	else
		render_draw_interface_only();
	bool can_present = !picture_is_held() && !early;
	main_time_wait_for_vblank();
	if (can_present)
	{
		port_pace_by_halves(true);
		back_buffer_swap(0, 0);
		port_pace_by_halves(false);
	}
}
