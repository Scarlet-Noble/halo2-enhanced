/* A wider view of the world, as the player chose it in the pause menu (field_of_view_row.cpp).

   The players' views are widened for the drawing of a picture alone and put back after it. So the game's world, its
   aiming, its network and its saves know nothing of it. A cutscene keeps its own view, and a scope its magnification:
   between the usual view and twice as near the widening goes away.

   The degrees are the game's own measure, 70 on the console. In the wide picture that is also about what is seen from
   side to side.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include "globals.h"
#include "cutscene_state.h"
#include "camera_storage.h"
#include "frame_storage.h"
#include "projection_storage.h"
#include "render_view_storage.h"
#include "depth_of_field_layers.h"
#include "vertex_inputs.h"
#include <xtl.h>
#include <math.h>
#include "field_of_view.h"

#define k_console_degrees 70
#define k_half_radians_per_degree 0.0087266463f
/* view_camera_from_placement (view_projection_and_weather.cpp) draws this part of a view's angle */
#define k_drawn_part 0.785f

static real g_angles[k_local_player_limit];
static bool g_is_widened;
/* how many times as much the picture at hand shows across as it would have at the console's width, by player; 0: as much */
static real g_widening[k_local_player_limit];

void port_field_of_view_begin(void)
{
	int const degrees = port_view_degrees();
	for (long i = 0; i < k_local_player_limit; i++)
		g_widening[i] = 0.0f;
	g_is_widened = degrees > k_console_degrees && !(g_cutscene_globals && g_cutscene_globals->is_playing);
	if (!g_is_widened)
		return;
	real const wider = (real)(tan(degrees * k_half_radians_per_degree) / tan(k_console_degrees * k_half_radians_per_degree));
	for (long i = 0; i < k_local_player_limit; i++)
	{
		real *const angle = &g_camera_observer_cameras[i].view.vertical_field_of_view;
		real part = g_camera_observer_cameras[i].view.field_of_view_ratio * 2.0f - 1.0f;
		g_angles[i] = *angle;
		if (!(*angle > 0.0f) || !(part > 0.0f))
			continue;
		if (part > 1.0f)
			part = 1.0f;
		g_widening[i] = 1.0f + (wider - 1.0f) * part;
		*angle = (real)(atan(tan(*angle * k_drawn_part * 0.5f) * (1.0f + (wider - 1.0f) * part)) * 2.0f / k_drawn_part);
	}
}

void port_field_of_view_end(void)
{
	if (!g_is_widened)
		return;
	for (long i = 0; i < k_local_player_limit; i++)
		g_camera_observer_cameras[i].view.vertical_field_of_view = g_angles[i];
	g_is_widened = false;
}

/* The gun and the arms in first person have a width of view of their own (HALO2_PORT_GUN_FIELD_OF_VIEW), as in the
   games since that draw them apart from the world: a wide view leaves them their size.

   This is render_projection_set_constants of src/rendering/render_device.cpp, which every draw of the first-person
   models goes through (their lights and the shadows on them take the matrix from the device, so they follow). Only
   the matrix's x and y are scaled: depths stay as they were. */

#define k_first_person_depth_scale 0.15f

extern real g_render_near_depth, g_render_far_depth;
extern bool g_render_projection_depth_scaled;

static real gun_scale(void)
{
	int const degrees = port_gun_view_degrees();
	if (!degrees)
		return 1.0f;    /* as the view */
	long const user = g_render_view_storage.view_context.local_user;
	real const widening = user >= 0 && user < k_local_player_limit && g_widening[user] > 0.0f ? g_widening[user] : 1.0f;
	return widening * (real)(tan(k_console_degrees * k_half_radians_per_degree) / tan(degrees * k_half_radians_per_degree));
}

/* the linkers' mark that this file's function stands for the game's */
extern "C" char const port_link_replaces_render_projection_set_constants = 1;

void render_projection_set_constants(bool scaled, real const *projection, real *output)
{
	real constants[16];
	D3DDevice_SetDepthClipPlanes((scaled ? k_first_person_depth_scale : 1.0f) * g_render_near_depth, g_render_far_depth,
		D3DSDCP_SET_VERTEXPROGRAM_PLANES);
	s_projection_storage const *matrix =
		(s_projection_storage const *)(projection ? projection : g_frame_storage.projection);
	if (!output)
		output = constants;
	real scale = k_maximum_depth / g_frame_storage.camera.far_distance;
	real const (*axes)[3] = (real const (*)[3])&matrix->camera.world_x_axis;
	real const (*clip)[4] = (real const (*)[4])&matrix->camera.projection_scale_x;
	long k = 0;
	for (long i = 0; i < 4; ++i)
	{
		for (long j = 0; j < 4; ++j)
		{
			output[k++] = (axes[j][0] * clip[0][i] +
				axes[j][1] * clip[1][i] +
				axes[j][2] * clip[2][i]) * scale;
		}
		output[k - 1] += clip[3][i] * scale;
	}
	if (scaled)
	{
		real const across = gun_scale();
		for (long j = 0; j < 8; ++j)
			output[j] *= across;
		for (long j = 0; j < 16; ++j)
			output[j] *= k_first_person_depth_scale;
	}
	if (output == constants && scaled != g_render_projection_depth_scaled)
	{
		D3DDevice_SetVertexShaderConstant(_vertex_constant_view, output, 4);
		g_render_projection_depth_scaled = scaled;
	}
}
