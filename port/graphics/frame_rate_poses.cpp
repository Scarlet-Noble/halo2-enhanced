/* The places between two steps of the world, for 60 pictures a second (HALO2_PORT_FRAME_RATE,
   frame_rate.cpp).

   The world moves in 30 steps a second, so with 60 pictures every second one has no step of its own.
   The picture that comes with a step shows everything halfway from the step before to this one. The
   next picture shows the step itself. All moves in 60 even steps, a sixtieth of a second later than
   the console's.

   port_poses_note keeps the poses before the steps of a picture. port_poses_begin puts the halfway
   poses into the game's records and port_poses_end puts the game's own back, bit by bit, so the
   world never sees them. Both stand around the drawing (held_frames.cpp).

   The player's own camera is shown halfway too, but looks where the controls turned it with this picture.

   A pose is halfway only where the thing moved: what is new, was moved to another place, or turned
   by more than a quarter turn is drawn where it is.

   This file uses the game's build flags. */

#include "base_definitions.h"
#include "bit_vector.h"
#include "globals.h"
#include "camera_modes.h"
#include "cutscene_state.h"
#include "data_array.h"
#include "first_person_storage.h"
#include "game_loop.h"
#include "local_player_lookup.h"
#include "matrix4x3.h"
#include "matrix_products.h"
#include "model_tag.h"
#include "object_datum.h"
#include "object_tag_definitions.h"
#include "object_transforms.h"
#include "player_datum.h"
#include "real_math_types.h"
#include "scratch_pose.h"
#include "render_model_tag.h"
#include <math.h>
#include <string.h>
#include "frame_rate_poses.h"

/* graphics_device.c: 30 or 60 */
extern "C" int __cdecl port_frame_rate(void);

enum
{
	k_most_objects = 2048,
	k_pose_bytes = 4 << 20, /* 80,000 nodes */
	k_most_users = 4
};

/* a pose before the picture's steps, and the game's own while the halfway one stands in its record */
struct s_object_pose
{
	short identifier;
	short bytes;
	long at; /* in g_before, g_own and g_halfway */
	bool halfway;
	bool unfinished; /* the game left some nodes out, for the drawing to finish */
	point3f position;
	point3f bounds_center;
	point3f world_bounding_sphere_center;
};
static s_object_pose g_objects[k_most_objects];
static long g_objects_noted;
static byte g_before[k_pose_bytes];
static byte g_own[k_pose_bytes];
static byte g_halfway[k_pose_bytes];

struct s_weapon_pose
{
	long weapon_index;
	long node_count;
	bool halfway;
	transform4x3f before[MAXIMUM_FIRST_PERSON_NODES];
	transform4x3f own[MAXIMUM_FIRST_PERSON_NODES];
};
static s_weapon_pose g_weapons[k_most_users][MAXIMUM_FIRST_PERSON_WEAPONS];

/* the cameras of the last picture, and the game's own of this one */
struct s_camera_pose
{
	bool known;
	bool stood; /* the last picture's was where the one before had it */
	long type;  /* e_camera_view_type */
	s_camera_observer_view last;
	s_camera_observer_view own;
};
static s_camera_pose g_cameras[k_most_users];

static long g_noted_at = NONE; /* the game's time when the poses were noted */

static inline s_object_header_datum *object_header(long slot)
{
	return (s_object_header_datum *)g_object_headers->data + slot;
}

static inline transform4x3f *object_nodes(s_object_common_datum *object)
{
	return (transform4x3f *)((byte *)object + object->node_matrices_offset);
}

static inline real dot(vector3f const &a, vector3f const &b)
{
	return a.i * b.i + a.j * b.j + a.k * b.k;
}

static inline void point_halfway(point3f const &before, point3f const &own, point3f *out)
{
	out->x = (before.x + own.x) * 0.5f;
	out->y = (before.y + own.y) * 0.5f;
	out->z = (before.z + own.z) * 0.5f;
}

/* the direction halfway between two; false where they are a quarter turn apart or more */
static bool direction_halfway(vector3f const &before, vector3f const &own, vector3f *out)
{
	if (!(dot(before, own) > 0.0f))
		return false;
	vector3f const sum = { before.i + own.i, before.j + own.j, before.k + own.k };
	real const scale = 1.0f / (real)sqrt(dot(sum, sum));
	out->i = sum.i * scale;
	out->j = sum.j * scale;
	out->k = sum.k * scale;
	return true;
}

/* OUT's part along AXIS taken away, and its length made 1 */
static void make_perpendicular(vector3f const &axis, vector3f *out)
{
	real const along = dot(axis, *out);
	out->i -= axis.i * along;
	out->j -= axis.j * along;
	out->k -= axis.k * along;
	real const scale = 1.0f / (real)sqrt(dot(*out, *out));
	out->i *= scale;
	out->j *= scale;
	out->k *= scale;
}

/* (left is not made from the other two: the weapon in the left hand is a mirror image) */
static bool node_halfway(transform4x3f const &before, transform4x3f const &own, transform4x3f *out)
{
	transform4x3f node;
	if (!direction_halfway(before.forward, own.forward, &node.forward) ||
		!direction_halfway(before.left, own.left, &node.left) || !direction_halfway(before.up, own.up, &node.up))
		return false;
	make_perpendicular(node.forward, &node.up);
	make_perpendicular(node.forward, &node.left);
	make_perpendicular(node.up, &node.left);
	node.scale = (before.scale + own.scale) * 0.5f;
	point_halfway(before.position, own.position, &node.position);
	*out = node;
	return true;
}

static void nodes_halfway(transform4x3f const *before, transform4x3f *nodes, long count)
{
	for (long i = 0; i < count; i++)
		node_halfway(before[i], nodes[i], &nodes[i]);
}

static real distance_squared(point3f const &a, point3f const &b)
{
	real const x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
	return x * x + y * y + z * z;
}

/* ---- before the steps ---- */

static void note_objects(void)
{
	long used = 0;
	g_objects_noted = g_object_headers->high_water_index < (long)k_most_objects ?
		g_object_headers->high_water_index : (long)k_most_objects;
	for (long slot = 0; slot < g_objects_noted; slot++)
	{
		s_object_header_datum const *header = object_header(slot);
		s_object_pose *pose = &g_objects[slot];
		pose->identifier = 0;
		pose->halfway = false;
		if (!header->identifier || !header->object)
			continue;
		s_object_common_datum *object = header->object;
		if (object->node_matrices_size <= 0 || used + object->node_matrices_size > (long)k_pose_bytes)
			continue;
		pose->identifier = header->identifier;
		pose->bytes = object->node_matrices_size;
		pose->at = used;
		pose->position = object->position;
		pose->bounds_center = object->bounds_center;
		pose->world_bounding_sphere_center = object->world_bounding_sphere_center;
		memcpy(g_before + used, object_nodes(object), pose->bytes);
		used += pose->bytes;
	}
}

static void note_weapons(void)
{
	for (long user = 0; user < (long)k_most_users; user++)
		for (long hand = 0; hand < MAXIMUM_FIRST_PERSON_WEAPONS; hand++)
		{
			s_first_person_weapon const *weapon = &first_person_users[user].weapons[hand];
			s_weapon_pose *pose = &g_weapons[user][hand];
			pose->halfway = false;
			pose->weapon_index = weapon->weapon_index;
			pose->node_count = weapon->node_count;
			if (weapon->weapon_index != NONE && weapon->node_count > 0 && weapon->node_count <= MAXIMUM_FIRST_PERSON_NODES)
				memcpy(pose->before, weapon->nodes, weapon->node_count * sizeof(transform4x3f));
		}
}

void port_poses_note(void)
{
	if (port_frame_rate() != 60 || game_mode_uses_network() || !g_object_headers || !g_first_person_users)
	{
		g_noted_at = NONE;
		return;
	}
	note_objects();
	note_weapons();
	g_noted_at = g_game_time_globals->game_time;
}

/* ---- around the drawing ---- */

/* a way no object goes in one step at its speed: it was put there */
static bool was_moved_away(s_object_pose const *pose, s_object_common_datum const *object)
{
	real const step = g_game_time_globals->seconds_per_tick;
	real const most = 1.0f + 2.0f * step * (real)sqrt(dot(object->linear_velocity, object->linear_velocity));
	return distance_squared(((transform4x3f const *)(g_before + pose->at))->position,
		object_nodes((s_object_common_datum *)object)->position) > most * most;
}

static bool is_unfinished(s_object_common_datum const *object)
{
	return (bool)((object->object_flags >> _object_has_deferred_nodes_bit) & 1);
}

/* The game leaves some nodes out of a step, those of a face for one, and finishes them once, when the object is
   first drawn (object_nodes_complete_for_rendering). The turns it stored are the step's, but it has put the
   nodes on the halfway pose. This puts them on the game's own, as that function does. (For a unit that speaks it
   finishes a copy, made anew at each drawing, and leaves the unit's own nodes as they are) */
static void finish_nodes(s_object_common_datum *object)
{
	s_object_definition const *definition =
		(s_object_definition const *)g_tag_instances[object->definition_index & k_tag_index_mask].bytes;
	s_model_tag_view const *model =
		(s_model_tag_view const *)g_tag_instances[definition->model_tag_index & k_tag_index_mask].bytes;
	s_render_model_tag_view const *render_model =
		(s_render_model_tag_view const *)g_tag_instances[model->render_model_index & k_tag_index_mask].bytes;
	rigid_transform_scaled const *turns = (rigid_transform_scaled const *)((byte const *)object + object->orientations_offset);
	transform4x3f *nodes = object_nodes(object);
	long const count = object->orientations_size / (long)sizeof(rigid_transform_scaled);
	for (long node = 1; node < count; node++)
		if (bit_vector_test(model->deferred_node_mask, node))
		{
			s_render_model_node const *own = TABLE_ENTRY(s_render_model_node, render_model->nodes, node);
			matrix4x3_from_orientation(&nodes[node], &turns[node]);
			matrix4x3_concatenate(&nodes[own->parent_node_index], &nodes[node], &nodes[node]);
		}
}

static void objects_begin(void)
{
	long const count = g_object_headers->high_water_index < g_objects_noted ?
		g_object_headers->high_water_index : g_objects_noted;
	for (long slot = 0; slot < count; slot++)
	{
		s_object_header_datum const *header = object_header(slot);
		s_object_pose *pose = &g_objects[slot];
		if (!pose->identifier || header->identifier != pose->identifier || !header->object)
			continue;
		s_object_common_datum *object = header->object;
		if (object->node_matrices_size != pose->bytes || !memcmp(g_before + pose->at, object_nodes(object), pose->bytes) ||
			was_moved_away(pose, object))
			continue;
		memcpy(g_own + pose->at, object_nodes(object), pose->bytes);
		point3f const position = object->position, bounds = object->bounds_center,
			sphere = object->world_bounding_sphere_center;
		nodes_halfway((transform4x3f const *)(g_before + pose->at), object_nodes(object),
			pose->bytes / (long)sizeof(transform4x3f));
		point_halfway(pose->position, position, &object->position);
		point_halfway(pose->bounds_center, bounds, &object->bounds_center);
		point_halfway(pose->world_bounding_sphere_center, sphere, &object->world_bounding_sphere_center);
		pose->position = position;
		pose->bounds_center = bounds;
		pose->world_bounding_sphere_center = sphere;
		memcpy(g_halfway + pose->at, object_nodes(object), pose->bytes);
		pose->unfinished = is_unfinished(object);
		pose->halfway = true;
	}
}

static void objects_end(void)
{
	for (long slot = 0; slot < g_objects_noted; slot++)
	{
		s_object_pose *pose = &g_objects[slot];
		if (!pose->halfway)
			continue;
		s_object_common_datum *object = object_header(slot)->object;
		bool const finished = pose->unfinished && !is_unfinished(object) &&
			memcmp(object_nodes(object), g_halfway + pose->at, pose->bytes) != 0;
		memcpy(object_nodes(object), g_own + pose->at, pose->bytes);
		object->position = pose->position;
		object->bounds_center = pose->bounds_center;
		object->world_bounding_sphere_center = pose->world_bounding_sphere_center;
		if (finished)
			finish_nodes(object);
		pose->halfway = false;
	}
}

static void weapons_begin(void)
{
	for (long user = 0; user < (long)k_most_users; user++)
		for (long hand = 0; hand < MAXIMUM_FIRST_PERSON_WEAPONS; hand++)
		{
			s_first_person_weapon *weapon = &first_person_users[user].weapons[hand];
			s_weapon_pose *pose = &g_weapons[user][hand];
			if (weapon->weapon_index == NONE || weapon->weapon_index != pose->weapon_index ||
				weapon->node_count != pose->node_count || weapon->node_count <= 0 ||
				weapon->node_count > MAXIMUM_FIRST_PERSON_NODES)
				continue;
			memcpy(pose->own, weapon->nodes, weapon->node_count * sizeof(transform4x3f));
			nodes_halfway(pose->before, weapon->nodes, weapon->node_count);
			pose->halfway = true;
		}
}

static void weapons_end(void)
{
	for (long user = 0; user < (long)k_most_users; user++)
		for (long hand = 0; hand < MAXIMUM_FIRST_PERSON_WEAPONS; hand++)
		{
			s_weapon_pose *pose = &g_weapons[user][hand];
			if (pose->halfway)
				memcpy(first_person_users[user].weapons[hand].nodes, pose->own, pose->node_count * sizeof(transform4x3f));
			pose->halfway = false;
		}
}

/* how far the object at the root of the player's unit (a vehicle, or the unit itself) stands from its own place now */
static bool unit_shift(long user, vector3f *shift)
{
	long const player_index = player_get_index(user);
	long object_index = player_index != NONE ? PLAYER_DATUM_AT(player_index)->unit_index : NONE;
	long slot;
	if (object_index == NONE)
		return false;
	for (;;)
	{
		slot = object_index & 0xffff;
		if (slot >= g_objects_noted || !object_header(slot)->object)
			return false;
		if (object_header(slot)->object->parent_index == NONE)
			break;
		object_index = object_header(slot)->object->parent_index;
	}
	if (!g_objects[slot].halfway)
		return false;
	point3f const &shown = object_nodes(object_header(slot)->object)->position;
	point3f const &own = ((transform4x3f const *)(g_own + g_objects[slot].at))->position;
	shift->i = shown.x - own.x;
	shift->j = shown.y - own.y;
	shift->k = shown.z - own.z;
	return true;
}

/* a cut to another place: more than one unit of the world (3 metres) in a picture, or a turn of some 25 degrees */
static bool is_a_cut(s_camera_observer_view const &before, s_camera_observer_view const &own)
{
	return distance_squared(before.position, own.position) > 1.0f || dot(before.forward, own.forward) < 0.9f ||
		dot(before.up, own.up) < 0.9f;
}

/* A camera that is not the player's own is shown as it was a sixtieth of a second before, when the world shown was the
   world's. Most move with every picture: that is the last picture's. Some move with the steps, and stood still
   in the last picture: theirs is halfway */
static void camera_before(s_camera_pose const *pose, bool stepped, s_camera_observer_view *view)
{
	s_camera_observer_view const own = *view;
	*view = pose->last;
	if (!stepped || !pose->stood)
		return;
	point_halfway(pose->last.position, own.position, &view->position);
	direction_halfway(pose->last.forward, own.forward, &view->forward);
	direction_halfway(pose->last.up, own.up, &view->up);
	make_perpendicular(view->forward, &view->up);
	view->vertical_field_of_view = (pose->last.vertical_field_of_view + own.vertical_field_of_view) * 0.5f;
}

/* the place a camera shows: where it is and looks */
static bool is_the_same_place(s_camera_observer_view const &a, s_camera_observer_view const &b)
{
	return !memcmp(&a.position, &b.position, sizeof(a.position)) && !memcmp(&a.forward, &b.forward, sizeof(a.forward));
}

/* The player's camera looks where the controls turned it with this picture. Its place goes with the world's steps, and by
   a little with the look too: the eyes are not where the head turns. So the place alone is halfway */
static void own_camera_before(s_camera_pose const *pose, bool stepped, s_camera_observer_view *view)
{
	if (stepped && distance_squared(pose->last.position, pose->own.position) <= 1.0f)
		point_halfway(pose->last.position, pose->own.position, &view->position);
}

static void cameras_begin(bool stepped)
{
	for (long user = 0; user < (long)k_most_users; user++)
	{
		s_camera_pose *pose = &g_cameras[user];
		s_camera_observer_view *view = &g_camera_observer_cameras[user].view;
		long const type = camera_get_view_type(user);
		bool const follows = pose->known && pose->type == type;
		pose->own = *view;
		if (type == _camera_view_first_person)
			own_camera_before(pose, stepped && follows, view);
		else if (type == _camera_view_following)
		{
			/* it stands around the unit, on the side the look gives: it goes the way the unit goes */
			vector3f shift;
			if (stepped && unit_shift(user, &shift))
			{
				view->position.x += shift.i;
				view->position.y += shift.j;
				view->position.z += shift.k;
			}
		}
		else if (follows && !is_a_cut(pose->last, pose->own))
			camera_before(pose, stepped, view);
		pose->stood = follows && is_the_same_place(pose->last, pose->own);
		pose->last = pose->own;
		pose->type = type;
		pose->known = true;
	}
}

static void cameras_end(void)
{
	for (long user = 0; user < (long)k_most_users; user++)
		if (g_cameras[user].known)
			g_camera_observer_cameras[user].view = g_cameras[user].own;
}

void port_poses_begin(void)
{
	if (g_noted_at == NONE)
		return;
	bool const stepped = g_game_time_globals->game_time == g_noted_at + 1;
	if (stepped)
	{
		objects_begin();
		weapons_begin();
	}
	cameras_begin(stepped);
	port_fades_begin(stepped);
}

void port_poses_end(void)
{
	if (g_noted_at == NONE)
		return;
	cameras_end();
	weapons_end();
	objects_end();
	port_fades_end();
	g_noted_at = NONE; /* (a picture without a turn of the world notes nothing) */
}
