/* What the console's game moves by one step a picture, with 60 pictures a second
   (HALO2_PORT_FRAME_RATE, frame_rate.cpp).

   Cloth, chains and the wind of a level take one step a picture whatever time has gone by. With 60
   pictures they step only with the world, 30 times a second, and get the time of both pictures.
   Particles, trails, sounds and the camera's shake go by the time of each picture.

   Without the setting this does what game_loop_frame_update in src/game_loop.cpp does.

   This file uses the game's build flags. port/link/doubled_known.tsv selects this definition. */

#include "render_device_settings.h"
#include "base_definitions.h"
#include "globals.h"
#include "camera_lifecycle.h"
#include "camera_observer_motion.h"
#include "contrail_points.h"
#include "decal_records.h"
#include "effect_instances.h"
#include "game_loop.h"
#include "game_subsystem_callbacks.h"
#include "game_time.h"
#include "level_wind.h"
#include "object_render_cache.h"
#include "object_widgets.h"
#include "render_device.h"
#include "render_frame_views.h"
#include "render_lights_shadows_sky.h"
#include "scenario_value_interpolation.h"
#include "sound_frame_sources.h"
#include <string.h>
#include "frame_rate_poses.h"

extern real g_game_loop_frame_seconds;

/* graphics_device.c: 30 or 60 */
extern "C" int __cdecl port_frame_rate(void);

static long g_effects_at; /* the game's time at the last step of these */
static real g_effects_seconds; /* the time gone by since */

/* the time for what steps once a picture, or 0 where this picture has none */
static real step_seconds(real seconds)
{
	if (port_frame_rate() != 60)
		return seconds;
	long const now = g_game_time_globals->game_time;
	g_effects_seconds += seconds;
	if (now == g_effects_at)
		return 0.0f;
	real const all = g_effects_seconds;
	g_effects_at = now;
	g_effects_seconds = 0.0f;
	return all;
}

void game_loop_frame_update(real seconds)
{
	if (seconds > 0.0f)
	{
		real const step = step_seconds(seconds);
		contrails_advance_frame(seconds);
		decals_frame_update();
		if (step > 0.0f)
			object_widgets_update_frame(*(long const *)&step); /* the widgets take the bits of a real in a long */
		game_looping_sounds_update(seconds);
		if (step > 0.0f)
			level_wind_update();
		interpolators_update(seconds);
		if (memcmp(&g_runtime_device_configuration, &g_device_setup_storage.settings,
			sizeof(g_device_setup_storage.settings)) != 0)
		{
			frame_buffers_release();
			render_device_configure(&g_device_setup_storage.settings);
			frame_buffers_create();
		}
		g_game_loop_frame_seconds = seconds;
		camera_tumbling_axes_update(seconds);
	}
	effects_advance_frame(seconds);
	g_render_time += seconds;
}

/* ---- around the drawing ---- */

/* Lights and shadows fade by a step a drawing, and the picture's brightness follows by a share. A picture between two
   steps of the world gives back what its drawing moved, so that both go on with the steps alone. The records are those of
   render_lights_shadows_sky.cpp and render_frame_views.cpp */
enum { k_views = 4, k_fades = 32 };
struct s_fade_list_entry
{
	byte input[0x14];
	real strength_delta;
	real current_strength;
	dword last_seen;
	dword created;
};
struct s_fade_list
{
	s_fade_list_entry entries[k_fades];
	long count;
};
extern s_fade_list g_light_view_fade_table[k_views];
extern s_fade_list g_shadow_view_fade_table[k_views];
extern s_render_frame_view g_render_game_frame_views[k_views + 1];

struct s_brightness
{
	real range[k_exposure_range_count][k_exposure_measure_count];
	dword frame_count;
};
static s_fade_list g_lights_kept[k_views];
static s_fade_list g_shadows_kept[k_views];
static s_brightness g_brightness_kept[k_views];
static bool g_kept;

void port_fades_begin(bool stepped)
{
	/* (nothing steps in a pause, and there they go on with the pictures) */
	g_kept = !stepped && !game_time_is_paused();
	if (!g_kept)
		return;
	memcpy(g_lights_kept, g_light_view_fade_table, sizeof(g_lights_kept));
	memcpy(g_shadows_kept, g_shadow_view_fade_table, sizeof(g_shadows_kept));
	for (long view = 0; view < (long)k_views; view++)
	{
		memcpy(g_brightness_kept[view].range, g_render_game_frame_views[view].histogram_range,
			sizeof(g_brightness_kept[view].range));
		g_brightness_kept[view].frame_count = g_render_game_frame_views[view].frame_count;
	}
}

void port_fades_end(void)
{
	if (!g_kept)
		return;
	g_kept = false;
	memcpy(g_light_view_fade_table, g_lights_kept, sizeof(g_lights_kept));
	memcpy(g_shadow_view_fade_table, g_shadows_kept, sizeof(g_shadows_kept));
	for (long view = 0; view < (long)k_views; view++)
	{
		memcpy(g_render_game_frame_views[view].histogram_range, g_brightness_kept[view].range,
			sizeof(g_brightness_kept[view].range));
		g_render_game_frame_views[view].frame_count = g_brightness_kept[view].frame_count;
	}
}
