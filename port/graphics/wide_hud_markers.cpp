/* A marker over something in the world keeps its place on the wide picture: its parts are narrowed about the point it
   marks (wide_hud.cpp).

   This file uses the game's build flags. port/link/doubled_known.tsv selects hud_marker_draw. */

#include "base_definitions.h"
#include "hud_marker.h"
#include "hud_marker_icons.h"
#include "hud_marker_pointer.h"
#include "hud_marker_border.h"
#include "wide_hud.h"

/* hud_marker_draw's first part of a marker */
static real wide_marker_pointer(s_hud_marker const *marker, s_hud_marker_placement const *placement)
{
	port_wide_about(PORT_WIDE_HUD, placement->position.x);
	return hud_marker_draw_pointer(marker, placement);
}

/* and its last: what is drawn after a marker is about the view's middle again */
static void wide_marker_border(s_hud_marker const *marker, s_hud_marker_placement const *placement,
	real pointer_height, long icon_count)
{
	hud_marker_draw_border(marker, placement, pointer_height, icon_count);
	port_wide_about_middle();
}

#define hud_marker_draw_pointer wide_marker_pointer
#define hud_marker_draw_border wide_marker_border
#include "../../src/menus_and_screens/hud/hud_marker_projection.cpp"
