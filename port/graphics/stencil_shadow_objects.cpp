/* The game's side of the stencil shadows: the shadows of objects (render_lights_shadows_sky.cpp).

   The console draws an object's shadow where a surface of the level is there to take it. A stencil shadow falls on objects
   too, so with HALO2_PORT_STENCIL_SHADOWS on it needs none: many a cutscene's room is made of objects alone. With the
   setting off the two functions do what the game's do.

   This file uses the game's build flags. */

#include "render_modes_storage.h"
#include "tag_groups.h"
#include "angles.h"
#include "collision_flags.h"
#include "collision_queries.h"
#include "collision_result.h"
#include "object_kinds.h"
#include "render_model_tag.h"
#include "model_tag.h"
#include "light_beams.h"
#include "weather_particles.h"
#include "sound_random_parameters.h"
#include "object_bounds.h"
#include "screen_transition.h"
#include "render_globals_definition.h"
#include "player_datum.h"
#include "object_datum.h"
#include "placement_table.h"
#include "render_state_cache.h"
#include "timed_effect.h"
#include "visible_geometry_list.h"
#include "render_queue_sources.h"
#include "visibility_query_record.h"
#include "visible_clusters.h"
#include "lightmap_object_lookup.h"
#include "camera_storage.h"
#include "frame_storage.h"
#include "shader_input_state.h"
#include "object_shadow_markers.h"
#include "screen_transition_drawing.h"
#include "light_visibility_storage.h"
#include "shadow_light_definition.h"
#include "cutscene_state.h"
#include "shadow_light_frame.h"
#include "light_datum.h"
#include "cache_file_record.h"
#include "cache_file_slots.h"
#include "map_tags_and_load_progress.h"
#include "scratch_pose.h"
#include "projection_storage.h"
#include "view_context_storage.h"
#include "layout_checks.h"
#include "base_definitions.h"
#include "split_screen_detail.h"
#include "particle_tag_views.h"
#include "globals.h"
#include "depth_groups_storage.h"
#include <string.h>
#include <math.h>
#include <xtl.h>
#include "crc.h"
#include "visibility_slot.h"
#include "geometry_materials.h"
#include "shader_pass_records.h"
#include "screen_quad_parameters.h"
#include "depth_of_field_layers.h"
#include "vertex_inputs.h"
#include "unit_record.h"
#include "structure_geometry.h"
#include "lens_flares.h"
#include "geometry_cache.h"
#include "render_pass_states.h"
#include "normalize3d.h"
#include "vector_products.h"
#include "axis_rotation.h"
#include "sound_playback.h"
#include "shader_external_vector.h"
#include "bit_vector.h"
#include "object_tag_definitions.h"
#include "unit_object_type.h"
#include "frustum_projection.h"
#include "matrix4x3.h"
#include "render_light_setup.h"
#include "tag_function.h"
#include "color_conversion.h"
#include "hs_game_evaluators.h"
#include "color_packing.h"
#include "object_queries.h"
#include "render_model_nodes_and_permutations.h"
#include "render_device.h"
#include "render_lights_shadows_sky.h"
#include "scenario_skies.h"
#include "shader_pass_parameters.h"
#include "render_filters_and_visibility.h"
#include "character_physics_walking.h"
#include "havok_memory_pools.h"
#include "matrix_products.h"
#include "game_time.h"
#include "vector_angle_and_perpendicular.h"
#include "render_visibility_lists.h"
#include "fullscreen_passes.h"
#include "object_render_cache.h"
#include "dynamic_lights.h"
#include "cutscene_state.h"
#include "object_base_type.h"
#include "object_widgets.h"
#include "object_attachment.h"
#include "render_queue.h"
#include "decal_records.h"
#include "frustum_set.h"
#include "real_math_types.h"
#include "visibility_query.h"
#include "contrail_rendering.h"
#include "contrail_points.h"
#include "bitmap_pixels.h"
#include "light_projection_constants.h"
#include "vector_basis_and_quaternion.h"
#include "collision_queries.h"
#include "view_projection_and_weather.h"
#include "render_targets.h"
#include "clamped_arccosine.h"
#include "visible_object_submit.h"
#include "object_transforms.h"
#include "first_person_users.h"
#include "visible_geometry_parts.h"
#include "light_shadow_constants.h"
#include "render_depth_layer.h"
#include "game_engine_shared_rules.h"
#include "fog_sheets.h"
#include "liquids.h"
#include "camera_modes.h"
#include "local_player_lookup.h"
#include "unit_weapon_queries.h"
#include "render_first_person_geometry.h"
#include "swarm_creature_steering.h"
#include "visibility_object_lists.h"
#include "object_memory_and_update.h"
#include "collision_result.h"
#include "vector_magnitudes.h"
#include "port_differences.h"
#include "interface_draw_inputs.h"
#include "vector_angles.h"
#include "quaternion_and_segment_math.h"
#include "box3f_points_and_edges.h"
#include "value_limits.h"
#include "object_markers.h"
#include "selected_source_pass.h"
#include "visible_geometry_entries.h"
#include "stencil_shadows.h"
#include "object_iterator.h"
#include "object_lighting_cache.h"
#include "object_lifecycle.h"
#include "object_drawing_state.h"
#include "structure_geometry.h"
#include "structure_location.h"

extern byte g_simple_shadow_states_ready;
extern byte *g_object_shadow_light_settings;
extern byte g_object_shadow_round_setup_due;
/* declared in the game's source file alone */
extern byte g_light_pass_active;
extern byte g_render_shadows_enabled;
struct s_oriented_box
{
	transform4x3f matrix;
	vector3f half_extents;
};
enum { k_fade_list_limit = 32 };
struct s_fade_list_input
{
	union
	{
		dword data[5];
		struct
		{
			byte first_person;
			union { byte priority; bool has_priority; };
			byte weapon_attachment;
			byte exempt_from_fade;
			long source_index;  /* the light, or the object that casts the shadow */
			dword object_index;  /* for a light the root of its object, by which lights are grouped */
			union { dword strength_bits; real strength; };
			real screen_size;
		};
	};
};
bool __stdcall object_get_shadow_opacity(long object_index, real *out_alpha, bool *out_is_round);
long shadow_gather_casters(c_entry_list const *list, s_fade_list_input *output, long layer_mode);
bool render_box_is_on_screen(s_oriented_box const *box);
void shadow_draw_ground_quad(long object_index, real opacity);
__declspec(noinline) bool lightmap_matches_structure();
__declspec(noinline) byte object_shadows_are_enabled();
enum { k_reduced_shadow_map_size = 256 };

PRIVATE __forceinline void render_mode_draw_configured(long mode)
{
	if (render_mode_begin_pass(mode))
	{
		render_mode_draw_queue();
		render_mode_end();
	}
}

#define object_shadow_absolute_value(value) ((value) >= 0.0f ? (value) : 0.0f - (value))
/* A fainter projected shadow is not drawn. */
#define k_least_shadow_opacity 0.09f
#define k_minimum_shadow_radius 0.0002f
#define k_shadow_up_alignment_limit 0.9f
#define g_shadow_light (*(s_light_source_frame *)g_shadow_light_frame_data.data)
#define g_shadow_light_definition (*(s_light_settings *)g_shadow_light_definition_data.data)

/* How strong a stencil shadow is (1 the whole), by the game's own measure for the place of its object. That is 0.8 in
   the open and 0.3 in the streets of Mombasa, where a shadow as faint as that is not seen at all. So a place with some
   light has most of the shadow, and only the darkest ones let it go */
static real stencil_shadow_strength(real intensity)
{
	real const strength = intensity < 0.2f ? intensity * 4.4f : 0.88f + (intensity - 0.2f) * 0.4f;
	return strength < 1.0f ? strength : 1.0f;
}

/* Some scenes light a face from below, as from a console's screens. Such a glow casts no shadow to speak of, and drawn sharp
   it goes up over the face: from the first height of the light's way (the sine) to the second it is gone */
static real const k_light_from_below = 0.25f, k_light_is_glow = 0.6f;
static real stencil_shadow_not_glow(s_lighting_record const *lighting)
{
	real const part = (k_light_is_glow - lighting->shadow_direction.k) / (k_light_is_glow - k_light_from_below);
	return part < 0.0f ? 0.0f : part > 1.0f ? 1.0f : part;
}

/* The same for an object of this kind. The game's measure comes from a curve for each kind, and the one for scenery leaves
   nothing in a dim street, for scenery had no shadow to give. So what is no character or vehicle has the shadow of the
   light that falls on it: the brighter and the more from one side, the stronger. In real darkness it has none */
#define k_scenery_shadow_most 0.95f
static real stencil_shadow_object_strength(s_lighting_record const *lighting, long kind)
{
	real const strength = stencil_shadow_strength(lighting->shadow_intensity);
	real const light = 0.3f * lighting->primary_color.red + 0.59f * lighting->primary_color.green +
		0.11f * lighting->primary_color.blue;
	real own = 5.0f * light * (0.4f + lighting->direction_length);
	own = own > k_scenery_shadow_most ? k_scenery_shadow_most : own;
	return own > strength ? own : strength;
}

#define k_shadow_light_size 100.0f         /* in pixels: how often the light is taken anew goes by it */
static real object_view_distance(point3f const *position)
{
	real const x = position->x - g_render_view_storage.camera.position.x;
	real const y = position->y - g_render_view_storage.camera.position.y;
	real const z = position->z - g_render_view_storage.camera.position.z;
	return (real)sqrt(z * z + y * y + x * x) * g_render_view_storage.camera.scale;
}

extern "C" int __cdecl port_stencil_sun_painted(void);
/* Out of doors the sun is where the player sees it, and the shadows painted in the level go away from it. The light that the
   game keeps for an object there is often what bounces off a wall opposite, and its shadow ran toward the sun. So under the
   open sky the shadow goes the sun's way, whatever that light says. travel: the way the sunlight goes */
static bool stencil_shadow_sun(vector3f *travel)
{
	static vector3f kept;
	static long kept_for = NONE;
	static bool known = false;
	if (kept_for != g_scenario_loaded_structure)
	{
		kept_for = g_scenario_loaded_structure;
		known = false;
	}
	if (g_render_view_storage.view_context.sky_has_render_model && g_render_view_storage.view_context.sky_index != NONE)
	{
		s_sky_tag *sky = scenario_get_sky((short)g_render_view_storage.view_context.sky_index);
		if (sky && sky->light_count > 0)
		{
			s_sky_light const *light = TABLE_ENTRY(s_sky_light, sky->lights, 0);
			real const heading = light->angles.heading, elevation = light->angles.elevation;
			if (sin(elevation) > 0.1)
			{
				/* (the level's painted light comes from the other side of the sky than the sun that is seen there: on Outskirts
				   what it keeps for an object in the sun travels toward the sun's disc) */
				real const side = port_stencil_sun_painted() ? 1.0f : -1.0f;
				kept.i = side * (real)(cos(heading) * cos(elevation));
				kept.j = side * (real)(sin(heading) * cos(elevation));
				kept.k = -(real)sin(elevation);
				known = true;
			}
		}
	}
	*travel = kept;
	return known;
}

extern "C" void __cdecl port_stencil_shadow_sun(float const travel[3]);
extern "C" int __cdecl port_stencil_sun_painted(void);
void stencil_level_give();

static bool level_trace(point3f const *from, vector3f const *way, s_collision_test_result *hit);

/* The sun reaches the place, or nothing is over it: not a room, where the lamps have it */
static bool stencil_shadow_open_sky(point3f const *place, vector3f const *travel)
{
	s_collision_test_result hit;
	vector3f const to_sun = { -travel->i * 100.0f, -travel->j * 100.0f, -travel->k * 100.0f };
	vector3f const up = { 0.0f, 0.0f, 100.0f };
	s_location location;
	location_find_for_position(&location, place);
	if (location.cluster_index == NONE || g_loaded_level_section->clusters[location.cluster_index].sky_index == NONE)
		return false;
	/* (a ray that leaves the level meets nothing: that is the sky too) */
	return !level_trace(place, &to_sun, &hit) || hit.bsp_material_index == NONE ||
		!level_trace(place, &up, &hit) || hit.bsp_material_index == NONE;
}

/* Asked of the level now and then for each object: a trace or two for every one in every picture is too many */
enum { k_shadow_sky_places = 1024, k_shadow_sky_wait = 20 };
static bool stencil_shadow_object_outdoors(long object_index, vector3f const *travel)
{
	static struct { long object; long wait; bool open; } places[k_shadow_sky_places];
	long const i = object_index & (k_shadow_sky_places - 1);
	if (places[i].object != object_index || --places[i].wait <= 0)
	{
		s_object_common_datum const *object = OBJECT_DATUM_AT(object_index);
		point3f const place = { object->bounds_center.x, object->bounds_center.y, object->bounds_center.z + 0.1f };
		places[i].object = object_index;
		places[i].wait = k_shadow_sky_wait + (object_index & 7);
		places[i].open = stencil_shadow_open_sky(&place, travel);
	}
	return places[i].open;
}

/* The light that an object is drawn in. The game's shadows know only the one that is taken as the object moves, so what has its
   light stored in the level had no shadow, nor had what came into the picture with a cut */
static s_lighting_record const *stencil_shadow_lighting(long object_index)
{
	static s_lighting_record turned;
	s_lighting_record const *lighting = object_render_state_get_lighting(object_index);
	if (!port_stencil_shadow_all_lights())
		return lighting;
	if (!lighting)
		lighting = object_lighting_for_drawing(object_get_root(object_index), k_shadow_light_size);
	/* (where the first light is a glow from below and the second is none, the second casts the shadow) */
	if (lighting && lighting->shadow_direction.k > k_light_from_below &&
		lighting->secondary_direction.k < k_light_from_below)
	{
		turned = *lighting;
		turned.shadow_direction = turned.primary_direction = lighting->secondary_direction;
		turned.primary_color_vector = lighting->secondary_color_vector;
		turned.secondary_direction = lighting->shadow_direction;
		turned.secondary_color_vector = lighting->primary_color_vector;
		lighting = &turned;
	}
	vector3f sun;
	if (lighting && stencil_shadow_sun(&sun) && stencil_shadow_object_outdoors(object_index, &sun))
	{
		turned = *lighting;
		/* (no flatter than the game casts its own: a low sun's long thin shadows broke up on uneven ground) */
		real const flat = (real)sqrt(sun.i * sun.i + sun.j * sun.j);
		if (sun.k > -0.64f && flat > 0.01f)
		{
			sun.i *= 0.768f / flat;
			sun.j *= 0.768f / flat;
			sun.k = -0.64f;
		}
		turned.shadow_direction = turned.primary_direction = sun;
		lighting = &turned;
	}
	return lighting;
}

/* The game's own measure, but that a body's shadow does not go a second after its death */
/* The vehicles whose tags say never, which are the dropships */
enum { k_shadow_flyers = 16 };
static long g_shadow_flyers[k_shadow_flyers], g_shadow_flyer_count;
#define k_shadow_least_flyer 4.0f          /* (no turret or anything that is driven is as large) */

/* what stencil_shadow_material_cut_out found, by tag: 0 not looked, 1 whole, 2 cut out */
static byte g_shadow_cut_outs[0x10000];

static bool stencil_shadow_is_flyer(long definition_index)
{
	for (long i = 0; i < g_shadow_flyer_count; i++)
		if (g_shadow_flyers[i] == (definition_index & k_tag_index_mask))
			return true;
	return false;
}

/* a craft that flies, whose shadow falls far below it */
static bool stencil_shadow_flies(s_object_common_datum const *object)
{
	return object->object_type == _object_kind_vehicle && object->parent_index == NONE &&
		stencil_shadow_is_flyer(object->definition_index);
}

static bool stencil_shadow_opacity(long object_index, real *alpha, bool *is_round)
{
	bool const seen = object_get_shadow_opacity(object_index, alpha, is_round);
	if (!port_stencil_shadow_all_lights())
		return seen;
	s_object_common_datum *object = OBJECT_DATUM_AT(object_index);
	byte object_opacity, opacity;
	/* (a dropship's tag switches its shadow off on the object too) */
	if (!seen && object->parent_index == NONE && stencil_shadow_is_flyer(object->definition_index))
	{
		object_get_distance_fades(object_index, object_view_distance(&object->bounds_center), &object_opacity, &opacity);
		*alpha = opacity * (1.0f / 255.0f);
		*is_round = false;
		return *alpha > 0.0f;
	}
	if (object->signed_object_type != _object_kind_biped || object->parent_index != NONE || !TEST_FIELD_BIT(object->body_depleted) ||
		(object->object_flags & (1 << _object_shadow_disabled_bit)))
		return seen;
	real const hidden = ((s_unit_record *)object)->camouflage_strength;
	object_get_distance_fades(object_index, object_view_distance(&object->bounds_center), &object_opacity, &opacity);
	*alpha = opacity * (1.0f / 255.0f) * (hidden > 0.0f ? hidden < 1.0f ? 1.0f - hidden : 0.0f : 1.0f);
	*is_round = false;
	return *alpha > 0.0f;
}

#include "structure_geometry.h"
#include "object_surface_lighting.h"
#include "structure_location.h"
void stencil_post_surfaces_give(long instance_index);
long stencil_post_measure(long instance_index, point3f *low, point3f *high, point3f *foot, real *reach);

/* A stencil shadow is a solid that everything in it lies in the shade of. On the console a shadow is on the first surface
   alone. Here it would go on through the floor, and what lies on a roof would show on the ceiling below it. So the level is
   looked for along the light, from a few places across the object. What has not moved since keeps what was found */
#define k_shadow_ground_furthest 4.0f     /* as graphics_stencil_shadows.c has it */
#define k_shadow_ground_past 0.2f 
#define k_shadow_ground_still 0.004f
enum { k_shadow_ground_kept = 256 };
struct s_shadow_ground
{
	long object_index;
	long structure;
	point3f middle, light;
	real reach;
	real depths[k_shadow_ground_places];
};
static s_shadow_ground g_shadow_grounds[k_shadow_ground_kept];
static bool points_are_near(point3f const *a, point3f const *b)
{
	return fabs(a->x - b->x) < k_shadow_ground_still && fabs(a->y - b->y) < k_shadow_ground_still &&
		fabs(a->z - b->z) < k_shadow_ground_still;
}
static bool level_trace(point3f const *from, vector3f const *way, s_collision_test_result *hit)
{
	return collision_trace_line(k_collision_level_flag | k_collision_instances_flag | k_collision_entering_solid_flag |
		k_collision_skip_surface_bit_1_flag | k_collision_skip_breakable_flag, from, way, NONE, NONE, hit);
}
/* how far past the middle's plane the level is on the way from the light through the place */
static real shadow_ground_depth(point3f const *light, point3f const *place, vector3f const *forward)
{
	vector3f way;
	s_collision_test_result hit;
	vector3d_from_points3d(light, place, &way);
	real const on = way.i * forward->i + way.j * forward->j + way.k * forward->k;
	if (!(on > 0.01f))
		return k_shadow_ground_furthest;
	real const times = k_shadow_ground_furthest / on;
	way.i *= times;
	way.j *= times;
	way.k *= times;
	return level_trace(place, &way, &hit) ? hit.t * k_shadow_ground_furthest + k_shadow_ground_past : k_shadow_ground_furthest;
}
static void shadow_ground_give(long object_index, point3f const *middle, real reach)
{
	point3f light;
	vector3f right, forward = g_shadow_light.forward, up = g_shadow_light.up;
	if (!port_stencil_shadow_light_place(&light.x))
		return;
	cross3f_staged(&up, &forward, &right);
	s_shadow_ground *const ground = &g_shadow_grounds[object_index & (k_shadow_ground_kept - 1)];
	if (ground->object_index != object_index || ground->structure != g_scenario_loaded_structure ||
		!points_are_near(&ground->middle, middle) || !points_are_near(&ground->light, &light) ||
		fabs(ground->reach - reach) > k_shadow_ground_still)
	{
		ground->object_index = object_index;
		ground->structure = g_scenario_loaded_structure;
		ground->middle = *middle;
		ground->light = light;
		ground->reach = reach;
		real const own = shadow_ground_depth(&light, middle, &forward);
		for (long i = 0; i < k_shadow_ground_places; ++i)
		{
			real const aside = reach * ((real)(2 * (i % k_shadow_ground_side)) / (k_shadow_ground_side - 1) - 1.0f);
			real const above = reach * ((real)(2 * (i / k_shadow_ground_side)) / (k_shadow_ground_side - 1) - 1.0f);
			vector3f const way = { right.i * aside + up.i * above, right.j * aside + up.j * above, right.k * aside + up.k * above };
			point3f const place = { middle->x + way.i, middle->y + way.j, middle->z + way.k };
			s_collision_test_result hit;
			/* (a place behind a wall tells nothing of this side) */
			ground->depths[i] = level_trace(middle, &way, &hit) ? own : shadow_ground_depth(&light, &place, &forward);
		}
	}
	port_stencil_shadow_ground(&ground->middle.x, &forward.i, &right.i, &up.i, reach, ground->depths);
}

void stencil_round_lights_begin();                  /* stencil_shadows.cpp */

bool __stdcall object_shadow_render(long object_index, real input_alpha)
{
	s_object_common_datum *object = OBJECT_DATUM_AT(object_index);
	bool result = false;
	real alpha = 0.0f;
	bool is_round;
	bool eligible = stencil_shadow_opacity(object_index, &alpha, &is_round);
	alpha *= input_alpha;
	if (eligible && object->parent_index == NONE && g_render_shadows_enabled)
	{
		bool is_first_person_unit;
		bool can_be_rendered = object_can_be_rendered(object_index, &is_first_person_unit);
		if (can_be_rendered)
		{
			if (!is_round)
			{
				real axial = object->bounds_radius > k_minimum_shadow_radius ? object->bounds_radius : k_minimum_shadow_radius;
				real radial = axial;
				s_lighting_record const *lighting = stencil_shadow_lighting(object_index);
				/* (the console leaves out who sits in a vehicle or stands at a gun) */
				bool includes_children = object->object_type != _object_kind_vehicle || port_stencil_shadow_all_lights();
				real const strength = !lighting ? 0.0f : !port_stencil_shadow_all_lights() ? lighting->shadow_intensity :
					stencil_shadow_object_strength(lighting, object->object_type) * stencil_shadow_not_glow(lighting);
				if (strength > 0.0f)
				{
					real const seen = alpha;
					alpha *= strength;
					if (alpha > k_least_shadow_opacity)
					{
						/* (the player's own body is not drawn in first person) */
						port_stencil_shadow_object(object_index, seen * strength, !is_first_person_unit,
							(object->object_type == _object_kind_scenery ? k_stencil_object_is_scenery : 0) |
								(object->object_type == _object_kind_biped || object->object_type == _object_kind_vehicle ||
									object->object_type == _object_kind_creature ? 0 : k_stencil_object_keeps_dark_side) |
								(g_cutscene_globals && g_cutscene_globals->is_playing ? k_stencil_object_in_cutscene : 0) |
								(object->object_type == _object_kind_vehicle ? k_stencil_object_is_vehicle : 0) |
								(stencil_shadow_flies(object) ? k_stencil_object_flies : 0));
						// Fit a cylinder around the object and its attachments along the shadow direction.
						vector3f const *direction = &lighting->shadow_direction;
						object_shadow_bounds_extend(object_index, &object->bounds_center, direction, &radial, &axial);
						g_shadow_light.position = g_shadow_light.endpoint = object->bounds_center;
						g_shadow_light.forward = *direction;
						vector3f_normalize_get_length(&g_shadow_light.forward);
						real across = object_shadow_absolute_value(g_shadow_light.forward.i);
						real aside = object_shadow_absolute_value(g_shadow_light.forward.j);
						real largest = across > aside ? across : aside;
						real cylinder_length = axial * 2.0f;
						real far_distance = (cylinder_length + largest) + axial;
						real near_distance = (cylinder_length + largest);
						g_shadow_light_definition.cone.far_distance = far_distance - axial;
						g_shadow_light_definition.cone.near_distance = near_distance - axial;
						real cone_width = radial * 2.0f;
						g_shadow_light_definition.cone.width = cone_width;
						// Nearly parallel axes give a poor cross product for the light's up direction.
						if (fabs(dot3f_kij(&g_shadow_light.forward, g_real_math_left3d)) < k_shadow_up_alignment_limit)
							cross3f_staged(&g_shadow_light.forward, g_real_math_left3d, &g_shadow_light.up);
						else
							cross3f_staged(&g_shadow_light.forward, g_real_math_backward3d, &g_shadow_light.up);
						vector3f_normalize_get_length(&g_shadow_light.up);
						// The box that the light and the shadow fill
						s_light_shape shape;
						light_shape_from_definition(&g_shadow_light_definition, &shape);
						light_shape_compute_extents((s_light_frame *)&g_shadow_light, &shape, &g_shadow_light_definition);
						s_oriented_box box;
						vector3f_assign(&box.half_extents, g_shadow_light_definition.cone.far_distance * 0.5f,
							shape.cone_render.width * 0.5f, shape.cone_render.height * 0.5f);
						box.matrix.forward = g_shadow_light.forward;
						cross3f_staged(&g_shadow_light.up, &g_shadow_light.forward, &box.matrix.left);
						box.matrix.up = g_shadow_light.up;
						// The light starts at the endpoint. Subtracting the point behind it gives
						// the forward half-length from the endpoint to the box center.
						point3f point_behind_endpoint;
						point_offset_along_vector(&g_shadow_light.endpoint, &box.matrix.forward,
							0.0f - box.half_extents.i, &point_behind_endpoint);
						vector3f offset;
						vector3f_assign(&offset, g_shadow_light.position.x - point_behind_endpoint.x,
							g_shadow_light.position.y - point_behind_endpoint.y,
							g_shadow_light.position.z - point_behind_endpoint.z);
						point_offset_along_vector(&g_shadow_light.endpoint, &offset, 1.0f, &box.matrix.position);
						box.matrix.scale = 1.0f;
						/* (the shadow may be in the picture where the object is not) */
						s_oriented_box seen_box = box;
						if (port_stencil_shadow_all_lights())
						{
							real const longer = stencil_shadow_flies(object) ? 60.0f : k_shadow_ground_furthest;
							seen_box.half_extents.i += 0.5f * longer;
							point_offset_along_vector(&box.matrix.position, &box.matrix.forward, 0.5f * longer,
								&seen_box.matrix.position);
						}
						bool visible = render_box_is_on_screen(&seen_box);
						if (visible)
						{
							// What the shadow can fall on
							s_planar_camera projections[k_search_camera_limit];
							short projection_count;
							g_light_pass_active = 0;
							g_shadow_light.shadow_opacity = alpha;
							light_shape_build_projections((s_light_frame *)&g_shadow_light, &shape, projections, &projection_count);
							visibility_query_run(_visibility_query_shadow, 0, projections, projection_count, &box.matrix.position,
								(real)sqrt(box.half_extents.i * box.half_extents.i + box.half_extents.j * box.half_extents.j +
									box.half_extents.k * box.half_extents.k),
								&g_visibility_camera_query, false, 0, object->location.cluster_index);
							s_visibility_object_lists *lists = (s_visibility_object_lists *)&g_visibility_light_query;
							visibility_object_lists_update_flags(lists, object_index, false, 0);
							/* (a stencil shadow falls on whatever is in it: nothing of the level is drawn for it once more) */
							if (port_stencil_shadow_all_lights())
								lists->clusters->count = lists->instances->count = 0;
							visible_geometry_collect(includes_children);
							visible_entries_mark_parts();
							g_render_view_storage.is_rendering_light = 1;
							g_render_view_storage.flags = 0;
							short cluster_count = g_visibility_light_query.lists[_visibility_list_clusters]->count;
							if (cluster_count > 0 || port_stencil_shadow_all_lights())
							{
								g_object_shadow_light_settings = g_shadow_light_definition_data.data;
								// The constants of this light, then the pass of the caster and that of the receivers
								g_render_view_storage.flags = (1 << _view_light_casts_shadow_bit) | (1 << _view_light_is_object_shadow_bit);
								light_pass_flag_set(_view_light_uses_full_shadow_map_bit, false);
								light_begin_rendering(NONE, (s_light_frame_view *)&g_shadow_light, (s_light_shape_view *)&shape,
									(s_light_projection_definition *)&g_shadow_light_definition, 1.0f, true, 1.0f);
								light_shadow_set_constants((s_light_frame_view const *)&g_shadow_light,
									(s_light_shape_view const *)&shape,
									(s_light_projection_definition const *)&g_shadow_light_definition);
								if (port_stencil_shadow_all_lights())
									shadow_ground_give(object_index, &object->bounds_center, radial);
								g_shader_input_state.shadow_opacity = alpha;
								render_queues_build(_depth_layer_none);
								dword pass_flags = g_render_queues.groups[_render_queue_shadow_casters].flags;
								dword mode_flags = g_render_queues.groups[_render_queue_lit].flags;
								if (!(bool)((~(pass_flags >> _render_mode_shadow_casters)) & 1) &&
									(port_stencil_shadow_all_lights() ||
										!(bool)((~(mode_flags >> _render_mode_shadow_receivers)) & 1)))
								{
									render_mode_draw_configured(_render_mode_shadow_casters);
									shadow_map_blur();
									if (!port_stencil_shadow_all_lights())
										draw_render_mode(_render_mode_shadow_receivers);
								}
								light_pass_end();
							}
							g_render_view_storage.is_rendering_light = 0;
							g_render_view_storage.flags = 0;
							result = true;
						}
					}
				}
				g_object_shadow_round_setup_due = 1;
				g_simple_shadow_states_ready = 0;
			}
			else
			{
				if (g_object_shadow_round_setup_due)
				{
					if (simple_shadow_begin())
					{
						g_simple_shadow_states_ready = 1;
						g_object_shadow_round_setup_due = 0;
					}
					else
						g_simple_shadow_states_ready = 0;
				}
				if (g_simple_shadow_states_ready)
					shadow_draw_ground_quad(object_index, alpha);
			}
		}
	}
	return result;
}
extern "C" char const port_link_replaces_object_shadow_render = 1;

/* The posts of the level: lamps, poles, signs on a leg. They are part of the level, and where the sun does not reach they
   have no shadow painted. There they cast one in the light that falls beside them, as an object would. In the open the
   painted one is enough */
struct s_level_post
{
	point3f middle, foot;
	vector3f forward;
	real radius, strength;                /* strength: below 0 while the light is not known */
	real thick;
	real depths[k_shadow_ground_places];
	long wait;                            /* pictures until the light is asked for again: its map may not be loaded yet */
};
enum { k_post_light_wait = 30 };
enum { k_level_posts = 256, k_posts_that_cast = 12 };
#define k_post_light_away 100.0f
#define k_post_thin 0.08f                 /* thinner than this and the painted light has no shadow of it: a young tree's trunk */
#define k_post_painted 0.55f              /* the game's measure of a shadow, from which on one is painted */
static s_level_post g_level_posts[k_level_posts];
static long g_level_post_count, g_level_post_key;

static void level_posts_find()
{
	s_structure_bsp_tag const *level = g_loaded_level_section;
	long const key = level ? (long)level ^ (long)level->instances ^ level->instance_count << 20 ^ g_scenario_loaded_structure : 0;
	if (key == g_level_post_key)
		return;
	g_level_post_key = key;
	g_level_post_count = 0;
	port_stencil_shadow_posts();
	for (long i = 0; level && i < level->instance_count && g_level_post_count < k_level_posts; ++i)
	{
		point3f low, high, foot;
		real thick;
		if (!stencil_post_measure(i, &low, &high, &foot, &thick))
			continue;
		point3f const middle = { (low.x + high.x) * 0.5f, (low.y + high.y) * 0.5f, (low.z + high.z) * 0.5f };
		/* free on at least three sides, or it is a pipe on a wall */
		long sides = 0;
		for (long k = 0; k < 4; ++k)
		{
			real const out = thick + 0.03f, reach = 0.5f;
			point3f const from = { foot.x + (k == 0 ? out : k == 1 ? -out : 0.0f), foot.y + (k == 2 ? out : k == 3 ? -out : 0.0f), foot.z };
			vector3f const way = { k == 0 ? reach : k == 1 ? -reach : 0.0f, k == 2 ? reach : k == 3 ? -reach : 0.0f, 0.0f };
			s_collision_test_result hit;
			sides += !level_trace(&from, &way, &hit);
		}
		if (sides < 3)
			continue;
		s_level_post *const post = &g_level_posts[g_level_post_count++];
		post->middle = middle;
		post->foot = foot;
		post->thick = thick;
		post->radius = 0.5f * (real)sqrt((high.x - low.x) * (high.x - low.x) + (high.y - low.y) * (high.y - low.y) +
			(high.z - low.z) * (high.z - low.z));
		post->strength = -1.0f;
		post->wait = 0;
		port_stencil_shadow_post();
		stencil_post_surfaces_give(i);
	}
}

static void level_post_light(s_level_post *post)
{
	s_light_sample sample;
	s_lighting_record record;
	if (post->wait > 0)
	{
		--post->wait;
		return;
	}
	post->wait = k_post_light_wait;
	/* (beside it, for its own surfaces are painted dark) */
	for (long k = 0; k < 4 && post->strength < 0.0f; ++k)
	{
		point3f const place = { post->foot.x + (k == 0 ? 0.5f : k == 1 ? -0.5f : 0.0f),
			post->foot.y + (k == 2 ? 0.5f : k == 3 ? -0.5f : 0.0f), post->foot.z };
		/* (it may say that it took one and leave it as it was) */
		sample.direction.i = sample.direction.j = sample.direction.k = 0.0f;
		if (surface_lighting_trace_rays(0, NONE, false, &sample, 0, &place) != _light_sample_taken ||
			sample.direction.i * sample.direction.i + sample.direction.j * sample.direction.j +
				sample.direction.k * sample.direction.k < 0.0001f)
			continue;
		object_lighting_build_record(_object_kind_scenery, &sample, false, &record);
		post->forward = record.shadow_direction;
		vector3f_normalize_get_length(&post->forward);
		/* (under the open sky its shadow is painted, the sun's way) */
		vector3f sun;
		if (stencil_shadow_sun(&sun) && stencil_shadow_open_sky(&post->middle, &sun))
		{
			post->strength = 0.0f;
			continue;
		}
		post->strength = (record.shadow_intensity >= k_post_painted && post->thick >= k_post_thin) || post->forward.k > -0.2f ? 0.0f :
			stencil_shadow_object_strength(&record, _object_kind_scenery);
	}
	if (!(post->strength > 0.0f))
		return;
	vector3f up, right;
	cross3f_staged(&post->forward, fabs(post->forward.j) < k_shadow_up_alignment_limit ? g_real_math_left3d : g_real_math_backward3d, &up);
	vector3f_normalize_get_length(&up);
	cross3f_staged(&up, &post->forward, &right);
	point3f const light = { post->middle.x - post->forward.i * k_post_light_away, post->middle.y - post->forward.j * k_post_light_away,
		post->middle.z - post->forward.k * k_post_light_away };
	for (long i = 0; i < k_shadow_ground_places; ++i)
	{
		real const aside = post->radius * ((real)(2 * (i % k_shadow_ground_side)) / (k_shadow_ground_side - 1) - 1.0f);
		real const above = post->radius * ((real)(2 * (i / k_shadow_ground_side)) / (k_shadow_ground_side - 1) - 1.0f);
		point3f const place = { post->middle.x + right.i * aside + up.i * above, post->middle.y + right.j * aside + up.j * above,
			post->middle.z + right.k * aside + up.k * above };
		/* (from a little further on, or the post itself would be the ground) */
		point3f const past = { place.x + post->forward.i * 0.25f, place.y + post->forward.j * 0.25f, place.z + post->forward.k * 0.25f };
		vector3f const way = { post->forward.i * 9.0f, post->forward.j * 9.0f, post->forward.k * 9.0f };
		s_collision_test_result hit;
		/* (no further than a little past the post's own size: further on it came out through floors into the rooms beyond) */
		real const most = 0.6f + 2.0f * post->radius;
		real const depth = level_trace(&past, &way, &hit) ? hit.t * 9.0f + 0.25f + k_shadow_ground_past : most;
		post->depths[i] = depth < most ? depth : most;
	}
}

static void posts_shadow_render()
{
	level_posts_find();
	long nearest[k_posts_that_cast];
	real away[k_posts_that_cast];
	long count = 0;
	for (long i = 0; i < g_level_post_count; ++i)
	{
		s_level_post *const post = &g_level_posts[i];
		vector3f way;
		vector3d_from_points3d(&g_render_view_storage.camera.position, &post->middle, &way);
		real const far = (real)sqrt(way.i * way.i + way.j * way.j + way.k * way.k);
		real const reach = 14.0f + 10.0f * post->radius;
		vector3f const *const ahead = &g_render_view_storage.camera.forward;
		if (far > reach || way.i * ahead->i + way.j * ahead->j + way.k * ahead->k < -2.0f * post->radius - 9.0f || post->strength == 0.0f)
			continue;
		if (post->strength < 0.0f)
			level_post_light(post);
		if (!(post->strength > 0.0f))
			continue;
		long at = count < k_posts_that_cast ? count++ : k_posts_that_cast;
		for (; at > 0 && away[at - 1] > far; --at)
			if (at < k_posts_that_cast)
			{
				away[at] = away[at - 1];
				nearest[at] = nearest[at - 1];
			}
		if (at < k_posts_that_cast)
		{
			away[at] = far;
			nearest[at] = i;
		}
	}
	if (!count)
		return;
	surface_select_with_viewport((short)g_render_main_target_index, 0, true);
	for (long n = 0; n < count; ++n)
	{
		s_level_post const *const post = &g_level_posts[nearest[n]];
		real const reach = 14.0f + 10.0f * post->radius;
		real const fade = (reach - away[n]) / (0.3f * reach);
		vector3f up, right;
		cross3f_staged(&post->forward, fabs(post->forward.j) < k_shadow_up_alignment_limit ? g_real_math_left3d : g_real_math_backward3d, &up);
		vector3f_normalize_get_length(&up);
		cross3f_staged(&up, &post->forward, &right);
		point3f const light = { post->middle.x - post->forward.i * k_post_light_away,
			post->middle.y - post->forward.j * k_post_light_away, post->middle.z - post->forward.k * k_post_light_away };
		port_stencil_shadow_ground(&post->middle.x, &post->forward.i, &right.i, &up.i, post->radius, post->depths);
		port_stencil_shadow_post_cast(nearest[n], &light.x, post->strength * (fade < 1.0f ? fade : 1.0f));
	}
}

/* The game's own (src/render_lights_shadows_sky.cpp) but for how far away a stencil shadow is seen. The console lets a car's
   go at a hundred feet. Here it goes by the size of the object, as what is large is seen from further away */
enum
{
	k_model_shadow_level_count = 4,
	k_detail_distances_index = (long)(offsetof(s_model_distance_settings, detail_distances) / sizeof(real)),
};
#define k_shadow_fade_radii 7.0f
#define k_shadow_fade_threshold 0.095f
#define k_shadow_reach_least 30.0f
#define k_shadow_reach_radii 20.0f
void __fastcall object_get_distance_fades(long object_index, real distance, byte *object_opacity, byte *shadow_opacity)
{
	s_object_common_datum *object = OBJECT_DATUM_AT(object_index);
	bool opaque = (bool)((object->object_flags >> (long)_object_never_fades_bit) & 1) | g_render_view_storage.uses_detail_override;
	*object_opacity = 0;
	*shadow_opacity = 0;
	if (opaque)
	{
		*object_opacity = 0xff;
		*shadow_opacity = 0xff;
		return;
	}
	s_object_definition *definition = (s_object_definition *)g_tag_instances[object->definition_index & k_tag_index_mask].bytes;
	if (definition->model.tag_index != NONE)
	{
		s_model_distance_settings *settings =
			&((s_model_tag_view *)g_tag_instances[definition->model.tag_index & k_tag_index_mask].bytes)->distance_settings;
		long root_index = object_get_root(object_index);
		if (root_index != object_index)
		{
			s_object_common_datum *root = OBJECT_DATUM_AT(root_index);
			s_object_definition *root_definition = (s_object_definition *)g_tag_instances[root->definition_index & k_tag_index_mask].bytes;
			if (root_definition->model.tag_index != NONE)
				settings =
					&((s_model_tag_view *)g_tag_instances[root_definition->model.tag_index & k_tag_index_mask].bytes)->distance_settings;
		}
		long level = k_model_shadow_level_count - settings->shadow_level;
		real width = object->bounds_radius * k_shadow_fade_radii;
		real shadow_fade = 1.0f;
		real object_fade = 1.0f;
		real limit = level > 0 ? ((real *)settings)[
			(level > k_model_shadow_level_count ? k_model_shadow_level_count : level) + k_detail_distances_index] : k_real_max;
		if (port_stencil_shadow_all_lights())
		{
			real const reach = k_shadow_reach_least + k_shadow_reach_radii * object->bounds_radius;
			limit = limit > reach ? limit : reach;
			width = width > 0.4f * limit ? width : 0.4f * limit;
		}
		if (distance >= limit + width)
			shadow_fade = 0.0f;
		else if (distance > limit)
		{
			shadow_fade = 1.0f - (distance - limit) / width;
			if (shadow_fade < 0.0f)
				shadow_fade = 0.0f;
			else if (shadow_fade > 1.0f)
				shadow_fade = 1.0f;
			else if (shadow_fade <= k_shadow_fade_threshold)
				shadow_fade = 0.0f;
		}
		if (settings->end_distance > 0.0f)
		{
			if (distance >= settings->end_distance)
				object_fade = 0.0f;
			else if (distance > settings->start_distance)
				object_fade = 1.0f - (distance - settings->start_distance) / (settings->end_distance - settings->start_distance);
		}
		*object_opacity = (byte)(object_fade * 255.0f);
		*shadow_opacity = (byte)(shadow_fade * 255.0f);
	}
}
extern "C" char const port_link_replaces_object_get_distance_fades = 1;

enum { k_stencil_casters = 48 };
#define k_shadow_beside_eye 6.0f          /* an object outside the picture casts into it from as far as this and its own size */
#define k_shadow_least_room 4.0f
#define k_shadow_building_part 1.0f       /* a machine this large is a door, a lift or a moving piece of the walls */
#define k_shadow_in_the_middle 6.25f      /* (0.4 of its radius from its middle) */
/* Whether a character sits inside the scenery, as in a drop pod: then it is a room, which would lie in its own shadow */
#define k_shadow_least_pod 0.6f
#define k_shadow_pod_middle 0.35f         /* of its radius: nobody stands so near to the middle of a crate */
static bool stencil_shadow_holds_character(s_object_common_datum const *object, c_entry_list const *list)
{
	if (object->object_type != _object_kind_scenery || object->bounds_radius < k_shadow_least_pod)
		return false;
	real const near_by = k_shadow_pod_middle * object->bounds_radius;
	for (long i = 0; i < list->count; ++i)
	{
		s_object_common_datum const *other = OBJECT_DATUM_AT(list->item_indices[(short)i]);
		real const x = other->bounds_center.x - object->bounds_center.x;
		real const y = other->bounds_center.y - object->bounds_center.y;
		real const z = other->bounds_center.z - object->bounds_center.z;
		if (other->object_type == _object_kind_biped && other->bounds_radius < object->bounds_radius &&
			x * x + y * y + z * z < near_by * near_by)
			return true;
	}
	return false;
}

/* What casts a stencil shadow: every object that has a shadow, where the console keeps four whole and lets the others fade.
   The strongest come first, and the round ones of small creatures, which are no volumes, last */
static long stencil_shadow_gather(c_entry_list const *list, s_fade_list_input *output, long layer_mode)
{
	real order[k_stencil_casters], size[k_stencil_casters];
	long selected = 0, beside_count = 0;
	/* What the picture does not show casts into it all the same */
	long beside[k_stencil_casters];
	if (layer_mode == _depth_layer_none)
	{
		s_object_table_cursor cursor;
		object_iterator_new(&cursor, k_object_iterator_all_types, k_object_header_in_clusters);
		while (beside_count < k_stencil_casters && object_advance_walk(&cursor))
		{
			s_object_common_datum const *object = OBJECT_DATUM_AT(cursor.object_index);
			real const reach = k_shadow_beside_eye + object->bounds_radius;
			real const x = object->bounds_center.x - g_render_view_storage.camera.position.x;
			real const y = object->bounds_center.y - g_render_view_storage.camera.position.y;
			real const z = object->bounds_center.z - g_render_view_storage.camera.position.z;
			if (object->parent_index != NONE || x * x + y * y + z * z > reach * reach)
				continue;
			/* (one that was never drawn has no light yet, and a place for it may cost another its own) */
			long const cache = object->lighting_cache_index;
			if (object->baked_lighting_index == NONE && (cache == NONE ||
				OBJECT_RENDER_STATE_AT(cache)->object_index != cursor.object_index || !OBJECT_RENDER_STATE_AT(cache)->has_lighting))
				continue;
			long k = 0;
			while (k < list->count && list->item_indices[(short)k] != cursor.object_index)
				++k;
			if (k == list->count)
				beside[beside_count++] = cursor.object_index;
		}
	}
	for (long i = 0; i < list->count + beside_count; ++i)
	{
		bool const listed = i < list->count;
		long object_index = listed ? list->item_indices[(short)i] : beside[i - list->count];
		word flags = listed ? ((word const *)list->entry_flags)[(short)i] : 0;
		real alpha;
		bool is_round;
		if (layer_mode != _depth_layer_none && !(layer_mode == _depth_layer_far && (flags & k_visible_item_is_in_front_flag)) &&
			!(layer_mode == _depth_layer_near && (flags & k_visible_item_is_behind_flag)))
			continue;
		s_object_common_datum const *object = OBJECT_DATUM_AT(object_index);
		/* (what hangs on another is in the shadow of that) */
		if (object->parent_index != NONE || !stencil_shadow_opacity(object_index, &alpha, &is_round))
			continue;
		s_lighting_record const *lighting = is_round ? NULL : stencil_shadow_lighting(object_index);
		real strength = is_round ? -1.0f : lighting ? alpha *
			stencil_shadow_object_strength(lighting, object->object_type) : 0.0f;
		if (!is_round && !(strength > k_least_shadow_opacity))
			continue;
		real const x = object->bounds_center.x - g_render_view_storage.camera.position.x;
		real const y = object->bounds_center.y - g_render_view_storage.camera.position.y;
		real const z = object->bounds_center.z - g_render_view_storage.camera.position.z;
		real const large = object->bounds_radius * object->bounds_radius / (x * x + y * y + z * z + 0.01f);
		/* (what the eye is in the middle of is a room too: the inside of a ship) */
		/* (doors, lifts and whatever is as large as a room are the building: the console gives them next to no shadow, and a
		   volume of one lies over its own sides in black) */
		if ((object->object_type == _object_kind_machine && object->bounds_radius > k_shadow_building_part) ||
			(object->object_type == _object_kind_crate && object->bounds_radius > k_shadow_least_room))
			continue;
		if (object->bounds_radius > k_shadow_least_room && large > k_shadow_in_the_middle &&
			object->object_type != _object_kind_biped && object->object_type != _object_kind_vehicle)
			continue;
		if (stencil_shadow_holds_character(object, list))
			continue;
		long at = selected;
		if (selected < k_stencil_casters)
			selected++;
		else
		{
			at = 0;
			for (long k = 1; k < k_stencil_casters; ++k)
				if (size[k] < size[at])
					at = k;
			if (size[at] >= large)
				continue;
		}
		size[at] = large;
		order[at] = strength;
		output[at].object_index = object_index;
		output[at].strength = 1.0f;
	}
	for (long i = 1; i < selected; ++i)
	{
		s_fade_list_input const entry = output[i];
		real const strength = order[i];
		long at = i;
		for (; at > 0 && order[at - 1] < strength; --at)
		{
			order[at] = order[at - 1];
			output[at] = output[at - 1];
		}
		order[at] = strength;
		output[at] = entry;
	}
	return selected;
}

/* The console gives a shadow to characters and vehicles, and to other things only where their tag asks for it: a parked bus
   has none, nor has the level one baked for it. With the stencil shadows on, scenery, crates, machines and weapons whose tag
   leaves it open have one too, and so do crates whose tag says no, for they can be moved. (The mode: 0 leaves it open, 1 is
   never, 2 always.) What is larger than any street is a ship in space, with nothing for its shadow to fall on */
#define k_shadow_largest_scenery 20.0f
/* Whether scenery is a stage set, a hologram, a beam or falling water: something large that nothing can touch. A cutscene's
   room is one object, and would lie in the shadow of its own ceiling */
#define k_shadow_least_set 1.5f
#define k_shadow_largest_figure 2.0f       /* a character that a cutscene stands there as scenery is no larger, and does not move */
static bool stencil_shadow_is_set(s_object_definition const *definition)
{
	if (!(definition->cull_radius >= k_shadow_least_set) || definition->model.tag_index == NONE)
		return false;
	s_model_tag_view const *model = (s_model_tag_view const *)g_tag_instances[definition->model.tag_index & k_tag_index_mask].bytes;
	return model && model->collision_model_index == NONE && model->physics_model_index == NONE &&
		(model->animation_graph_index != NONE || definition->cull_radius > k_shadow_largest_figure);
}

static void stencil_shadow_modes_apply()
{
	static dword done_tags;
	static long done_count;
	static char done_map[32];
	if (!cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags)
		return;
	if (done_tags == (dword)(long)g_tag_instances[0].bytes && done_count == cache_file_globals.tags->instance_count &&
		!strncmp(done_map, cache_file_globals.header.name, sizeof(done_map)))
		return;
	done_tags = (dword)(long)g_tag_instances[0].bytes;
	done_count = cache_file_globals.tags->instance_count;
	strncpy(done_map, cache_file_globals.header.name, sizeof(done_map));
	g_shadow_flyer_count = 0;
	memset(g_shadow_cut_outs, 0, sizeof(g_shadow_cut_outs));
	for (long i = 0; i < done_count; i++)
	{
		dword const group = (dword)g_tag_instances[i].group_tag;
		s_object_definition *definition = (s_object_definition *)g_tag_instances[i].bytes;
		if (!definition || (group != 'scen' && group != 'bloc' && group != 'mach' && group != 'weap' && group != 'vehi'))
			continue;
		if (definition->cull_radius > k_shadow_largest_scenery || stencil_shadow_is_set(definition))
			continue;
		/* (a Pelican flying or crashed with no shadow looks like a picture stuck on the level) */
		if (group == 'vehi')
		{
			if (definition->lightmap_shadow_mode == 1 && definition->cull_radius >= k_shadow_least_flyer &&
				g_shadow_flyer_count < k_shadow_flyers)
			{
				g_shadow_flyers[g_shadow_flyer_count++] = i;
				definition->lightmap_shadow_mode = 2;
			}
			continue;
		}
		if (definition->lightmap_shadow_mode == 0 || (group == 'bloc' && definition->lightmap_shadow_mode == 1))
			definition->lightmap_shadow_mode = 2;
	}
}

void __stdcall object_shadows_render(long layer_mode)
{
	if (port_stencil_shadow_all_lights())
		stencil_shadow_modes_apply();
	port_stencil_shadow_objects();
	stencil_round_lights_begin();
	if ((!lightmap_matches_structure() && !port_stencil_shadow_all_lights()) || !object_shadows_are_enabled())
		return;
	s_fade_list_input records[k_stencil_casters];
	g_object_shadows_rendering = true;
	render_target_set_size(_render_target_shadow_map, k_reduced_shadow_map_size, k_reduced_shadow_map_size);
	g_object_shadow_round_setup_due = true;
	c_entry_list const *objects = g_visibility_camera_query.lists[_visibility_list_objects];
	long count = port_stencil_shadow_all_lights() ? stencil_shadow_gather(objects, records, layer_mode) :
		shadow_gather_casters(objects, records, layer_mode);
	for (long i = 0; i < count; ++i)
		object_shadow_render(records[i].object_index, records[i].strength);
	if (port_stencil_shadow_all_lights())
	{
		posts_shadow_render();
		vector3f sun;
		s_location eye;
		location_find_for_position(&eye, &g_render_view_storage.camera.position);
		if (stencil_shadow_sun(&sun) && eye.cluster_index != NONE &&
			g_loaded_level_section->clusters[eye.cluster_index].sky_index != NONE)
		{
			stencil_level_give();
			port_stencil_shadow_sun(&sun.i);
		}
		surface_select_with_viewport((short)g_render_main_target_index, 0, true);
		port_stencil_shadow_objects_end();
	}
	g_object_shadow_round_setup_due = 0;
	g_object_shadows_rendering = 0;
}
extern "C" char const port_link_replaces_object_shadows_render = 1;

/* Gunfire's lights have a second colour (tag_changes.cpp), the one that shines on metal and wet stone. The game
   gives none to a light that shines all round, except in cutscenes. Those meant here have the same colour twice */
extern "C" int __cdecl port_muzzle_light_wanted(void);
static bool light_shines_on_metal(s_light_projection_definition const *definition)
{
	byte const *light = (byte const *)definition;
	return port_muzzle_light_wanted() && !(definition->flags & k_light_without_second_color_flag) &&
		!memcmp(light + 0x4c, light + 0x64, 3 * sizeof(real));
}

/* A second color darker than this in all its parts counts as none. */
#define k_least_second_color 0.01f
void light_render_marked_object_shadows();
extern long g_object_shadow_marker_count;

/* The game's own (src/render_lights_shadows_sky.cpp) but for that */
void light_render(long light_tag_index, s_light_shape_view *light_shape, long light_index, s_light_frame_view *light_frame, bool casts_shadow, real light_strength)
{
	s_light_projection_definition *light_definition = (s_light_projection_definition *)g_tag_instances[light_tag_index & k_tag_index_mask].bytes;
	render_queues_build(_depth_layer_none);
	if (casts_shadow)
		casts_shadow = (g_render_queues.groups[_render_queue_shadow_casters].flags & RENDER_MODE_FLAG(_render_mode_shadow_casters)) != 0;
	// The constants of the light, and the flags that choose the variants of its passes
	light_begin_rendering(light_index, light_frame, light_shape, light_definition, k_unused_light_render_scale, casts_shadow, light_strength);
	g_render_view_storage.is_rendering_light = 1;
	g_render_view_storage.flags = 0;
	if ((!g_cutscene_globals || !g_cutscene_globals->is_playing) && light_definition->kind == _light_kind_sphere &&
		!light_shines_on_metal(light_definition))
		g_shader_input_state.colors.secondary_color.k = g_shader_input_state.colors.secondary_color.j = g_shader_input_state.colors.secondary_color.i = 0.0f;
	g_render_view_storage.flags = light_shape->kind_low == _light_kind_sphere ? 1 << _view_light_is_omnidirectional_bit : 0;
	bit_vector_set(&g_render_view_storage.flags, _view_light_has_second_color_bit, g_shader_input_state.colors.secondary_color.i > k_least_second_color || g_shader_input_state.colors.secondary_color.j > k_least_second_color || g_shader_input_state.colors.secondary_color.k > k_least_second_color);
	if (casts_shadow && !(bool)((g_render_view_storage.flags >> _view_light_is_omnidirectional_bit) & 1))
	{
		g_render_view_storage.flags |= (1 << _view_light_casts_shadow_bit) | (1 << _view_light_uses_full_shadow_map_bit);
		bit_vector_set(&g_render_view_storage.flags, _view_light_filters_shadow_bit, g_shader_input_state.shadow_filter_fade > 0.0f && light_definition->shadow_filter_mode != k_shadow_filter_mode_none);
	}
	else
		g_render_view_storage.flags &= ~((1 << _view_light_casts_shadow_bit) | (1 << _view_light_filters_shadow_bit) | (1 << _view_light_uses_full_shadow_map_bit));
	g_render_view_storage.flags = g_render_view_storage.flags & ~(1 << _view_light_is_object_shadow_bit);
	// The passes
	if ((bool)((g_render_view_storage.flags >> _view_light_casts_shadow_bit) & 1))
	{
		light_shadow_set_constants(light_frame, light_shape, light_definition);
		render_mode_draw_configured(_render_mode_shadow_casters);
	}
	if ((bool)((g_render_view_storage.flags >> _view_light_casts_shadow_bit) & 1) || (bool)((g_render_view_storage.flags >> _view_light_has_second_color_bit) & 1) || (light_definition->flags_low & k_light_in_first_person_flag))
		draw_render_mode(_render_mode_shadow_receivers);
	if (g_cutscene_globals && g_cutscene_globals->is_playing && (bool)((g_render_view_storage.flags >> _view_light_casts_shadow_bit) & 1) && g_object_shadow_marker_count > 0)
	{
		port_stencil_shadow_marked(1);
		light_render_marked_object_shadows();
		port_stencil_shadow_marked(0);
	}
	draw_render_mode(_render_mode_light_offscreen);
	draw_render_mode(_render_mode_light_color);
	if ((g_render_view_storage.flags & (1 << _view_light_is_omnidirectional_bit)) && (bool)((g_render_view_storage.flags >> _view_light_has_second_color_bit) & 1))
		draw_render_mode(_render_mode_light_second_color);
	g_light_pass_active = 0;
	g_render_state_cache[_render_state_stencil_enabled] = 0;
	D3DDevice_SetRenderState(D3DRS_STENCILENABLE, FALSE);
	D3DDevice_SetScissors(0, false, 0);
	render_depth_planes_apply(0, 0);
	surface_select_with_viewport((short)g_render_main_target_index, 0, true);
	g_render_view_storage.is_rendering_light = 0;
	g_render_view_storage.flags = 0;
}
extern "C" char const port_link_replaces_light_render = 1;

/* The game's own (src/visible_object_submit.cpp) but for one thing. The player who looks out of a body is submitted twice to
   a light: the arms and the gun, which are lit, and then the whole body, which only casts a shadow, whatever the light says
   of it. On the console no light that spares its carrier casts a shadow at all. Here one does, and the flashlight showed the
   shadow of whoever holds it: the body is left out where the light leaves it out */
void visibility_submit_objects(s_visibility_query *query, bool includes_children)
{
	visibility_move_lit_models_first(query);
	long group_counter = 0;
	bool only_casts_shadow = false;
	long list_index = 0;
	while (list_index < query->lists[_visibility_list_objects]->count)
	{
		bool const spared = port_stencil_shadow_all_lights() &&
			!(((word const *)query->lists[_visibility_list_objects]->entry_flags)[(short)list_index] & k_visible_item_casts_shadow_flag);
		bool used_first_person = visibility_submit_object(query, (short)list_index, only_casts_shadow,
			&group_counter, NONE, includes_children);
		only_casts_shadow = false;
		if (used_first_person && query->mode == _visibility_query_light && !spared)
		{
			only_casts_shadow = true;
			list_index--;
		}
		list_index++;
	}
}
extern "C" char const port_link_replaces_visibility_submit_objects = 1;

/* Whether a material cuts texels out of its triangles when it is lit: its lightmap pass tests alpha. The pass that casts
   shadows says nothing of it (it binds a blank texture for some of these) */
static bool stencil_shadow_material_cut_out(long shader_tag)
{
	if (shader_tag == NONE || g_tag_instances[(short)shader_tag].group_tag != _tag_code_shader)
		return false;
	s_material_shader_data const *material = ((s_material_shader *)g_tag_instances[shader_tag & k_tag_index_mask].bytes)->data;
	s_material_shader_template *definition = (s_material_shader_template *)g_tag_instances[material->template_index & k_tag_index_mask].bytes;
	s_shader_pass_tables *tables = definition->tables;
	for (long g = 0; g < tables->group_count; g++)
	{
		word const range = TABLE_ENTRY(s_shader_stage_group, tables->groups, g)->stage_range;
		if (SHADER_RANGE_COUNT(range) <= _render_mode_lightmap)
			continue;
		word const passes = tables->stage_ranges[SHADER_RANGE_FIRST(range) + _render_mode_lightmap];
		for (long i = 0; i < SHADER_RANGE_COUNT(passes); i++)
		{
			s_shader_pass_entry *pass = TABLE_ENTRY(s_shader_pass_entry, tables->passes, SHADER_RANGE_FIRST(passes) + i);
			s_shader_pass_definition *d = ((s_shader_pass_tag *)g_tag_instances[pass->pass_tag & k_tag_index_mask].bytes)->definition;
			for (long v = 0; v < d->variant_count; v++)
			{
				word const used = TABLE_ENTRY(s_shader_pass_program_view, d->variants, v)->render_state_range;
				s_shader_render_state const *states = TABLE_ENTRY(s_shader_render_state, d->render_states, SHADER_RANGE_FIRST(used));
				for (long k = 0; k < SHADER_RANGE_COUNT(used); k++)
					if (states[k].state == D3DRS_ALPHATESTENABLE && states[k].value)
						return true;
			}
		}
	}
	return false;
}

static bool stencil_shadow_material_cut_out_kept(long shader_tag)
{
	if (shader_tag == NONE)
		return false;
	byte *const kept = &g_shadow_cut_outs[shader_tag & k_tag_index_mask];
	if (!*kept)
		*kept = stencil_shadow_material_cut_out(shader_tag) ? 2 : 1;
	return *kept == 2;
}

/* The game's own (src/render_device.cpp) but for telling the stencil shadows what casts */
void __fastcall visible_part_apply_shader(byte const *source, long stage, byte screen_size_weight, short entry_index,
	long shader_tag, long group, long pass, long variant)
{
	s_visible_geometry_entry *entry = &g_visible_geometry.visible_geometry_entries[entry_index];
	real scale = screen_size_weight * ((s_geometry_part_range const *)source)->sort_priority *
		g_render_detail_scale * k_pixels_per_screen_size_weight;
	if (stage == _render_mode_shadow_casters)
	{
		g_render_state_cache[_render_state_solid_offset_enabled] = 1;
		D3DDevice_SetRenderState(D3DRS_SOLIDOFFSETENABLE, 1);
		real offset = 550.0f;
		g_render_state_cache[_render_state_polygon_offset] = *(dword *)&offset;
		D3DDevice_SetRenderState(D3DRS_POLYGONOFFSETZOFFSET, *(dword *)&offset);
		real slope = 2.0f;
		g_render_state_cache[_render_state_polygon_offset_slope] = *(dword *)&slope;
		D3DDevice_SetRenderState(D3DRS_POLYGONOFFSETZSLOPESCALE, *(dword *)&slope);
		port_stencil_shadow_part(port_stencil_shadow_all_lights() && stencil_shadow_material_cut_out_kept(shader_tag));
	}
	shader_inputs_set_context(VISIBLE_ENTRY_OBJECT(entry));
	shader_pass_set(shader_tag, group, stage, pass, variant, scale);
}
extern "C" char const port_link_replaces_visible_part_apply_shader = 1;
