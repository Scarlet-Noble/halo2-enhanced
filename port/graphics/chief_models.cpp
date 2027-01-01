/* The Master Chief of an earlier copy of the game in place of the finished one (HALO2_PORT_CHIEF=markv or 2003): the
   body, the arms in first person, and how the armour and the visor shine.

   The port has nothing of those copies. port/tools/chief_models.py makes a pack on the player's own computer, out of the
   player's own copies: geometry blocks in the finished game's form, textures, and for the armour the older reflection's
   pixel program. After a map's tags arrive, the Chief's sections, regions and textures are pointed at the pack: their
   locations are offsets above k_pack_base, which no map file reaches, and the read of such a location goes to the pack.
   The maps and the files are not changed. Without the setting or the pack, nothing is.

   Multiplayer maps keep the finished textures, which carry the team colours; the two share one layout.

   This file uses the game's build flags. */

#include "effects.h"
#include "render_pass_states.h"
#include "base_definitions.h"
#include <xtl.h>
#include <string.h>
#include "globals.h"
#include "map_tags_and_load_progress.h"
#include "cache_file_record.h"
#include "files.h"
#include "geometry_materials.h"
#include "shader_pass_state.h"
#include "shader_pass_records.h"
#include "render_device.h"
#include "chief_models.h"

/* The host's text does not reach the game, so it is copied into the game's own buffer. */
extern "C" int __cdecl port_chief_pack_path(char *to, int size);
extern "C" void __cdecl port_tag_note(char const *what, char const *name);

namespace
{
enum
{
	k_pack_base = 0x3f000000,
	k_pack_maps = 40,
	k_pack_sections = 8,
	k_pack_regions = 8,
	k_pack_textures = 12,
	k_pack_tags = 16,
	k_pack_words = 32,
	k_multiplayer = 1,
};

/* the pack's layout, which port/tools/chief_models.py writes */
struct s_pack_header
{
	dword magic, version, maps, sections, regions, textures;
};

struct s_pack_map
{
	char name[28];
	long type;
	long tags[k_pack_tags]; /* the body, the arms, then the textures */
};

struct s_pack_section
{
	long model; /* 0 the body, 1 the arms in first person */
	long section;
	byte info[44]; /* the record from its part summary to its node, then two bytes of nothing */
	dword block_offset, block_size, header_size, resource_size;
	byte resources[8 * 16];
};

struct s_pack_region
{
	long model, region;
	short section, unused;
};

struct s_pack_texture
{
	long tag;
	short width, height, mipmaps, image; /* image 1 is added beside the bitmap's own */
	dword offset[3];
	dword size[3];
};

struct s_pack_word
{
	dword tag, offset, was, value;
};

s_pack_header g_header;
s_pack_map g_maps[k_pack_maps];
s_pack_section g_sections[k_pack_sections];
s_pack_region g_regions[k_pack_regions];
s_pack_texture g_textures[k_pack_textures];
dword g_word_count;
s_pack_word g_words[k_pack_words];
/* the older armour's reflection program, for a pack that has one, and the shaders that it draws in the loaded map */
enum { k_armour_shaders = 2 };
bool g_has_program;
D3DPIXELSHADERDEF g_old_program;
long g_old_armour[k_armour_shaders] = { NONE, NONE };
bool g_old_program_set;
/* a render model's materials, 32 bytes each with the shader's tag at 0xc: the arms' own and, for a Chief whose arms
   wear his body's skin too, the body's */
byte g_arm_materials[2 * 32];
/* a bitmap's images, its own and the pack's */
enum { k_image_size = 0x74 };
byte g_two_images[2 * k_image_size];
HANDLE g_pack = INVALID_HANDLE_VALUE;
bool g_asked;

bool pack_part(void *to, dword size)
{
	DWORD got = 0;
	return ReadFile(g_pack, to, size, &got, NULL) && got == size;
}

bool pack_open()
{
	if (!g_asked)
	{
		g_asked = true;
		char path[64];
		if (port_chief_pack_path(path, sizeof(path)))
		{
			g_pack = CreateFile(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
			bool good = g_pack != INVALID_HANDLE_VALUE && pack_part(&g_header, sizeof(g_header)) &&
				g_header.magic == 0x4d4c3248 && (g_header.version == 6 || g_header.version == 7) && g_header.maps <= k_pack_maps &&
				g_header.sections >= 1 && g_header.sections <= k_pack_sections && g_header.regions <= k_pack_regions &&
				g_header.textures <= k_pack_textures &&
				pack_part(g_maps, g_header.maps * sizeof(s_pack_map)) &&
				pack_part(g_sections, g_header.sections * sizeof(s_pack_section)) &&
				pack_part(g_regions, g_header.regions * sizeof(s_pack_region)) &&
				pack_part(g_textures, g_header.textures * sizeof(s_pack_texture)) &&
				pack_part(&g_word_count, 4) && g_word_count <= k_pack_words &&
				pack_part(g_words, g_word_count * sizeof(s_pack_word)) &&
				(g_header.version == 6 || pack_part(&g_old_program, sizeof(g_old_program)));
			g_has_program = good && g_header.version == 7;
			if (!good)
			{
				port_tag_note("no pack that can be read (port/tools/chief_models.py makes it) at", path);
				if (g_pack != INVALID_HANDLE_VALUE)
					CloseHandle(g_pack);
				g_pack = INVALID_HANDLE_VALUE;
			}
		}
	}
	return g_pack != INVALID_HANDLE_VALUE;
}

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

/* Whether the pass about to draw is the reflection on the older Chief's armour. The pass is known by its four stages and
   its kinds of texture read. */
bool old_reflection_wanted(s_shader_pass_state const *state)
{
	if (!g_has_program || state->program.PSCombinerCount != 0x11104 || state->program.PSTextureModes != 0x62e21)
		return false;
	long material = state->material_tag & k_tag_index_mask;
	if (material != g_old_armour[0] && material != g_old_armour[1])
		return false;
	static bool noted[k_armour_shaders];
	long which = material == g_old_armour[0] ? 0 : 1;
	if (!noted[which])
	{
		noted[which] = true;
		port_tag_note("the older reflection is drawn on", which ? "the arms" : "the armour");
	}
	return true;
}

/* The older program calculates the same values a stage later, so the constants that the finished template places move
   along with them. */
void old_reflection_set(s_shader_pass_state const *state)
{
	D3DPIXELSHADERDEF program = g_old_program;
	program.PSConstant0[0] = state->program.PSConstant0[0];
	program.PSConstant0[3] = state->program.PSConstant0[2];
	program.PSConstant0[4] = state->program.PSConstant0[3];
	D3DDevice_SetPixelShaderProgram(&program);
	g_old_program_set = true;
}
}

/* Points the loaded map's Chief at the pack. Does nothing when it is done already or does not apply. A multiplayer
   map takes the older body alone: its textures carry the team colours and share the old layout. */
void chief_models_apply(void)
{
	if (!pack_open() || !cache_file_globals.loaded || !g_tag_instances || !cache_file_globals.tags)
	{
		g_old_armour[0] = g_old_armour[1] = NONE;
		return;
	}
	s_pack_map const *map = NULL;
	for (dword i = 0; i < g_header.maps; i++)
		if (!strncmp(cache_file_globals.header.name, g_maps[i].name, sizeof(g_maps[i].name)))
			map = &g_maps[i];
	if (!map)
	{
		g_old_armour[0] = g_old_armour[1] = NONE;
		return;
	}
	byte *models[2] = { tag_bytes(map->tags[0], 'mode'), tag_bytes(map->tags[1], 'mode') };
	if (!models[0] || at<long>(models[0], 0x24) != 20 || at<long>(models[0], 0x1c) != 4)
		return;
	if (map->type == k_multiplayer || (models[1] && (at<long>(models[1], 0x24) != 2 || at<long>(models[1], 0x1c) != 2)))
		models[1] = NULL;
	byte *first = at<byte *>(models[0], 0x28) + g_sections[0].section * 0x5c;
	if (at<dword>(first, 0x38) == k_pack_base + g_sections[0].block_offset)
		return;

	for (dword i = 0; i < g_header.sections; i++)
	{
		s_pack_section const &from = g_sections[i];
		byte *model = models[from.model & 1];
		if (!model)
			continue;
		byte *record = at<byte *>(model, 0x28) + from.section * 0x5c;
		if (at<long>(record, 0x48) != 8)
		{
			port_tag_note("a section is not the one expected in", map->name);
			return;
		}
		memcpy(record + 4, from.info, 42);
		at<dword>(record, 0x38) = k_pack_base + from.block_offset;
		at<dword>(record, 0x3c) = from.block_size;
		at<dword>(record, 0x40) = from.header_size;
		at<dword>(record, 0x44) = from.resource_size;
		memcpy(at<byte *>(record, 0x4c), from.resources, sizeof(from.resources));
	}
	for (dword i = 0; i < g_header.regions; i++)
	{
		byte *model = models[g_regions[i].model & 1];
		if (!model)
			continue;
		byte *region = at<byte *>(model, 0x20) + g_regions[i].region * 0x10;
		byte *permutations = at<byte *>(region, 0xc);
		for (long k = 0; k < at<long>(region, 8); k++)
			for (long level = 0; level < 6; level++)
				at<short>(permutations + k * 0x10, 4 + level * 2) = g_regions[i].section;
	}
	if (map->type != k_multiplayer)
	{
		for (dword i = 0; i < g_header.textures; i++)
		{
			byte *bitmap = tag_bytes(map->tags[g_textures[i].tag % k_pack_tags], 'bitm');
			if (!bitmap || at<long>(bitmap, 0x44) < 1)
				continue;
			byte *image = at<byte *>(bitmap, 0x48);
			if (g_textures[i].image == 1)
			{
				if (at<long>(bitmap, 0x44) != 1)
					continue;
				memcpy(g_two_images, image, k_image_size);
				memcpy(g_two_images + k_image_size, image, k_image_size);
				at<byte *>(bitmap, 0x48) = g_two_images;
				at<long>(bitmap, 0x44) = 2;
				image = g_two_images + k_image_size;
			}
			at<short>(image, 4) = g_textures[i].width;
			at<short>(image, 6) = g_textures[i].height;
			at<short>(image, 0x14) = g_textures[i].mipmaps;
			for (long level = 0; level < 3; level++)
			{
				at<dword>(image, 0x1c + level * 4) = k_pack_base + g_textures[i].offset[level];
				at<dword>(image, 0x34 + level * 4) = g_textures[i].size[level];
			}
		}
		/* single words: the visor's tints, and for the Mark V wider bounds and no legs under him. Each is put only where
		   the finished value is found */
		for (dword i = 0; i < g_word_count; i++)
		{
			s_pack_word const &word = g_words[i];
			byte *tag = word.tag < k_pack_tags && map->tags[word.tag] >= 0 && map->tags[word.tag] < cache_file_globals.tags->instance_count
				? (byte *)g_tag_instances[map->tags[word.tag]].bytes : NULL;
			if (tag && at<dword>(tag, word.offset) == word.was)
				at<dword>(tag, word.offset) = word.value;
		}
		/* the visor's reflection: the older one, where the map has it */
		byte *visor = tag_bytes(map->tags[9], 'shad');
		if (visor && tag_bytes(map->tags[10], 'bitm') && tag_bytes(map->tags[11], 'bitm'))
			for (dword offset = 0x40; offset + 4 <= 0x3a0; offset += 4)
				if (at<long>(visor, offset) == g_tag_instances[map->tags[11]].datum_index)
					at<long>(visor, offset) = g_tag_instances[map->tags[10]].datum_index;
	}
	byte *skin = map->tags[15] >= 0 ? tag_bytes(map->tags[15], 'shad') : NULL;
	if (skin && models[1] && at<long>(models[1], 0x60) == 1 && at<byte *>(models[1], 0x64) != g_arm_materials)
	{
		byte *own = at<byte *>(models[1], 0x64);
		memcpy(g_arm_materials, own, 32);
		memcpy(g_arm_materials + 32, own, 32);
		at<long>(g_arm_materials + 32, 0xc) = g_tag_instances[map->tags[15]].datum_index;
		at<byte *>(models[1], 0x64) = g_arm_materials;
		at<long>(models[1], 0x60) = 2;
	}
	g_old_armour[0] = g_old_armour[1] = NONE;
	if (g_has_program && map->type != k_multiplayer)
	{
		for (long i = 0; i < k_armour_shaders; i++)
			if (tag_bytes(map->tags[13 + i], 'shad'))
				g_old_armour[i] = map->tags[13 + i];
		/* The finished template draws the reflection by itself only when he fills most of the picture; further away it
		   is folded into the light. The older one always drew it, so the first detail level is made to serve every
		   distance. Only his armour uses this template. */
		if (g_old_armour[0] != NONE)
		{
			s_material_shader *own = (s_material_shader *)g_tag_instances[g_old_armour[0]].bytes;
			((s_material_shader_template *)g_tag_instances[own->data->template_index & k_tag_index_mask].bytes)
				->tables->groups[0].detail_threshold = 0.0f;
		}
	}
	port_tag_note("the older Chief is in", map->name);
}

void chief_models_read(HANDLE *file, dword *offset)
{
	if (*offset >= k_pack_base && g_pack != INVALID_HANDLE_VALUE)
	{
		*file = g_pack;
		*offset -= k_pack_base;
	}
}

extern "C" char const port_link_replaces_shader_state_apply_pixel_program = 1;

/* The game's own (src/rendering/render_device.cpp), but for the older Chief's reflection. */
void __fastcall shader_state_apply_pixel_program(s_shader_pass_state *state)
{
	if (old_reflection_wanted(state))
		old_reflection_set(state);
	else
	{
		D3DDevice_SetPixelShaderProgram(&state->program);
		g_old_program_set = false;
	}
	state->program_changed = false;
}

extern "C" char const port_link_replaces_shader_submit_changed_pixel_constants = 1;

/* The game's own (src/rendering/shader_pass_parameters.cpp) sends only the constants when two materials in turn share a
   pass. Between the older Chief and another material the program changes too, so it is sent whole. */
void __stdcall shader_submit_changed_pixel_constants(s_shader_pass_state *shader)
{
	enum { k_first_constant0 = 10, k_first_constant1 = 18, k_stages = 8 };
	bool wanted = old_reflection_wanted(shader);
	dword first = shader->changed_constants0, second = shader->changed_constants1;
	shader->changed_constants0 = shader->changed_constants1 = 0;
	if (wanted)
		old_reflection_set(shader);
	else if (g_old_program_set)
	{
		D3DDevice_SetPixelShaderProgram(&shader->program);
		g_old_program_set = false;
	}
	else
	{
		for (long index = 0; index < k_stages; index++)
			if (first & (1 << index))
				D3DDevice_SetRenderState((D3DRENDERSTATETYPE)(index + k_first_constant0), shader->program.PSConstant0[index]);
		for (long index = 0; index < k_stages; index++)
			if (second & (1 << index))
				D3DDevice_SetRenderState((D3DRENDERSTATETYPE)(index + k_first_constant1), shader->program.PSConstant1[index]);
		if (first & (1 << k_stages))
			D3DDevice_SetRenderState(D3DRS_PSFINALCOMBINERCONSTANT0, shader->program.PSFinalCombinerConstant0);
		if (second & (1 << k_stages))
			D3DDevice_SetRenderState(D3DRS_PSFINALCOMBINERCONSTANT1, shader->program.PSFinalCombinerConstant1);
	}
}
