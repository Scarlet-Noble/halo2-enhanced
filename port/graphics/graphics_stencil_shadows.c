/* Stencil shadows (HALO2_PORT_STENCIL_SHADOWS=1): shadows with sharp edges at any size of the picture, on the level and on
   characters alike.

   The console draws an object, as its light sees it, into a map of 128 x 128 pixels, blurs the map and lays it on the
   level. Here the same triangles make a volume instead: the space that the object keeps the light from. The method is
   the well-known one of shadow volumes, counted where the depth test fails:

   - port_stencil_shadow_draw keeps the casters' triangles. The vertex program has already bent them to the object's pose,
     and the light's rows in its constants lead from their places in the map back to the world.
   - port_stencil_shadow_count makes the volume and draws it into the stencil. Its near end is the triangles that face the
     light, its far end the same moved away from the light, and its sides hang from the edges where the lit part ends. An
     edge that two of the triangles go along in opposite ways is inside. Every other gets a side, as often as it is left
     over. So the volume is closed whatever the model is like: with holes, loose sheets or parts that only touch.
     Behind each pixel of the picture the faces turned one way add one and those turned the other way take one away. What
     lies outside comes back to where it was.
   - The volumes of all objects stay in the stencil until the first draw that is not an object's shadow. Then
     port_shadow_darken makes everything in them darker, once, however many there are. Shadows of different strength come
     strongest first, and a bit of the stencil marks what is dark. The game's own laying of its map on the level is left
     out.
   - A shadow that begins on the object itself would show the triangles of the model along its edge. So the lit side grows
     dark before it, by the angle at which the light meets it (port_shadow_soften).

   A light with a shadow map of its own (port_shadow_light_draw) is kept out of its volume, and nothing else is darkened.
   A light that shines all round has no map, and on the console no shadow. It gets one from the objects whose own shadows
   were drawn before, which are kept in the world's places for that (port_shadow_round). */

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "graphics_core.h"
#include "graphics_vertex.h"
#include "graphics_target.h"
#include "graphics_target_internal.h"
#include "graphics_vulkan.h"
#include "graphics_plan.h"
#include "graphics_stencil_shadows.h"

int port_stencil_shadow_ready(int32_t const *mode, uint32_t const *view_flags);
void port_stencil_shadow_count(void);
void port_stencil_shadow_end(void);
void port_stencil_shadow_watch(int32_t const *mode, uint32_t const *view_flags);
void port_stencil_shadow_objects(void);
void port_stencil_shadow_object(int32_t object, float strength, int seen);
void port_stencil_shadow_round(float const at[3], float radius, int32_t carrier, int32_t carriers_top);

/* the game's: e_render_mode and the flags of its view (render_modes_storage.h, render_view_storage.h) */
enum { PORT_MODE_CASTERS = 10, PORT_MODE_RECEIVERS = 11, PORT_MODE_LIGHT_COLOR = 12, PORT_MODE_LIGHT_SECOND_COLOR = 13,
	PORT_VIEW_ALL_ROUND = 1 << 0, PORT_VIEW_CASTS_SHADOW = 1 << 2, PORT_VIEW_OBJECT_SHADOW = 1 << 4,
	PORT_VIEW_FULL_MAP = 1 << 5 };
/* the rows of the vertex constants, from the first of all (vertex_inputs.h, render_pass_states.h) */
enum { PORT_ROW_PROJECTION = 0, PORT_ROW_WINDOW = 8, PORT_ROW_LIGHT = 31, PORT_ROW_LIGHT_DEPTH = 35, PORT_ROW_MAP_SIZE = 42,
	PORT_ROW_FADE = 45 };
/* How far a shadow reaches past the object, in the world's units (ten feet): enough for something twenty feet high with the
   light thirty degrees over the ground. The game's own is gone after a third of a unit */
#define PORT_SHADOW_LENGTH 4.0f
/* What a shadow leaves of the colors, of 255 */
#define PORT_SHADOW_LEFT 90
/* An object's shadow is as strong as the game says its light is there: little of it is left to take away in the shade. From
   PORT_SHADOW_WHOLE on it is the whole. Shadows of one step are darkened together */
#define PORT_SHADOW_WHOLE 0.7f
enum { PORT_SHADOW_STEPS = 24, PORT_SHADOW_IS_DARK = 0x80, PORT_SHADOW_COUNT_BITS = 0x7f };
/* A light's shadow reaches a little past the end of its light. Its near end lies this far behind the lit surfaces, in the
   world's units, or they would lie in their own shadow */
#define PORT_LIGHT_END 1.25f
#define PORT_LIGHT_BEHIND 0.012f

/* values of the device's states that nothing else here has a name for */
enum { PORT_CULL_CLOCKWISE = 0x900, PORT_CULL_ANTICLOCKWISE = 0x901, PORT_STENCIL_ZERO = 0,
	PORT_COMPARE_LESS = 0x201, PORT_BLEND_SOURCE_COLOR = 0x300, PORT_STENCIL_UP = 0x8507, PORT_STENCIL_DOWN = 0x8508 };

/* Where a caster turns away from the light its own shadow begins, along the edges of its triangles. Before it the lit side
   grows dark by the angle to the light (its cosine): from none at the first to the whole shadow at the second */
#define PORT_SOFT_NONE 0.6f
#define PORT_SOFT_FULL 0.15f

struct port_shadow_corner
{
	float key[3];                 /* its place in the map and its distance, as the program gave them */
	float at[3];                  /* in the world */
	float normal[3];              /* of all triangles around it, as large as they are */
	uint32_t number;              /* its place among the volume's corners plus one: 0 for one of dark triangles alone */
	uint32_t next;
};
struct port_shadow_edge
{
	uint32_t from, to;            /* from is the lower number */
	int times;                    /* along it less against it */
	uint32_t next;
};
enum { PORT_SHADOW_SLOTS = 1 << 14, PORT_SHADOW_SPARE = 16384 };

static struct
{
	struct port_shadow_corner *corners;
	struct port_shadow_edge *edges;
	uint32_t *triangles;          /* three corners each, all turned the same way to the light */
	unsigned corner_count, corner_room, edge_count, edge_room, triangle_count, triangle_room;
	uint32_t corner_slots[PORT_SHADOW_SLOTS], edge_slots[PORT_SHADOW_SLOTS];     /* number plus one */
	int lost;                     /* no memory: the soft shadow then */
	float light[3], rows[3][3], inverse[3][3], far_end, base;
	struct port_vertex_out *vertices;
	unsigned *order;
	unsigned char *marks;         /* each vertex's: the sides of the window it lies past, PORT_PAST_... */
	unsigned vertex_count, vertex_room, order_count, order_room, mark_room;
	uint32_t *dark_triangles;     /* those that face away from the light */
	unsigned dark_count, dark_room;
	struct port_vertex_out *soft; /* the triangles that turn away from the light, of all objects until port_shadow_darken */
	unsigned *soft_order;
	unsigned soft_count, soft_room, soft_order_count, soft_order_room, lit_count;
	int counted, drawing;
	int light_state;              /* what is done of a light's shadow: PORT_LIGHT_... */
	float behind;
	struct D3DSurface *light_target, *light_depth, *wait_target;
	int step, waiting_step;       /* how strong the shadow of the object at hand is, and those that wait */
	int unseen;                   /* the object at hand is not in the picture: the body of the player who looks out of it */
	int waiting;                  /* volumes of objects are in the stencil, and what lies in them is not dark yet */
} shadow;

/* The objects of this picture that cast shadows, for the lights that shine all round */
enum { PORT_KEPT_OBJECTS = 64, PORT_KEPT_BOTH_SIDES = 1u << 31 };
static struct
{
	float (*corners)[3];          /* in the world */
	uint32_t *triangles;          /* three corners each, turned so that the normal leads out. The first may have the mark of a
	                                 triangle that is seen from both sides */
	unsigned corner_room, triangle_count, triangle_room;
	struct { int32_t object; unsigned corner_count, triangle_count; float middle[3], radius; } objects[PORT_KEPT_OBJECTS];
	unsigned object_count;        /* (each has its corners and triangles from the end of the one before) */
	int32_t object;               /* the one at hand */
} kept;
/* The light at hand that shines all round, and the objects it hangs on, which cast no shadow from it */
static struct { float at[3], radius; int32_t carriers[2]; } port_shadow_round_light;
/* A part of an object this near to such a light, in the world's units, is taken for its lamp and casts no shadow. A light
   that reaches less far than the second has none at all */
#define PORT_ROUND_LAMP 0.15f
#define PORT_ROUND_LEAST 0.5f

enum { PORT_LIGHT_NONE, PORT_LIGHT_TAKING, PORT_LIGHT_COUNTED, PORT_LIGHT_LEFT };      /* LEFT: its map is drawn, as ever */

static int32_t const *port_shadow_mode;
static uint32_t const *port_shadow_view;

static int port_stencil_shadows_on(void)
{
	static int on = -1;
	if (on < 0)
	{
		char const *v = getenv("HALO2_PORT_STENCIL_SHADOWS");
		on = v && atoi(v) != 0;
	}
	return on && port_vulkan_on();
}

static int port_shadow_room(void **list, unsigned *room, unsigned count, size_t each)
{
	unsigned more = *room ? *room : 1024;
	void *made;
	if (count <= *room)
		return 1;
	while (more < count)
		more *= 2;
	if (!(made = realloc(*list, more * each)))
	{
		shadow.lost = 1;
		return 0;
	}
	*list = made;
	*room = more;
	return 1;
}

static void port_shadow_empty(void)
{
	shadow.corner_count = shadow.edge_count = shadow.triangle_count = shadow.dark_count = shadow.lit_count = 0;
	memset(shadow.corner_slots, 0, sizeof(shadow.corner_slots));
	memset(shadow.edge_slots, 0, sizeof(shadow.edge_slots));
	shadow.lost = 0;
}

static int port_shadow_whole;         /* the light at hand has a map of its own (port_shadow_light) */

static float port_shadow_dot(float const a[3], float const b[3])
{
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

/* The light of the casters to come: its place, and the way from the map back to the world. The vertex program gives a
   point p at -size * (row 2 . (p - light)) / w and -size * (row 3 . (p - light)) / w, where w is its distance on the
   fade's row, from the light on. 0 where the rows lead nowhere */
static int port_shadow_light(int whole)
{
	float const (*c)[4] = (float const (*)[4])port_graphics.vertex_constants;
	float (*const m)[3] = shadow.rows, (*const n)[3] = shadow.inverse, over;
	int i, k;
	port_shadow_whole = whole;
	memcpy(shadow.light, c[PORT_ROW_LIGHT], sizeof(shadow.light));
	memcpy(m[0], c[PORT_ROW_LIGHT + 2], sizeof(m[0]));
	memcpy(m[1], c[PORT_ROW_LIGHT + 3], sizeof(m[1]));
	for (i = 0; i < 3; i++)
		m[2][i] = whole ? -c[PORT_ROW_LIGHT_DEPTH][i] : c[PORT_ROW_FADE][i];
	for (i = 0; i < 3; i++)
		for (k = 0; k < 3; k++)
			n[k][i] = m[(i + 1) % 3][(k + 1) % 3] * m[(i + 2) % 3][(k + 2) % 3] -
				m[(i + 1) % 3][(k + 2) % 3] * m[(i + 2) % 3][(k + 1) % 3];
	over = m[0][0] * n[0][0] + m[0][1] * n[1][0] + m[0][2] * n[2][0];
	if (!isfinite(over) || over == 0.0f || !(c[PORT_ROW_MAP_SIZE][0] > 0.0f) || !(c[PORT_ROW_MAP_SIZE][1] > 0.0f))
		return 0;
	for (i = 0; i < 3; i++)
		for (k = 0; k < 3; k++)
			n[k][i] /= over;
	shadow.behind = PORT_LIGHT_BEHIND * sqrtf(port_shadow_dot(m[2], m[2]));
	if (whole)
	{
		/* w is 1 where the light ends. (A parallel light has no place that its shadows go out from) */
		shadow.base = 0.0f;
		shadow.far_end = PORT_LIGHT_END;
		return c[PORT_ROW_LIGHT][3] == 1.0f;
	}
	/* w at the light is 0, and 1 on the fade's row is this far on */
	shadow.base = port_shadow_dot(m[2], shadow.light) + c[PORT_ROW_FADE][3];
	shadow.far_end = PORT_SHADOW_LENGTH * sqrtf(port_shadow_dot(m[2], m[2])) - shadow.base;
	return shadow.far_end > 0.0f;
}

static uint32_t port_shadow_corner_of(struct port_vertex_out const *v)
{
	float const (*c)[4] = (float const (*)[4])port_graphics.vertex_constants;
	float const key[3] = { v->x, v->y, v->w };
	uint32_t bits[3], slot, i;
	struct port_shadow_corner *corner;
	float along[3];
	memcpy(bits, key, sizeof(bits));
	slot = ((bits[0] * 0x9e3779b1u) ^ (bits[1] * 0x85ebca77u) ^ (bits[2] * 0xc2b2ae3du)) >> 18;
	for (i = shadow.corner_slots[slot]; i; i = shadow.corners[i - 1].next)
		if (!memcmp(shadow.corners[i - 1].key, key, sizeof(key)))
			return i - 1;
	if (!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, shadow.corner_count + 1, sizeof(*corner)))
		return 0;
	corner = &shadow.corners[shadow.corner_count];
	memcpy(corner->key, key, sizeof(key));
	along[0] = -v->x * v->w / c[PORT_ROW_MAP_SIZE][0];
	along[1] = -v->y * v->w / c[PORT_ROW_MAP_SIZE][1];
	along[2] = v->w;
	for (i = 0; i < 3; i++)
		corner->at[i] = shadow.light[i] + port_shadow_dot(shadow.inverse[i], along);
	memset(corner->normal, 0, sizeof(corner->normal));
	corner->number = 0;
	corner->next = shadow.corner_slots[slot];
	return (shadow.corner_slots[slot] = ++shadow.corner_count) - 1;
}

/* The same for the draw's vertex number AT: a draw names a vertex about six times, and its place is looked for once */
static struct { uint32_t draw, corner; } *port_shadow_named;
static unsigned port_shadow_named_room;
static uint32_t port_shadow_draw_number;
static uint32_t port_shadow_corner_named(struct port_vertex_out const *vertices, unsigned at)
{
	unsigned const before = port_shadow_named_room;
	if (at >= before)
	{
		if (!port_shadow_room((void **)&port_shadow_named, &port_shadow_named_room, at + 1, sizeof(*port_shadow_named)))
			return 0;
		memset(port_shadow_named + before, 0, (port_shadow_named_room - before) * sizeof(*port_shadow_named));
	}
	if (port_shadow_named[at].draw != port_shadow_draw_number)
	{
		port_shadow_named[at].corner = port_shadow_corner_of(&vertices[at]);
		port_shadow_named[at].draw = port_shadow_draw_number;
	}
	return port_shadow_named[at].corner;
}

static void port_shadow_edge_add(uint32_t from, uint32_t to)
{
	int const way = from < to ? 1 : -1;
	uint32_t const low = from < to ? from : to, high = from < to ? to : from;
	uint32_t const slot = ((low * 0x9e3779b1u) ^ (high * 0x85ebca77u)) >> 18;
	uint32_t i;
	struct port_shadow_edge *edge;
	for (i = shadow.edge_slots[slot]; i; i = shadow.edges[i - 1].next)
		if (shadow.edges[i - 1].from == low && shadow.edges[i - 1].to == high)
		{
			shadow.edges[i - 1].times += way;
			return;
		}
	if (!port_shadow_room((void **)&shadow.edges, &shadow.edge_room, shadow.edge_count + 1, sizeof(*edge)))
		return;
	edge = &shadow.edges[shadow.edge_count];
	edge->from = low;
	edge->to = high;
	edge->times = way;
	edge->next = shadow.edge_slots[slot];
	shadow.edge_slots[slot] = ++shadow.edge_count;
}

/* A triangle's part in the normals of its corners: towards the light if it is LIT, else away from it. And the triangle
   kept for the round lights */
static void port_shadow_normal(uint32_t const corner[3], int lit, int both_sides)
{
	float const *const a = shadow.corners[corner[0]].at, *const b = shadow.corners[corner[1]].at,
		*const c = shadow.corners[corner[2]].at;
	float normal[3], to_light = 0.0f;
	int i, k;
	for (i = 0; i < 3; i++)
	{
		int const j = (i + 1) % 3, l = (i + 2) % 3;
		normal[i] = (b[j] - a[j]) * (c[l] - a[l]) - (b[l] - a[l]) * (c[j] - a[j]);
		to_light += normal[i] * (shadow.light[i] - a[i]);
	}
	for (k = 0; k < 3; k++)
		for (i = 0; i < 3; i++)
			shadow.corners[corner[k]].normal[i] += (to_light > 0.0f) == lit ? normal[i] : -normal[i];
	if (kept.object_count < PORT_KEPT_OBJECTS && port_shadow_room((void **)&kept.triangles, &kept.triangle_room,
		3 * (kept.triangle_count + 1), sizeof(*kept.triangles)))
	{
		uint32_t *const triangle = &kept.triangles[3 * kept.triangle_count++];
		int const turned = (to_light > 0.0f) != lit;
		triangle[0] = corner[0] | (both_sides ? PORT_KEPT_BOTH_SIDES : 0);
		triangle[1] = corner[turned ? 2 : 1];
		triangle[2] = corner[turned ? 1 : 2];
	}
}

/* A triangle that faces the light: a part of the volume's near end, and its edges */
static void port_shadow_lit(uint32_t const corner[3])
{
	uint32_t *triangle;
	int k;
	if (!port_shadow_room((void **)&shadow.triangles, &shadow.triangle_room, 3 * (shadow.triangle_count + 1),
			sizeof(*triangle)))
		return;
	triangle = &shadow.triangles[3 * shadow.triangle_count++];
	for (k = 0; k < 3; k++)
	{
		if (!shadow.corners[corner[k]].number)
			shadow.corners[corner[k]].number = ++shadow.lit_count;
		triangle[k] = corner[k];
		port_shadow_edge_add(corner[k], corner[(k + 1) % 3]);
	}
}

/* A triangle of a caster, if the game would have drawn it into the map: the cull mode leaves out those that face away.
   Those that are drawn from both sides are turned to face the light */
static void port_shadow_triangle(struct port_vertex_out const *vertices, unsigned first, unsigned second, unsigned third)
{
	struct port_vertex_out const *const a = &vertices[first], *const b = &vertices[second], *const c = &vertices[third];
	DWORD const cull = D3D__RenderState[D3DRS_CULLMODE];
	float const area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
	uint32_t corner[3];
	int lit;
	if (!(area != 0.0f) || !isfinite(area) || !(a->w > 0.0f && b->w > 0.0f && c->w > 0.0f))
		return;
	lit = !((cull == PORT_CULL_CLOCKWISE && area > 0.0f) || (cull == PORT_CULL_ANTICLOCKWISE && area < 0.0f));
	if (!lit && port_shadow_whole)
		return;
	corner[0] = port_shadow_corner_named(vertices, first);
	corner[1] = port_shadow_corner_named(vertices, area > 0.0f ? second : third);
	corner[2] = port_shadow_corner_named(vertices, area > 0.0f ? third : second);
	if (shadow.lost)
		return;
	if (!port_shadow_whole)
		port_shadow_normal(corner, lit, cull != PORT_CULL_CLOCKWISE && cull != PORT_CULL_ANTICLOCKWISE);
	if (!lit)
	{
		if (port_shadow_room((void **)&shadow.dark_triangles, &shadow.dark_room, 3 * (shadow.dark_count + 1),
			sizeof(*shadow.dark_triangles)))
			memcpy(&shadow.dark_triangles[3 * shadow.dark_count++], corner, sizeof(corner));
		return;
	}
	port_shadow_lit(corner);
}

static int port_shadow_volume(void);
static void port_shadow_volume_draw(int back, unsigned bits);

static void port_shadow_take(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count)
{
	unsigned i;
	port_shadow_draw_number++;
#define PORT_AT(n) (order ? order[n] : (n))
	if (primitive == D3DPT_TRIANGLELIST)
		for (i = 0; i + 2 < count; i += 3)
			port_shadow_triangle(vertices, PORT_AT(i), PORT_AT(i + 1), PORT_AT(i + 2));
	else if (primitive == D3DPT_TRIANGLESTRIP)
		for (i = 0; i + 2 < count; i++)
			port_shadow_triangle(vertices, PORT_AT(i), PORT_AT(i + 1 + (i & 1)), PORT_AT(i + 2 - (i & 1)));
	else if (primitive == D3DPT_TRIANGLEFAN)
		for (i = 1; i + 1 < count; i++)
			port_shadow_triangle(vertices, PORT_AT(0), PORT_AT(i), PORT_AT(i + 1));
#undef PORT_AT
}

/* Whether the texture that a caster is drawn with has holes: texels with no alpha at all, which the stage's alpha kill
   leaves out. A quarter of the size shows them as well as the whole. Kept for each texture, and looked at again now and
   then, as a level's textures come and go in the same memory */
static int port_shadow_texture_holes(void)
{
	static struct { DWORD physical, format, size; int holes; unsigned left; } kept[1024], *k;
	static struct port_sampler s;
	static float *texels;
	static size_t room;
	DWORD level = 0, i, width, height;
	if (D3D__TextureState[0][D3DTSS_ALPHAKILL] != 4 || !port_graphics.textures[0])
		return 0;
	port_sampler_setup(0, &s, 0);
	if (!s.on || s.volume || s.cube)
		return 0;
	k = &kept[(((s.physical >> 7) ^ s.format) * 2654435761u) >> 22];
	if (k->left && k->physical == s.physical && k->format == s.format && k->size == s.size)
	{
		k->left--;
		return k->holes;
	}
	while (level < 2 && level + 1 < s.levels)
		level++;
	width = s.width >> level ? s.width >> level : 1;
	height = s.height >> level ? s.height >> level : 1;
	if ((size_t)width * height > room)
	{
		float *const more = realloc(texels, (size_t)width * height * 4 * sizeof(*texels));
		if (!more)
			return 0;
		texels = more;
		room = (size_t)width * height;
	}
	port_sampler_decode(&s, level, 0, texels);
	k->physical = s.physical;
	k->format = s.format;
	k->size = s.size;
	k->left = 4000;
	k->holes = 0;
	for (i = 0; i < width * height && !k->holes; i++)
		k->holes = texels[4 * i + 3] < 0.5f / 255.0f;
	return k->holes;
}

/* A draw while a light with a shadow map is drawn. Its casters are kept and not drawn, so that the map says lit
   everywhere. Before the first draw that the light falls on, the volume is counted, and then the light's colors are drawn
   outside it alone */
static int port_shadow_light_draw(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count)
{
	if (*port_shadow_mode == PORT_MODE_CASTERS)
	{
		if (shadow.light_state == PORT_LIGHT_NONE)
		{
			port_shadow_empty();
			shadow.light_state = port_shadow_light(1) ? PORT_LIGHT_TAKING : PORT_LIGHT_LEFT;
		}
		if (shadow.light_state == PORT_LIGHT_LEFT)
			return PORT_STENCIL_SHADOW_NONE;
		/* (a texture with holes: its shadow has them in the map alone) */
		if (port_shadow_texture_holes())
			return PORT_STENCIL_SHADOW_NONE;

		if (shadow.light_state == PORT_LIGHT_TAKING)
			port_shadow_take(primitive, vertices, order, count);
		return PORT_STENCIL_SHADOW_TAKEN;
	}
	if (*port_shadow_mode < PORT_MODE_RECEIVERS || *port_shadow_mode > PORT_MODE_LIGHT_SECOND_COLOR)
		return PORT_STENCIL_SHADOW_NONE;
	if (shadow.light_state == PORT_LIGHT_TAKING)
	{
		if (!shadow.triangle_count || shadow.lost || !port_shadow_volume())
			shadow.light_state = PORT_LIGHT_LEFT;
		else
		{
			port_shadow_volume_draw(0, 255);
			shadow.light_state = PORT_LIGHT_COUNTED;
			shadow.light_target = port_graphics.render_target;
			shadow.light_depth = port_graphics.depth_target;
		}
		port_shadow_empty();
	}
	return shadow.light_state == PORT_LIGHT_COUNTED && *port_shadow_mode != PORT_MODE_RECEIVERS &&
		port_graphics.render_target == shadow.light_target ? PORT_STENCIL_SHADOW_LIT : PORT_STENCIL_SHADOW_NONE;
}

/* The object at hand is whole: its corners kept too. Without room for them it is left out */
static void port_shadow_keep(void)
{
	unsigned i, k, corners = 0, triangles = 0;
	float low[3] = { INFINITY, INFINITY, INFINITY }, high[3] = { -INFINITY, -INFINITY, -INFINITY };
	for (i = 0; i < kept.object_count; i++)
	{
		corners += kept.objects[i].corner_count;
		triangles += kept.objects[i].triangle_count;
	}
	if (kept.object_count == PORT_KEPT_OBJECTS || shadow.lost ||
		!port_shadow_room((void **)&kept.corners, &kept.corner_room, corners + shadow.corner_count, sizeof(*kept.corners)))
	{
		kept.triangle_count = triangles;
		return;
	}
	for (i = 0; i < shadow.corner_count; i++)
	{
		memcpy(kept.corners[corners + i], shadow.corners[i].at, sizeof(*kept.corners));
		for (k = 0; k < 3; k++)
		{
			low[k] = fminf(low[k], shadow.corners[i].at[k]);
			high[k] = fmaxf(high[k], shadow.corners[i].at[k]);
		}
	}
	for (k = 0; k < 3; k++)
	{
		kept.objects[i = kept.object_count].middle[k] = 0.5f * (low[k] + high[k]);
		low[k] = 0.5f * (high[k] - low[k]);
	}
	kept.objects[i].radius = sqrtf(port_shadow_dot(low, low));
	kept.objects[i].object = kept.object;
	kept.objects[i].corner_count = shadow.corner_count;
	kept.objects[i].triangle_count = kept.triangle_count - triangles;
	kept.object_count++;
}

/* The volume of all the kept objects that the round light at hand reaches; 0 where there is none */
static int port_shadow_round(void)
{
	float const radius = port_shadow_round_light.radius;
	uint32_t const *triangle = kept.triangles;
	float (*at)[3] = kept.corners;
	unsigned n, i, k, base = 0;
	port_shadow_empty();
	memcpy(shadow.light, port_shadow_round_light.at, sizeof(shadow.light));
	shadow.far_end = 2.0f;                         /* (its corners lie on a ball, whose flat sides cut into it) */
	shadow.behind = PORT_LIGHT_BEHIND / radius;
	for (n = 0; n < kept.object_count; n++)
	{
		unsigned const corners = kept.objects[n].corner_count, triangles = kept.objects[n].triangle_count;
		float way[3];
		for (k = 0; k < 3; k++)
			way[k] = kept.objects[n].middle[k] - shadow.light[k];
		if (kept.objects[n].object != port_shadow_round_light.carriers[0] &&
			kept.objects[n].object != port_shadow_round_light.carriers[1] &&
			sqrtf(port_shadow_dot(way, way)) < radius + kept.objects[n].radius)
		{
			if (!port_shadow_room((void **)&shadow.corners, &shadow.corner_room, base + corners, sizeof(*shadow.corners)))
				break;
			for (i = 0; i < corners; i++)
			{
				struct port_shadow_corner *const corner = &shadow.corners[base + i];
				memcpy(corner->at, at[i], sizeof(corner->at));
				for (k = 0; k < 3; k++)
					way[k] = at[i][k] - shadow.light[k];
				corner->key[2] = sqrtf(port_shadow_dot(way, way)) / radius;     /* 1 where the light ends */
				corner->number = 0;
			}
			for (i = 0; i < triangles; i++)
			{
				uint32_t corner[3] = { base + (triangle[3 * i] & ~PORT_KEPT_BOTH_SIDES), base + triangle[3 * i + 1],
					base + triangle[3 * i + 2] };
				struct port_shadow_corner const *const a = &shadow.corners[corner[0]], *const b = &shadow.corners[corner[1]],
					*const c = &shadow.corners[corner[2]];
				float const nearest = fminf(a->key[2], fminf(b->key[2], c->key[2]));
				float to_light = 0.0f;
				for (k = 0; k < 3; k++)
				{
					unsigned const j = (k + 1) % 3, l = (k + 2) % 3;
					to_light += ((b->at[j] - a->at[j]) * (c->at[l] - a->at[l]) - (b->at[l] - a->at[l]) * (c->at[j] - a->at[j])) *
						(shadow.light[k] - a->at[k]);
				}
				if (nearest >= 1.0f || nearest * radius < PORT_ROUND_LAMP ||
					!(to_light > 0.0f || (to_light < 0.0f && (triangle[3 * i] & PORT_KEPT_BOTH_SIDES))))
					continue;
				if (to_light < 0.0f)
				{
					uint32_t const second = corner[1];
					corner[1] = corner[2];
					corner[2] = second;
				}
				port_shadow_lit(corner);
			}
			base += corners;
			shadow.corner_count = base;
		}
		at += corners;
		triangle += 3 * triangles;
	}
	i = shadow.triangle_count && !shadow.lost && port_shadow_volume();
	port_shadow_empty();
	return i;
}

/* A draw of a round light's: its color falls outside the volume alone */
static int port_shadow_round_draw(void)
{
	if (*port_shadow_mode < PORT_MODE_RECEIVERS || *port_shadow_mode > PORT_MODE_LIGHT_SECOND_COLOR)
		return PORT_STENCIL_SHADOW_NONE;
	if (shadow.light_state == PORT_LIGHT_NONE)
	{
		shadow.light_state = port_shadow_round() ? PORT_LIGHT_COUNTED : PORT_LIGHT_LEFT;
		if (shadow.light_state == PORT_LIGHT_COUNTED)
		{
			port_shadow_volume_draw(0, 255);
			shadow.light_target = port_graphics.render_target;
			shadow.light_depth = port_graphics.depth_target;
		}
	}
	return shadow.light_state == PORT_LIGHT_COUNTED && *port_shadow_mode != PORT_MODE_RECEIVERS &&
		port_graphics.render_target == shadow.light_target ? PORT_STENCIL_SHADOW_LIT : PORT_STENCIL_SHADOW_NONE;
}

static void port_shadow_darken(void);

int port_stencil_shadow_draw(D3DPRIMITIVETYPE primitive, struct port_vertex_out const *vertices, unsigned const *order,
	unsigned count)
{
	if (shadow.drawing || !port_shadow_mode)
		return PORT_STENCIL_SHADOW_NONE;
	if (shadow.waiting && !(*port_shadow_view & PORT_VIEW_OBJECT_SHADOW) && port_graphics.render_target == shadow.wait_target)
		port_shadow_darken();
	if ((*port_shadow_view & (PORT_VIEW_CASTS_SHADOW | PORT_VIEW_OBJECT_SHADOW | PORT_VIEW_FULL_MAP)) ==
		(PORT_VIEW_CASTS_SHADOW | PORT_VIEW_FULL_MAP))
		return port_shadow_light_draw(primitive, vertices, order, count);
	if (port_shadow_round_light.radius > 0.0f && (*port_shadow_view & (PORT_VIEW_ALL_ROUND | PORT_VIEW_OBJECT_SHADOW)) ==
		PORT_VIEW_ALL_ROUND)
		return port_shadow_round_draw();
	if (!(*port_shadow_view & PORT_VIEW_OBJECT_SHADOW) || (*port_shadow_view & PORT_VIEW_FULL_MAP))
		return PORT_STENCIL_SHADOW_NONE;
	if (*port_shadow_mode == PORT_MODE_RECEIVERS)
	{
		return shadow.counted ? PORT_STENCIL_SHADOW_TAKEN : PORT_STENCIL_SHADOW_NONE;
	}
	if (*port_shadow_mode != PORT_MODE_CASTERS || shadow.lost)
		return PORT_STENCIL_SHADOW_NONE;
	if (!shadow.triangle_count && !port_shadow_light(0))
		return PORT_STENCIL_SHADOW_NONE;
	port_shadow_take(primitive, vertices, order, count);
	return PORT_STENCIL_SHADOW_TAKEN;
}

/* a point of the world in the picture, as the game's vertex programs place it */
static void port_shadow_vertex(float const at[3], struct port_vertex_out *out)
{
	float const (*c)[4] = (float const (*)[4])port_graphics.vertex_constants;
	float place[4];
	int i;
	for (i = 0; i < 4; i++)
		place[i] = port_shadow_dot(c[PORT_ROW_PROJECTION + i], at) + c[PORT_ROW_PROJECTION + i][3];
	/* (a point beside the eye has no place in the window. A nearest one stands for it until the cut at the near plane, which
	   goes back to the products x * w and y * w) */
	if (fabsf(place[3]) < 1.0f)
		place[3] = place[3] < 0.0f ? -1.0f : 1.0f;
	memset(out, 0, sizeof(*out));
	out->x = place[0] * c[PORT_ROW_WINDOW][0] / place[3] + c[PORT_ROW_WINDOW][3];
	out->y = place[1] * c[PORT_ROW_WINDOW + 1][1] / place[3] + c[PORT_ROW_WINDOW + 1][3];
	out->z = place[2] * c[PORT_ROW_WINDOW + 2][2] / place[3];
	out->w = place[3];
	out->fog = out->point_size = 1.0f;
}

/* The sides of the window that a vertex lies more than a pixel past, told in a way that holds behind the eye too: a
   triangle with all its corners past one of them touches no pixel */
enum { PORT_PAST_LEFT = 1, PORT_PAST_RIGHT = 2, PORT_PAST_TOP = 4, PORT_PAST_BOTTOM = 8, PORT_PAST_EYE = 16 };
static unsigned char port_shadow_mark(struct port_vertex_out const *v)
{
	D3DVIEWPORT8 const *const window = &port_graphics.viewport;
	float const left = (float)window->X - 1.0f, right = (float)window->X + (float)window->Width + 1.0f;
	float const top = (float)window->Y - 1.0f, bottom = (float)window->Y + (float)window->Height + 1.0f;
	if (fabsf(v->w) <= 1.0f)              /* (held off the eye: its place is not its own) */
		return 0;
	return (unsigned char)(((v->x - left) * v->w < 0.0f ? PORT_PAST_LEFT : 0) |
		((v->x - right) * v->w > 0.0f ? PORT_PAST_RIGHT : 0) | ((v->y - top) * v->w < 0.0f ? PORT_PAST_TOP : 0) |
		((v->y - bottom) * v->w > 0.0f ? PORT_PAST_BOTTOM : 0) | (v->w < 0.0f ? PORT_PAST_EYE : 0));
}

/* The volume of the triangles kept. Their corner number n is vertex 2 n - 2, and the same at the far end 2 n - 1 */
static int port_shadow_volume(void)
{
	unsigned i, k, sides = 0;
	unsigned *order;
	for (i = 0; i < shadow.edge_count; i++)
		sides += (unsigned)abs(shadow.edges[i].times);
	shadow.vertex_count = 2 * shadow.lit_count;
	shadow.order_count = 6 * (shadow.triangle_count + sides);
	/* (the draw adds the corners that its cuts at the edges make. Without room for them it takes a slower way) */
	if (!port_shadow_room((void **)&shadow.vertices, &shadow.vertex_room, 2 * shadow.vertex_count + PORT_SHADOW_SPARE,
			sizeof(*shadow.vertices)) ||
		!port_shadow_room((void **)&shadow.order, &shadow.order_room, 3 * shadow.order_count, sizeof(*shadow.order)) ||
		!port_shadow_room((void **)&shadow.marks, &shadow.mark_room, shadow.vertex_count, sizeof(*shadow.marks)))
		return 0;
	for (i = 0; i < shadow.corner_count; i++)
	{
		struct port_shadow_corner const *const corner = &shadow.corners[i];
		float const further = shadow.far_end > corner->key[2] ? shadow.far_end / corner->key[2] : 1.0f;
		float const nearer = 1.0f + shadow.behind / corner->key[2];
		unsigned const at = corner->number ? 2 * (corner->number - 1) : 0;
		float near_end[3], end[3];
		if (!corner->number)
			continue;
		for (k = 0; k < 3; k++)
		{
			near_end[k] = shadow.light[k] + (corner->at[k] - shadow.light[k]) * nearer;
			end[k] = shadow.light[k] + (corner->at[k] - shadow.light[k]) * (further > nearer ? further : nearer);
		}
		port_shadow_vertex(near_end, &shadow.vertices[at]);
		port_shadow_vertex(end, &shadow.vertices[at + 1]);
	}
	order = shadow.order;
	for (i = 0; i < shadow.triangle_count; i++)
	{
		uint32_t const *const t = &shadow.triangles[3 * i];
		unsigned const n0 = 2 * shadow.corners[t[0]].number - 2, n1 = 2 * shadow.corners[t[1]].number - 2,
			n2 = 2 * shadow.corners[t[2]].number - 2;
		unsigned const both[6] = { n0, n1, n2, n0 + 1, n2 + 1, n1 + 1 };
		memcpy(order, both, sizeof(both));
		order += 6;
	}
	for (i = 0; i < shadow.edge_count; i++)
	{
		struct port_shadow_edge const *const e = &shadow.edges[i];
		unsigned const from = 2 * shadow.corners[e->times > 0 ? e->from : e->to].number - 2,
			to = 2 * shadow.corners[e->times > 0 ? e->to : e->from].number - 2;
		unsigned const side[6] = { from, from + 1, to, to, from + 1, to + 1 };
		for (k = 0; k < (unsigned)abs(e->times); k++, order += 6)
			memcpy(order, side, sizeof(side));
	}
	return 1;
}

/* what a shadow of this step leaves of the colors */
static float port_shadow_left(int step)
{
	return 1.0f - (1.0f - PORT_SHADOW_LEFT / 255.0f) * (float)step / PORT_SHADOW_STEPS;
}

/* The object's triangles that turn away from the light, kept with what is left of the colors at each corner. Those that
   face away are among them: the volume begins a little behind the lit side and leaves a strip of them out. They are
   drawn once the volumes of all objects are in the stencil. A little nearer to the eye than the object, or it would hide
   them here and there: moved along the line to the eye, so that they stay where they are in the window */
#define PORT_SOFT_NEARER 0.002f
static void port_shadow_soften(void)
{
	unsigned i, k, first = shadow.soft_count;
	if (shadow.unseen || !port_shadow_room((void **)&shadow.soft, &shadow.soft_room, 2 * (first + shadow.corner_count) + PORT_SHADOW_SPARE,
			sizeof(*shadow.soft)) ||
		!port_shadow_room((void **)&shadow.soft_order, &shadow.soft_order_room, shadow.soft_order_count +
			3 * (shadow.triangle_count + shadow.dark_count), sizeof(*shadow.soft_order)))
		return;
	for (i = 0; i < shadow.corner_count; i++)
	{
		struct port_shadow_corner const *const corner = &shadow.corners[i];
		struct port_vertex_out *const out = &shadow.soft[first + i];
		float way[3], long_normal, long_way, part;
		for (k = 0; k < 3; k++)
			way[k] = shadow.light[k] - corner->at[k];
		long_normal = sqrtf(port_shadow_dot(corner->normal, corner->normal));
		long_way = sqrtf(port_shadow_dot(way, way));
		part = long_normal > 0.0f && long_way > 0.0f ? port_shadow_dot(corner->normal, way) / (long_normal * long_way) : 0.0f;
		part = (PORT_SOFT_NONE - part) / (PORT_SOFT_NONE - PORT_SOFT_FULL);
		part = part < 0.0f ? 0.0f : part > 1.0f ? 1.0f : part * part * (3.0f - 2.0f * part);
		port_shadow_vertex(corner->at, out);
		out->w *= 1.0f - PORT_SOFT_NEARER;
		part = 1.0f - part * (1.0f - port_shadow_left(shadow.step));
		out->color[0] = out->color[1] = out->color[2] = part;
		out->color[3] = 1.0f;
	}
	shadow.soft_count += shadow.corner_count;
	for (i = 0; i < shadow.triangle_count + shadow.dark_count; i++)
	{
		uint32_t const *const t = i < shadow.triangle_count ? &shadow.triangles[3 * i] :
			&shadow.dark_triangles[3 * (i - shadow.triangle_count)];
		unsigned const at[3] = { first + t[0], first + t[1], first + t[2] };
		if (shadow.soft[at[0]].color[0] + shadow.soft[at[1]].color[0] + shadow.soft[at[2]].color[0] > 2.98f)
			continue;
		memcpy(shadow.soft_order + shadow.soft_order_count, at, sizeof(at));
		shadow.soft_order_count += 3;
	}
}

/* the states this file sets, and the game's meanwhile */
static struct { D3DRENDERSTATETYPE state; DWORD kept; } port_shadow_states[] = {
	{ D3DRS_STENCILENABLE, 0 }, { D3DRS_STENCILFUNC, 0 }, { D3DRS_STENCILREF, 0 }, { D3DRS_STENCILMASK, 0 },
	{ D3DRS_STENCILWRITEMASK, 0 }, { D3DRS_STENCILFAIL, 0 }, { D3DRS_STENCILZFAIL, 0 }, { D3DRS_STENCILPASS, 0 },
	{ D3DRS_COLORWRITEENABLE, 0 }, { D3DRS_ZENABLE, 0 }, { D3DRS_ZWRITEENABLE, 0 }, { D3DRS_ZFUNC, 0 }, { D3DRS_ZBIAS, 0 },
	{ D3DRS_CULLMODE, 0 }, { D3DRS_ALPHATESTENABLE, 0 }, { D3DRS_ALPHABLENDENABLE, 0 }, { D3DRS_STIPPLEENABLE, 0 },
	{ D3DRS_SOLIDOFFSETENABLE, 0 }, { D3DRS_DEPTHCLIPCONTROL, 0 }, { D3DRS_TWOSIDEDLIGHTING, 0 },
	{ D3DRS_SRCBLEND, 0 }, { D3DRS_DESTBLEND, 0 }, { D3DRS_BLENDOP, 0 }, { D3DRS_BLENDCOLOR, 0 }, { D3DRS_FOGENABLE, 0 } };

static void port_shadow_states_keep(int keep)
{
	size_t i;
	for (i = 0; i < sizeof(port_shadow_states) / sizeof(port_shadow_states[0]); i++)
		if (keep)
			port_shadow_states[i].kept = D3D__RenderState[port_shadow_states[i].state];
		else
			D3D__RenderState[port_shadow_states[i].state] = port_shadow_states[i].kept;
}

/* The volume's triangles by the side they show, those that turn clockwise in the window second: each is drawn once, not
   twice with half of them left out. A corner behind the eye turns the window's area round. The two lists follow the
   order they are made from */
static void port_shadow_sides(unsigned counts[2])
{
	unsigned *const lists[2] = { shadow.order + shadow.order_count, shadow.order + 2 * shadow.order_count };
	unsigned i, side;
	counts[0] = counts[1] = 0;
	/* (now, not when the volume is made: the window may still be the small map's then) */
	for (i = 0; i < shadow.vertex_count; i++)
		shadow.marks[i] = port_shadow_mark(&shadow.vertices[i]);
	for (i = 0; i < shadow.order_count; i += 3)
	{
		unsigned const *const o = &shadow.order[i];
		struct port_vertex_out const *const a = &shadow.vertices[o[0]], *const b = &shadow.vertices[o[1]],
			*const c = &shadow.vertices[o[2]];
		float const area = (b->x - a->x) * (c->y - a->y) - (b->y - a->y) * (c->x - a->x);
		int const turned = (a->w < 0.0f) ^ (b->w < 0.0f) ^ (c->w < 0.0f);
		if (shadow.marks[o[0]] & shadow.marks[o[1]] & shadow.marks[o[2]])
			continue;
		side = turned ? area < 0.0f : area > 0.0f;
		memcpy(lists[side] + counts[side], o, 3 * sizeof(*o));
		counts[side] += 3;
	}
}

/* The volume drawn into these bits of the stencil: up where it is entered and down where it is left, or the other way
   round */
static void port_shadow_volume_draw(int back, unsigned bits)
{
	int turn;
	unsigned counts[2];
	int const program = port_graphics.has_pixel_shader_program;
	port_shadow_sides(counts);
	port_shadow_states_keep(1);
	D3D__RenderState[D3DRS_STENCILENABLE] = TRUE;
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	D3D__RenderState[D3DRS_STENCILREF] = 0;
	D3D__RenderState[D3DRS_STENCILMASK] = 255;
	D3D__RenderState[D3DRS_STENCILWRITEMASK] = bits;
	D3D__RenderState[D3DRS_STENCILFAIL] = D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
	D3D__RenderState[D3DRS_ZWRITEENABLE] = FALSE;
	D3D__RenderState[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	D3D__RenderState[D3DRS_ZBIAS] = 0;
	D3D__RenderState[D3DRS_ALPHATESTENABLE] = D3D__RenderState[D3DRS_ALPHABLENDENABLE] = FALSE;
	D3D__RenderState[D3DRS_STIPPLEENABLE] = D3D__RenderState[D3DRS_SOLIDOFFSETENABLE] = FALSE;
	D3D__RenderState[D3DRS_TWOSIDEDLIGHTING] = FALSE;
	D3D__RenderState[D3DRS_DEPTHCLIPCONTROL] = 0x10;        /* (held at the far plane, not left out) */
	port_graphics.has_pixel_shader_program = 0;
	shadow.drawing = 1;
	for (turn = 0; turn < 2; turn++)
	{
		D3D__RenderState[D3DRS_CULLMODE] = turn ? PORT_CULL_ANTICLOCKWISE : PORT_CULL_CLOCKWISE;
		D3D__RenderState[D3DRS_STENCILZFAIL] = turn != back ? PORT_STENCIL_DOWN : PORT_STENCIL_UP;
		if (counts[turn])
			port_target_draw(D3DPT_TRIANGLELIST, shadow.vertices, shadow.vertex_count, shadow.vertex_room,
				shadow.order + (turn + 1) * shadow.order_count, counts[turn]);
	}
	shadow.drawing = 0;
	port_graphics.has_pixel_shader_program = program;
	port_shadow_states_keep(0);
}

/* the whole window */
static void port_shadow_window_draw(void)
{
	static struct port_vertex_out at[4];
	static unsigned const order[6] = { 0, 1, 2, 2, 1, 3 };
	int i;
	memset(at, 0, sizeof(at));
	for (i = 0; i < 4; i++)
	{
		at[i].x = i & 1 ? 2048.0f : -16.0f;
		at[i].y = i & 2 ? 2048.0f : -16.0f;
		at[i].w = at[i].fog = at[i].point_size = 1.0f;
	}
	port_target_draw(D3DPT_TRIANGLELIST, at, 4, 4, order, 6);
}

/* The states that darken by a color, begun and ended */
static void port_shadow_dark_states(int on)
{
	static int program;
	if (!on)
	{
		shadow.drawing = 0;
		port_graphics.has_pixel_shader_program = program;
		port_shadow_states_keep(0);
		return;
	}
	program = port_graphics.has_pixel_shader_program;
	port_shadow_states_keep(1);
	D3D__RenderState[D3DRS_STENCILENABLE] = TRUE;
	D3D__RenderState[D3DRS_STENCILREF] = PORT_SHADOW_IS_DARK;
	D3D__RenderState[D3DRS_STENCILMASK] = D3D__RenderState[D3DRS_STENCILWRITEMASK] = 255;
	D3D__RenderState[D3DRS_STENCILFAIL] = D3D__RenderState[D3DRS_STENCILZFAIL] = D3DSTENCILOP_KEEP;
	D3D__RenderState[D3DRS_ZENABLE] = D3D__RenderState[D3DRS_ZWRITEENABLE] = FALSE;
	D3D__RenderState[D3DRS_ZFUNC] = D3DCMP_LESSEQUAL;
	D3D__RenderState[D3DRS_ZBIAS] = 0;
	D3D__RenderState[D3DRS_CULLMODE] = 0;
	D3D__RenderState[D3DRS_ALPHATESTENABLE] = D3D__RenderState[D3DRS_STIPPLEENABLE] = FALSE;
	D3D__RenderState[D3DRS_SOLIDOFFSETENABLE] = D3D__RenderState[D3DRS_TWOSIDEDLIGHTING] = FALSE;
	D3D__RenderState[D3DRS_FOGENABLE] = FALSE;
	D3D__RenderState[D3DRS_DEPTHCLIPCONTROL] = 0x10;
	D3D__RenderState[D3DRS_ALPHABLENDENABLE] = TRUE;
	D3D__RenderState[D3DRS_SRCBLEND] = 0;
	D3D__RenderState[D3DRS_BLENDOP] = D3DBLENDOP_ADD;
	port_graphics.has_pixel_shader_program = 0;
	shadow.drawing = 1;
}

/* The volumes that wait are all of one step: what lies in any of them is darkened, be it the level or a character, and is
   marked in the stencil. What a stronger shadow has darkened already is left as it is */
static void port_shadow_step_end(void)
{
	port_shadow_dark_states(1);
	/* what is dark already: only its mark stays */
	D3D__RenderState[D3DRS_STENCILFUNC] = PORT_COMPARE_LESS;
	D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_REPLACE;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	port_shadow_window_draw();
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_NOTEQUAL;
	D3D__RenderState[D3DRS_STENCILMASK] = PORT_SHADOW_COUNT_BITS;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0x010101;
	D3D__RenderState[D3DRS_DESTBLEND] = D3DBLEND_CONSTANTCOLOR;
	D3D__RenderState[D3DRS_BLENDCOLOR] = (DWORD)(255.0f * port_shadow_left(shadow.waiting_step) + 0.5f) * 0x010101u;
	port_shadow_window_draw();
	port_shadow_dark_states(0);
}

/* All the objects' shadows are made: the last step's darkened, then the lit sides that turn away from the light, where no
   shadow lies, and the stencil goes back to 0 */
static void port_shadow_darken(void)
{
	shadow.waiting = 0;
	port_shadow_step_end();
	port_shadow_dark_states(1);
	if (shadow.soft_order_count)
	{
		D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_EQUAL;
		D3D__RenderState[D3DRS_STENCILREF] = 0;
		D3D__RenderState[D3DRS_STENCILPASS] = D3DSTENCILOP_KEEP;
		D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0x010101;
		D3D__RenderState[D3DRS_ZENABLE] = D3DZB_USEW;
		D3D__RenderState[D3DRS_DESTBLEND] = PORT_BLEND_SOURCE_COLOR;
		port_target_draw(D3DPT_TRIANGLELIST, shadow.soft, shadow.soft_count, shadow.soft_room, shadow.soft_order,
			shadow.soft_order_count);
		D3D__RenderState[D3DRS_ZENABLE] = FALSE;
	}
	shadow.soft_count = shadow.soft_order_count = 0;
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_ALWAYS;
	D3D__RenderState[D3DRS_STENCILPASS] = PORT_STENCIL_ZERO;
	D3D__RenderState[D3DRS_COLORWRITEENABLE] = 0;
	port_shadow_window_draw();
	port_shadow_dark_states(0);
}

int port_stencil_shadow_ready(int32_t const *mode, uint32_t const *view_flags)
{
	int ready;
	if (!port_stencil_shadows_on())
		return 0;
	port_shadow_mode = mode;
	port_shadow_view = view_flags;
	ready = shadow.triangle_count && !shadow.lost && port_shadow_volume();
	if (ready)
	{
		port_shadow_soften();
		port_shadow_keep();
	}
	port_shadow_empty();
	return ready;
}

void port_stencil_shadow_count(void)
{
	/* (the strongest come first) */
	if (shadow.waiting && shadow.waiting_step != shadow.step)
		port_shadow_step_end();
	shadow.waiting_step = shadow.step;
	port_shadow_volume_draw(0, PORT_SHADOW_COUNT_BITS);
	shadow.counted = shadow.waiting = 1;
	shadow.wait_target = port_graphics.render_target;
}

/* A light is done: the stencil back to the game's */
void port_stencil_shadow_light_end(void)
{
	if (shadow.light_state == PORT_LIGHT_COUNTED)
	{
		struct D3DSurface *const target = port_graphics.render_target, *const depth = port_graphics.depth_target;
		port_graphics.render_target = shadow.light_target;
		port_graphics.depth_target = shadow.light_depth;
		port_shadow_volume_draw(1, 255);
		port_graphics.render_target = target;
		port_graphics.depth_target = depth;
	}
	shadow.light_state = PORT_LIGHT_NONE;
	port_shadow_round_light.radius = 0.0f;
}

/* The shadows of a view's objects begin, and the next of them */
void port_stencil_shadow_objects(void)
{
	kept.triangle_count = kept.object_count = 0;
}

void port_stencil_shadow_object(int32_t object, float strength, int seen)
{
	float const part = strength / PORT_SHADOW_WHOLE;
	kept.object = object;
	shadow.unseen = !seen;
	shadow.step = part >= 1.0f ? PORT_SHADOW_STEPS : part > 0.0f ? (int)(part * PORT_SHADOW_STEPS + 0.5f) : 0;
}

/* The next light shines all round. The objects it hangs on are -1 for none */
void port_stencil_shadow_round(float const at[3], float radius, int32_t carrier, int32_t carriers_top)
{
	if (!port_stencil_shadows_on() || !(radius >= PORT_ROUND_LEAST) || !kept.object_count)
		return;
	memcpy(port_shadow_round_light.at, at, sizeof(port_shadow_round_light.at));
	port_shadow_round_light.radius = radius;
	port_shadow_round_light.carriers[0] = carrier;
	port_shadow_round_light.carriers[1] = carriers_top;
}

/* the game's state that tells its draws apart */
void port_stencil_shadow_watch(int32_t const *mode, uint32_t const *view_flags)
{
	if (port_stencil_shadows_on())
	{
		port_shadow_mode = mode;
		port_shadow_view = view_flags;
	}
}

void port_stencil_shadow_end(void)
{
	shadow.counted = 0;
}

void port_stencil_shadow_test(int on)
{
	port_shadow_states_keep(on);
	if (!on)
		return;
	D3D__RenderState[D3DRS_STENCILENABLE] = TRUE;
	D3D__RenderState[D3DRS_STENCILFUNC] = D3DCMP_EQUAL;
	D3D__RenderState[D3DRS_STENCILREF] = 0;
	D3D__RenderState[D3DRS_STENCILMASK] = 255;
	D3D__RenderState[D3DRS_STENCILWRITEMASK] = 0;
	D3D__RenderState[D3DRS_STENCILFAIL] = D3D__RenderState[D3DRS_STENCILZFAIL] = D3D__RenderState[D3DRS_STENCILPASS] =
		D3DSTENCILOP_KEEP;
}

int port_stencil_shadow_all_lights(void)
{
	return port_stencil_shadows_on();
}
