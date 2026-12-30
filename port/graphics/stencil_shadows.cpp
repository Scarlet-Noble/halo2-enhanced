/* The game's side of the stencil shadows (HALO2_PORT_STENCIL_SHADOWS, graphics_stencil_shadows.c).

   The console draws an object from its light into a small map, blurs that and lays it on the level. The functions here
   stand in place of the blur, of the end of the laying on, and of the choice of what casts a shadow. With the setting off
   they do what the game's do.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include "globals.h"
#include "render_view_storage.h"
#include "render_targets.h"
#include "render_state_cache.h"
#include "render_device.h"
#include "render_filters_and_visibility.h"
#include "render_pass_states.h"
#include "light_datum.h"
#include "object_render_cache.h"
#include "object_drawing_state.h"
#include "value_limits.h"
#include "object_kinds.h"
#include "object_bounds.h"
#include "object_queries.h"
#include "unit_record.h"
#include "unit_object_type.h"
#include "game_time.h"
#include "cutscene_state.h"
#include "render_lights_shadows_sky.h"
#include "visibility_slot.h"
#include "camera_storage.h"
#include "angles.h"
#include "object_memory_and_update.h"
#include "object_datum.h"
#include "object_tag_definitions.h"
#include "dynamic_lights.h"
#include "render_light_setup.h"
#include "visibility_query_record.h"
#include "projection_storage.h"
#include "render_modes_storage.h"
#include "structure_geometry.h"
#include "structure_location.h"
#include "structure_cluster_portals.h"
#include "collision_bsp_queries.h"
#include "collision_flags.h"
#include "breakable_surface_groups.h"
#include "geometry_materials.h"
#include "shader_pass_records.h"
#include "matrix_products.h"
#include "stencil_shadows.h"

/* the game's own numbers (render_filters_and_visibility.cpp, render_pass_states.cpp) */
#define k_shadow_blur_passes 2.0f
#define k_shadow_blur_distortion 2.0f
#define k_shadow_compare_off 0x200
#define SET_FLAG(flags, flag, value) ((value) ? ((flags) |= (flag)) : ((flags) &= ~(flag)))

extern long g_render_active_mode;
extern long g_render_main_target_index;
extern byte g_render_shadows_enabled;

void __fastcall shadow_map_blur(void)
{
	int const ready = port_stencil_shadow_ready(&g_render_active_mode, (dword const *)&g_render_view_storage.flags);
	if (ready)
	{
		/* (the map is not used: the stencil has the shape) */
		surface_select_with_viewport((short)g_render_main_target_index, 0, true);
		if (ready > 0)
			port_stencil_shadow_count();
		return;
	}
	render_filter_blur(_render_target_object_shadow, k_shadow_blur_passes, k_shadow_blur_distortion, 0.5f,
		_render_target_object_shadow_blur, NONE, _render_target_object_shadow, 1, 1, 0.0f, 0.0f);
}
extern "C" char const port_link_replaces_shadow_map_blur = 1;

void __fastcall shadow_compare_states_end(void)
{
	port_stencil_shadow_watch(&g_render_active_mode, (dword const *)&g_render_view_storage.flags);
	port_stencil_shadow_end();
	g_render_state_cache[D3DRS_SHADOWFUNC] = k_shadow_compare_off;
	D3DDevice_SetRenderState(D3DRS_SHADOWFUNC, k_shadow_compare_off);
	g_render_state_cache[_render_state_depth_clip_control] = 0;
	D3DDevice_SetRenderState(D3DRS_DEPTHCLIPCONTROL, 0);
	g_render_state_cache[_render_state_color_write_mask] = k_color_write_all;
	D3DDevice_SetRenderState(D3DRS_COLORWRITEENABLE, k_color_write_all);
}
extern "C" char const port_link_replaces_shadow_compare_states_end = 1;


static __forceinline void light_update_visibility_flags(s_visibility_object_lists *lists, long parent_index,
	long root_index, bool refresh_objects, bool update_geometry, bool casts_shadow, bool is_lit)
{
	if (refresh_objects)
	{
		for (long i = 0; i < lists->objects->count; ++i)
			if (parent_index == NONE || parent_index == lists->objects->item_indices[(short)i])
			{
				word *flag_word = (word *)&lists->objects->entry_flags[(short)i];
				short flags = *flag_word;
				SET_FLAG(flags, k_visible_item_casts_shadow_flag, casts_shadow);
				SET_FLAG(flags, k_visible_item_is_lit_flag, is_lit);
				*flag_word = flags;
			}
		if (parent_index != root_index)
		{
			for (long i = 0; i < lists->objects->count; ++i)
				if (root_index == NONE || root_index == lists->objects->item_indices[(short)i])
				{
					word *flag_word = (word *)&lists->objects->entry_flags[(short)i];
					short flags = *flag_word;
					SET_FLAG(flags, k_visible_item_casts_shadow_flag, casts_shadow);
					SET_FLAG(flags, k_visible_item_is_lit_flag, is_lit);
					*flag_word = flags;
				}
		}
	}
	if (update_geometry)
	{
		for (long i = 0; i < lists->clusters->count; ++i)
		{
			word *flag_word = (word *)&lists->clusters->entry_flags[(short)i];
			short flags = *flag_word;
			SET_FLAG(flags, k_visible_item_casts_shadow_flag, casts_shadow);
			SET_FLAG(flags, k_visible_item_is_lit_flag, is_lit);
			*flag_word = flags;
		}
		for (long i = 0; i < lists->instances->count; ++i)
		{
			word *flag_word = (word *)&lists->instances->entry_flags[(short)i];
			short flags = *flag_word;
			SET_FLAG(flags, k_visible_item_casts_shadow_flag, casts_shadow);
			SET_FLAG(flags, k_visible_item_is_lit_flag, is_lit);
			*flag_word = flags;
		}
	}
}

/* Whether light goes through a surface of the level: glass, a field, a sheet of light. Its material has no pass that the
   level's own baked light is drawn in */
static bool level_material_is_clear(long material_index)
{
	if (material_index < 0)
		return false;
	long shader = g_loaded_level_section->collision_materials[material_index].shader_tag_index;
	if (shader == NONE)
		return false;
	s_material_shader const *material = (s_material_shader const *)g_tag_instances[shader & k_tag_index_mask].bytes;
	if (!material || !material->data || material->data->template_index == NONE)
		return false;
	s_material_shader_template const *shape =
		(s_material_shader_template const *)g_tag_instances[material->data->template_index & k_tag_index_mask].bytes;
	return shape && shape->tables && !(shape->tables->groups[0].stage_mask & (1 << _render_mode_lightmap));
}

/* Whether the sky is over a surface's open side. Rooms under a roof take no shadow from the sun, and their walls cast none */
static bool level_surface_under_sky(point3f const *points, long count, vector3f const *normal, real side)
{
	point3f middle = { 0.0f, 0.0f, 0.0f };
	for (long k = 0; k < count; ++k)
	{
		middle.x += points[k].x / count;
		middle.y += points[k].y / count;
		middle.z += points[k].z / count;
	}
	middle.x += normal->i * side;
	middle.y += normal->j * side;
	middle.z += normal->k * side;
	s_location location;
	location_find_for_position(&location, &middle);
	return location.cluster_index != NONE && g_loaded_level_section->clusters[location.cluster_index].sky_index != NONE;
}

/* The surfaces of one collision mesh, the level's or a piece's that is placed in it */
static void level_mesh_give(s_bsp3d const *bsp, transform4x3f const *placed)
{
	for (long i = 0; i < bsp->surface_count; ++i)
	{
		s_collision_bsp_surface_view const *surface = &bsp->surfaces[i];
		point3f points[16];
		if ((surface->flags & (k_surface_bit_1_flag | k_surface_breakable_flag)) || level_material_is_clear(surface->material_index))
			continue;
		long count = collision_bsp_get_surface_vertices(bsp, i, points);
		s_bsp3d_plane const *plane = &bsp->planes[surface->plane_index & 0x7fff];
		vector3f normal = plane->normal;
		if (surface->plane_index < 0)
		{
			normal.i = -normal.i;
			normal.j = -normal.j;
			normal.k = -normal.k;
		}
		if (placed)
		{
			point3f origin = { 0.0f, 0.0f, 0.0f }, tip = { normal.i, normal.j, normal.k };
			for (long k = 0; k < count; ++k)
				transform4x3f_apply_point(placed, &points[k], &points[k]);
			transform4x3f_apply_point(placed, &origin, &origin);
			transform4x3f_apply_point(placed, &tip, &tip);
			real scale = 1.0f / placed->scale;
			normal.i = (tip.x - origin.x) * scale;
			normal.j = (tip.y - origin.y) * scale;
			normal.k = (tip.z - origin.z) * scale;
		}
		bool const both = (surface->flags & k_surface_two_sided_flag) != 0;
		/* (the sky's own surfaces cast nothing from the sun) */
		bool const sun = count >= 3 && surface->material_index != NONE &&
			(level_surface_under_sky(points, count, &normal, 0.15f) || (both && level_surface_under_sky(points, count, &normal, -0.15f)));
		port_stencil_shadow_level_surface(points, count, &normal.i, (both ? 1 : 0) | (sun ? 2 : 0));
	}
}

/* Whether a piece placed in the level is a post: upright, taller than a man, and thin at least up to the middle, where a
   lamp's arm begins. foot is the middle of that lower half, at a third of the height, and reach how far it goes from there */
#define k_post_least_height 0.9f
#define k_post_most_height 9.0f
#define k_post_widest_foot 0.3f
struct s_post_box { point3f low, high; long count; };
static void post_box_grow(s_post_box *box, point3f const *point)
{
	if (!box->count++)
		box->low = box->high = *point;
	box->low.x = point->x < box->low.x ? point->x : box->low.x;
	box->low.y = point->y < box->low.y ? point->y : box->low.y;
	box->low.z = point->z < box->low.z ? point->z : box->low.z;
	box->high.x = point->x > box->high.x ? point->x : box->high.x;
	box->high.y = point->y > box->high.y ? point->y : box->high.y;
	box->high.z = point->z > box->high.z ? point->z : box->high.z;
}
static real post_box_width(s_post_box const *box)
{
	real const x = box->high.x - box->low.x, y = box->high.y - box->low.y;
	return x > y ? x : y;
}
long stencil_post_measure(long instance_index, point3f *low, point3f *high, point3f *foot, real *reach)
{
	s_structure_geometry_instance const *piece = &g_loaded_level_section->instances[instance_index];
	s_bsp3d const *bsp = &g_loaded_level_section->instance_definitions[piece->definition_index].bsp;
	s_post_box whole = { { 0.0f, 0.0f, 0.0f }, { 0.0f, 0.0f, 0.0f }, 0 }, lower = whole;
	if (bsp->surface_count < 4 || bsp->surface_count > 200 || piece->radius < 0.4f * k_post_least_height || piece->radius > k_post_most_height)
		return 0;
	for (long pass = 0; pass < 2; ++pass)
	{
		real const half = (whole.low.z + whole.high.z) * 0.5f;
		for (long i = 0; i < bsp->surface_count; ++i)
		{
			point3f points[16];
			long const count = collision_bsp_get_surface_vertices(bsp, i, points);
			for (long k = 0; k < count; ++k)
			{
				transform4x3f_apply_point(&piece->transform, &points[k], &points[k]);
				if (!pass || points[k].z < half)
					post_box_grow(pass ? &lower : &whole, &points[k]);
			}
		}
		if (!pass)
		{
			real const height = whole.high.z - whole.low.z;
			if (!whole.count || height < k_post_least_height || height > k_post_most_height || post_box_width(&whole) > 0.7f * height)
				return 0;
		}
	}
	*reach = 0.5f * post_box_width(&lower);
	if (!lower.count || *reach > k_post_widest_foot)
		return 0;
	*low = whole.low;
	*high = whole.high;
	foot->x = (lower.low.x + lower.high.x) * 0.5f;
	foot->y = (lower.low.y + lower.high.y) * 0.5f;
	foot->z = whole.low.z + 0.35f * (whole.high.z - whole.low.z);
	return 1;
}

void stencil_post_surfaces_give(long instance_index)
{
	s_structure_geometry_instance const *piece = &g_loaded_level_section->instances[instance_index];
	s_bsp3d const *bsp = &g_loaded_level_section->instance_definitions[piece->definition_index].bsp;
	for (long i = 0; i < bsp->surface_count; ++i)
	{
		point3f points[16];
		long const count = collision_bsp_get_surface_vertices(bsp, i, points);
		if (count < 3 || level_material_is_clear(bsp->surfaces[i].material_index))
			continue;
		for (long k = 0; k < count; ++k)
			transform4x3f_apply_point(&piece->transform, &points[k], &points[k]);
		/* (the corners go round it as seen from outside or from inside: the mesh's own plane tells) */
		s_bsp3d_plane const *plane = &bsp->planes[bsp->surfaces[i].plane_index & 0x7fff];
		real const turn = bsp->surfaces[i].plane_index < 0 ? -1.0f : 1.0f;
		point3f origin = { 0.0f, 0.0f, 0.0f };
		point3f tip = { plane->normal.i * turn, plane->normal.j * turn, plane->normal.k * turn };
		transform4x3f_apply_point(&piece->transform, &origin, &origin);
		transform4x3f_apply_point(&piece->transform, &tip, &tip);
		vector3f normal;
		vector3d_from_points3d(&origin, &tip, &normal);
		port_stencil_shadow_post_surface(points, count, &normal.i);
	}
}

static void level_give();
void stencil_level_give()
{
	level_give();
}

static void level_give()
{
	s_structure_bsp_tag const *level = g_loaded_level_section;
	if (!level || !g_structure_collision_bsp || g_scenario_loaded_structure == NONE ||
		!port_stencil_shadow_level((long)level ^ (long)level->clusters ^ level->instance_count << 20 ^ g_scenario_loaded_structure))
		return;
	level_mesh_give((s_bsp3d const *)g_structure_collision_bsp, NULL);
	for (long i = 0; i < level->instance_count; ++i)
		level_mesh_give(&level->instance_definitions[level->instances[i].definition_index].bsp, &level->instances[i].transform);
	port_stencil_shadow_level_end();
}

/* In a fight there may be twenty of these lights, a volume of the level for each. The first of a view that are near or
   large in it cast: they come in the order of their size in the picture */
#define k_round_light_small 0.025f       /* its radius by its distance */
enum { k_round_lights_that_cast = 12 };
static long g_round_lights_cast;
/* The red lamps that turn on Cairo's walls (lamps_apply, tag_changes.cpp): a hall has a dozen, each a beam with a
   picture of depth of its own. The two largest in the picture cast, and those only that the eye is near */
#define k_turning_lamp_near 0.2f         /* its radius by its distance */
enum { k_turning_lamp_lit_flags = 0x103008, k_glow_that_casts_none = 0x138008, k_turning_lamps_that_cast = 6 };
static long g_turning_lamps_cast;
void stencil_round_lights_begin()
{
	g_round_lights_cast = g_turning_lamps_cast = 0;
}
static bool stencil_light_is_large(s_light_datum const *light, real least)
{
	real const x = light->centre.x - g_render_view_storage.camera.position.x;
	real const y = light->centre.y - g_render_view_storage.camera.position.y;
	real const z = light->centre.z - g_render_view_storage.camera.position.z;
	return light->radius * light->radius >= least * least * (x * x + y * y + z * z);
}
static bool stencil_round_light_may_cast(s_light_datum const *light)
{
	if (g_round_lights_cast >= k_round_lights_that_cast || !stencil_light_is_large(light, k_round_light_small))
		return false;
	++g_round_lights_cast;
	return true;
}
static bool stencil_turning_lamp_may_cast(s_light_datum const *light)
{
	if (g_turning_lamps_cast >= k_turning_lamps_that_cast || !stencil_light_is_large(light, k_turning_lamp_near))
		return false;
	++g_turning_lamps_cast;
	return true;
}

void light_mark_shadow_casters(long light_index, long light_tag_index, s_visibility_object_lists *lists,
	long parent_index, long root_index, bool is_spherical, bool *casts_shadow)
{
	s_light_datum *light = &((s_light_datum *)g_lights->data)[light_index & k_record_pool_index_mask];
	s_light_projection_definition const *definition =
		(s_light_projection_definition const *)g_tag_instances[light_tag_index & k_tag_index_mask].bytes;
	if (definition->flags & k_light_without_level_shadows_flag)
		light_update_visibility_flags(lists, NONE, NONE, false, true, false, true);
	if (definition->flags & k_light_without_object_shadows_flag)
		light_update_visibility_flags(lists, NONE, NONE, true, false, false, true);
	if (definition->flags &
		(k_light_spares_carrier_flag | k_light_without_carrier_shadow_flag | k_light_treats_carrier_apart_flag))
	{
		byte lights_carrier = (byte)~(definition->flags >> _light_spares_carrier_bit);
		byte is_like_others = (byte)~(definition->flags >> _light_treats_carrier_apart_bit);
		byte shadows_carrier = (byte)~(definition->flags >> _light_without_carrier_shadow_bit);
		byte is_lit = (lights_carrier | is_like_others) & 1;
		byte has_shadow = (shadows_carrier | is_like_others) & 1;
		light_update_visibility_flags(lists, parent_index, root_index, true, false, has_shadow != 0, is_lit != 0);
	}
	if (lists->clusters->count > 0 && (definition->flags & k_light_has_full_shadow_flag) && lists->clusters->count > 1)
	{
		light->shadow_opacity = 1.0f;
		// The only caller passes &casts_shadow, so the opacity changes above but this block never runs.
		if (!casts_shadow && !is_spherical)
		{
			for (long i = 0; i < lists->clusters->count; ++i)
			{
				word *flag_word = (word *)&lists->clusters->entry_flags[(short)i];
				*flag_word |= k_visible_item_is_lit_flag | k_visible_item_casts_shadow_flag;
			}
			*casts_shadow = true;
		}
	}

	/* With the stencil shadows on, a light that the console gives no shadow casts one from objects and from the level, though
	   not from what the light hangs on */
	/* (a glow that is said to cast nothing) */
	if ((definition->flags & k_glow_that_casts_none) == k_glow_that_casts_none)
	{
		*casts_shadow = false;
		return;
	}
	if (is_spherical && g_render_shadows_enabled && port_stencil_shadow_all_lights() && stencil_round_light_may_cast(light))
	{
		/* (an effect's light, as a gun's flash is, knows what it hangs on by another name) */
		long carrier = parent_index != NONE ? parent_index : light->parent_index;
		long top = carrier != NONE ? object_get_root(carrier) : NONE;
		/* (a gun in somebody's hands is drawn as a part of them, and it is they who hold the light) */
		if (carrier != NONE && OBJECT_DATUM_AT(carrier)->object_type == _object_kind_weapon)
			carrier = top;
		level_give();
		port_stencil_shadow_round(&light->frame.position.x, light->radius, carrier, top,
			g_structure_bsp3d && bsp3d_find_leaf(g_structure_bsp3d, 0, &light->frame.position) != NONE);
	}
	if (!is_spherical && definition->flags == k_turning_lamp_lit_flags && !stencil_turning_lamp_may_cast(light))
	{
		*casts_shadow = false;
		return;
	}
	if (!*casts_shadow && !is_spherical && g_render_shadows_enabled && light->shadow_opacity > 0.0f &&
		lists->objects->count > 0 && port_stencil_shadow_all_lights())
	{
		light_update_visibility_flags(lists, NONE, NONE, false, true, false, true);
		if (parent_index != NONE)
		{
			light_update_visibility_flags(lists, parent_index, root_index, true, false, false,
				!((definition->flags & k_light_spares_carrier_flag) && (definition->flags & k_light_treats_carrier_apart_flag)));
			/* nor from anything else that hangs on the same body, as the gun in its hands: this is the flashlight */
			for (long i = 0; i < lists->objects->count; ++i)
				if (object_get_root(lists->objects->item_indices[(short)i]) == root_index)
					((word *)lists->objects->entry_flags)[(short)i] &= ~k_visible_item_casts_shadow_flag;
		}
		*casts_shadow = true;
	}
}
extern "C" char const port_link_replaces_light_mark_shadow_casters = 1;

/* The game draws no shadow of an object in a cutscene unless its script asks. With the stencil shadows on, it does */
extern byte g_cutscene_object_shadows_enabled;
byte object_shadows_are_enabled(void)
{
	if (g_cutscene_globals && g_cutscene_globals->is_playing)
		return g_cutscene_object_shadows_enabled || port_stencil_shadow_all_lights();
	return true;
}
extern "C" char const port_link_replaces_object_shadows_are_enabled = 1;
