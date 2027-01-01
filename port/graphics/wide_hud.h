/* The HUD and menus in their own proportions on the wide picture (wide_hud.cpp). */

#ifndef PORT_WIDE_HUD_H
#define PORT_WIDE_HUD_H

/* How the immediate draws that follow are narrowed to three quarters of their width */
enum
{
	PORT_WIDE_OFF,
	PORT_WIDE_HUD,     /* about the pivot */
	PORT_WIDE_MENU,    /* about the pivot, with what lies on the view's side edges held there */
	PORT_WIDE_OWN      /* each draw about its own middle: a marker over something in the world */
};

#ifdef __cplusplus
extern "C" {
#endif

/* graphics_calls.c: in the order of the game's calls, from left to right of the view in the window's pixels. The
   game's build flags give a plain declaration another calling convention than the C file's */
#ifdef __cplusplus
void __cdecl port_game_wide_shape(int mode, float pivot, float left, float right);
#else
void port_game_wide_shape(int mode, float pivot, float left, float right);
#endif
/* graphics_draw.c */
void port_wide_shape_set(int mode, float pivot, float left, float right);

#ifdef __cplusplus
}

/* wide_hud.cpp */
void port_wide_scope_begin(int mode);
void port_wide_scope_end(void);
/* in a scope: from here on about x, or the view's left edge, middle or right edge */
void port_wide_about(int mode, float x);
void port_wide_about_middle(void);
#endif

#endif
