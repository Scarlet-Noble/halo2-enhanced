/* port/graphics/graphics_view.c: the player's field of view: whether it can be chosen, its degrees, and the file that
   keeps them from game to game, field_of_view.txt in the port's data folder.
   HALO2_PORT_FIELD_OF_VIEW=70 to 110 offers the choice and is the value without the file. */

#include <string.h>
#include <stdio.h>
#include <stdlib.h>

#include "graphics_core.h"

int port_own_file(char *out, size_t room, char const *name);
int port_file_replace(char const *written, char const *path);

enum { PORT_VIEW_LEAST = 70, PORT_VIEW_MOST = 110, PORT_VIEW_STEP = 5 };

static int port_view_now = -1;           /* -1: not read yet; 0: no choice */

static int port_view_within(int degrees)
{
	return degrees < PORT_VIEW_LEAST ? PORT_VIEW_LEAST : degrees > PORT_VIEW_MOST ? PORT_VIEW_MOST : degrees;
}

/* the degrees, 70 the console's; 0 where the player has no choice */
int port_view_degrees(void)
{
	if (port_view_now < 0)
	{
		char const *v = getenv("HALO2_PORT_FIELD_OF_VIEW");
		char path[1024];
		char line[32], *end;
		FILE *file;
		char const *offered = getenv("HALO2_PORT_FOV_SLIDER");
		port_view_now = v && atoi(v) > 0 && !(offered && !strcmp(offered, "0")) ? port_view_within(atoi(v)) : 0;
		if (port_view_now && port_own_file(path, sizeof(path), "field_of_view.txt") && (file = fopen(path, "r")) != NULL)
		{
			/* (no fscanf: the host layer for Windows has none) */
			if (fgets(line, sizeof(line), file))
			{
				long const kept = strtol(line, &end, 10);
				if (end != line)
					port_view_now = port_view_within((int)kept);
			}
			fclose(file);
		}
	}
	return port_view_now;
}

/* a step wider (1) or narrower (-1); around: from the widest on to the first. Kept at once */
/* HALO2_PORT_GUN_FIELD_OF_VIEW=50 to 110, the width the gun and arms are drawn at, the console's 70 without it; "same":
   as wide as the view */
int port_gun_view_degrees(void)
{
	static int now = -1;
	if (now < 0)
	{
		char const *v = getenv("HALO2_PORT_GUN_FIELD_OF_VIEW");
		int const degrees = v ? atoi(v) : 0;
		now = v && !strcmp(v, "same") ? 0 : degrees <= 0 ? 70 : degrees < 50 ? 50 : degrees > 110 ? 110 : degrees;
	}
	return now;
}

void port_view_step(int way, int around)
{
	int const before = port_view_degrees();
	char path[1024], written[1040];
	FILE *file;
	if (!before)
		return;
	port_view_now = around && before + way * PORT_VIEW_STEP > PORT_VIEW_MOST ? PORT_VIEW_LEAST :
		port_view_within(before + way * PORT_VIEW_STEP);
	if (port_view_now == before || !port_own_file(path, sizeof(path), "field_of_view.txt"))
		return;
	snprintf(written, sizeof(written), "%s.new", path);
	if ((file = fopen(written, "w")) != NULL)
	{
		int const good = fprintf(file, "%d\n", port_view_now) > 0;
		if (fclose(file) == 0 && good)
			port_file_replace(written, path);
	}
}

/* tag_changes.cpp */
int __cdecl port_muzzle_light_wanted(void)
{
	char const *value = getenv("HALO2_PORT_MUZZLE_LIGHT");
	return value && !strcmp(value, "1");
}

/* How many times as far objects are seen */
int __cdecl port_draw_distance_wanted(void)
{
	char const *value = getenv("HALO2_PORT_DRAW_DISTANCE");
	int const times = value ? atoi(value) : 1;
	return times < 1 ? 1 : times > 8 ? 8 : times;
}

/* Leaning with the D-pad (lean.cpp) */
int __cdecl port_lean_wanted(void)
{
	char const *value = getenv("HALO2_PORT_LEAN");
	return value && !strcmp(value, "1");
}

/* The battle rifle of single shots */
int __cdecl port_rifle_wanted(void)
{
	char const *value = getenv("HALO2_PORT_RIFLE");
	return value && !strcmp(value, "single");
}

/* The earlier Master Chiefs (chief_models.cpp): HALO2_PORT_CHIEF names one, whose pack, made by
   port/tools/chief_models.py, is on the drive m:. Writes the pack's path and tells whether one is wanted. */
int __cdecl port_chief_pack_path(char *to, int size)
{
	char const *chief = getenv("HALO2_PORT_CHIEF");
	if (!chief || (strcmp(chief, "2003") && strcmp(chief, "markv")))
		return 0;
	snprintf(to, (size_t)size, "m:\\chief%s.h2lm", chief);
	return 1;
}

void __cdecl port_tag_note(char const *what, char const *name)
{
	fprintf(stderr, "tags: %s %s\n", what, name);
}
