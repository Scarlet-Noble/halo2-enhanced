/* What the HUD draws without asking for an anchor, narrowed about the view's middle (wide_hud.cpp): the game type's
   part of the HUD, which follows the motion sensor's place in the bottom left.

   This file uses the game's build flags. port/link/doubled_known.tsv selects new_hud_render_current_view. */

#include "game_engine_shared_rules.h"
#include "radar_blips.h"
#include "wide_hud.h"

static void wide_engine_hud(long user_index)
{
	port_wide_about_middle();
	game_engine_render_hud_for_player(user_index);
	port_wide_about_middle();
}

static void wide_engine_overlay(void)
{
	port_wide_about_middle();
	game_engine_render_overlay();
}

/* this file's own copies of the game file's tables */
#define g_motion_sensor_blip_color_table wide_motion_sensor_blip_color_table
#define g_new_hud_motion_sensor_offset_table wide_new_hud_motion_sensor_offset_table
#define game_engine_render_hud_for_player wide_engine_hud
#define game_engine_render_overlay wide_engine_overlay
#include "../../src/menus_and_screens/hud/new_hud_frame.cpp"
