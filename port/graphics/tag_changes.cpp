/* Changes to the loaded map's tags, made in memory once a map's tags have arrived: longer draw distances
   (HALO2_PORT_DRAW_DISTANCE), and lights for gunfire, plasma in flight and Cairo's turning lamps (HALO2_PORT_MUZZLE_LIGHT).
   The map files are not changed, and without the two settings nothing is, but for the bolts' lights' tags.

   This file uses the game's build flags. */

#include "effects.h"
#include "render_pass_states.h"
#include "base_definitions.h"
#include <xtl.h>
#include <string.h>
#include "globals.h"
#include "map_tags_and_load_progress.h"
#include "cache_file_slots.h"
#include "cache_file_record.h"
#include "cache_file_reads.h"
#include "files.h"
#include "async.h"
#include "async_file_tasks.h"

/* The host's text does not reach the game, so it has numbers only */
extern "C" int __cdecl port_muzzle_light_wanted(void);
extern "C" int __cdecl port_draw_distance_wanted(void);
extern "C" void __cdecl port_tag_note(char const *what, char const *name);

namespace
{
byte *tag_bytes(long index, dword group)
{
	if (index < 0 || index >= cache_file_globals.tags->instance_count || g_tag_instances[index].group_tag != group)
		return NULL;
	return (byte *)g_tag_instances[index].bytes;
}

template <typename T> T &at(byte *base, long offset)
{
	return *(T *)(base + offset);
}

/* the tags' names from the map file, one after another; NULL without them */
enum { k_most_names = 0xa0000 };
char g_tag_names[k_most_names];
char *tag_names_read(dword *size)
{
	enum { k_names_at = 0x2c4, k_names_size = 0x2c8 };
	char path[128];
	dword header[(k_names_size + 4) / 4];
	DWORD got = 0;
	char *names = NULL;
	long const length = strlen(cache_file_globals.header.name);
	if (length >= 64)
		return NULL;
	memcpy(path, "d:\\maps\\", 8);
	memcpy(path + 8, cache_file_globals.header.name, length);
	memcpy(path + 8 + length, ".map", 5);
	HANDLE file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return NULL;
	if (ReadFile(file, header, sizeof(header), &got, NULL) && got == sizeof(header))
	{
		*size = header[k_names_size / 4];
		if (*size && *size <= k_most_names &&
			SetFilePointer(file, header[k_names_at / 4], NULL, FILE_BEGIN) == header[k_names_at / 4] &&
			ReadFile(file, g_tag_names, *size, &got, NULL) && got == *size && !g_tag_names[*size - 1])
			names = g_tag_names;
	}
	CloseHandle(file);
	return names;
}

/* Plasma in flight lights what it passes. The game gives a light to a plasma pistol's charged
   shot and to a grenade alone, so each other bolt gets one more attachment: a light made here after one of the map's own.
   The tags are known by their names, which the map file has and the loaded map does not. The new lights' tags stand after
   the map's in a longer copy of the table. They stand there with the setting off too, for a checkpoint may name them. */
struct s_bolt_light
{
	char const *name;             /* the end of the tag's */
	real reach, colour[3];
	dword group;                  /* 0: a projectile. An effect gets the light as a part of its first event */
	char const *marker;           /* where on the model; NULL: at its own place */
	long function;                /* the object's value that it burns with; 0: always */
	dword flags;                  /* 0: a bolt's */
	real scale;                   /* 0: a bolt's */
	real angle;                   /* of a beam, in radians; 0: it shines all round */
	real duration;                /* in seconds; of an effect's light */
};
enum
{
	/* no shadow map, never inside a wall, and not one of the three lights at a time */
	k_glow_flags = 0x8 | 0x8000 | 0x100000,
	k_glow_casts_none = 0x10000 | 0x20000,           /* neither from the level nor from objects: stencil_shadows.cpp */
	k_turning_beam_flags = 0x103008,                 /* (k_turning_lamp_lit_flags in stencil_shadows.cpp) */
	/* the game's own names for values of an object, the same in every map */
	k_function_alive = 0x0500055b,
	k_function_shield = 0x0f000559,
	k_function_shield_damage = 0x15000557,
	k_function_turned_on = 0x09000568,
	k_function_power = 0x05000081
};
#define k_level_lamp_name "\\the level's own lamp"
s_bolt_light const g_bolt_lights[] =
{
	{ "\\plasma_rifle_bolt", 0.54f, { 0.25f, 0.62f, 1.0f } },
	{ "\\plasma_pistol_bolt", 0.48f, { 0.25f, 1.0f, 0.35f } },
	{ "\\brute_plasma_rifle_bolt", 0.54f, { 1.0f, 0.32f, 0.26f } },
	{ "\\plasma_cannon_bolt", 0.78f, { 0.25f, 0.85f, 1.0f } },
	{ "\\ghost_bolt", 0.60f, { 0.42f, 0.62f, 1.0f } },
	{ "\\banshee_bolt", 0.60f, { 0.42f, 0.62f, 1.0f } },
	{ "\\wraith_minigun_bolt", 0.60f, { 0.42f, 0.62f, 1.0f } },
	{ "\\plasma_turret_bolt", 0.72f, { 1.0f, 0.4f, 0.88f } },
	{ "\\phantom_turret", 0.72f, { 1.0f, 0.4f, 0.88f } },
	{ "\\flak_bolt", 1.3f, { 0.4f, 0.98f, 0.5f } },
	{ "\\flak_projectile", 1.5f, { 0.4f, 0.98f, 0.5f } },           /* the fuel rod */
	{ "\\scarab_main_gun_beam", 4.0f, { 0.45f, 1.0f, 0.6f } },     /* (no further: all the level near it casts) */
	{ "\\cov_watchtower_pod", 4.0f, { 0.31f, 0.75f, 0.96f }, 'mach', "lift_up", 0, k_glow_flags, 1.1f }, /* it floats on a glowing lift */
	/* What glows and lit nothing. (New ones at the end alone: a checkpoint names a light by its place here) */
	{ "\\cov_watchtower_base", 4.5f, { 0.31f, 0.75f, 0.96f }, 'mach', "antigrav_beam", k_function_power, k_glow_flags | k_glow_casts_none, 1.6f },
	{ "\\light_red_rotate", 6.0f, { 1.0f, 0.06f, 0.04f }, 'scen', "light1", 0, k_turning_beam_flags, 1.3f, 1.7f }, /* the lamps that turn on Cairo */
	{ "\\light_red_rotate", 6.0f, { 1.0f, 0.06f, 0.04f }, 'scen', "light2", 0, k_turning_beam_flags, 1.3f, 1.7f },
	{ "\\light_red_rotate_klaxon", 6.0f, { 1.0f, 0.06f, 0.04f }, 'scen', "light1", 0, k_turning_beam_flags, 1.3f, 1.7f },
	{ "\\light_red_rotate_klaxon", 6.0f, { 1.0f, 0.06f, 0.04f }, 'scen', "light2", 0, k_turning_beam_flags, 1.3f, 1.7f },
	{ "\\energy_blade", 1.8f, { 0.80f, 0.94f, 1.0f }, 'weap', "flare", k_function_turned_on, k_glow_flags | 0x40, 0.375f }, /* others see it */
	{ "\\energy_blade", 1.8f, { 0.80f, 0.94f, 1.0f }, 'weap', "flare", k_function_turned_on, k_glow_flags | 0x20, 0.35f }, /* who holds it */
	/* (a rifle's hit is 0.05 of this value, and the armor glows brightly from there on) */
	{ "\\elite", 1.5f, { 0.45f, 0.70f, 1.0f }, 'bipd', "body", k_function_shield_damage, k_glow_flags | k_glow_casts_none, 3.5f },
	{ "\\dervish", 1.5f, { 0.45f, 0.70f, 1.0f }, 'bipd', "body", k_function_shield_damage, k_glow_flags | k_glow_casts_none, 3.5f },
	/* (dark: its weapon lights it. The row stays, as a checkpoint names a light by its place) */
	{ "\\grunt", 0.1f, { 0.0f, 0.0f, 0.0f }, 'bipd', "body", k_function_alive, k_glow_flags | k_glow_casts_none, 0.0f },
	{ "\\jackal", 1.0f, { 0.35f, 1.0f, 0.85f }, 'bipd', "shield_light", k_function_shield, k_glow_flags | k_glow_casts_none, 0.9f },
	/* the burst of a shield: a part of its effect */
	{ "\\elite_shield_depletion", 3.4f, { 0.86f, 0.94f, 1.0f }, 'effe', NULL, 0, k_glow_flags, 1.3f, 0.0f, 0.35f },
	{ "\\characters\\jackal\\shield_depletion", 1.8f, { 0.60f, 1.0f, 0.75f }, 'effe', NULL, 0, k_glow_flags | k_glow_casts_none, 1.4f, 0.0f, 0.25f },
	{ "\\heretic_shield_depletion", 3.4f, { 0.84f, 0.70f, 1.0f }, 'effe', NULL, 0, k_glow_flags, 1.3f, 0.0f, 0.35f },
	/* the lamps of the level itself (level_lamps_gather, stencil_shadow_objects.cpp): it hangs on nothing */
	{ k_level_lamp_name, 1.0f, { 1.0f, 1.0f, 1.0f }, 'ligh', NULL, 0, k_glow_flags, 1.0f },
	/* fires that burn in a level: these are scenery (light_is_a_fire: from the first to the last of them) */
	{ "\\fire_basic_large", 5.0f, { 1.0f, 0.50f, 0.17f }, 'scen', NULL, 0, k_glow_flags | k_glow_casts_none, 1.1f },
	{ "\\fire_basic_smoky_large", 5.0f, { 1.0f, 0.50f, 0.17f }, 'scen', NULL, 0, k_glow_flags | k_glow_casts_none, 1.0f },
	{ "\\fire_basic_medium", 3.6f, { 1.0f, 0.50f, 0.17f }, 'scen', NULL, 0, k_glow_flags | k_glow_casts_none, 0.95f },
	{ "\\fire_basic_smoky_medium", 3.6f, { 1.0f, 0.50f, 0.17f }, 'scen', NULL, 0, k_glow_flags | k_glow_casts_none, 0.85f },
	{ "\\fire_basic_small", 2.4f, { 1.0f, 0.50f, 0.17f }, 'scen', NULL, 0, k_glow_flags | k_glow_casts_none, 0.8f },
	{ "\\pelican_crash_fire", 5.0f, { 1.0f, 0.50f, 0.17f }, 'scen', NULL, 0, k_glow_flags | k_glow_casts_none, 1.1f },
	/* (after the fires: k_lights_after_fires counts them) */
	/* The machine gun of the Scorpion. The Warthog's gun and the turret have a light on the weapon, this one has none in any
	   map: each shot's effect gets one, in the colour of theirs. It hangs on the turret, which casts no shadow of it */
	{ "\\scorpion\\secondary_fire_bullet", 3.5f, { 0.976f, 0.796f, 0.467f }, 'effe', NULL, 0, k_glow_flags, 1.0f, 0.0f, 0.08f },
};
enum { k_fire_lights = 6, k_lights_after_fires = 1 };
enum { k_bolt_lights = sizeof(g_bolt_lights) / sizeof(g_bolt_lights[0]), k_light_tag_size = 228, k_most_tags = 0x4000,
	k_most_bolt_attachments = 8, k_attachments = 0x94, k_attachment_size = 0x18,
	/* no shadow map, no shadow of the bolt itself, never inside a wall, and not one of the three lights at a time */
	k_bolt_light_flags = 0x8 | 0x1000 | 0x8000 | 0x100000 | k_glow_casts_none };
s_tag_instance g_longer_tags[k_most_tags];
byte g_bolt_light_tags[k_bolt_lights][k_light_tag_size];
byte g_bolt_attachments[k_bolt_lights][k_most_bolt_attachments * k_attachment_size];

/* The names of markers, which the map file has too. The game knows one by its place among them with its length above */
void marker_names_read(long markers[k_bolt_lights])
{
	enum { k_strings_size = 0x168, k_strings_at = 0x170 };
	char path[128];
	dword header[(k_strings_at + 4) / 4];
	DWORD got = 0;
	long const length = strlen(cache_file_globals.header.name);
	for (long n = 0; n < k_bolt_lights; n++)
		markers[n] = NONE;
	if (length >= 64)
		return;
	memcpy(path, "d:\\maps\\", 8);
	memcpy(path + 8, cache_file_globals.header.name, length);
	memcpy(path + 8 + length, ".map", 5);
	HANDLE file = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
	if (file == INVALID_HANDLE_VALUE)
		return;
	if (ReadFile(file, header, sizeof(header), &got, NULL) && got == sizeof(header))
	{
		dword const size = header[k_strings_size / 4];
		if (size && size <= k_most_names &&
			SetFilePointer(file, header[k_strings_at / 4], NULL, FILE_BEGIN) == header[k_strings_at / 4] &&
			ReadFile(file, g_tag_names, size, &got, NULL) && got == size && !g_tag_names[size - 1])
		{
			long place = 0;
			for (char const *name = g_tag_names; name < g_tag_names + size; name += strlen(name) + 1, place++)
				for (long n = 0; n < k_bolt_lights; n++)
					if (g_bolt_lights[n].marker && markers[n] == NONE && !strcmp(name, g_bolt_lights[n].marker))
						markers[n] = ((long)strlen(name) << 24) | place;
		}
	}
	CloseHandle(file);
}

/* Which materials of the level are lamps. A material that gives light says so (level_lamp_colour, stencil_shadows.cpp), but
   doors, panels and glass do that too: the name tells them apart */
dword g_lamp_shaders[k_most_tags / 32];
/* What glows in a small part of its picture, whose colour the picture or the material has: the light is told here. A door
   that opens is an object, and has the colour of its state */
struct s_panel_light
{
	char const *name;
	real colour[3], most;         /* the largest that its glowing part is taken for */
};
s_panel_light const g_panel_lights[] =
{
	{ "door_mech_small", { 1.0f, 0.10f, 0.06f }, 0.12f },
	{ "doors_large_poop", { 1.0f, 0.10f, 0.06f }, 0.12f },
	{ "panel_tech_rack", { 0.30f, 0.45f, 1.0f }, 0.16f },
	{ "gunrack_interior", { 0.80f, 0.84f, 1.0f }, 0.08f },
	{ "panel_wide_curcuitglow", { 0.20f, 0.85f, 0.95f }, 0.25f },
	{ "nm_lightbox", { 0.90f, 0.92f, 1.0f }, 0.4f },
	{ "panel_railing", { 0.80f, 0.89f, 0.98f }, 0.05f },
	{ "panel_railing_rust", { 0.80f, 0.89f, 0.98f }, 0.05f },
	{ "panel_pipe_illum", { 0.65f, 0.83f, 0.90f }, 0.1f },
	{ "striplight_a", { 0.80f, 0.75f, 1.0f }, 0.4f },
	{ "ss_door_int_mech_small", { 0.0f, 0.0f, 0.0f }, 0.0f },
	{ "ss_door_int_mech_large", { 0.0f, 0.0f, 0.0f }, 0.0f },
	{ "ss_door_int_hab_large", { 0.0f, 0.0f, 0.0f }, 0.0f },
	{ "ss_gun_rack_slim", { 1.0f, 0.08f, 0.05f }, 0.0f },
	{ "ss_elevator_gunchamber", { 0.88f, 0.93f, 1.0f }, 0.0f },
	{ "ss_elevator_vehicle", { 0.88f, 0.93f, 1.0f }, 0.0f },
	{ "ss_elevator_armory", { 0.88f, 0.93f, 1.0f }, 0.0f },
};
enum { k_panel_lights = sizeof(g_panel_lights) / sizeof(g_panel_lights[0]) };
byte g_panel_of_tag[k_most_tags];    /* its place there and one, or 0 */
byte panel_of_name(char const *name)
{
	char const *last = strrchr(name, '\\');
	last = last ? last + 1 : name;
	for (long k = 0; k < k_panel_lights; k++)
		if (!strcmp(last, g_panel_lights[k].name))
			return (byte)(k + 1);
	return 0;
}
bool tag_name_is_lamp(char const *name)
{
	static char const *const yes[] = { "light", "fluor", "flour", "halogen" };
	static char const *const no[] = { "volume", "pool", "invis", "unlit", "blackout", "dashlight", "headlight", "flash", "sunlight" };
	char const *last = strrchr(name, '\\');
	last = last ? last + 1 : name;
	for (long k = 0; k < (long)(sizeof(no) / sizeof(no[0])); k++)
		if (strstr(last, no[k]))
			return false;
	for (long k = 0; k < (long)(sizeof(yes) / sizeof(yes[0])); k++)
		if (strstr(last, yes[k]))
			return true;
	return false;
}
}

/* (stencil_shadows.cpp and stencil_shadow_objects.cpp ask) */
bool level_shader_is_lamp(long tag_index)
{
	long const i = tag_index & 0xffff;
	return i < k_most_tags && (g_lamp_shaders[i >> 5] >> (i & 31)) & 1;
}
/* Such a panel's light, NULL for none. COLOUR gets three parts; the result is the largest that it is taken for, 0 for a
   door, below 0 for what is no panel */
real level_panel_light(long tag_index, real colour[3])
{
	long const i = tag_index & 0xffff;
	if (i >= k_most_tags || !g_panel_of_tag[i])
		return -1.0f;
	memcpy(colour, g_panel_lights[g_panel_of_tag[i] - 1].colour, 3 * sizeof(real));
	return g_panel_lights[g_panel_of_tag[i] - 1].most;
}
/* Whether a light is a fire's (stencil_shadow_objects.cpp makes it flicker) */
bool light_is_a_fire(long tag_index)
{
	if (g_tag_instances != g_longer_tags || !cache_file_globals.tags)
		return false;
	long const n = (tag_index & 0xffff) - cache_file_globals.tags->instance_count;
	long const end = k_bolt_lights - k_lights_after_fires;
	return n >= end - k_fire_lights && n < end;
}
/* The same for one beam of a lamp that turns: the light that the alarms of Cairo Station have */
long level_beam_tag()
{
	if (!port_muzzle_light_wanted() || g_tag_instances != g_longer_tags || !cache_file_globals.tags)
		return NONE;
	for (long n = 0; n < k_bolt_lights; n++)
		if (!strcmp(g_bolt_lights[n].name, "\\light_red_rotate"))
			return g_longer_tags[cache_file_globals.tags->instance_count + n].datum_index;
	return NONE;
}
/* The tag of such a lamp's light, NONE without one */
long level_lamp_tag()
{
	if (!port_muzzle_light_wanted() || g_tag_instances != g_longer_tags || !cache_file_globals.tags)
		return NONE;
	for (long n = 0; n < k_bolt_lights; n++)
		if (!strcmp(g_bolt_lights[n].name, k_level_lamp_name))
			return g_longer_tags[cache_file_globals.tags->instance_count + n].datum_index;
	return NONE;
}

namespace
{
enum { k_most_effect_parts = 8 };
s_effect_part g_burst_parts[k_bolt_lights][k_most_effect_parts];
void bolt_lights_apply()
{
	if (!cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags ||
		g_tag_instances != (s_tag_instance *)cache_file_globals.tags->instances)
		return;
	long const count = cache_file_globals.tags->instance_count;
	if (count + k_bolt_lights > k_most_tags)
		return;
	/* a light of the map's that shines all round, for all that is not set below */
	byte *like = NULL;
	for (long i = 0; i < count && !like; i++)
	{
		byte *light = tag_bytes(i, 'ligh');
		if (light && at<short>(light, 4) == 0 && at<long>(light, 0x7c) == NONE)
			like = light;
	}
	/* (and for the beams one of the game's own, as the flashlight: the light goes through its round picture) */
	byte *beam = NULL;
	for (long i = 0; i < count && !beam; i++)
	{
		byte *light = tag_bytes(i, 'ligh');
		if (light && at<short>(light, 4) == 2 && at<long>(light, 0x7c) != NONE &&
			(at<dword>(light, 0) & 0x201000) == 0x201000)
			beam = light;
	}
	if (!like)
		return;
	memcpy(g_longer_tags, g_tag_instances, count * sizeof(s_tag_instance));
	memset(g_lamp_shaders, 0, sizeof(g_lamp_shaders));
	memset(g_panel_of_tag, 0, sizeof(g_panel_of_tag));
	for (long n = 0; n < k_bolt_lights; n++)
	{
		byte *light = g_bolt_light_tags[n];
		memcpy(light, like, k_light_tag_size);
		at<dword>(light, 0) = k_bolt_light_flags;
		at<real>(light, 8) = at<real>(light, 0xc) = 1.0f;
		at<real>(light, 0x18) = at<real>(light, 0x1c) = g_bolt_lights[n].reach;
		for (long k = 0; k < 3; k++)
			at<real>(light, 0x40 + 4 * k) = at<real>(light, 0x4c + 4 * k) = at<real>(light, 0x58 + 4 * k) =
				at<real>(light, 0x64 + 4 * k) = g_bolt_lights[n].colour[k];
		at<real>(light, 0x70) = at<real>(light, 0x74) = 1.4f;
		s_bolt_light const &wanted = g_bolt_lights[n];
		if (wanted.flags)
			at<dword>(light, 0) = wanted.flags;
		if (wanted.scale > 0.0f || wanted.group)             /* (0 is dark for all but a bolt) */
			at<real>(light, 0x70) = at<real>(light, 0x74) = wanted.scale;
		if (wanted.group)
		{
			at<long>(light, 0x94) = NONE;                 /* no flare, no drawn beam, no kind of game, no pulse */
			at<real>(light, 0x98) = 0.0f;
			at<long>(light, 0xa0) = NONE;
			at<short>(light, 0xa4) = 0;
			at<real>(light, 0xb0) = wanted.duration;
			/* (a shot's goes out evenly. The light that this one is made after has another curve in each map) */
			if (wanted.duration > 0.0f && wanted.duration < 0.1f)
				at<short>(light, 0xb6) = 0;
			memset(light + 0xc0, 0, 0xdc - 0xc0);
			/* (dark where the value is none, and at the end of its time) */
			if (wanted.function || wanted.duration > 0.0f)
				for (long k = 0; k < 3; k++)
					at<real>(light, 0x40 + 4 * k) = at<real>(light, 0x58 + 4 * k) = 0.0f;
		}
		if (wanted.angle > 0.0f)
		{
			at<short>(light, 4) = 2;
			if (beam)
				memcpy(light + 0x78, beam + 0x78, 0x90 - 0x78);
			at<real>(light, 0x20) = 0.1f;
			at<real>(light, 0x24) = 1.0f;
			at<real>(light, 0x28) = wanted.angle;
			at<real>(light, 0x2c) = 0.4f * wanted.reach;       /* (whole up to here, then less and less) */
			at<real>(light, 0x30) = wanted.reach;
		}
		for (long k = 0; k < 3; k++)
			at<short>(light, 0xb8 + 2 * k) = 1;
		s_tag_instance *tag = &g_longer_tags[count + n];
		tag->group_tag = 'ligh';
		tag->datum_index = g_tag_instances[0].datum_index + (count + n) * 0x10001;
		tag->bytes = light;
	}
	g_tag_instances = g_longer_tags;
	if (!port_muzzle_light_wanted())
		return;
	static long markers[k_bolt_lights];
	marker_names_read(markers);
	dword size = 0;
	char *names = tag_names_read(&size);
	if (!names)
	{
		port_tag_note("no names of tags in", cache_file_globals.header.name);
		return;
	}
	char const *name = names;
	for (long i = 0; i < count && name < names + size; i++, name += strlen(name) + 1)
	{
		long const length = strlen(name);
		if (i < k_most_tags && tag_name_is_lamp(name))
			g_lamp_shaders[i >> 5] |= 1u << (i & 31);
		if (i < k_most_tags)
			g_panel_of_tag[i] = panel_of_name(name);
		for (long n = 0; n < k_bolt_lights; n++)
		{
			s_bolt_light const &wanted = g_bolt_lights[n];
			long const part = strlen(wanted.name);
			if (length < part || strcmp(name + length - part, wanted.name))
				continue;
			/* (attachments stand in the same place in every kind of object) */
			byte *object = tag_bytes(i, wanted.group ? wanted.group : 'proj');
			if (!object || (wanted.marker && markers[n] == NONE))
				continue;
			if (wanted.group == 'effe')
			{
				s_effect_definition *effect = (s_effect_definition *)object;
				if (effect->event_count < 1 || effect->location_count < 1 || effect->events[0].part_count < 0 ||
					effect->events[0].part_count >= k_most_effect_parts)
					continue;
				s_effect_event *event = &effect->events[0];
				s_effect_part *parts = g_burst_parts[n];
				memcpy(parts, event->parts, event->part_count * sizeof(s_effect_part));
				s_effect_part *burst = &parts[event->part_count];
				memset(burst, 0, sizeof(*burst));
				burst->base_group_tag = burst->group_tag = 'ligh';
				burst->tag_index = g_longer_tags[count + n].datum_index;
				event->parts = parts;
				event->part_count++;
				port_tag_note(wanted.name, "gives light");
				continue;
			}
			long const had = at<long>(object, k_attachments);
			if (had < 0 || had >= k_most_bolt_attachments)
				continue;
			byte *entries = g_bolt_attachments[n];
			memcpy(entries, at<byte *>(object, k_attachments + 4), had * k_attachment_size);
			memset(entries + had * k_attachment_size, 0, k_attachment_size);
			at<dword>(entries + had * k_attachment_size, 0) = 'ligh';
			at<long>(entries + had * k_attachment_size, 4) = g_longer_tags[count + n].datum_index;
			if (wanted.marker)
				at<long>(entries + had * k_attachment_size, 8) = markers[n];
			at<long>(entries + had * k_attachment_size, 0x10) = wanted.function;
			at<byte *>(object, k_attachments + 4) = entries;
			at<long>(object, k_attachments) = had + 1;
			port_tag_note(wanted.name, wanted.group ? "lights what is around it" : "lights its way");
		}
	}
}

/* The map's own lights, changed. Gunfire, grenades and explosions: their lights are picked by their tags' names, and each
   reaches further by the factor of its sort, has its own colour as the second one too, which shines on metal, and begins
   to fade further from the camera. The red lamps that turn on the walls of Cairo Station, a beam that lights little and
   casts no shadow: it reaches further and casts one, but for the lamp's own (stencil_shadows.cpp) */
enum { k_turning_lamp_flags = 0x20020a, k_flash_fade = 1 };
static real const k_flash_reach = 1.75f, k_blast_reach = 1.5f;

/* how much further the light of this name reaches, 0 for one that stays */
real reach_factor(char const *name)
{
	long const length = strlen(name);
	/* the lights of cutscenes and of the levels themselves are as their makers set them */
	if (strstr(name, "cinematics\\") || strstr(name, "scenarios\\"))
		return 0.0f;
	if (strstr(name, "muzzle") || strstr(name, "charged_bolt") || strstr(name, "overcharge") ||
		(length > 5 && !strcmp(name + length - 5, "_fire")) || (length > 7 && !strcmp(name + length - 7, "\\firing")))
		return k_flash_reach;
	if (strstr(name, "explosion") || strstr(name, "\\grenade\\"))
		return k_blast_reach;
	return 0.0f;
}

bool near_to(byte const *value, real wanted)
{
	real const off = *(real const *)value - wanted;
	return off < 0.002f && off > -0.002f;
}

char g_lit_map[32];

void map_lights_apply()
{
	static long wanted = NONE;
	if (wanted == NONE)
		wanted = port_muzzle_light_wanted();
	if (!wanted || !cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags)
		return;
	static dword done_tags;
	static long done_count;
	if (done_tags == (dword)(long)g_tag_instances[0].bytes && done_count == cache_file_globals.tags->instance_count &&
		!strncmp(g_lit_map, cache_file_globals.header.name, sizeof(g_lit_map)))
		return;
	done_tags = (dword)(long)g_tag_instances[0].bytes;
	done_count = cache_file_globals.tags->instance_count;
	strncpy(g_lit_map, cache_file_globals.header.name, sizeof(g_lit_map));
	for (long i = 0; i < done_count; i++)
	{
		byte *light = tag_bytes(i, 'ligh');
		if (light && at<dword>(light, 0) == k_turning_lamp_flags && near_to(light + 0x64, 1.0f) && near_to(light + 0x68, 0.0f))
		{
			at<dword>(light, 0) = k_turning_lamp_flags | 0x1000 | 0x2000 | 0x100000;
			at<real>(light, 0x18) = at<real>(light, 0x1c) = 2.0f * at<real>(light, 0x1c);
			at<real>(light, 0x74) = 1.6f;
			port_tag_note("a turning lamp lights further in", g_lit_map);
		}
	}
	dword size = 0;
	char *names = tag_names_read(&size);
	if (!names)
	{
		port_tag_note("no names of tags in", g_lit_map);
		return;
	}
	char const *name = names;
	long changed = 0;
	for (long i = 0; i < done_count && name < names + size; i++, name += strlen(name) + 1)
	{
		byte *light = tag_bytes(i, 'ligh');
		/* (lights that shine all round, with a reach) */
		if (!light || at<short>(light, 4) != 0 || !(at<real>(light, 0x18) > 0.0f))
			continue;
		real const factor = reach_factor(name);
		if (factor == 0.0f)
			continue;
		at<real>(light, 0x1c) = at<real>(light, 0x18) = at<real>(light, 0x18) * factor;
		for (long k = 0; k < 3; k++)
		{
			at<real>(light, 0x40 + 4 * k) = at<real>(light, 0x58 + 4 * k);
			at<real>(light, 0x4c + 4 * k) = at<real>(light, 0x64 + 4 * k);
		}
		at<dword>(light, 0) &= ~2u; /* it has a second colour */
		if (strstr(name, "\\covenant_carbine\\"))   /* (0.8 in every map: a little brighter) */
			at<real>(light, 0x70) = at<real>(light, 0x74) = 1.0f;
		for (long k = 0; k < 3; k++)
			if (at<short>(light, 0xb8 + 2 * k) > k_flash_fade)
				at<short>(light, 0xb8 + 2 * k) = k_flash_fade;
		changed++;
	}
	if (changed)
		port_tag_note("gunfire lights further in", g_lit_map);
}

/* HALO2_PORT_DRAW_DISTANCE: objects fade out that many times as far away, and keep their finer models and their shadows
   half that many times as far. The distances are in the settings of each model tag (s_model_distance_settings): the end and
   the start of the fade, then five distances of detail, the farthest first. Without an end an object never fades. */
char g_far_map[32];

void draw_distance_apply()
{
	static long times = NONE;
	if (times == NONE)
		times = port_draw_distance_wanted();
	if (times < 2 || !cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags)
		return;
	static dword done_tags;
	static long done_count;
	if (done_tags == (dword)(long)g_tag_instances[0].bytes && done_count == cache_file_globals.tags->instance_count &&
		!strncmp(g_far_map, cache_file_globals.header.name, sizeof(g_far_map)))
		return;
	done_tags = (dword)(long)g_tag_instances[0].bytes;
	done_count = cache_file_globals.tags->instance_count;
	strncpy(g_far_map, cache_file_globals.header.name, sizeof(g_far_map));
	for (long i = 0; i < done_count; i++)
	{
		byte *model = tag_bytes(i, 'hlmt');
		if (!model)
			continue;
		for (long k = 0; k < 2; k++)
			if (at<real>(model, 0x28 + 4 * k) > 0.0f)
				at<real>(model, 0x28 + 4 * k) *= (real)times;
		for (long k = 0; k < 5; k++)
			at<real>(model, 0x34 + 4 * k) *= (real)times * 0.5f;
	}
	port_tag_note("objects are seen from further away in", g_far_map);
}
}

extern "C" char const port_link_replaces_cache_file_queue_location_read = 1;

/* The game's own (src/cache_file_reads.cpp), with the changes made before it: by then a map's tags have arrived. */
long cache_file_queue_location_read(dword location, long size, void *buffer, dword *bytes_read, bool *done,
	long category, long priority)
{
	bolt_lights_apply();
	map_lights_apply();
	draw_distance_apply();

	HANDLE file = g_cache_file_table.files[g_cache_file_table.current].handle;
	/* the top two bits name the file: none, or a map that this one draws on */
	switch (location >> 30)
	{
	case 1 + _map_dependency_main_menu:
		file = g_cache_file_table.files[_cache_file_slot_main_menu].handle;
		break;
	case 1 + _map_dependency_shared:
		file = g_cache_file_table.files[_cache_file_slot_shared].handle;
		break;
	case 1 + _map_dependency_campaign_shared:
		file = g_cache_file_table.files[_cache_file_slot_campaign_shared].handle;
		break;
	}

	s_file_handle handle;

	handle.handle = file;
	return async_read_queue_task(handle, buffer, size, location & 0x3fffffff, category, priority, bytes_read, done);
}
