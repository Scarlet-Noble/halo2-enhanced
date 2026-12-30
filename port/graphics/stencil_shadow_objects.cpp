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
#include "shader_pass_state.h"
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
#include "render_geometry.h"
#include "first_person_model_request.h"
#include "particle_simulation_and_rendering.h"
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

/* Whether any of a shadow's box is in the picture. The console's test asks for its edges, and finds none of them where the
   box is larger than the picture: then the middle of the picture looks at a side of it, or from inside it */
PRIVATE bool stencil_shadow_box_is_seen(s_oriented_box const *box)
{
	if (render_box_is_on_screen(box))
		return true;
	vector3f const *const axes[3] = { &box->matrix.forward, &box->matrix.left, &box->matrix.up };
	real const half[3] = { box->half_extents.i, box->half_extents.j, box->half_extents.k };
	vector3f const *const way = &g_render_view_storage.camera.forward;
	real const x = g_render_view_storage.camera.position.x - box->matrix.position.x;
	real const y = g_render_view_storage.camera.position.y - box->matrix.position.y;
	real const z = g_render_view_storage.camera.position.z - box->matrix.position.z;
	real first = 0.0f, last = 1000.0f;
	for (long i = 0; i < 3; ++i)
	{
		real const from = x * axes[i]->i + y * axes[i]->j + z * axes[i]->k;
		real const along = way->i * axes[i]->i + way->j * axes[i]->j + way->k * axes[i]->k;
		if (along < 1.0e-5f && along > -1.0e-5f)
		{
			if (from > half[i] || from < -half[i])
				return false;
			continue;
		}
		real const a = (-half[i] - from) / along, b = (half[i] - from) / along;
		if ((a < b ? a : b) > first)
			first = a < b ? a : b;
		if ((a < b ? b : a) < last)
			last = a < b ? b : a;
	}
	return first <= last;
}

/* The box of an object that is not in the picture, with its shadow */
PRIVATE bool stencil_shadow_beside_is_seen(s_object_common_datum const *object, vector3f const *travel, real longer)
{
	s_oriented_box box;
	box.matrix.scale = 1.0f;
	box.matrix.forward = *travel;
	vector3f_normalize_get_length(&box.matrix.forward);
	if (fabs(box.matrix.forward.k) > 0.9f)
		cross3f_staged(&box.matrix.forward, g_real_math_left3d, &box.matrix.up);
	else
		cross3f_staged(&box.matrix.forward, g_real_math_up3d, &box.matrix.up);
	vector3f_normalize_get_length(&box.matrix.up);
	cross3f_staged(&box.matrix.up, &box.matrix.forward, &box.matrix.left);
	box.half_extents.i = object->bounds_radius + 0.5f * longer;
	box.half_extents.j = box.half_extents.k = object->bounds_radius;
	point_offset_along_vector(&object->bounds_center, &box.matrix.forward, 0.5f * longer, &box.matrix.position);
	return stencil_shadow_box_is_seen(&box);
}

/* Some materials have no pass that casts a shadow (a road cone's, some crates'): the game never asks for one. Where all of
   what an object is made of is solid, the default material stands in for it, since only its shape counts. True if one does */
bool visible_part_get_sort_info(short index, s_visible_part_sort_context *context, short part, short region_index);
void *visible_geometry_get_section_data(short index, bool instance, bool load);
static bool stencil_shadow_material_cut_out_kept(long shader_tag);
PRIVATE bool stencil_shadow_materials_stand_in()
{
	long const first = (word)g_visible_geometry.list.previous, past = (word)g_visible_geometry.list.current;
	long const stand_in = render_globals_get()->default_material.tag_index;
	long const place = g_visible_geometry.list.replacement_material_count;
	if (first >= past || stand_in == NONE || place >= k_replacement_material_limit)
		return false;
	for (long i = first; i < past; ++i)
	{
		s_visible_geometry_entry const *entry = &g_visible_geometry.visible_geometry_entries[i];
		s_draw_geometry *geometry = (s_draw_geometry *)visible_geometry_get_section_data((short)i, false, false);
		if (!geometry || g_visible_geometry.list.material_indices[i] != k_no_replacement_material)
			return false;
		for (long part = 0; part < geometry->part_count; ++part)
		{
			s_visible_part_sort_context context;
			if (!visible_part_get_sort_info((short)i, &context, (short)part, (short)VISIBLE_ENTRY_REGION(entry->flags)) ||
				context.material == NONE || g_tag_instances[context.material & k_tag_index_mask].group_tag != _tag_code_shader)
				return false;
			s_material_shader_data const *material =
				((s_material_shader *)g_tag_instances[context.material & k_tag_index_mask].bytes)->data;
			s_shader_pass_tables *tables =
				((s_material_shader_template *)g_tag_instances[material->template_index & k_tag_index_mask].bytes)->tables;
			dword const stages = tables->group_count > 0 ? TABLE_ENTRY(s_shader_stage_group, tables->groups, 0)->stage_mask : 0;
			if (!(stages & (1 << _render_mode_lightmap)) || (stages & (1 << _render_mode_transparent)))
				return false;
			/* (cables on a card, whose texture has their shape: the card itself would cast) */
			if (stencil_shadow_material_cut_out_kept(context.material))
				return false;
		}
	}
	g_visible_geometry.list.materials[place] = stand_in;
	g_visible_geometry.list.replacement_material_count = place + 1;
	for (long i = first; i < past; ++i)
		g_visible_geometry.list.material_indices[i] = (byte)place;
	return true;
}

/* Leaves one object in the list, whole and casting. The query takes the camera's list as its filter: an object that
   the camera does not see would lose its flag there, and with it a shadow that is still in the picture. */
PRIVATE void stencil_shadow_list_caster(c_entry_list *list, long object_index)
{
	s_object_common_datum const *object = OBJECT_DATUM_AT(object_index);
	s_object_definition const *definition = (s_object_definition *)g_tag_instances[object->definition_index & k_tag_index_mask].bytes;
	list->count = 0;
	/* (whether it casts at all is settled by now: a dropship's and some crates' own flag says no: stencil_shadow_opacity) */
	if (definition->model_tag_index == NONE)
		return;
	list->add(object_index, (short)(k_visible_item_casts_shadow_flag | k_visible_item_is_contained_flag), 0, NONE);
}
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
static real const k_prop_light_from_below = -0.15f, k_prop_light_is_glow = 0.1f;
#define k_shadow_vehicle_least 0.6f    /* in a dark tunnel a vehicle had none at all */
static real stencil_shadow_object_strength(s_lighting_record const *lighting, long kind)
{
	real const strength = stencil_shadow_strength(lighting->shadow_intensity);
	real const light = 0.3f * lighting->primary_color.red + 0.59f * lighting->primary_color.green +
		0.11f * lighting->primary_color.blue;
	real own = 5.0f * light * (0.4f + lighting->direction_length);
	own = own > k_scenery_shadow_most ? k_scenery_shadow_most : own;
	real most = own > strength ? own : strength;
	/* (what hangs or stands over glowing screens threw its shadow at the ceiling) */
	if (kind != _object_kind_vehicle && kind != _object_kind_biped)
	{
		real const down = (k_prop_light_is_glow - lighting->shadow_direction.k) / (k_prop_light_is_glow - k_prop_light_from_below);
		most *= down < 0.0f ? 0.0f : down > 1.0f ? 1.0f : down;
	}
	return kind == _object_kind_vehicle && most < k_shadow_vehicle_least ? k_shadow_vehicle_least : most;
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

extern "C" void __cdecl port_stencil_shadow_sun(float const travel[3], float part);
extern "C" void __cdecl port_stencil_sunless_level(void (__cdecl *draw)(void));
static bool g_sunless_drawing;
static long g_sunless_layer;
static void __cdecl stencil_sunless_level(void);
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
/* (no flatter than the game casts its own: long thin shadows broke up on uneven ground) */
static void stencil_shadow_steepen(vector3f *travel)
{
	real const flat = (real)sqrt(travel->i * travel->i + travel->j * travel->j);
	if (travel->k <= -0.64f)
		return;
	if (flat > 0.01f)
	{
		travel->i *= 0.768f / flat;
		travel->j *= 0.768f / flat;
		travel->k = -0.64f;
	}
	else
	{
		travel->i = travel->j = 0.0f;
		travel->k = -1.0f;
	}
}

/* Light from right above, as the lamps of a tunnel give, left all of a truck's shadow under the truck. It leans a little, the
   way that light leans or else the lesser light, and not at all where neither does */
#define k_shadow_lean_down -0.85f
#define k_shadow_lean_aside 0.527f
static void stencil_shadow_lean(vector3f *travel, vector3f const *lesser)
{
	if (travel->k > k_shadow_lean_down)
		return;
	vector3f way = *travel;
	real flat = (real)sqrt(way.i * way.i + way.j * way.j);
	if (flat < 0.03f)
	{
		way = *lesser;
		flat = (real)sqrt(way.i * way.i + way.j * way.j);
	}
	if (flat < 0.03f)
		return;
	travel->i = way.i * k_shadow_lean_aside / flat;
	travel->j = way.j * k_shadow_lean_aside / flat;
	travel->k = k_shadow_lean_down;
}
/* cars, trucks and containers, most of which are crates to the game */
#define k_shadow_large_crate 0.5f
static bool stencil_shadow_is_large(long object_index)
{
	s_object_common_datum const *object = OBJECT_DATUM_AT(object_index);
	return object->object_type == _object_kind_vehicle ||
		(object->object_type == _object_kind_crate && object->bounds_radius >= k_shadow_large_crate);
}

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
		stencil_shadow_steepen(&sun);
		turned.shadow_direction = turned.primary_direction = sun;
		lighting = &turned;
	}
	else if (lighting && stencil_shadow_is_large(object_index))
	{
		/* (under a roof too: a light from low on the wall, or from the road, left a vehicle none) */
		turned = *lighting;
		stencil_shadow_steepen(&turned.shadow_direction);
		stencil_shadow_lean(&turned.shadow_direction, &lighting->secondary_direction);
		turned.primary_direction = turned.shadow_direction;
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
#define k_shadow_floor_thick 0.7f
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
static real shadow_ground_depth(point3f const *light, point3f const *place, vector3f const *forward, vector3f *normal = NULL)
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
	if (!level_trace(place, &way, &hit))
		return k_shadow_ground_furthest;
	if (normal)
		*normal = hit.plane.n;
	/* (how thick the floor is: back from below it. An even ground gets PORT_GROUND_PAST more in graphics_stencil_shadows.c) */
	real past = k_shadow_ground_past;
	real const depth = hit.t * k_shadow_ground_furthest, below = hit.t + k_shadow_floor_thick / k_shadow_ground_furthest;
	point3f const under = { place->x + way.i * below, place->y + way.j * below, place->z + way.k * below };
	real const back = -k_shadow_floor_thick / k_shadow_ground_furthest;
	vector3f const up = { way.i * back, way.j * back, way.k * back };
	s_location location;
	location_find_for_position(&location, &under);
	bool const open = location.cluster_index != NONE && level_trace(&under, &up, &hit);
	if (open)
	{
		real const thick = (1.0f - hit.t) * k_shadow_floor_thick;
		past = 0.6f * thick - 0.15f;
		past = past < 0.02f ? 0.02f : past > k_shadow_ground_past ? k_shadow_ground_past : past;
	}
	return depth + past;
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
		vector3f floor = { 0.0f, 0.0f, 0.0f };
		real const own = shadow_ground_depth(&light, middle, &forward, &floor);
		real const against = floor.i * forward.i + floor.j * forward.j + floor.k * forward.k;
		for (long i = 0; i < k_shadow_ground_places; ++i)
		{
			real const aside = reach * ((real)(2 * (i % k_shadow_ground_side)) / (k_shadow_ground_side - 1) - 1.0f);
			real const above = reach * ((real)(2 * (i / k_shadow_ground_side)) / (k_shadow_ground_side - 1) - 1.0f);
			vector3f const way = { right.i * aside + up.i * above, right.j * aside + up.j * above, right.k * aside + up.k * above };
			point3f const place = { middle->x + way.i, middle->y + way.j, middle->z + way.k };
			s_collision_test_result hit;
			/* A place behind a wall or below the floor tells nothing of this side, and one past an edge would lead the shadow
			   through the floor, onto the ceiling below. They take the plane of the floor under the middle */
			real plain = own;
			if (fabs(against) > 0.3f)
				plain -= (way.i * floor.i + way.j * floor.j + way.k * floor.k) / against;
			ground->depths[i] = level_trace(middle, &way, &hit) ? plain : shadow_ground_depth(&light, &place, &forward);
			if (ground->depths[i] > own + 2.0f * reach + 0.5f)
				ground->depths[i] = plain;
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
						bool visible = port_stencil_shadow_all_lights() ? stencil_shadow_box_is_seen(&seen_box) : render_box_is_on_screen(&seen_box);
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
							{
								lists->clusters->count = lists->instances->count = 0;
								stencil_shadow_list_caster(lists->objects, object_index);
							}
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
								if (port_stencil_shadow_all_lights() && !((pass_flags >> _render_mode_shadow_casters) & 1) &&
									stencil_shadow_materials_stand_in())
								{
									render_queues_build(_depth_layer_none);
									pass_flags = g_render_queues.groups[_render_queue_shadow_casters].flags;
								}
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
long g_stencil_casters[k_stencil_casters], g_stencil_caster_count;
#define k_shadow_beside_eye 40.0f         /* an object outside the picture casts into it from as far as this and its own size */
enum { k_stencil_beside = 192 };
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

static bool stencil_shadow_is_lamp(s_object_common_datum const *object)
{
	s_object_definition const *definition =
		(s_object_definition const *)g_tag_instances[object->definition_index & k_tag_index_mask].bytes;
	s_attachment_definition const *entries = (s_attachment_definition const *)definition->attachments.address;
	for (long k = 0; k < definition->attachments.count; ++k)
		if (entries[k].group == 'ligh')
			return true;
	return false;
}

/* What hangs from a ceiling, cables say, begins above it, and would lay the ceiling itself in its shadow */
static bool stencil_shadow_hangs(s_object_common_datum const *object)
{
	return (object->object_type == _object_kind_scenery || object->object_type == _object_kind_machine ||
		object->object_type == _object_kind_crate) && object->position.z > object->bounds_center.z + 0.35f * object->bounds_radius;
}

/* What casts a stencil shadow: every object that has a shadow, where the console keeps four whole and lets the others fade.
   Those with the most triangles come first, and the round ones of small creatures, which are no volumes, last */
static long stencil_shadow_gather(c_entry_list const *list, s_fade_list_input *output, long layer_mode)
{
	real order[k_stencil_casters], size[k_stencil_casters];
	long selected = 0, beside_count = 0;
	/* What the picture does not show casts into it all the same */
	long beside[k_stencil_beside];
	if (layer_mode == _depth_layer_none)
	{
		s_object_table_cursor cursor;
		object_iterator_new(&cursor, k_object_iterator_all_types, k_object_header_in_clusters);
		while (beside_count < k_stencil_beside && object_advance_walk(&cursor))
		{
			s_object_common_datum const *object = OBJECT_DATUM_AT(cursor.object_index);
			real const reach = k_shadow_beside_eye + object->bounds_radius;
			real const x = object->bounds_center.x - g_render_view_storage.camera.position.x;
			real const y = object->bounds_center.y - g_render_view_storage.camera.position.y;
			real const z = object->bounds_center.z - g_render_view_storage.camera.position.z;
			if (object->parent_index != NONE || x * x + y * y + z * z > reach * reach)
				continue;
			/* (behind the eye, and too far for its shadow to come past it) */
			vector3f const *way = &g_render_view_storage.camera.forward;
			if (x * way->i + y * way->j + z * way->k < -(object->bounds_radius + 5.0f) && !stencil_shadow_flies(object))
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
		if (stencil_shadow_hangs(object))
			continue;
		/* (a lamp on a wall or a ceiling: the light painted around it is its own, and does not come from behind it) */
		if (object->object_type == _object_kind_scenery && stencil_shadow_is_lamp(object))
			continue;
		/* (what hangs on another is in the shadow of that) */
		if (object->parent_index != NONE || !stencil_shadow_opacity(object_index, &alpha, &is_round))
			continue;
		s_lighting_record const *lighting = is_round ? NULL : stencil_shadow_lighting(object_index);
		real strength = is_round ? -1.0f : lighting ? alpha *
			stencil_shadow_object_strength(lighting, object->object_type) : 0.0f;
		if (!is_round && !(strength > k_least_shadow_opacity))
			continue;
		if (!listed && (is_round || !stencil_shadow_beside_is_seen(object, &lighting->shadow_direction,
			stencil_shadow_flies(object) ? 60.0f : 4.0f)))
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
		/* The volumes are made by other threads while the next objects are gathered, and drawn by strength when all are there
		   (port_shadow_works_draw). So those with the most work come first: vehicles, characters, then the largest. The round
		   shadows are last */
		order[at] = is_round ? -1.0f : object->bounds_radius + (object->object_type == _object_kind_vehicle ? 2000.0f :
			object->object_type == _object_kind_biped ? 1000.0f : 0.0f);
		output[at].object_index = object_index;
		output[at].strength = 1.0f;
	}
	for (long i = 1; i < selected; ++i)
	{
		s_fade_list_input const entry = output[i];
		real const work = order[i];
		long at = i;
		for (; at > 0 && order[at - 1] < work; --at)
		{
			order[at] = order[at - 1];
			output[at] = output[at - 1];
		}
		order[at] = work;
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
	g_stencil_caster_count = 0;
	g_object_shadows_rendering = true;
	render_target_set_size(_render_target_shadow_map, k_reduced_shadow_map_size, k_reduced_shadow_map_size);
	g_object_shadow_round_setup_due = true;
	c_entry_list const *objects = g_visibility_camera_query.lists[_visibility_list_objects];
	long count = port_stencil_shadow_all_lights() ? stencil_shadow_gather(objects, records, layer_mode) :
		shadow_gather_casters(objects, records, layer_mode);
	for (long i = 0; i < count; ++i)
	{
		if (g_stencil_caster_count < k_stencil_casters)
			g_stencil_casters[g_stencil_caster_count++] = records[i].object_index;
		object_shadow_render(records[i].object_index, records[i].strength);
	}
	if (port_stencil_shadow_all_lights())
	{
		posts_shadow_render();
		vector3f sun;
		s_location eye;
		location_find_for_position(&eye, &g_render_view_storage.camera.position);
		if (stencil_shadow_sun(&sun) && eye.cluster_index != NONE &&
			g_loaded_level_section->clusters[eye.cluster_index].sky_index != NONE)
		{
			{
				stencil_level_give();
				g_sunless_layer = layer_mode;
				port_stencil_sunless_level(stencil_sunless_level);
				port_stencil_shadow_sun(&sun.i, 1.0f);
			}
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
		/* (the light's own query takes the camera's list as its filter too: who has just left the picture stands in the
		   light still. Not who holds the light, whom its tag may leave out) */
		if (port_stencil_shadow_all_lights() && query->mode == _visibility_query_light && query->filter)
		{
			long const object_index = query->lists[_visibility_list_objects]->item_indices[(short)list_index];
			word *const flags = (word *)&query->lists[_visibility_list_objects]->entry_flags[(short)list_index];
			s_object_common_datum const *object = OBJECT_DATUM_AT(object_index);
			real const x = query->center.x - object->bounds_center.x, y = query->center.y - object->bounds_center.y,
				z = query->center.z - object->bounds_center.z;
			if (!(*flags & (k_visible_item_is_lit_flag | k_visible_item_casts_shadow_flag)) &&
				!(object->object_flags & k_object_shadow_disabled) && object->parent_index == NONE &&
				x * x + y * y + z * z > object->bounds_radius * object->bounds_radius &&
				g_visibility_camera_query.lists[_visibility_list_objects]->find(object_index) == NONE)
				*flags |= k_visible_item_casts_shadow_flag;
		}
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

/* The level drawn once more for the shadow of its sun (port_sun_darken): what light each part of it has */
extern "C" void __cdecl port_stencil_sunless_light(int stage, float light);
static void stencil_sunless_part(s_visible_geometry_entry const *entry)
{
	byte *const state = (byte *)g_shader_input_state.data;
	long const kind = (entry->render_flags & k_visible_entry_lightmap_kind_mask) >> k_visible_entry_lightmap_kind_shift;
	if (g_level_baked_lighting && g_level_baked_lighting->count > 0)
		for (long stage = 0; stage < 4; stage++)
			if (((s_render_reset_state *)state)->texture_stage_mask & 1 << stage &&
				SHADER_STATE_SLOT_FIELD(state, stage, long, bitmap_tag) == g_level_baked_lighting->lighting->bitmap_tag_index)
			{
				port_stencil_sunless_light((int)stage, 0.0f);
				return;
			}
	s_shader_input_context const *const object = VISIBLE_ENTRY_OBJECT(entry);
	s_lighting_record const *const lighting = !object || object->object_index == NONE ? NULL :
		object_lighting_for_drawing(object_get_root(object->object_index), k_shadow_light_size);
	port_stencil_sunless_light(-1, !lighting ? -1.0f : 0.3f * lighting->primary_color.red + 0.59f * lighting->primary_color.green +
		0.11f * lighting->primary_color.blue);
}

static void __cdecl stencil_sunless_level(void)
{
	render_queues_build(g_sunless_layer);
	g_sunless_drawing = true;
	if (render_mode_begin_pass(_render_mode_lightmap))
	{
		render_mode_draw_queue();
		render_mode_end();
	}
	g_sunless_drawing = false;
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
		port_stencil_shadow_part(port_stencil_shadow_all_lights() && stencil_shadow_material_cut_out_kept(shader_tag),
			(dword)VISIBLE_ENTRY_OBJECT(entry));
	}
	if (stage == _render_mode_light_color)
	{
		dword piece = 0;
		if (!VISIBLE_ENTRY_OBJECT(entry))
		{
			dword const *placed = (dword const *)VISIBLE_ENTRY_TRANSFORM(entry);
			piece = 0x811c9dc5 ^ (dword)source;
			for (long i = 0; placed && i < (long)(sizeof(transform4x3f) / sizeof(dword)); ++i)
				piece = (piece ^ placed[i]) * 0x01000193 ^ piece >> 13;
			piece |= 1;
		}
		port_stencil_shadow_piece(piece);
	}
	shader_inputs_set_context(VISIBLE_ENTRY_OBJECT(entry));
	shader_pass_set(shader_tag, group, stage, pass, variant, scale);
	if (g_sunless_drawing)
		stencil_sunless_part(entry);
}
extern "C" char const port_link_replaces_visible_part_apply_shader = 1;

void __stdcall light_update_color_and_intensity(long light_index);
/* An object from a checkpoint of an older version has slots for the attachments that its tag had then. Its memory grows by
   the slots that are missing and the lights in them are made, so that an old checkpoint shows the new lights too */
enum { k_most_slots = 16 };
static void stencil_lights_complete()
{
	if (!cache_file_globals.loaded || !cache_file_globals.tags || !g_object_headers || !g_tag_instances)
		return;
	long const own_tags = cache_file_globals.tags->instance_count;
	for (long i = 0; i < g_object_headers->high_water_index; ++i)
	{
		s_object_header_datum const *header = &((s_object_header_datum const *)g_object_headers->data)[i];
		if (!header->identifier || !header->object)
			continue;
		s_object_common_datum const *old = (s_object_common_datum const *)OBJECT_DATUM_AT(i);
		s_object_definition const *definition =
			(s_object_definition const *)g_tag_instances[old->definition_index & k_tag_index_mask].bytes;
		long const count = definition->attachments.count;
		long const had = old->attachments_size / (long)sizeof(s_object_attachment_slot);
		s_attachment_definition const *entries = (s_attachment_definition const *)definition->attachments.address;
		if (count <= had || count > k_most_slots || (entries[count - 1].tag_index & k_tag_index_mask) < own_tags)
			continue;
		s_object_attachment_slot slots[k_most_slots];
		memset(slots, 0xff, sizeof(slots));
		if (had > 0)
			memcpy(slots, (byte const *)old + old->attachments_offset, had * sizeof(slots[0]));
		long const object_index = data_datum_index(g_object_headers, i);
		if (!object_memory_append(object_index, (long)offsetof(s_object_common_datum, attachments_size),
			(short)(count * sizeof(slots[0])), 2))
			continue;
		for (long k = had; k < count; ++k)
			if (entries[k].group == 'ligh' && (entries[k].tag_index & k_tag_index_mask) >= own_tags)
			{
				slots[k].index = light_create_for_attachment(entries[k].tag_index, object_index, (short)k,
					entries[k].function_name, (short)entries[k].tint_index);
				if (slots[k].index != NONE)
					slots[k].kind = _attachment_light;
			}
		s_object_common_datum *object = (s_object_common_datum *)OBJECT_DATUM_AT(i);
		memcpy((byte *)object + object->attachments_offset, slots, count * sizeof(slots[0]));
		object->object_flags |= 1 << _object_has_attached_light_bit;
	}
}

/* A grunt's little lights are on its pack, where the model has no marker. The light stands behind it, and so falls on the
   pack and the ground and not on the grunt's front */
enum { k_light_of_life = 0x0500055b };
#define k_pack_behind 0.21f
static void stencil_light_behind(s_light_datum *light)
{
	if (light->function_name != k_light_of_life || light->owner_index == NONE ||
		(light->tag_index & k_tag_index_mask) < cache_file_globals.tags->instance_count)
		return;
	vector3f const *way = &OBJECT_DATUM_AT(light->owner_index)->forward;
	point3f *const places[] = { &light->frame.position, &light->frame.endpoint, &light->centre, &light->fade_centre };
	for (long k = 0; k < 4; ++k)
	{
		places[k]->x -= way->i * k_pack_behind;
		places[k]->y -= way->j * k_pack_behind;
		places[k]->z += 0.05f;
	}
}

enum { k_light_of_shield = 0x0f000559 };   /* the function that it burns with (k_function_shield where the lights are made) */
/* The game's own (src/dynamic_lights.cpp), after the above */
void lights_advance_tick()
{
	static long turn;
	if (++turn % 30 == 0)
		stencil_lights_complete();
	long const time = g_game_time_globals->game_time;
	for (long i = data_find_index(g_lights, 0); i != NONE; i = data_find_index(g_lights, i + 1))
	{
		long const index = data_datum_index(g_lights, i);
		s_light_datum *light = &((s_light_datum *)g_lights->data)[i];
		s_light_settings const *definition = (s_light_settings const *)g_tag_instances[light->tag_index & k_tag_index_mask].bytes;
		/* (a level's lamp has its place only while a picture is drawn: this one is left over, from a checkpoint perhaps) */
		if (light->tag_index == level_lamp_tag())
		{
			record_pool_release(g_lights, index);
			continue;
		}
		light_update_color_and_intensity(index);
		/* (the light of a jackal's shield has the shield's colour, which goes by rank; who has none has no light) */
		if (light->function_name == k_light_of_shield && light->owner_index != NONE &&
			(light->tag_index & k_tag_index_mask) >= cache_file_globals.tags->instance_count)
		{
			/* (and a dead one's shield is out, however he died) */
			if (((s_object_vitality_flags const *)OBJECT_DATUM_AT(light->owner_index))->body_depleted)
				light->fraction = light->primary_color.red = light->primary_color.green = light->primary_color.blue =
					light->secondary_color.red = light->secondary_color.green = light->secondary_color.blue = 0.0f;
			long const rank = OBJECT_DATUM_AT(light->owner_index)->variant_index;
			real const lit = rank == 1 ? light->fraction : 0.0f;
			if (rank > 0)
			{
				light->primary_color.red = light->secondary_color.red = lit;
				light->primary_color.green = light->secondary_color.green = 0.60f * lit;
				light->primary_color.blue = light->secondary_color.blue = 0.18f * lit;
			}
		}
		if (light->flags & k_light_datum_connected_flag)
		{
			long const carrier = light->owner_index != NONE ? light->owner_index : light->parent_index;
			if (carrier != NONE && (((s_object_header_datum const *)g_object_headers->data)[carrier & k_object_pool_index_mask].flags >>
				_object_header_late_update_bit) & 1)
			{
				light_remove_from_cluster_partition(index);
				light_connect_to_map(index);
				stencil_light_behind(light);
			}
		}
		if ((light->flags & k_light_datum_has_lifetime_flag) &&
			(real)(time - light->start_time) > (real)g_game_time_globals->ticks_per_second * definition->duration)
			light_disconnect_and_release(index, true);
	}
}
extern "C" char const port_link_replaces_lights_advance_tick = 1;

/* (src/render_lights_shadows_sky.cpp has the two functions and these) */
struct s_fade_list_entry
{
	s_fade_list_input input;
	real strength_delta;
	real current_strength;
	dword last_seen;
	dword created;
};
struct s_fade_list
{
	s_fade_list_entry entries[32];
	long count;
};
void fade_list_update_entries(s_fade_list *state, s_fade_list_input const *inputs, long count);
long __stdcall fade_list_rank_and_fade(s_fade_list *state, s_fade_list_input *output, long limit, real step);
extern s_fade_list g_light_view_fade_table[k_local_player_limit];

/* The lights that are drawn. The game draws three at full strength, those largest in the picture, and has a new one on a gun
   begin at nothing: a flash is over before it shows, wherever three lamps burn. The Xbox had no time for more. With the
   stencil shadows on there are sixteen, and what is found is what burns: the nearest of a crowd, the player's own first */
enum { k_lights_kept = 16, k_lights_seen = 128 };

/* The level's own lamps. Their light is painted on the level, but falls on nobody who stands in it and gives way to nobody's
   shadow. So the nearest ones that can be seen burn as real lights beside that, not brightly. A lamp comes and goes over half
   a second, and with the distance before it is given up. Its light has a place in the game's list only while it is drawn:
   a checkpoint knows nothing of it */
enum { k_lamps_burning = 28, k_lamps_at_least = 10 };
#define k_lamp_far 40.0f
#define k_lamp_fades 16.0f
#define k_lamp_seconds 1.2f
#define k_lamp_white 0.55f             /* of a white lamp's light: the rooms are to stay dark */
#define k_lamp_crowd 0.45f
enum { k_lamp_look_turn = 6, k_lamp_places = 4 };
#define k_lamp_picture_wide 1.2f      /* from the middle of the picture to its corner */
static long g_lamp_slots[2 * k_lamps_burning], g_lamp_of_slot[2 * k_lamps_burning];
static real g_lamp_powers[2 * k_lamps_burning];
static long g_lamp_looks;
static long g_lamp_slot_count;
static void level_lamp_slots_free()
{
	while (g_lamp_slot_count > 0)
	{
		long const index = g_lamp_slots[--g_lamp_slot_count];
		if (index != NONE && ((s_light_datum *)g_lights->data)[index & k_record_pool_index_mask].salt == (short)(index >> 16) &&
			((s_light_datum *)g_lights->data)[index & k_record_pool_index_mask].tag_index == level_lamp_tag())
			record_pool_release(g_lights, index);
	}
}
static real level_lamp_size(s_level_lamp const *lamp)
{
	real const size = (real)sqrt(lamp->area);
	if (lamp->most > 0.0f)
		return size > lamp->most ? lamp->most : size;
	return size < 0.15f ? 0.15f : size > 1.2f ? 1.2f : size;
}
static real level_lamp_reach(s_level_lamp const *lamp)
{
	return lamp->most > 0.0f ? 1.5f + 5.0f * level_lamp_size(lamp) : 2.6f + 3.8f * level_lamp_size(lamp);
}
/* The elevators have tubes under their roofs, which move with them, and a cabin has red strips at its back door. What
   tells their lamps from others is in the place of the normal, longer than any */
#define k_lamp_elevator 2.0f
#define k_lamp_elevator_back 3.0f
#define k_elevator_back 0.6f
enum { k_elevator_cabin_parts = 3 };  /* a cabin and the two halves of its door; an open platform is one part */
static bool level_lamp_is_elevator(s_level_lamp const *lamp)
{
	return lamp >= &g_level_lamps[g_level_lamps_fixed] && lamp->normal.k > 1.5f;
}
/* What a light hangs on if it is a lamp that moves, else NONE. It has no walls of the level worked out for it, and its
   cabin casts no shadow of it */
long level_lamp_carrier(long light_index)
{
	for (long i = 0; i < g_lamp_slot_count; ++i)
		if (g_lamp_slots[i] == light_index)
			return level_lamp_is_elevator(&g_level_lamps[g_lamp_of_slot[i]]) ? g_level_lamps[g_lamp_of_slot[i]].shader : NONE;
	return NONE;
}
static void level_lamp_of_elevator(s_level_lamp *lamp)
{
	/* (the object stays where it is, and the first of its parts goes up and down) */
	s_object_common_datum const *elevator = OBJECT_DATUM_AT(lamp->shader);
	transform4x3f const *cabin = (transform4x3f const *)((byte const *)elevator + elevator->node_matrices_offset);
	bool const back = lamp->normal.k == k_lamp_elevator_back;
	real const behind = back ? k_elevator_back : 0.0f;
	lamp->place.x = cabin->position.x - behind * elevator->forward.i;
	lamp->place.y = cabin->position.y - behind * elevator->forward.j;
	lamp->place.z = cabin->position.z + (back ? 0.65f : 0.95f);
}
/* How much of its light a lamp keeps where many are close together: a hall with a panel on every wall was white */
static real level_lamp_share(long at)
{
	static real shares[k_level_lamps];
	static long count;
	static point3f first;
	if (at >= g_level_lamps_fixed)
		return 1.0f;
	if (count != g_level_lamps_fixed || memcmp(&first, &g_level_lamps[0].place, sizeof(first)))
	{
		count = g_level_lamps_fixed;
		first = g_level_lamps[0].place;
		for (long i = 0; i < count; ++i)
		{
			real others = 0.0f;
			for (long k = 0; k < count; ++k)
			{
				real const x = g_level_lamps[k].place.x - g_level_lamps[i].place.x, y = g_level_lamps[k].place.y - g_level_lamps[i].place.y,
					z = g_level_lamps[k].place.z - g_level_lamps[i].place.z;
				real const reach = level_lamp_reach(&g_level_lamps[k]), away = x * x + y * y + z * z;
				if (k != i && away < reach * reach)
					others += (1.0f - (real)sqrt(away) / reach) * (0.5f + 0.5f * level_lamp_size(&g_level_lamps[k]));
			}
			shares[i] = 1.0f / (1.0f + k_lamp_crowd * others);
		}
	}
	/* (the red strips of doors stay as they are) */
	return g_level_lamps[at].colour[1] < 0.5f * g_level_lamps[at].colour[0] ? 1.0f : shares[at];
}
/* The doors with strips of light: green where it opens, red where it is locked. The light is on the side of the eye. Racks
   for guns have red bars */
#define k_door_locked 0x06000560      /* the game's name of the value, the same in every map */
static void level_lamps_of_doors(point3f const *eye)
{
	enum { k_most_doors = 48 };
	static s_level_lamp before[k_most_doors];
	static long wait;
	if (g_level_lamp_count > g_level_lamps_fixed && --wait > 0)
	{
		for (long i = g_level_lamps_fixed; i < g_level_lamp_count; ++i)
		{
			s_object_header_datum const *const header = &((s_object_header_datum const *)g_object_headers->data)[g_level_lamps[i].shader & 0xffff];
			if (level_lamp_is_elevator(&g_level_lamps[i]) && *(short const *)header == (short)(g_level_lamps[i].shader >> 16))
				level_lamp_of_elevator(&g_level_lamps[i]);
		}
		return;
	}
	wait = 12;
	long const had = g_level_lamp_count - g_level_lamps_fixed;
	memcpy(before, &g_level_lamps[g_level_lamps_fixed], had * sizeof(*before));
	long count = 0;
	s_object_table_cursor cursor;
	object_iterator_new(&cursor, k_object_machine_flag | k_object_scenery_flag, k_object_header_in_clusters);
	while (count < k_most_doors && g_level_lamps_fixed + count < k_level_lamps && object_advance_walk(&cursor))
	{
		s_object_common_datum const *door = OBJECT_DATUM_AT(cursor.object_index);
		real own[3];
		if (level_panel_light(door->definition_index, own) != 0.0f)
			continue;
		real const far_x = door->bounds_center.x - eye->x, far_y = door->bounds_center.y - eye->y, far_z = door->bounds_center.z - eye->z;
		if (far_x * far_x + far_y * far_y + far_z * far_z > k_lamp_far * k_lamp_far)
			continue;
		bool beside = false;
		for (long i = 0; i < count && !beside; ++i)
		{
			point3f const *other = &g_level_lamps[g_level_lamps_fixed + i].place, *place = &door->bounds_center;
			real const x = other->x - place->x, y = other->y - place->y, z = other->z - place->z;
			beside = x * x + y * y + z * z < 0.45f * 0.45f;
		}
		if (beside)
			continue;
		if (own[1] > 0.5f && own[1] > 0.5f * own[0])
		{
			long const lamps = door->node_matrices_size < k_elevator_cabin_parts * (long)sizeof(transform4x3f) ? 1 : 2;
			for (long k = 0; k < lamps && count < k_most_doors && g_level_lamps_fixed + count < k_level_lamps; ++k)
			{
				static real const back[3] = { 1.0f, 0.10f, 0.06f };
				s_level_lamp *lamp = &g_level_lamps[g_level_lamps_fixed + count++];
				memset(lamp, 0, sizeof(*lamp));
				lamp->normal.k = k ? k_lamp_elevator_back : k_lamp_elevator;
				for (long i = 0; i < had; ++i)
					if (before[i].shader == cursor.object_index && before[i].normal.k == lamp->normal.k)
						*lamp = before[i];
				lamp->shader = cursor.object_index;
				memcpy(lamp->colour, k ? back : own, sizeof(lamp->colour));
				lamp->area = lamp->most = k ? 0.14f : 0.3f;
				lamp->cluster = door->location.cluster_index;
				for (long i = 0; i < 3 && !k; ++i)
					lamp->colour[i] *= 0.6f;
				level_lamp_of_elevator(lamp);
			}
			continue;
		}
		s_level_lamp *lamp = &g_level_lamps[g_level_lamps_fixed + count++];
		memset(lamp, 0, sizeof(*lamp));
		for (long i = 0; i < had; ++i)
			if (before[i].shader == cursor.object_index)
				*lamp = before[i];
		lamp->shader = cursor.object_index;
		vector3f const *way = &door->forward;
		point3f const *middle = &door->bounds_center;
		real const side = (eye->x - middle->x) * way->i + (eye->y - middle->y) * way->j + (eye->z - middle->z) * way->k < 0.0f ? -0.3f : 0.3f;
		lamp->place.x = middle->x + side * way->i;
		lamp->place.y = middle->y + side * way->j;
		lamp->place.z = middle->z + side * way->k + 0.2f;
		lamp->normal = *way;
		static real const free[3] = { 0.18f, 1.0f, 0.14f }, locked[3] = { 1.0f, 0.10f, 0.06f };
		bool const is_locked = object_get_function_value_or_zero(cursor.object_index, k_door_locked) > 0.0f;
		memcpy(lamp->colour, own[0] > 0.0f ? own : is_locked ? locked : free, sizeof(lamp->colour));
		if (own[0] > 0.0f)
			for (long k = 0; k < 3; ++k)
				lamp->colour[k] *= 0.6f;
		lamp->area = lamp->most = 0.14f;
		lamp->cluster = door->location.cluster_index;
	}
	g_level_lamp_count = g_level_lamps_fixed + count;
}
/* How many of the white lamps may burn. Below 45 frames a second the least of them go out, one a second. The strips of
   doors and panels always burn */
static long level_lamps_allowed(long now)
{
	static long last, changed, allowed = k_lamps_burning, wait;
	static real average = 16.0f;
	long const took = now - last;
	last = now;
	if (took <= 0 || took > 60)
		return allowed;
	average += (took - average) * 0.05f;
	if (average > 22.0f && allowed > k_lamps_at_least && now - changed > 1000)
	{
		--allowed;
		changed = now;
		wait = 4000;
	}
	else if (average < 20.0f && allowed < k_lamps_burning && now - changed > wait)
	{
		++allowed;
		changed = now;
		wait = 400;
	}
	return allowed;
}
/* A small hall behind a locked door is to be red. A white lamp that hangs in it washed that out: beside a door's strips it is
   a dim one */
#define k_lamp_by_door 2.0f
#define k_lamp_by_door_part 0.2f
static real level_lamp_by_door(s_level_lamp const *lamp)
{
	real nearest = 2.0f * k_lamp_by_door;
	if (lamp->most > 0.0f)
		return 1.0f;
	for (long i = g_level_lamps_fixed; i < g_level_lamp_count; ++i)
	{
		s_level_lamp const *door = &g_level_lamps[i];
		if (door->colour[1] > 0.5f * door->colour[0])
			continue;
		real const x = door->place.x - lamp->place.x, y = door->place.y - lamp->place.y, z = door->place.z - lamp->place.z;
		real const away = (real)sqrt(x * x + y * y + z * z);
		nearest = away < nearest ? away : nearest;
	}
	/* (all of it from half as far again) */
	real const part = (nearest - k_lamp_by_door) / (0.5f * k_lamp_by_door);
	return part <= 0.0f ? k_lamp_by_door_part : part >= 1.0f ? 1.0f : k_lamp_by_door_part + (1.0f - k_lamp_by_door_part) * part;
}
/* A room has a dozen lamps, but most of the light on somebody in it is that of the nearest few. Each lamp more would draw
   them and their shadow once more. So each object has its own few, those that give it most and are not behind a wall */
enum { k_lamps_of_object = 2, k_lamps_of_somebody = 3, k_lamps_of_large_object = 4, k_objects_with_lamps = 256, k_lamp_ways = 16, k_lamp_ways_at_once = 64 };
struct s_lamps_of_object
{
	long object, looks, count, lamps[k_lamps_of_large_object];
	point3f at;                                 /* where the ways to its lamps were looked at */
	long looked, way_count, way_lamps[k_lamp_ways];
	bool open[k_lamp_ways];
};
static s_lamps_of_object g_lamps_of_objects[k_objects_with_lamps];
static long g_lamp_ways_looked;
static bool lamp_way_is_open(s_lamps_of_object *own, s_object_common_datum const *object, long lamp)
{
	for (long i = 0; i < own->way_count; ++i)
		if (own->way_lamps[i] == lamp)
			return own->open[i];
	if (own->way_count == k_lamp_ways || ++g_lamp_ways_looked > k_lamp_ways_at_once)
		return true;
	point3f const *from = &g_level_lamps[lamp].place;
	vector3f const to = { 0.95f * (object->bounds_center.x - from->x), 0.95f * (object->bounds_center.y - from->y),
		0.95f * (object->bounds_center.z - from->z) };
	s_collision_test_result hit;
	own->way_lamps[own->way_count] = lamp;
	return own->open[own->way_count++] = !level_trace(from, &to, &hit);
}
bool level_lamp_lights(long light_index, long object_index)
{
	long slot = 0;
	while (slot < g_lamp_slot_count && g_lamp_slots[slot] != light_index)
		++slot;
	long const top = object_index == NONE ? NONE : object_get_root(object_index);
	if (slot == g_lamp_slot_count || top == NONE)
		return true;
	/* (its own do in any case) */
	if (level_lamp_is_elevator(&g_level_lamps[g_lamp_of_slot[slot]]) && g_level_lamps[g_lamp_of_slot[slot]].shader == top)
		return true;
	s_object_common_datum const *object = OBJECT_DATUM_AT(top);
	s_lamps_of_object *own = &g_lamps_of_objects[top & (k_objects_with_lamps - 1)];
	if (own->object != top)
	{
		memset(own, 0, sizeof(*own));
		own->object = top;
	}
	if (own->looks != g_lamp_looks)
	{
		real scores[k_lamps_of_large_object];
		long lamps[k_lamps_of_large_object], count = 0;
		long const most = object->bounds_radius > 2.5f ? k_lamps_of_large_object :
			object->object_type == _object_kind_biped ? k_lamps_of_somebody : k_lamps_of_object;
		real const x = own->at.x - object->bounds_center.x, y = own->at.y - object->bounds_center.y, z = own->at.z - object->bounds_center.z;
		own->looks = g_lamp_looks;
		if (x * x + y * y + z * z > 0.25f * 0.25f || g_lamp_looks - own->looked > 40 + (top & 15))
		{
			own->at = object->bounds_center;
			own->looked = g_lamp_looks;
			own->way_count = 0;
		}
		for (long i = 0; i < g_lamp_slot_count; ++i)
		{
			long const lamp = g_lamp_of_slot[i];
			point3f const *place = &g_level_lamps[lamp].place;
			real const a = place->x - object->bounds_center.x, b = place->y - object->bounds_center.y, c = place->z - object->bounds_center.z;
			real const away = (real)sqrt(a * a + b * b + c * c) - 0.5f * object->bounds_radius, reach = level_lamp_reach(&g_level_lamps[lamp]);
			if (away - 0.5f * object->bounds_radius >= reach)
				continue;
			real score = g_lamp_powers[i] * (1.05f - (away < 0.0f ? 0.0f : away > reach ? reach : away) / reach);
			if (count == most && score * 1.25f <= scores[count - 1])
				continue;
			if (!lamp_way_is_open(own, object, lamp))
				score *= 0.25f;
			/* (one of the last picture's stays rather than change with another as bright) */
			for (long k = 0; k < own->count; ++k)
				if (own->lamps[k] == lamp)
					score *= 1.25f;
			long at = count < most ? count++ : most;
			if (at == most && !(score > scores[--at]))
				continue;
			for (; at > 0 && scores[at - 1] < score; --at)
			{
				scores[at] = scores[at - 1];
				lamps[at] = lamps[at - 1];
			}
			scores[at] = score;
			lamps[at] = lamp;
		}
		own->count = count;
		memcpy(own->lamps, lamps, count * sizeof(*lamps));
	}
	for (long k = 0; k < own->count; ++k)
		if (own->lamps[k] == g_lamp_of_slot[slot])
			return true;
	return false;
}
static long level_lamps_gather(s_fade_list_input *output, long count, long view)
{
	++g_lamp_looks;
	g_lamp_ways_looked = 0;
	static long times[k_level_lamp_views], looks;
	++looks;
	level_lamp_slots_free();
	long const tag = level_lamp_tag();
	if (tag == NONE)
		return count;
	stencil_level_give();
	point3f const *eye = &g_render_view_storage.camera.position;
	level_lamps_of_doors(eye);
	c_entry_list const *clusters = g_visibility_camera_query.lists[_visibility_list_clusters];
	long const now = (long)GetTickCount();
	real step = 0.001f * (now - times[view]) / k_lamp_seconds;
	if (!(step >= 0.0f && step < 1.0f))
		step = 1.0f;
	times[view] = now;
	static long most = k_lamps_burning;
	if (view == 0)
		most = level_lamps_allowed(now);
	/* the nearest by their size; one that burns already comes before one that does not */
	byte here[(k_level_lamps + 7) / 8] = { 0 };       /* in the picture and not hidden */
	long nearest[k_lamps_burning];
	real score[k_lamps_burning];
	long chosen = 0;
	for (long i = 0; i < g_level_lamp_count; ++i)
	{
		s_level_lamp const *lamp = &g_level_lamps[i];
		real const x = lamp->place.x - eye->x, y = lamp->place.y - eye->y, z = lamp->place.z - eye->z;
		real const away = (real)sqrt(x * x + y * y + z * z), reach = level_lamp_reach(lamp);
		if (away > k_lamp_far)
		{
			g_level_lamps[i].burns[view] = -1.0f;
			continue;
		}
		vector3f const *way = &g_render_view_storage.camera.forward;
		/* (one whose light is all beside the picture would take the place of one in it) */
		real const along = x * way->i + y * way->j + z * way->k, beside = away * away - along * along;
		if ((beside > 0.0f ? (real)sqrt(beside) : 0.0f) - k_lamp_picture_wide * along > 1.5f * reach)
			continue;
		bool seen = away < 1.5f * reach;
		for (long k = 0; k < clusters->count && !seen; ++k)
			seen = clusters->item_indices[(short)k] == lamp->cluster;
		if (!seen)
		{
			g_level_lamps[i].burns[view] = -1.0f;
			continue;
		}
		/* The light on a wall is seen before the lamp around the corner is. So the eye looks for the lamp, for a place to
		   either side of it and for one below, one at a time in turn */
		long const turn = lamp->open[view] ? k_lamp_look_turn : 1;
		if ((i + looks) % turn == 0)
		{
			long const place = (i + looks) / turn % k_lamp_places;
			real const flat = (real)sqrt(x * x + y * y) + 0.001f, aside = place == 1 ? 0.6f * reach : place == 2 ? -0.6f * reach : 0.0f;
			vector3f to = { -y / flat * aside, x / flat * aside, place == 3 ? -0.6f * reach : 0.0f };
			s_collision_test_result hit;
			real part = 0.0f;
			if (place)
				part = level_trace(&lamp->place, &to, &hit) ? 0.9f * hit.t : 1.0f;
			point3f const there = { lamp->place.x + to.i * part, lamp->place.y + to.j * part, lamp->place.z + to.k * part };
			to.i = 0.98f * (there.x - eye->x);
			to.j = 0.98f * (there.y - eye->y);
			to.k = 0.98f * (there.z - eye->z);
			byte *const open = &g_level_lamps[i].open[view];
			*open = level_trace(eye, &to, &hit) ? *open & ~(1 << place) : *open | 1 << place;
		}
		if (!lamp->open[view] && away > reach)
		{
			g_level_lamps[i].burns[view] = -1.0f;
			continue;
		}
		here[i >> 3] |= (byte)(1 << (i & 7));
		real const worth = (lamp->most > 0.0f ? 100.0f : 0.0f) + (!lamp->open[view] ? 0.3f : 1.0f) * (lamp->most > 0.0f ? 2.6f * reach : reach) / (away + 1.0f) * (lamp->burns[view] > 0.0f ? 1.3f : 1.0f);
		long at = chosen < k_lamps_burning ? chosen++ : k_lamps_burning;
		if (at == k_lamps_burning && !(worth > score[--at]))
			continue;
		for (; at > 0 && score[at - 1] < worth; --at)
		{
			score[at] = score[at - 1];
			nearest[at] = nearest[at - 1];
		}
		score[at] = worth;
		nearest[at] = i;
	}
	for (long i = 0, white = 0; i < chosen; ++i)
		if (!(g_level_lamps[nearest[i]].most > 0.0f) && ++white > most)
		{
			chosen = i;
			break;
		}
	/* One that comes into the picture burns already. Only where another takes a lamp's turn does it come and go slowly */
	for (long i = 0; i < g_level_lamp_count; ++i)
	{
		if (!(here[i >> 3] & 1 << (i & 7)))
			continue;
		s_level_lamp *lamp = &g_level_lamps[i];
		bool wanted = false;
		for (long k = 0; k < chosen && !wanted; ++k)
			wanted = nearest[k] == i;
		real burns = lamp->burns[view];
		if (!wanted && !(burns > 0.0f))
		{
			lamp->burns[view] = 0.0f;
			continue;
		}
		burns = burns < 0.0f ? 1.0f : burns + (wanted ? step : -step);
		lamp->burns[view] = burns = burns < 0.0f ? 0.0f : burns > 1.0f ? 1.0f : burns;
		real const x = lamp->place.x - eye->x, y = lamp->place.y - eye->y, z = lamp->place.z - eye->z;
		real const left = (k_lamp_far - (real)sqrt(x * x + y * y + z * z)) / k_lamp_fades;
		real const strength = burns * (left < 0.0f ? 0.0f : left > 1.0f ? 1.0f : left);
		if (strength < 0.08f || g_lamp_slot_count == 2 * k_lamps_burning || count >= k_lights_seen)
			continue;
		long const index = record_pool_allocate(g_lights);
		if (index == NONE)
			break;
		g_lamp_of_slot[g_lamp_slot_count] = i;
		g_lamp_slots[g_lamp_slot_count++] = index;
		s_light_datum *light = &((s_light_datum *)g_lights->data)[index & k_record_pool_index_mask];
		real const reach = level_lamp_reach(lamp), power = level_lamp_by_door(lamp) * level_lamp_share(i) *
			(lamp->most > 0.0f ? 0.55f + 0.6f * level_lamp_size(lamp) : k_lamp_white * (0.75f + 0.6f * level_lamp_size(lamp)));
		light->flags = k_light_datum_enabled_flag | k_light_datum_lit_flag;
		light->tag_index = tag;
		light->scenario_index = light->first_cluster_reference = light->start_time = NONE;
		light->owner_index = light->attachment_index = light->parent_index = light->parent_node_index = NONE;
		light->centre = light->fade_centre = light->location_point = light->frame.position = lamp->place;
		light->radius = light->fade_radius = reach;
		location_find_for_position(&light->location, &lamp->place);
		light->frame.forward.i = light->frame.up.k = 1.0f;
		light->frame.forward.j = light->frame.forward.k = light->frame.up.i = light->frame.up.j = 0.0f;
		light->frame.endpoint = lamp->place;
		light->frame.endpoint.x += 1.0f;
		light->frame.radius_scale = reach;
		light->scale = light->fraction = 1.0f;
		g_lamp_powers[g_lamp_slot_count - 1] = power * strength * (lamp->colour[0] > lamp->colour[1] ? lamp->colour[0] : lamp->colour[1]);
		light->primary_color.red = lamp->colour[0] * power;
		light->primary_color.green = lamp->colour[1] * power;
		light->primary_color.blue = lamp->colour[2] * power;
		light->intensity = 1.0f;
		light->shadow_opacity = light->shadow_resolution_scale = light->distance_fade = 1.0f;
		light->unknown10c = NONE;
		s_fade_list_input *result = &output[count++];
		memset(result, 0, sizeof(*result));
		result->source_index = index;
		result->object_index = NONE;
		result->strength = strength;
		result->exempt_from_fade = 1;
	}
	return count;
}
#define k_light_rank_least_depth 0.1f
#define k_light_rank_step 0.01f
long __stdcall light_gather_visible(s_fade_list_input *output)
{
	long const view = g_render_view_storage.view_context.view_index < 0 ? 0 :
		g_render_view_storage.view_context.view_index > k_local_player_limit - 1 ? k_local_player_limit - 1 :
		g_render_view_storage.view_context.view_index;
	bool const more = port_stencil_shadow_all_lights();
	c_entry_list const *list = g_visibility_camera_query.lists[_visibility_list_lights];
	long const total = list->count;
	long count = 0;
	for (long i = 0; i < total && count < k_lights_seen; ++i)
	{
		long const index = list->item_indices[(short)i];
		byte shape[sizeof(s_light_shape)];
		if (index == NONE || !light_should_draw(index, (s_light_shape *)shape))
			continue;
		s_light_datum const *entry = &((s_light_datum *)g_lights->data)[index & k_record_pool_index_mask];
		s_light_projection_definition const *definition =
			(s_light_projection_definition const *)g_tag_instances[entry->tag_index & k_tag_index_mask].bytes;
		long const root_index = object_get_root(entry->owner_index);
		s_fade_list_input *result = &output[count];
		result->source_index = index;
		result->object_index = root_index;
		result->strength_bits = entry->distance_fade_bits;
		real depth = g_render_view_storage.projection.camera.world_y_axis.k * entry->centre.y +
			g_render_view_storage.projection.camera.world_x_axis.k * entry->centre.x +
			g_render_view_storage.projection.camera.world_z_axis.k * entry->centre.z +
			g_render_view_storage.projection.camera.world_origin.z;
		if (!(depth >= 0.0f))
			depth = 0.0f - depth;
		if (!(depth > k_light_rank_least_depth))
			depth = k_light_rank_least_depth;
		result->screen_size = (g_render_view_storage.projection.scale.y / depth) * entry->radius * 2.0f;
		result->weapon_attachment = (byte)(entry->owner_index != NONE &&
			OBJECT_DATUM_AT(entry->owner_index)->object_type == _object_kind_weapon);
		result->first_person = object_is_in_first_person_view(root_index);
		result->priority = (byte)((definition->flags >> _light_in_first_person_bit) & 1);
		result->exempt_from_fade = (byte)(more || ((definition->flags >> _light_is_kept_from_fading_bit) & 1));
		++count;
	}
	if (more)
		for (; count > k_lights_kept; --count)
		{
			long least = 0;
			for (long i = 1; i < count; ++i)
				if ((output[i].first_person ? 1.0e6f : 0.0f) + output[i].screen_size <
					(output[least].first_person ? 1.0e6f : 0.0f) + output[least].screen_size)
					least = i;
			output[least] = output[count - 1];
		}
	fade_list_update_entries(&g_light_view_fade_table[view], output, count);
	count = fade_list_rank_and_fade(&g_light_view_fade_table[view], output, more ? k_lights_kept : 3, k_light_rank_step);
	return more ? level_lamps_gather(output, count, view) : count;
}
extern "C" char const port_link_replaces_light_gather_visible = 1;

/* The gun and the hands in first person cast on each other. They are drawn after the world, which has the shadow of the
   player's whole body: this one is short, and the same light throws it */
#define k_all_depth_layers_mask (~0UL)
extern long g_first_person_geometry_count;
extern "C" void __cdecl port_stencil_shadow_objects_end(void);
#define k_hands_across 0.7f
static void first_person_shadow_render(dword selection)
{
	enum { k_most = 32 };
	dword const added = VISIBLE_ENTRY_FLAG(_visible_entry_is_lit_bit) | VISIBLE_ENTRY_FLAG(_visible_entry_casts_shadow_bit);
	dword kept[k_most];
	long entries[k_most], count = 0, unit = NONE;
	for (long n = 0; n < g_first_person_geometry_count && count < k_most; ++n)
	{
		short const index = (short)g_first_person_light_cache.records.indices[n];
		if (index == NONE)
			continue;
		s_visible_geometry_entry *entry = &g_visible_geometry.visible_geometry_entries[index];
		if (!((entry->render_flags & selection) & k_visible_entry_flags_mask) ||
			!(entry->render_flags & VISIBLE_ENTRY_FLAG(_visible_entry_is_marked_bit)) || VISIBLE_ENTRY_OPACITY(entry) < 255 ||
			(entry->flags & k_visible_entry_depth_group_mask) != k_visible_entry_depth_group_mask)
			continue;
		if (VISIBLE_ENTRY_OBJECT(entry) && VISIBLE_ENTRY_OBJECT(entry)->object_index != NONE)
			unit = object_get_root(VISIBLE_ENTRY_OBJECT(entry)->object_index);
		entries[count++] = index;
	}
	s_lighting_record const *lighting = unit == NONE ? NULL : stencil_shadow_lighting(unit);
	real const strength = !lighting ? 0.0f : stencil_shadow_object_strength(lighting, _object_kind_biped) * stencil_shadow_not_glow(lighting);
	if (!(strength > k_least_shadow_opacity))
		return;
	s_record_sources const lit = g_render_queues.groups[_render_queue_lit], casters = g_render_queues.groups[_render_queue_shadow_casters];
	g_render_queues.groups[_render_queue_lit].count = g_render_queues.groups[_render_queue_lit].first = 0;
	g_render_queues.groups[_render_queue_shadow_casters].count = g_render_queues.groups[_render_queue_shadow_casters].first = 0;
	g_render_queues.groups[_render_queue_lit].flags = g_render_queues.groups[_render_queue_shadow_casters].flags = 0;
	for (long n = 0; n < count; ++n)
	{
		s_visible_geometry_entry *entry = &g_visible_geometry.visible_geometry_entries[entries[n]];
		kept[n] = entry->render_flags;
		entry->render_flags |= added;
		s_draw_geometry *geometry = (s_draw_geometry *)visible_geometry_get_section_data((short)entries[n], false, false);
		for (long part = 0; geometry && part < geometry->part_count; ++part)
		{
			s_visible_part_sort_context context;
			if (visible_part_get_sort_info((short)entries[n], &context, (short)part, (short)VISIBLE_ENTRY_REGION(entry->flags)) &&
				visible_geometry_part_is_visible(VISIBLE_ENTRY_SUBPARTS(entry), (short)entries[n], part) && context.material != NONE)
				render_queue_add_visible_part(entries[n], part, _render_queue_lit, g_visible_geometry.list.weights[entries[n]], &context,
					context.material, true, k_keep_all_pass_flags, k_add_no_pass_flags);
		}
	}
	if ((g_render_queues.groups[_render_queue_shadow_casters].flags >> _render_mode_shadow_casters) & 1)
	{
		port_stencil_shadow_object(-1, strength, true, k_stencil_object_in_hands);
		point3f const *eye = &g_render_view_storage.camera.position;
		vector3f const *ahead = &g_render_view_storage.camera.forward;
		g_shadow_light.position.x = eye->x + 0.3f * ahead->i;
		g_shadow_light.position.y = eye->y + 0.3f * ahead->j;
		g_shadow_light.position.z = eye->z + 0.3f * ahead->k;
		g_shadow_light.endpoint = g_shadow_light.position;
		g_shadow_light.forward = lighting->shadow_direction;
		vector3f_normalize_get_length(&g_shadow_light.forward);
		g_shadow_light_definition.cone.far_distance = 3.0f * k_hands_across;
		g_shadow_light_definition.cone.near_distance = 2.0f * k_hands_across;
		g_shadow_light_definition.cone.width = 2.0f * k_hands_across;
		cross3f_staged(&g_shadow_light.forward,
			fabs(dot3f_kij(&g_shadow_light.forward, g_real_math_left3d)) < k_shadow_up_alignment_limit ? g_real_math_left3d : g_real_math_backward3d,
			&g_shadow_light.up);
		vector3f_normalize_get_length(&g_shadow_light.up);
		s_light_shape shape;
		light_shape_from_definition(&g_shadow_light_definition, &shape);
		light_shape_compute_extents((s_light_frame *)&g_shadow_light, &shape, &g_shadow_light_definition);
		g_light_pass_active = 0;
		g_shadow_light.shadow_opacity = strength;
		g_render_view_storage.is_rendering_light = 1;
		g_object_shadow_light_settings = g_shadow_light_definition_data.data;
		g_render_view_storage.flags = (1 << _view_light_casts_shadow_bit) | (1 << _view_light_is_object_shadow_bit);
		light_pass_flag_set(_view_light_uses_full_shadow_map_bit, false);
		light_begin_rendering(NONE, (s_light_frame_view *)&g_shadow_light, (s_light_shape_view *)&shape,
			(s_light_projection_definition *)&g_shadow_light_definition, 1.0f, true, 1.0f);
		light_shadow_set_constants((s_light_frame_view const *)&g_shadow_light, (s_light_shape_view const *)&shape,
			(s_light_projection_definition const *)&g_shadow_light_definition);
		g_shader_input_state.shadow_opacity = strength;
		render_mode_draw_configured(_render_mode_shadow_casters);
		shadow_map_blur();
		light_pass_end();
		g_render_view_storage.is_rendering_light = 0;
		g_render_view_storage.flags = 0;
		surface_select_with_viewport((short)g_render_main_target_index, 0, true);
		port_stencil_shadow_objects_end();
	}
	for (long n = 0; n < count; ++n)
		g_visible_geometry.visible_geometry_entries[entries[n]].render_flags = kept[n];
	g_render_queues.groups[_render_queue_lit] = lit;
	g_render_queues.groups[_render_queue_shadow_casters] = casters;
}

/* The game's own (src/render_first_person_geometry.cpp) but for that */
bool first_person_geometry_draw(long mode, bool only_fog)
{
	// First-person draws start after the entries already queued.
	g_transparent_queue.first_draw_index = g_transparent_queue.count;
	dword selection = !mode ? k_all_depth_layers_mask :
		mode == _depth_layer_near ? VISIBLE_ENTRY_FLAG(_visible_entry_is_behind_plane_bit) :
		VISIBLE_ENTRY_FLAG(_visible_entry_is_in_front_of_plane_bit);
	g_render_queues.groups[_render_queue_view].saved_flags = g_render_queues.groups[_render_queue_view].flags;
	g_render_queues.groups[_render_queue_view].flags = 0;
	g_render_queues.groups[_render_queue_view].first = g_render_queues.groups[_render_queue_view].count;
	particle_systems_queue_for_view(true);
	for (long n = 0; n < g_first_person_geometry_count; ++n)
	{
		// These are the entries of g_first_person_light_cache.records.indices. The array follows the last light
		// block, where it reads as the values of the eighth record. As a short, an empty entry equals NONE.
		short index_bits = (short)g_first_person_light_cache.records.indices[n];
		if (index_bits == NONE)
			continue;
		long index = (short)index_bits;
		s_visible_geometry_entry const *entry = &g_visible_geometry.visible_geometry_entries[index];
		if (!((entry->render_flags & selection) & k_visible_entry_flags_mask) ||
			!(entry->render_flags & VISIBLE_ENTRY_FLAG(_visible_entry_is_marked_bit)) ||
			VISIBLE_ENTRY_OPACITY(entry) <= 0 ||
			(entry->flags & k_visible_entry_depth_group_mask) != k_visible_entry_depth_group_mask)
			continue;

		// A replacement material applies to every visible part of this section.
		byte weight = g_visible_geometry.list.weights[index];
		long region_index = VISIBLE_ENTRY_REGION(entry->flags);
		byte material_index = g_visible_geometry.list.material_indices[index];
		long material = NONE;
		if (material_index != k_no_replacement_material)
			material = g_visible_geometry.list.materials[material_index];
		s_draw_geometry *geometry = (s_draw_geometry *)visible_geometry_get_section_data(
			(short)index_bits, (bool)((entry->render_flags >> _visible_entry_is_instance_bit) & 1), false);
		if (!geometry)
			continue;
		for (long part = 0; part < geometry->part_count; ++part)
		{
			s_visible_part_sort_context context;
			if (visible_part_get_sort_info((short)index_bits, &context, (short)part, (short)region_index) &&
				visible_geometry_part_is_visible(VISIBLE_ENTRY_SUBPARTS(entry), index, part))
			{
				long chosen = context.material;
				if (material != NONE)
					chosen = material;
				if (chosen != NONE)
					render_queue_add_visible_part(index, part, _render_queue_view, weight, &context, chosen, false,
						k_keep_all_pass_flags, k_add_no_pass_flags);
			}
		}
	}
	// After lighting, only the fog pass remains.
	if (only_fog)
		draw_render_mode(_render_mode_fog);
	else
	{
		draw_render_mode(_render_mode_offscreen);
		draw_render_mode(_render_mode_lightmap);
		draw_render_mode(_render_mode_before_lights);
		draw_render_mode(_render_mode_second_before_lights);
		draw_render_mode(_render_mode_last_before_lights);
		if (port_stencil_shadow_all_lights())
			first_person_shadow_render(selection);
		if (render_mode_begin_pass(_render_mode_after_lights)) { render_mode_draw_queue(); render_mode_end(); }
	}
	g_render_queues.groups[_render_queue_view].flags = g_render_queues.groups[_render_queue_view].saved_flags;
	g_render_queues.groups[_render_queue_view].first = 0;
	return true;
}
extern "C" char const port_link_replaces_first_person_geometry_draw = 1;
