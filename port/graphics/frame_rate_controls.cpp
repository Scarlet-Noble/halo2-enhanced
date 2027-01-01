/* The players' controls with 60 or 120 pictures a second (HALO2_PORT_FRAME_RATE, frame_rate.cpp).

   The game reads the gamepads once a picture and its world takes the last action in each of its 30
   steps a second. With more pictures there are some between two steps whose action the next one's would
   replace: a button let go within a sixtieth of a second would never have been pressed. So an action
   that no step has taken adds its buttons to the next. The view and the sticks are the newest.

   player_control_build_action also counts pictures and moves the view by a share a picture. Here it
   counts those with a step, and its shares are of a picture's part of a step.

   Without the setting this does what player_control_submit_local_actions in
   src/player_control_action_submission.cpp does.

   This file uses the game's build flags. port/link/doubled_known.tsv selects this definition. */

#include "base_definitions.h"
#include "globals.h"
#include "data_array.h"
#include "game_loop.h"
#include "player_action.h"
#include "player_control_action_builder.h"
#include "player_control_action_submission.h"
#include "player_control_gamepad_input.h"
#include "player_control_view.h"
#include "local_player_lookup.h"
#include "simulation_view_records.h"
#include "game_time.h"
#include "player_datum.h"
#include "player_lifecycle.h"
#include "player_slots.h"
#include "simulation_world_and_updates.h"
#include "frame_rate.h"
#include "frame_rate_poses.h"
#include "lean.h"

enum { k_local_users = 4 };
static real const k_limit_step = 0.012271847f; /* a step of the world's: player_control_view.cpp's k_pitch_limit_step */

/* what has been asked for since the last step of the world */
struct s_asked
{
	dword buttons;
	word interactions;
	real main_pressure;
	real offhand_pressure;
};
static s_asked g_asked[k_local_users];
static dword g_asked_mask;
static long g_asked_at; /* the game's time then */

/* whether this is a picture between two steps of the world: none has gone by since the last one's action */
static bool is_between_steps(void)
{
	return g_asked_mask != 0 && g_asked_at == g_game_time_globals->game_time;
}

static void add_asked(s_player_action *action, s_asked const *asked)
{
	action->buttons |= asked->buttons;
	action->flags |= asked->interactions;
	if (asked->main_pressure > action->main_weapon_pressure)
		action->main_weapon_pressure = asked->main_pressure;
	if (asked->offhand_pressure > action->offhand_weapon_pressure)
		action->offhand_weapon_pressure = asked->offhand_pressure;
}

static real part_of_limit_step(real before, real now)
{
	real const way = now - before;
	real const most = k_limit_step * port_picture_share();
	return before + (way > most ? most : way < -most ? -most : way);
}

/* The view's limits up and down go to a seat's by a small step a picture. With more pictures the step is as much shorter, and
   a view that a limit pushes moves evenly */
static void ease_pitch_limits(s_player_control_action_state const &before, s_player_control_action_state *state,
	s_player_action *action)
{
	real const lowest = state->minimum_pitch;
	real const highest = state->maximum_pitch;
	state->minimum_pitch = part_of_limit_step(before.minimum_pitch, lowest);
	state->maximum_pitch = part_of_limit_step(before.maximum_pitch, highest);
	if (state->facing.pitch == lowest && state->minimum_pitch < lowest)
		state->facing.pitch = state->minimum_pitch;
	else if (state->facing.pitch == highest && state->maximum_pitch > highest)
		state->facing.pitch = state->maximum_pitch;
	action->facing_pitch = state->facing.pitch;
}

static void build_action_of_part(long user_index, long player_index, real frame_seconds, real elapsed_seconds, bool between,
	s_player_action *action)
{
	s_player_control_action_state *state = (s_player_control_action_state *)&g_player_control_globals->entries[user_index];
	s_player_control_action_state const before = *state;
	real const step = g_game_time_globals->seconds_per_tick;
	s_asked asked;

	/* the view levels itself by the way of one step (player_control_apply_look_delta) */
	g_game_time_globals->seconds_per_tick = step * port_picture_share();
	player_control_build_action(player_index, frame_seconds, elapsed_seconds, action);
	g_game_time_globals->seconds_per_tick = step;
	if (between)
	{
		if (state->zoom_hold_frame_count == before.zoom_hold_frame_count + 1)
			state->zoom_hold_frame_count = before.zoom_hold_frame_count;
		if (state->recenter_frame_count == before.recenter_frame_count + 1)
			state->recenter_frame_count = before.recenter_frame_count;
	}
	if (state->unit_index == before.unit_index)
		ease_pitch_limits(before, state, action);

	if (between && (g_asked_mask >> user_index) & 1)
		add_asked(action, &g_asked[user_index]);
	asked.buttons = action->buttons;
	asked.interactions = action->flags;
	asked.main_pressure = action->main_weapon_pressure;
	asked.offhand_pressure = action->offhand_weapon_pressure;
	g_asked[user_index] = asked;
}

void __stdcall player_control_submit_local_actions(real frame_seconds, real elapsed_seconds)
{
	s_player_action actions[k_local_users];
	dword user_mask = 0;
	bool const more = port_frame_rate() > 30 && !game_simulation_uses_network() && !game_time_is_paused();
	bool const between = more && is_between_steps();

	for (long user_index = 0; user_index < (long)k_local_users; user_index++)
	{
		long const player_index = player_get_index(user_index);
		if (player_index == NONE)
			continue;
		port_lean_turn_view(user_index, frame_seconds);
		if (more)
			build_action_of_part(user_index, player_index, frame_seconds, elapsed_seconds, between, &actions[user_index]);
		else
			player_control_build_action(player_index, frame_seconds, elapsed_seconds, &actions[user_index]);
		user_mask |= 1 << user_index;
	}
	g_asked_mask = more ? user_mask : 0;
	g_asked_at = g_game_time_globals->game_time;

	/* the steps of this picture come next */
	port_poses_note();
	if (!g_simulation_halted && ((c_simulation_world_state *)g_simulation_shared_game)->role)
		simulation_world_submit_local_actions((c_simulation_world_state *)g_simulation_shared_game, actions, user_mask);
}
