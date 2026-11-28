#include "platform/native_skins.h"

#include "platform/native_config.h"
#include "platform/native_log.h"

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

static unsigned char *s_nativeSkinFiles[NATIVE_SKINS_CHARACTERS];
static void *s_nativeSkinModels[NATIVE_SKINS_CHARACTERS];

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

// mod.ini's kind and character; 1 when it is a skin for a racer.
static int NativeSkins_ReadInfo(const char *path, int *character)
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
	}
	fclose(file);
	return isSkin && (*character >= 0);
}

static void NativeSkins_Load(const char *skin)
{
	char path[1024];
	unsigned char *bytes;
	unsigned int size = 0;
	void *model = NULL;
	int character;

	snprintf(path, sizeof(path), "%s/%s/mod.ini", g_nativeConfig.modsDir, skin);
	if (!NativeSkins_ReadInfo(path, &character))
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
	if ((bytes == NULL) || !NativeSkins_Relocate(bytes, size, &model))
	{
		Platform_Log("[CTR Skins] %s: no model.ctr the game can read: %s stays the original\n", skin, s_nativeSkinCharacters[character]);
		free(bytes);
		return;
	}
	free(s_nativeSkinFiles[character]);
	s_nativeSkinFiles[character] = bytes;
	s_nativeSkinModels[character] = model;
	Platform_Log("[CTR Skins] %s: %s wears it\n", skin, s_nativeSkinCharacters[character]);
}

void NativeSkins_Init(void)
{
	char names[sizeof(g_nativeConfig.skins)];

	if (g_nativeConfig.skins[0] == '\0')
	{
		return;
	}
	strcpy(names, g_nativeConfig.skins);
	for (char *name = strtok(names, ",;"); name != NULL; name = strtok(NULL, ",;"))
	{
		name = NativeSkins_Trim(name);
		// A skin is a folder name, never a path out of mods/.
		if ((*name == '\0') || (strstr(name, "..") != NULL) || (strchr(name, '/') != NULL) || (strchr(name, '\\') != NULL) ||
			(strchr(name, ':') != NULL))
		{
			continue;
		}
		NativeSkins_Load(name);
	}
	Platform_Log("[CTR Skins] %d racer(s) in a skin\n", NativeSkins_Count());
}

void *NativeSkins_ForModel(const char *name, void *disc)
{
	const int character = NativeSkins_CharacterIndex(name);
	unsigned char *skin;

	if ((disc == NULL) || (character < 0) || (s_nativeSkinModels[character] == NULL))
	{
		return disc;
	}
	// The skin goes by the disc model's name and id, so the game finds and treats it as that racer.
	skin = (unsigned char *)s_nativeSkinModels[character];
	memcpy(skin, disc, NATIVE_SKIN_MODEL_NAME_BYTES);
	memcpy(skin + NATIVE_SKIN_MODEL_ID, (const unsigned char *)disc + NATIVE_SKIN_MODEL_ID, sizeof(int16_t));
	return skin;
}

int NativeSkins_Wears(const char *name)
{
	const int character = NativeSkins_CharacterIndex(name);
	return (character >= 0) && (s_nativeSkinModels[character] != NULL);
}

int NativeSkins_Count(void)
{
	int count = 0;
	for (int i = 0; i < NATIVE_SKINS_CHARACTERS; i++)
	{
		count += s_nativeSkinModels[i] != NULL;
	}
	return count;
}
