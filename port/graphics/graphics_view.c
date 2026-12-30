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
		port_view_now = v && atoi(v) > 0 ? port_view_within(atoi(v)) : 0;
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

void __cdecl port_tag_note(char const *what, char const *name)
{
	fprintf(stderr, "tags: %s %s\n", what, name);
}
