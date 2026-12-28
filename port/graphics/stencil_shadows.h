/* Stencil shadows (HALO2_PORT_STENCIL_SHADOWS): what stencil_shadows.cpp, on the game's side, asks of
   graphics_stencil_shadows.c. */

#ifndef PORT_STENCIL_SHADOWS_H
#define PORT_STENCIL_SHADOWS_H

/* The casters are drawn. 1 where their volume is to stand for the soft shadow. The first call tells where the game keeps
   the mode it draws in and the flags of its view, which every draw is asked by later */
extern "C" int __cdecl port_stencil_shadow_ready(long const *mode, dword const *view_flags);
/* Where the game keeps those two, for the shadows of lights */
extern "C" void __cdecl port_stencil_shadow_watch(long const *mode, dword const *view_flags);
/* The volume into the stencil of the main target, where it stays; the end of the object's shadow */
extern "C" void __cdecl port_stencil_shadow_count(void);
extern "C" void __cdecl port_stencil_shadow_end(void);
/* The shadows of a view's objects begin, and the next of them, with the strength of its light and 0 where the object is
   not in the picture but only its shadow. They are kept for the lights that shine all round */
extern "C" void __cdecl port_stencil_shadow_objects(void);
extern "C" void __cdecl port_stencil_shadow_object(long object, float strength, int seen);
/* The next light shines all round. The object it hangs on and the topmost one that carries it cast no shadow from it (NONE:
   there is none) */
extern "C" void __cdecl port_stencil_shadow_round(float const *at, float radius, long carrier, long carriers_top);
/* 1 where every light but a sphere is to cast shadows */
extern "C" int __cdecl port_stencil_shadow_all_lights(void);

#endif
