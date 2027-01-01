/* Leaning round a corner with left and right on the D-pad (HALO2_PORT_LEAN=1).

   The game counts how far a player leans (bipeds.cpp: standing, outside multiplayer; a quarter of a second to the full
   lean), but nothing in it reads the count. Here the lean moves the eye, where the game's camera, its aiming and its
   shots all start, and turns the player's own view, which the shots follow. The step that places the eye traces the way
   there and keeps it off the walls. The tilt is for the picture alone.

   With the setting unset or 0, in a game over a network and in a cutscene, nothing changes.

   This file uses the game's build flags. */

#include "base_definitions.h"

/* The game's own steps of the eye, under other names: the eye's is called below, the other is its helper. */
#define biped_camera_apply_pitch_offset lean_original_pitch_offset
#define biped_camera_get_horizontal_axes lean_original_horizontal_axes
#include "../../src/cameras/biped_camera_pitch.cpp"
#undef biped_camera_apply_pitch_offset
#undef biped_camera_get_horizontal_axes

#include "camera_modes.h"
#include "cutscene_state.h"
#include "game_loop.h"
#include "game_time.h"
#include "local_player_lookup.h"
#include "player_control_gamepad_input.h"
#include "player_control_view.h"
#include "player_datum.h"
#include "lean.h"

extern "C" int __cdecl port_lean_wanted(void);

namespace
{
/* at the full lean: the swing about a point this far under the eye, the turn back to the corner, and the tilt that is
   left of the swing in the picture */
real const k_swing = 0.34906585f;      /* 20 degrees */
real const k_turn = 0.52359878f;       /* 30 */
real const k_swing_arm = 1.3f;
real const k_tilt_part = 0.4f;
real const k_out_per_second = 4.0f;    /* the world's own rates (bipeds.cpp) */
real const k_back_per_second = 6.0f;
real const k_full_turn = 6.2831855f;

/* how far each player's view is turned by now, from -1 to 1; it goes after the world's lean picture by picture */
struct s_leaning
{
	long unit_index;
	long time;
	real lean;
};
s_leaning g_leaning[k_local_player_limit];
vector3f g_level_forward[k_local_player_limit];
vector3f g_level_up[k_local_player_limit];
dword g_tilted;

bool lean_is_on(void)
{
	static long wanted = NONE;
	if (wanted == NONE)
		wanted = port_lean_wanted();
	return wanted != 0 && !game_simulation_uses_network();
}

bool in_cutscene(void)
{
	return g_cutscene_globals && g_cutscene_globals->is_playing;
}

/* The lean of a unit that a player holds, on foot */
real unit_lean(long unit_index)
{
	s_unit_record const *unit = (s_unit_record const *)OBJECT_DATUM_AT(unit_index);
	if (unit->object_type != _object_kind_biped || unit->parent_index != NONE || unit->controlling_player == NONE)
		return 0.0f;
	return ((s_biped_record const *)unit)->torso_lean_fraction;
}

void turn_about(vector3f *vector, vector3f const &axis, real sine, real cosine)
{
	vector3f const from = *vector;
	real const along = (from.i * axis.i + from.j * axis.j + from.k * axis.k) * (1.0f - cosine);
	vector->i = from.i * cosine + axis.i * along + (axis.j * from.k - axis.k * from.j) * sine;
	vector->j = from.j * cosine + axis.j * along + (axis.k * from.i - axis.i * from.k) * sine;
	vector->k = from.k * cosine + axis.k * along + (axis.i * from.j - axis.j * from.i) * sine;
}

/* the way there is fast at first */
real eased(real lean)
{
	real const part = curve_evaluate_transition((real)fabs(lean), _transition_curve_square_root);
	return lean < 0.0f ? -part : part;
}
}

extern "C" char const port_link_replaces_biped_camera_apply_pitch_offset = 1;

/* Moves the eye as the game does when the player looks down, and by the lean. The caller traces the way there. */
void __fastcall biped_camera_apply_pitch_offset(long unit_index, point3f *position, vector3f *forward, vector3f *up)
{
	lean_original_pitch_offset(unit_index, position, forward, up);
	real const lean = lean_is_on() && !in_cutscene() ? unit_lean(unit_index) : 0.0f;
	if (lean == 0.0f)
		return;
	real const angle = eased(lean) * k_swing;
	real const across = (real)sin(angle) * k_swing_arm;
	real const down = ((real)cos(angle) - 1.0f) * k_swing_arm;
	position->x += (forward->j * up->k - forward->k * up->j) * across + up->i * down;
	position->y += (forward->k * up->i - forward->i * up->k) * across + up->j * down;
	position->z += (forward->i * up->j - forward->j * up->i) * across + up->k * down;
}

/* Turns a player's view toward the corner as the lean grows and back as it goes. The player's own turns add to it. */
void port_lean_turn_view(long user_index, real seconds)
{
	if (!lean_is_on())
	{
		/* the view is taken as it is when the lean counts again */
		g_leaning[user_index].unit_index = NONE;
		return;
	}
	s_player_control_action_state *state = (s_player_control_action_state *)&g_player_control_globals->entries[user_index];
	s_leaning &leaning = g_leaning[user_index];
	long const time = g_game_time_globals->game_time;
	/* another body, or a checkpoint loaded: its view is taken as it is */
	if (state->unit_index == NONE || state->unit_index != leaning.unit_index || time < leaning.time)
	{
		leaning.unit_index = state->unit_index;
		leaning.time = time;
		leaning.lean = state->unit_index == NONE ? 0.0f : unit_lean(state->unit_index);
		return;
	}
	leaning.time = time;
	/* in a cutscene the view goes back */
	real const wanted = in_cutscene() ? 0.0f : unit_lean(state->unit_index);
	if (wanted == leaning.lean)
		return;
	bool const grows = fabs(wanted) > fabs(leaning.lean);
	real const most = seconds * (grows ? k_out_per_second : k_back_per_second);
	real const way = wanted - leaning.lean;
	real const lean = way > most ? leaning.lean + most : way < -most ? leaning.lean - most : wanted;
	real yaw = state->facing.yaw + (eased(lean) - eased(leaning.lean)) * k_turn;
	leaning.lean = lean;
	if (yaw < 0.0f)
		yaw += k_full_turn;
	else if (yaw >= k_full_turn)
		yaw -= k_full_turn;
	state->facing.yaw = yaw;
}

/* The tilt of the picture, for its drawing alone. The crosshair is not in the middle of the picture, so the tilt goes
   about the line of aim: the crosshair stays on what the shots hit. */
void port_lean_tilt_begin(void)
{
	g_tilted = 0;
	if (!lean_is_on() || in_cutscene())
		return;
	for (long i = 0; i < k_local_player_limit; i++)
	{
		if (g_leaning[i].unit_index == NONE || g_leaning[i].lean == 0.0f || !local_player_is_active(i))
			continue;
		s_camera_observer_view *const view = &g_camera_observer_cameras[i].view;
		s_view_angles const *const facing = &g_player_control_globals->entries[i].angles;
		real const flat = (real)cos(facing->pitch);
		vector3f aim;
		aim.i = flat * (real)cos(facing->yaw);
		aim.j = flat * (real)sin(facing->yaw);
		aim.k = (real)sin(facing->pitch);
		real const angle = eased(g_leaning[i].lean) * k_swing * k_tilt_part;
		g_level_forward[i] = view->forward;
		g_level_up[i] = view->up;
		turn_about(&view->forward, aim, (real)sin(angle), (real)cos(angle));
		turn_about(&view->up, aim, (real)sin(angle), (real)cos(angle));
		g_tilted |= 1 << i;
	}
}

void port_lean_tilt_end(void)
{
	for (long i = 0; i < k_local_player_limit; i++)
		if (g_tilted >> i & 1)
		{
			g_camera_observer_cameras[i].view.forward = g_level_forward[i];
			g_camera_observer_cameras[i].view.up = g_level_up[i];
		}
	g_tilted = 0;
}
