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
	if (port_stencil_shadow_ready(&g_render_active_mode, (dword const *)&g_render_view_storage.flags))
	{
		/* (the map stays empty: the stencil has the shape) */
		surface_select_with_viewport(_render_target_object_shadow, 0, true);
		render_target_clear(k_clear_color, 0, 0.0f, 0);
		surface_select_with_viewport((short)g_render_main_target_index, 0, true);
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

	/* With the stencil shadows on, a light that the console gives no shadow casts one from objects, though not from the level
	   nor from what the light hangs on */
	if (is_spherical && g_render_shadows_enabled)
		port_stencil_shadow_round(&light->frame.position.x, light->radius, parent_index, root_index);
	if (!*casts_shadow && !is_spherical && g_render_shadows_enabled && light->shadow_opacity > 0.0f &&
		lists->objects->count > 0 && port_stencil_shadow_all_lights())
	{
		light_update_visibility_flags(lists, NONE, NONE, false, true, false, true);
		if (parent_index != NONE)
			light_update_visibility_flags(lists, parent_index, root_index, true, false, false,
				!((definition->flags & k_light_spares_carrier_flag) && (definition->flags & k_light_treats_carrier_apart_flag)));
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
