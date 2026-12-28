/* Stencil shadows (HALO2_PORT_STENCIL_SHADOWS): what a draw asks of graphics_stencil_shadows.c. */

#ifndef GRAPHICS_STENCIL_SHADOWS_H
#define GRAPHICS_STENCIL_SHADOWS_H

struct port_vertex_out;

enum
{
	PORT_STENCIL_SHADOW_NONE,     /* a draw like any other */
	PORT_STENCIL_SHADOW_TAKEN,    /* not to be drawn: a caster, whose triangles are kept, or the map laid on the level */
	PORT_STENCIL_SHADOW_LIT       /* a light's color: to be drawn outside the volume alone */
};
/* order names the corners' vertices, one after another; NULL where they are the vertices as they come */
int port_stencil_shadow_draw(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count);
/* The stencil test of a light's color set (1), and the game's states put back (0) */
void port_stencil_shadow_test(int on);
/* A light's last draw is made */
void port_stencil_shadow_light_end(void);

/* 1 where every light but a sphere is to cast shadows (stencil_shadows.cpp) */
int port_stencil_shadow_all_lights(void);

#endif
