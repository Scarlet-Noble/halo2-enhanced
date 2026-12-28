/* The game's side of the stencil shadows: the shadows of objects (render_lights_shadows_sky.cpp).

   The console draws an object's shadow where a surface of the level is there to take it. A stencil shadow falls on objects
   too, so with HALO2_PORT_STENCIL_SHADOWS on it needs none: many a cutscene's room is made of objects alone. With the
   setting off the two functions do what the game's do.

   This file uses the game's build flags. */

#include "render_modes_storage.h"
#include "tag_groups.h"
#include "angles.h"
#include "collision_flags.h"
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
#include "shadow_light_frame.h"
#include "light_datum.h"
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

bool __stdcall object_shadow_render(long object_index, real input_alpha)
{
	s_object_common_datum *object = OBJECT_DATUM_AT(object_index);
	bool result = false;
	real alpha = 0.0f;
	bool is_round;
	bool eligible = object_get_shadow_opacity(object_index, &alpha, &is_round);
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
				s_lighting_record const *lighting = object_render_state_get_lighting(object_index);
				bool includes_children = object->object_type != _object_kind_vehicle;
				if (lighting && lighting->shadow_intensity > 0.0f)
				{
					alpha *= lighting->shadow_intensity;
					if (alpha > k_least_shadow_opacity)
					{
						/* (the player's own body is not drawn in first person) */
						port_stencil_shadow_object(object_index, alpha, !is_first_person_unit);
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
						bool visible = render_box_is_on_screen(&box);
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

/* What casts a stencil shadow: every object that has a shadow, where the console keeps four whole and lets the others fade.
   The strongest come first, and the round ones of small creatures, which are no volumes, last */
static long stencil_shadow_gather(c_entry_list const *list, s_fade_list_input *output, long layer_mode)
{
	real order[k_fade_list_limit];
	long selected = 0;
	for (long i = 0; i < list->count; ++i)
	{
		long object_index = list->item_indices[(short)i];
		word flags = ((word const *)list->entry_flags)[(short)i];
		real alpha;
		bool is_round;
		if (layer_mode != _depth_layer_none && !(layer_mode == _depth_layer_far && (flags & k_visible_item_is_in_front_flag)) &&
			!(layer_mode == _depth_layer_near && (flags & k_visible_item_is_behind_flag)))
			continue;
		if (!object_get_shadow_opacity(object_index, &alpha, &is_round))
			continue;
		s_lighting_record const *lighting = is_round ? NULL : object_render_state_get_lighting(object_index);
		real strength = is_round ? -1.0f : lighting ? alpha * lighting->shadow_intensity : 0.0f;
		long at = selected < k_fade_list_limit ? selected++ : k_fade_list_limit;
		for (; at > 0 && order[at - 1] < strength; --at)
			if (at < k_fade_list_limit)
			{
				order[at] = order[at - 1];
				output[at] = output[at - 1];
			}
		if (at < k_fade_list_limit)
		{
			order[at] = strength;
			output[at].object_index = object_index;
			output[at].strength = 1.0f;
		}
	}
	return selected;
}

void __stdcall object_shadows_render(long layer_mode)
{
	port_stencil_shadow_objects();
	if ((!lightmap_matches_structure() && !port_stencil_shadow_all_lights()) || !object_shadows_are_enabled())
		return;
	s_fade_list_input records[k_fade_list_limit];
	g_object_shadows_rendering = true;
	render_target_set_size(_render_target_shadow_map, k_reduced_shadow_map_size, k_reduced_shadow_map_size);
	g_object_shadow_round_setup_due = true;
	c_entry_list const *objects = g_visibility_camera_query.lists[_visibility_list_objects];
	long count = port_stencil_shadow_all_lights() ? stencil_shadow_gather(objects, records, layer_mode) :
		shadow_gather_casters(objects, records, layer_mode);
	for (long i = 0; i < count; ++i)
		object_shadow_render(records[i].object_index, records[i].strength);
	g_object_shadow_round_setup_due = 0;
	g_object_shadows_rendering = 0;
}
extern "C" char const port_link_replaces_object_shadows_render = 1;
