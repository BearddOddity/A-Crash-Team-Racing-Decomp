// Mods and skins (platform/native_mods.c, platform/native_skins.c): what a mods folder gives, read beside the disc.

#include "platform/native_config.h"
#include "platform/native_mods.h"
#include "platform/native_skins.h"

#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(p) _mkdir(p)
#else
#define MAKE_DIR(p) mkdir((p), 0755)
#endif

static int s_failures;

#define EXPECT(cond)                                                    \
	do                                                                  \
	{                                                                   \
		if (!(cond))                                                    \
		{                                                               \
			fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #cond); \
			s_failures++;                                               \
		}                                                               \
	} while (0)

void Platform_Log(const char *fmt, ...)
{
	va_list args;
	va_start(args, fmt);
	vprintf(fmt, args);
	va_end(args);
}

static char s_root[256];

static void WriteFile(const char *relative, const void *bytes, size_t size)
{
	char path[512];
	FILE *file;
	snprintf(path, sizeof(path), "%s/%s", s_root, relative);
	file = fopen(path, "wb");
	if (file == NULL)
	{
		fprintf(stderr, "can't write %s\n", path);
		exit(1);
	}
	fwrite(bytes, 1, size, file);
	fclose(file);
}

static void WriteText(const char *relative, const char *text)
{
	WriteFile(relative, text, strlen(text));
}

static void MakeDir(const char *relative)
{
	char path[512];
	snprintf(path, sizeof(path), "%s/%s", s_root, relative);
	MAKE_DIR(path);
}

static void Put32(unsigned char *p, uint32_t v)
{
	memcpy(p, &v, sizeof(v));
}

// A model file as CTR-tools writes one: [map offset][Model "skin", id 7, 1 header -> +0x18][header][map: 1 pointer].
static size_t MakeModel(unsigned char *out, const char *name)
{
	const uint32_t dataBytes = 0x18 + 0x40;
	int16_t id = 7;
	int16_t headers = 1;
	memset(out, 0, 4 + dataBytes + 8);
	Put32(out, dataBytes);
	memcpy(out + 4, name, strlen(name));
	memcpy(out + 4 + 0x10, &id, 2);
	memcpy(out + 4 + 0x12, &headers, 2);
	Put32(out + 4 + 0x14, 0x18);
	Put32(out + 4 + dataBytes, 4);
	Put32(out + 4 + dataBytes + 4, 0x14);
	return 4 + dataBytes + 8;
}

static void TestMods(void)
{
	unsigned int size = 0;
	char bytes[8] = {0};

	MakeDir("mods");
	MakeDir("mods/A");
	MakeDir("mods/A/levels");
	MakeDir("mods/B");
	MakeDir("mods/B/bigfile");
	WriteText("mods/bigfile.txt", "# list\n001=levels\\one.lev\r\n005=levels\\five.lev\n");
	WriteText("mods/A/levels/one.lev", "AA");
	WriteText("mods/B/bigfile/001.bin", "BB");
	WriteText("mods/B/bigfile/005.bin", "5");

	snprintf(g_nativeConfig.modsDir, sizeof(g_nativeConfig.modsDir), "%s/mods", s_root);
	strcpy(g_nativeConfig.mods, " A , B, ../evil ");
	NativeMods_Init();
	EXPECT(NativeMods_Count() == 2);
	// B comes later, so its 001 wins over A's.
	EXPECT(NativeMods_Size(1, &size) && (size == 2) && NativeMods_Read(1, bytes, size) && (memcmp(bytes, "BB", 2) == 0));
	EXPECT(NativeMods_Size(5, &size) && (size == 1));
	EXPECT(!NativeMods_Size(0, &size));
	EXPECT(!NativeMods_Read(5, bytes, 2));
}

static void TestSkins(void)
{
	static unsigned char file[256];
	static unsigned char disc[0x18];
	size_t size;
	void *model = NULL;
	unsigned char *skin;
	int16_t id = 0x33;

	EXPECT(NativeSkins_CharacterIndex("Crash") == 0);
	EXPECT(NativeSkins_CharacterIndex("oxide") == 15);
	EXPECT(NativeSkins_CharacterIndex("spyro") == -1);

	// A good file relocates; one whose map points outside the data does not.
	size = MakeModel(file, "skin");
	EXPECT(NativeSkins_Relocate(file, (unsigned int)size, &model) && (model == file + 4));
	if (sizeof(void *) == 4)
	{
		uint32_t headers;
		memcpy(&headers, file + 4 + 0x14, 4);
		EXPECT(headers == (uint32_t)(uintptr_t)(file + 4 + 0x18));
	}
	size = MakeModel(file, "skin");
	Put32(file + 4 + 0x58 + 4, 0x60);
	EXPECT(!NativeSkins_Relocate(file, (unsigned int)size, &model));
	size = MakeModel(file, "skin");
	EXPECT(!NativeSkins_Relocate(file, (unsigned int)size - 4, &model));

	// A skin folder for Crash, one that names no racer, and one with a broken model.
	size = MakeModel(file, "goldcrash");
	MakeDir("mods/Gold Crash");
	WriteText("mods/Gold Crash/mod.ini", "; a costume\nkind = skin\ncharacter = Crash\nname = Gold Crash\n");
	WriteFile("mods/Gold Crash/model.ctr", file, size);
	MakeDir("mods/Nobody");
	WriteText("mods/Nobody/mod.ini", "kind = skin\ncharacter = spyro\n");
	WriteFile("mods/Nobody/model.ctr", file, size);
	MakeDir("mods/Broken Coco");
	WriteText("mods/Broken Coco/mod.ini", "kind=costume\ncharacter=coco\n");
	WriteText("mods/Broken Coco/coco.ctr", "junk");

	memcpy(disc, "crash", 6);
	memcpy(disc + 0x10, &id, 2);
	EXPECT(NativeSkins_ForModel("crash", disc) == disc);

	strcpy(g_nativeConfig.skins, "Gold Crash, Nobody, Broken Coco, ../x");
	NativeSkins_Init();
	EXPECT(NativeSkins_Count() == 1);
	EXPECT(NativeSkins_Wears("crash") && !NativeSkins_Wears("coco"));
	skin = (unsigned char *)NativeSkins_ForModel("crash", disc);
	EXPECT((skin != NULL) && (skin != disc));
	if (skin != NULL)
	{
		int16_t skinId;
		memcpy(&skinId, skin + 0x10, 2);
		// The skin goes by the disc model's name and id.
		EXPECT(strcmp((const char *)skin, "crash") == 0);
		EXPECT(skinId == 0x33);
	}
	EXPECT(NativeSkins_ForModel("coco", disc) == disc);
	// No disc model for that racer: nothing to dress.
	EXPECT(NativeSkins_ForModel("crash", NULL) == NULL);
	EXPECT(strcmp(NativeSkins_WornLabel("crash"), "GOLD CRASH") == 0);
	EXPECT(NativeSkins_WornLabel("coco") == NULL);
	EXPECT(!NativeSkins_Cycle("coco", 1));
}

static void TestCostumes(void)
{
	static unsigned char file[256];
	static unsigned char disc[0x18];
	const size_t size = MakeModel(file, "robo");

	MakeDir("mods/robo_crash");
	WriteText("mods/robo_crash/mod.ini", "kind = costume\ncharacter = crash\n");
	WriteFile("mods/robo_crash/crash.ctr", file, size);
	memcpy(disc, "crash", 6);

	// Gold Crash worn already; robo_crash only offered. Read once, though named twice.
	strcpy(g_nativeConfig.costumes, "robo_crash, Gold Crash, robo_crash");
	NativeSkins_Init();
	EXPECT(NativeSkins_Costumes("crash") == 2);
	EXPECT(NativeSkins_Count() == 1);
	EXPECT(strcmp(NativeSkins_WornLabel("crash"), "GOLD CRASH") == 0);
	// Original, Gold Crash, robo_crash, and round again.
	EXPECT(NativeSkins_Cycle("crash", 1) && (strcmp(NativeSkins_WornLabel("crash"), "ROBO CRASH") == 0));
	EXPECT(NativeSkins_Cycle("crash", 1) && (strcmp(NativeSkins_WornLabel("crash"), "ORIGINAL") == 0));
	EXPECT(NativeSkins_ForModel("crash", disc) == disc);
	EXPECT(!NativeSkins_Wears("crash"));
	EXPECT(NativeSkins_Cycle("crash", -1) && (strcmp(NativeSkins_WornLabel("crash"), "ROBO CRASH") == 0));
	EXPECT(NativeSkins_ForModel("crash", disc) != disc);
	EXPECT(NativeSkins_Cycle("CRASH", -1) && (strcmp(NativeSkins_WornLabel("crash"), "GOLD CRASH") == 0));
}

int main(int argc, char **argv)
{
	const char *base = (argc > 1) ? argv[1] : ".";
	snprintf(s_root, sizeof(s_root), "%s/native_mods_test", base);
	MAKE_DIR(s_root);
	NativeConfig_SetDefaults(&g_nativeConfig);
	TestMods();
	TestSkins();
	TestCostumes();
	if (s_failures != 0)
	{
		fprintf(stderr, "native_mods: %d failure(s)\n", s_failures);
		return 1;
	}
	printf("native_mods: ok\n");
	return 0;
}
