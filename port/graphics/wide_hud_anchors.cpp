/* The point each HUD widget is narrowed about on the wide picture (wide_hud.cpp): the side of the view that its
   anchor is in, or for the middle and for a weapon's lock the anchor itself.

   This file uses the game's build flags. port/link/doubled_known.tsv selects the function below. */

#define new_hud_get_anchor_position wide_original_anchor_position
#include "../../src/menus_and_screens/hud/new_hud_anchors.cpp"
#undef new_hud_get_anchor_position

#include "wide_hud.h"

void __fastcall new_hud_get_anchor_position(long anchor, point2f *point)
{
	wide_original_anchor_position(anchor, point);
	if (anchor == _hud_anchor_top_left || anchor == _hud_anchor_bottom_left)
		port_wide_about(PORT_WIDE_HUD, (float)g_render_view_storage.camera.left);
	else if (anchor == _hud_anchor_top_right || anchor == _hud_anchor_bottom_right)
		port_wide_about(PORT_WIDE_HUD, (float)g_render_view_storage.camera.right);
	else
		port_wide_about(PORT_WIDE_HUD, point->x);
}
