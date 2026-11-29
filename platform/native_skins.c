#include "platform/native_skins.h"

#include "platform/native_config.h"
#include "platform/native_log.h"
#include "platform/native_hd_skins.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: kept free of SDL and game headers so tests can build it alone. A struct Model is read by its offsets:
// name[16] at 0x0, s16 id at 0x10, s16 numHeaders at 0x12, struct ModelHeader *headers at 0x14.

enum
{
	NATIVE_SKIN_MODEL_NAME_BYTES = 0x10,
	NATIVE_SKIN_MODEL_ID = 0x10,
	NATIVE_SKIN_MODEL_HEADERS = 0x12,
	NATIVE_SKIN_MODEL_BYTES = 0x18,
	NATIVE_SKIN_FILE_MAX = 4 * 1024 * 1024,
};

static const char *const s_nativeSkinCharacters[NATIVE_SKINS_CHARACTERS] = {
	"crash", "cortex", "tiny", "coco", "ngin", "dingo", "polar", "pura",
	"pinstripe", "papu", "roo", "joe", "ntropy", "pen", "fake", "oxide",
};

struct NativeSkin
{
	char folder[64];
	char label[NATIVE_SKINS_LABEL_BYTES];
	int character;
	unsigned char *file;
	void *model; // NULL: only an HD model, the disc's .ctr under it
	int hasHd;
	struct NativeHdSkin hd;
};

// Every skin read at start, in the order [mods] skins then costumes name them; each racer wears one or none.
static struct NativeSkin s_nativeSkins[NATIVE_SKINS_MAX];
static int s_nativeSkinCount;
static int s_nativeSkinWorn[NATIVE_SKINS_CHARACTERS] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};

static int NativeSkins_EqualsNoCase(const char *a, const char *b)
{
	for (; (*a != '\0') && (*b != '\0'); a++, b++)
	{
		char ca = (*a >= 'A' && *a <= 'Z') ? (char)(*a - 'A' + 'a') : *a;
		char cb = (*b >= 'A' && *b <= 'Z') ? (char)(*b - 'A' + 'a') : *b;
		if (ca != cb)
		{
			return 0;
		}
	}
	return *a == *b;
}

int NativeSkins_CharacterIndex(const char *name)
{
	if (name == NULL)
	{
		return -1;
	}
	for (int i = 0; i < NATIVE_SKINS_CHARACTERS; i++)
	{
		if (NativeSkins_EqualsNoCase(name, s_nativeSkinCharacters[i]))
		{
			return i;
		}
	}
	return -1;
}

static uint32_t NativeSkins_Word(const unsigned char *p)
{
	uint32_t word;
	memcpy(&word, p, sizeof(word));
	return word;
}

int NativeSkins_Relocate(unsigned char *bytes, unsigned int size, void **model)
{
	uint32_t dataBytes;
	uint32_t mapBytes;
	unsigned char *data;
	int16_t numHeaders;

	// The game's pointers are 32 bits, as the file's are.
	if ((sizeof(void *) != 4) || (bytes == NULL) || (size < 8 + NATIVE_SKIN_MODEL_BYTES) || (((uintptr_t)bytes & 3) != 0))
	{
		return 0;
	}
	// [u32 pointer map offset][data][u32 map bytes][u32 offsets...], as LOAD_DramFileCallback reads a model file.
	dataBytes = NativeSkins_Word(bytes);
	if ((dataBytes < NATIVE_SKIN_MODEL_BYTES) || (dataBytes > size - 8) || ((dataBytes & 3) != 0))
	{
		return 0;
	}
	data = bytes + 4;
	mapBytes = NativeSkins_Word(data + dataBytes);
	if (((mapBytes & 3) != 0) || (mapBytes > size - 8 - dataBytes))
	{
		return 0;
	}
	// Every offset must name a word inside the data that holds an offset inside the data, or the file is not one.
	for (uint32_t i = 0; i < mapBytes; i += 4)
	{
		const uint32_t at = NativeSkins_Word(data + dataBytes + 4 + i) & ~3u;
		if ((at > dataBytes - 4) || (NativeSkins_Word(data + at) >= dataBytes))
		{
			return 0;
		}
	}
	for (uint32_t i = 0; i < mapBytes; i += 4)
	{
		const uint32_t at = NativeSkins_Word(data + dataBytes + 4 + i) & ~3u;
		const uint32_t value = NativeSkins_Word(data + at) + (uint32_t)(uintptr_t)data;
		memcpy(data + at, &value, sizeof(value));
	}
	memcpy(&numHeaders, data + NATIVE_SKIN_MODEL_HEADERS, sizeof(numHeaders));
	if ((numHeaders <= 0) || (NativeSkins_Word(data + NATIVE_SKIN_MODEL_HEADERS + 2) == 0))
	{
		return 0;
	}
	*model = data;
	return 1;
}

static unsigned char *NativeSkins_ReadFile(const char *path, unsigned int *size)
{
	FILE *file = fopen(path, "rb");
	unsigned char *bytes;
	long length;

	if (file == NULL)
	{
		return NULL;
	}
	if ((fseek(file, 0, SEEK_END) != 0) || ((length = ftell(file)) <= 0) || (length > NATIVE_SKIN_FILE_MAX) ||
		(fseek(file, 0, SEEK_SET) != 0))
	{
		fclose(file);
		return NULL;
	}
	bytes = (unsigned char *)malloc((size_t)length);
	if ((bytes != NULL) && (fread(bytes, 1, (size_t)length, file) != (size_t)length))
	{
		free(bytes);
		bytes = NULL;
	}
	fclose(file);
	*size = (unsigned int)length;
	return bytes;
}

static char *NativeSkins_Trim(char *s)
{
	char *end;
	while ((*s == ' ') || (*s == '\t'))
	{
		s++;
	}
	end = s + strlen(s);
	while ((end > s) && ((end[-1] == ' ') || (end[-1] == '\t') || (end[-1] == '\r') || (end[-1] == '\n')))
	{
		*--end = '\0';
	}
	return s;
}

// What the game's font can draw: capitals, digits, space and a little punctuation.
static void NativeSkins_Label(char *out, const char *name)
{
	int n = 0;
	for (; (*name != '\0') && (n < NATIVE_SKINS_LABEL_BYTES - 1); name++)
	{
		char c = *name;
		if ((c >= 'a') && (c <= 'z'))
		{
			c = (char)(c - 'a' + 'A');
		}
		if (!(((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) || (c == '.') || (c == '-') || (c == '\'') || (c == '!')))
		{
			c = ' ';
		}
		if ((c == ' ') && ((n == 0) || (out[n - 1] == ' ')))
		{
			continue;
		}
		out[n++] = c;
	}
	while ((n > 0) && (out[n - 1] == ' '))
	{
		n--;
	}
	out[n] = '\0';
}

// mod.ini's kind, character, name and the HD model's file and unit; 1 when it is a skin for a racer.
static int NativeSkins_ReadInfo(const char *path, int *character, char *label, char *hd, size_t hdBytes, float *hdUnit)
{
	char line[256];
	int isSkin = 0;
	FILE *file = fopen(path, "rb");

	*character = -1;
	if (file == NULL)
	{
		return 0;
	}
	while (fgets(line, sizeof(line), file) != NULL)
	{
		char *eq = strchr(line, '=');
		char *comment = strpbrk(line, ";#");
		char *key;
		char *value;
		if ((comment != NULL) && ((eq == NULL) || (comment < eq)))
		{
			continue;
		}
		if (eq == NULL)
		{
			continue;
		}
		*eq = '\0';
		key = NativeSkins_Trim(line);
		value = NativeSkins_Trim(eq + 1);
		if (NativeSkins_EqualsNoCase(key, "kind"))
		{
			isSkin = NativeSkins_EqualsNoCase(value, "skin") || NativeSkins_EqualsNoCase(value, "costume");
		}
		else if (NativeSkins_EqualsNoCase(key, "character"))
		{
			*character = NativeSkins_CharacterIndex(value);
		}
		else if (NativeSkins_EqualsNoCase(key, "name"))
		{
			NativeSkins_Label(label, value);
		}
		else if (NativeSkins_EqualsNoCase(key, "hd"))
		{
			snprintf(hd, hdBytes, "%s", value);
		}
		else if (NativeSkins_EqualsNoCase(key, "hd_unit"))
		{
			*hdUnit = strtof(value, NULL);
		}
	}
	fclose(file);
	return isSkin && (*character >= 0);
}

// Reads skin folder `skin`; `wear` puts it on its racer. A folder named twice is read once.
static void NativeSkins_Load(const char *skin, int wear)
{
	char path[1024];
	char label[NATIVE_SKINS_LABEL_BYTES];
	unsigned char *bytes;
	unsigned int size = 0;
	void *model = NULL;
	int character;
	struct NativeSkin *slot;

	for (int i = 0; i < s_nativeSkinCount; i++)
	{
		if (NativeSkins_EqualsNoCase(s_nativeSkins[i].folder, skin))
		{
			if (wear)
			{
				s_nativeSkinWorn[s_nativeSkins[i].character] = i;
			}
			return;
		}
	}
	if ((s_nativeSkinCount >= NATIVE_SKINS_MAX) || (strlen(skin) >= sizeof(slot->folder)))
	{
		Platform_Log("[CTR Skins] %s: too many skins (or too long a name): skipped\n", skin);
		return;
	}
	char hdName[128];
	float hdUnit = NATIVE_HD_UNIT_DEFAULT;
	int hasHd = 0;

	label[0] = '\0';
	snprintf(hdName, sizeof(hdName), "%s", "model_hd.glb");
	snprintf(path, sizeof(path), "%s/%s/mod.ini", g_nativeConfig.modsDir, skin);
	if (!NativeSkins_ReadInfo(path, &character, label, hdName, sizeof(hdName), &hdUnit))
	{
		Platform_Log("[CTR Skins] %s: no mod.ini with kind = skin and a racer's character: skipped\n", skin);
		return;
	}
	snprintf(path, sizeof(path), "%s/%s/model.ctr", g_nativeConfig.modsDir, skin);
	bytes = NativeSkins_ReadFile(path, &size);
	if (bytes == NULL)
	{
		snprintf(path, sizeof(path), "%s/%s/%s.ctr", g_nativeConfig.modsDir, skin, s_nativeSkinCharacters[character]);
		bytes = NativeSkins_ReadFile(path, &size);
	}
	if ((bytes != NULL) && !NativeSkins_Relocate(bytes, size, &model))
	{
		free(bytes);
		bytes = NULL;
		model = NULL;
	}
	slot = &s_nativeSkins[s_nativeSkinCount];
	memset(slot, 0, sizeof(*slot));
	// The HD model ([graphics] hd_skins): a bare file name in the skin's folder, model_hd.glb unless mod.ini's hd says.
	if (g_nativeConfig.hdSkins && (hdName[0] != '\0'))
	{
		char error[256];
		if ((strchr(hdName, '/') != NULL) || (strchr(hdName, '\\') != NULL) || (strchr(hdName, ':') != NULL) || (strstr(hdName, "..") != NULL))
		{
			Platform_Log("[CTR Skins] %s: hd = %s is a path, not a file in the skin's folder: no HD model\n", skin, hdName);
		}
		else
		{
			FILE *probe;
			int exists;
			snprintf(path, sizeof(path), "%s/%s/%s", g_nativeConfig.modsDir, skin, hdName);
			// A skin with no HD model says nothing; one mod.ini names and that is missing is said below.
			probe = fopen(path, "rb");
			exists = probe != NULL;
			if (exists)
			{
				fclose(probe);
				hasHd = NativeHdSkin_Load(&slot->hd, path, hdUnit, error, sizeof(error));
			}
			else
			{
				snprintf(error, sizeof(error), "no such file");
			}
			if (hasHd)
			{
				Platform_Log("[CTR Skins] %s: HD model %s: %u vertices, %u triangles, %d animation frames, %d textures, %u KB\n", skin, hdName,
							 slot->hd.vertexCount, slot->hd.indexCount / 3, slot->hd.frameCount - 1, slot->hd.imageCount,
							 (unsigned)(NativeHdSkin_Bytes(&slot->hd) >> 10));
			}
			else if (exists || (strcmp(hdName, "model_hd.glb") != 0))
			{
				Platform_Log("[CTR Skins] %s: HD model %s: %s\n", skin, hdName, error);
			}
		}
	}
	if ((model == NULL) && !hasHd)
	{
		Platform_Log("[CTR Skins] %s: no model.ctr the game can read: %s stays the original\n", skin, s_nativeSkinCharacters[character]);
		free(bytes);
		return;
	}
	snprintf(slot->folder, sizeof(slot->folder), "%s", skin);
	if (label[0] == '\0')
	{
		NativeSkins_Label(label, skin);
	}
	if (label[0] == '\0')
	{
		snprintf(label, sizeof(label), "SKIN %d", s_nativeSkinCount + 1);
	}
	snprintf(slot->label, sizeof(slot->label), "%s", label);
	slot->character = character;
	slot->file = bytes;
	slot->model = model;
	slot->hasHd = hasHd;
	if (wear)
	{
		s_nativeSkinWorn[character] = s_nativeSkinCount;
	}
	s_nativeSkinCount++;
	Platform_Log("[CTR Skins] %s: %s for %s\n", skin, wear ? "worn" : "a costume", s_nativeSkinCharacters[character]);
}

static void NativeSkins_LoadList(const char *list, int wear)
{
	char names[sizeof(g_nativeConfig.costumes)];

	snprintf(names, sizeof(names), "%s", list);
	for (char *name = strtok(names, ",;"); name != NULL; name = strtok(NULL, ",;"))
	{
		name = NativeSkins_Trim(name);
		// A skin is a folder name, never a path out of mods/.
		if ((*name == '\0') || (strstr(name, "..") != NULL) || (strchr(name, '/') != NULL) || (strchr(name, '\\') != NULL) ||
			(strchr(name, ':') != NULL))
		{
			continue;
		}
		NativeSkins_Load(name, wear);
	}
}

void NativeSkins_Init(void)
{
	if ((g_nativeConfig.skins[0] == '\0') && (g_nativeConfig.costumes[0] == '\0'))
	{
		return;
	}
	NativeSkins_LoadList(g_nativeConfig.skins, 1);
	NativeSkins_LoadList(g_nativeConfig.costumes, 0);
	Platform_Log("[CTR Skins] %d skin(s), %d racer(s) wearing one\n", s_nativeSkinCount, NativeSkins_Count());
}

void *NativeSkins_ForModel(const char *name, void *disc)
{
	const int character = NativeSkins_CharacterIndex(name);
	unsigned char *skin;

	if ((disc == NULL) || (character < 0) || (s_nativeSkinWorn[character] < 0))
	{
		return disc;
	}
	// The skin goes by the disc model's name and id, so the game finds and treats it as that racer. An HD-only skin
	// rides on the disc's model (its animations, its .ctr where HD isn't drawn).
	skin = (unsigned char *)s_nativeSkins[s_nativeSkinWorn[character]].model;
	if (skin == NULL)
	{
		return disc;
	}
	memcpy(skin, disc, NATIVE_SKIN_MODEL_NAME_BYTES);
	memcpy(skin + NATIVE_SKIN_MODEL_ID, (const unsigned char *)disc + NATIVE_SKIN_MODEL_ID, sizeof(int16_t));
	return skin;
}

int NativeSkins_Wears(const char *name)
{
	const int character = NativeSkins_CharacterIndex(name);
	return (character >= 0) && (s_nativeSkinWorn[character] >= 0);
}

int NativeSkins_Costumes(const char *name)
{
	const int character = NativeSkins_CharacterIndex(name);
	int count = 0;
	for (int i = 0; i < s_nativeSkinCount; i++)
	{
		count += s_nativeSkins[i].character == character;
	}
	return (character >= 0) ? count : 0;
}

int NativeSkins_Cycle(const char *name, int dir)
{
	const int character = NativeSkins_CharacterIndex(name);
	int options[NATIVE_SKINS_MAX + 1];
	int count = 0;
	int at = 0;

	if ((character < 0) || (NativeSkins_Costumes(name) == 0))
	{
		return 0;
	}
	// Original first, then the racer's skins in the order they were read.
	options[count++] = -1;
	for (int i = 0; i < s_nativeSkinCount; i++)
	{
		if (s_nativeSkins[i].character == character)
		{
			if (s_nativeSkinWorn[character] == i)
			{
				at = count;
			}
			options[count++] = i;
		}
	}
	at = (at + ((dir < 0) ? count - 1 : 1)) % count;
	s_nativeSkinWorn[character] = options[at];
	return 1;
}

const char *NativeSkins_WornLabel(const char *name)
{
	const int character = NativeSkins_CharacterIndex(name);
	if ((character < 0) || (NativeSkins_Costumes(name) == 0))
	{
		return NULL;
	}
	return (s_nativeSkinWorn[character] < 0) ? "ORIGINAL" : s_nativeSkins[s_nativeSkinWorn[character]].label;
}

const struct NativeHdSkin *NativeSkins_WornHd(const char *name)
{
	const int character = NativeSkins_CharacterIndex(name);
	if ((character < 0) || (s_nativeSkinWorn[character] < 0) || !s_nativeSkins[s_nativeSkinWorn[character]].hasHd)
	{
		return NULL;
	}
	return &s_nativeSkins[s_nativeSkinWorn[character]].hd;
}

int NativeSkins_Count(void)
{
	int count = 0;
	for (int i = 0; i < NATIVE_SKINS_CHARACTERS; i++)
	{
		count += s_nativeSkinWorn[i] >= 0;
	}
	return count;
}
