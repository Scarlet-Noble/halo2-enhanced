/* The HUD and the menus in their own proportions on the wide picture (HALO2_PORT_WIDESCREEN=1).

   The game draws its HUD, menus and letters for a 4:3 frame, also with the console's widescreen setting, where only
   the 3D view, water, letterbox bars and split screen know of it. The frame is shown a third wider, so all of them
   came out a third too wide. Here they are drawn three quarters as wide: the HUD's corners stay at the view's corners,
   its middle in the middle, markers over what they mark, and the menus in the middle 4:3 of the picture. The draws
   themselves are narrowed by graphics_draw.c; this says which, and about which point.

   With the normal picture nothing here changes anything.

   This file uses the game's build flags. port/link/doubled_known.tsv selects the two drawing functions below. */

#include "base_definitions.h"
#include "globals.h"
#include "camera_modes.h"
#include "game_engine_shared_rules.h"
#include "game_loop.h"
#include "game_loop_status.h"
#include "game_time.h"
#include "local_player_lookup.h"
#include "player_datum.h"
#include "render_view_storage.h"
#include "shader_pass_parameters.h"
#include "window_channels.h"
#include "window_manager.h"
#include "window_manager_variables.h"
#include "disc_error_overlay.h"
#include "movie_player.h"
#include "interface_rectangle.h"
#include "ui_drawing_and_resources.h"
#include "x87_round.h"
#include "hud_message_display.h"
#include "hud_prompts_and_item_messages.h"
#include "hud_scripted_waypoints.h"
#include "new_hud_frame.h"
#include "wide_hud.h"

/* hud_prompts_and_item_messages.cpp */
void __fastcall hud_update_action_prompt(long user_index);
void __fastcall hud_draw_teammate_markers(long local_player_index);

namespace
{
int g_wide_mode;           /* of the scope drawing now, PORT_WIDE_OFF outside one */
real g_wide_left, g_wide_right;

/* as window_manager.cpp's */
enum
{
	k_wide_opening_black_end = 3000,
	k_wide_opening_fade_end = 4000,
	k_wide_opening_fade_length = k_wide_opening_fade_end - k_wide_opening_black_end
};
}

void port_wide_about(int mode, float x)
{
	if (g_wide_mode != PORT_WIDE_OFF)
	{
		g_wide_mode = mode;
		port_game_wide_shape(mode, x, g_wide_left, g_wide_right);
	}
}

void port_wide_about_middle(void)
{
	port_wide_about(PORT_WIDE_HUD, 0.5f * (g_wide_left + g_wide_right));
}

/* in the view drawing now */
void port_wide_scope_begin(int mode)
{
	if (!g_video_widescreen_enabled)
		return;
	g_wide_left = (real)g_render_view_storage.camera.left;
	g_wide_right = (real)g_render_view_storage.camera.right;
	g_wide_mode = mode;
	port_wide_about(mode, 0.5f * (g_wide_left + g_wide_right));
}

void port_wide_scope_end(void)
{
	if (g_wide_mode != PORT_WIDE_OFF)
	{
		g_wide_mode = PORT_WIDE_OFF;
		port_game_wide_shape(PORT_WIDE_OFF, 0.0f, 0.0f, 0.0f);
	}
}

/* hud_prompts_and_item_messages.cpp's, in a scope */
void __fastcall hud_draw_for_current_player(void)
{
	long local_player_index = g_render_view_storage.view_context.local_user;
	long player_index = player_get_index(local_player_index);
	port_wide_scope_begin(PORT_WIDE_HUD);
	if (player_index != NONE && game_engine_hud_is_visible(player_index))
	{
		short view_type = (short)camera_get_view_type(local_player_index);
		if (g_hud_visibility_flags->draw_prompt_and_markers)
		{
			bool draw_markers = false;
			if (view_type != _camera_view_other && view_type != _camera_view_scripted &&
				PLAYER_DATUM_AT(player_index)->unit_index != NONE)
				draw_markers = true;
			hud_update_action_prompt(local_player_index);
			if (draw_markers)
			{
				/* each a single picture over a teammate */
				port_wide_about(PORT_WIDE_OWN, 0.0f);
				hud_draw_teammate_markers(g_render_view_storage.view_context.local_user);
				port_wide_about_middle();
				hud_nav_points_draw(g_render_view_storage.view_context.local_user);
				port_wide_about_middle();
			}
		}
		if (g_hud_visibility_flags->draw_messages)
			hud_draw_player_messages(g_render_view_storage.view_context.local_user);
	}
	port_wide_about_middle();
	new_hud_render_current_view();
	port_wide_scope_end();
}

/* window_manager.cpp's, its screens in a scope; the shades and fades over the whole view stay whole */
void __fastcall window_manager_render(long index, long fallback_index, c_render_window *window)
{
	short_rectangle2d const *view = (short_rectangle2d const *)window;
	disc_error_set_overlay();
	if (index == NONE && fallback_index != NONE)
		index = fallback_index;
	*(long *)g_window_manager.render_window_index = index;
	if (bink_playback_has_open_movie())
		return;
	if (g_video_widescreen_enabled)
	{
		g_wide_left = (real)view->left;
		g_wide_right = (real)view->right;
		g_wide_mode = PORT_WIDE_MENU;
		port_wide_about(PORT_WIDE_MENU, 0.5f * (g_wide_left + g_wide_right));
	}
	if (index >= 0 && index < k_windows_per_channel)
	{
		/* from the back to the front */
		if ((byte)game_time_is_paused() && window_manager_has_any_screen())
			window->window_fill_background(0x7f000000);
		if (index == k_window_channel_shared_window)
			g_window_manager.background_window.c_channel_window::render((long)window);
		g_window_manager.menu_windows[index].render((long)window);
		if (index == k_window_channel_shared_window)
			g_window_manager.online_menu_window.render((long)window);
		g_window_manager.submenu_windows[index].render((long)window);
		if (index == k_window_channel_shared_window)
			g_window_manager.keyboard_window.render((long)window);
		g_window_manager.dialog_windows[index].render((long)window);
		if (index == k_window_channel_shared_window)
			g_window_manager.priority_dialog_window.c_channel_window::render((long)window);
	}
	if (index == k_window_channel_shared_window)
	{
		/* Running campaign and multiplayer games skip the opening fade. */
		dword elapsed = g_window_manager_time_ms - g_window_manager.opening_fade_start_time;
		dword color;
		if (elapsed <= k_wide_opening_black_end)
			color = k_black_color;
		else if (elapsed <= k_wide_opening_fade_end)
		{
			dword fade_time = elapsed - k_wide_opening_black_end;
			if (fade_time > k_wide_opening_fade_length)
				fade_time = k_wide_opening_fade_length;
			real fade = (1.f - (real)fade_time * 0.001f) * k_ui_color_channel_scale;
			color = (dword)real_to_long(fade) << k_ui_alpha_shift;
		}
		else
			color = 0;
		if (game_loop_running() && (g_current_game->game_mode == _game_mode_campaign_level ||
			g_current_game->game_mode == _game_mode_multiplayer))
			color = 0;
		if (color)
			window->window_fill_background(color);
		if (g_window_manager.debug_display_flags[_debug_display_safe_frame])
		{
			color4f outline;
			short_rectangle2d bounds;
			outline.alpha = 1.f;
			outline.red = 0.f;
			outline.green = 1.f;
			outline.blue = 0.f;
			bounds.left = 272;
			bounds.right = -272;
			bounds.top = 204;
			bounds.bottom = -204;
			ui_draw_rectangle_outline(&bounds, 0.f, (short_rectangle2d *)window, &outline);
		}
	}
	port_wide_scope_end();
}
