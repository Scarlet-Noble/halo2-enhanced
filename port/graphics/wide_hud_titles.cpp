/* Cutscene titles and subtitles in their own proportions on the wide picture, in the middle (wide_hud.cpp). The
   letterbox bars are as wide as the view and stay.

   This file uses the game's build flags. port/link/doubled_known.tsv selects cutscene_draw_overlay. */

/* this file's own copies, but for the one it replaces */
#define cutscene_draw_subtitle wide_original_cutscene_subtitle
#define cutscene_draw_overlay wide_original_cutscene_overlay
#include "../../src/scripts/cutscene_draw.cpp"
#undef cutscene_draw_overlay

#include "wide_hud.h"

void __fastcall cutscene_draw_overlay(void)
{
	port_wide_scope_begin(PORT_WIDE_MENU);
	wide_original_cutscene_overlay();
	port_wide_scope_end();
}
