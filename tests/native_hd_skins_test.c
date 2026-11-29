// HD skins (platform/native_hd_skins.c, its use in platform/native_skins.c): a .glb as Blender writes one, built
// here byte by byte, read back as the game will draw it.

#include "platform/native_config.h"
#include "platform/native_hd_skins.h"
#include "platform/native_skins.h"

#include <math.h>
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

#define EXPECT(cond)                                                          \
	do                                                                        \
	{                                                                         \
		if (!(cond))                                                          \
		{                                                                     \
			fprintf(stderr, "%s:%d: %s failed\n", __FILE__, __LINE__, #cond); \
			s_failures++;                                                     \
		}                                                                     \
	} while (0)

#define NEAR(a, b) (fabsf((a) - (b)) < 1e-3f)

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

static void MakeDir(const char *relative)
{
	char path[512];
	snprintf(path, sizeof(path), "%s/%s", s_root, relative);
	MAKE_DIR(path);
}

static void Path(char *out, size_t outBytes, const char *relative)
{
	snprintf(out, outBytes, "%s/%s", s_root, relative);
}

// ------------------------------------------------------------------------------------------------ a PNG, stored

static uint32_t Crc(const unsigned char *p, size_t n, uint32_t crc)
{
	crc = ~crc;
	for (size_t i = 0; i < n; i++)
	{
		crc ^= p[i];
		for (int k = 0; k < 8; k++)
		{
			crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1)));
		}
	}
	return ~crc;
}

static void Be32(unsigned char *p, uint32_t v)
{
	p[0] = (unsigned char)(v >> 24);
	p[1] = (unsigned char)(v >> 16);
	p[2] = (unsigned char)(v >> 8);
	p[3] = (unsigned char)v;
}

static size_t Chunk(unsigned char *out, const char *type, const unsigned char *data, uint32_t n)
{
	Be32(out, n);
	memcpy(out + 4, type, 4);
	if (n > 0)
	{
		memcpy(out + 8, data, n);
	}
	Be32(out + 8 + n, Crc(out + 4, 4 + n, 0));
	return 12 + n;
}

// A 2x2 RGBA PNG: red, green / blue, white with alpha 128.
static size_t MakePng(unsigned char *out)
{
	static const unsigned char rows[] = {0, 255, 0, 0, 255, 0, 255, 0, 255, 0, 0, 0, 255, 255, 255, 255, 255, 128};
	unsigned char ihdr[13] = {0, 0, 0, 2, 0, 0, 0, 2, 8, 6, 0, 0, 0};
	unsigned char idat[64];
	uint32_t a = 1, b = 0;
	size_t n = 0, at = 0;

	idat[n++] = 0x78;
	idat[n++] = 0x01;
	idat[n++] = 0x01; // last block, stored
	idat[n++] = (unsigned char)sizeof(rows);
	idat[n++] = 0;
	idat[n++] = (unsigned char)~sizeof(rows);
	idat[n++] = 0xff;
	memcpy(idat + n, rows, sizeof(rows));
	n += sizeof(rows);
	for (size_t i = 0; i < sizeof(rows); i++)
	{
		a = (a + rows[i]) % 65521;
		b = (b + a) % 65521;
	}
	Be32(idat + n, (b << 16) | a);
	n += 4;

	memcpy(out, "\x89PNG\r\n\x1a\n", 8);
	at = 8;
	at += Chunk(out + at, "IHDR", ihdr, sizeof(ihdr));
	at += Chunk(out + at, "IDAT", idat, (uint32_t)n);
	at += Chunk(out + at, "IEND", NULL, 0);
	return at;
}

// ------------------------------------------------------------------------------------------------ a .glb

static unsigned char s_bin[4096];
static size_t s_binBytes;

static size_t Add(const void *bytes, size_t n)
{
	const size_t at = s_binBytes;
	memcpy(s_bin + at, bytes, n);
	s_binBytes += n;
	while (s_binBytes & 3)
	{
		s_bin[s_binBytes++] = 0;
	}
	return at;
}

static void Le32(unsigned char *p, uint32_t v)
{
	memcpy(p, &v, 4);
}

static size_t Glb(unsigned char *out, const char *json)
{
	size_t jsonBytes = strlen(json);
	const size_t jsonPadded = (jsonBytes + 3) & ~(size_t)3;
	size_t at = 12;

	memcpy(out, "glTF", 4);
	Le32(out + 4, 2);
	Le32(out + at, (uint32_t)jsonPadded);
	memcpy(out + at + 4, "JSON", 4);
	memcpy(out + at + 8, json, jsonBytes);
	memset(out + at + 8 + jsonBytes, ' ', jsonPadded - jsonBytes);
	at += 8 + jsonPadded;
	Le32(out + at, (uint32_t)s_binBytes);
	memcpy(out + at + 4, "BIN\0", 4);
	memcpy(out + at + 8, s_bin, s_binBytes);
	at += 8 + s_binBytes;
	Le32(out + 8, (uint32_t)at);
	return at;
}

// A quad 0.01 Blender units (1 CTR unit) wide, its node moved up 0.1 (10 CTR units), shape keys steer|000,
// steer|002 (+2 units on x), idle|000 and "Key 1" (no game frame), and a 2x2 PNG texture. `indexMax` is the
// highest vertex a triangle names (3 for a good file).
static size_t MakeQuad(unsigned char *out, int indexMax, const char *bufferUri)
{
	static char json[8192];
	const float pos[12] = {0, 0, 0, 0.01f, 0, 0, 0, 0.01f, 0, 0.01f, 0.01f, 0};
	const float zero[12] = {0};
	const float right[12] = {0.02f, 0, 0, 0.02f, 0, 0, 0.02f, 0, 0, 0.02f, 0, 0};
	const float uv[8] = {0, 1, 1, 1, 0, 0, 1, 0};
	uint16_t idx[6] = {0, 1, 2, 2, 1, 3};
	unsigned char png[256];
	size_t pngBytes = MakePng(png);
	size_t oPos, oIdx, oZero, oRight, oUv, oPng;

	idx[5] = (uint16_t)indexMax;
	s_binBytes = 0;
	oPos = Add(pos, sizeof(pos));
	oIdx = Add(idx, sizeof(idx));
	oZero = Add(zero, sizeof(zero));
	oRight = Add(right, sizeof(right));
	oUv = Add(uv, sizeof(uv));
	oPng = Add(png, pngBytes);

	snprintf(json, sizeof(json),
			 "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0]}],"
			 "\"nodes\":[{\"mesh\":0,\"translation\":[0,0.1,0]}],"
			 "\"meshes\":[{\"name\":\"crash_hd\",\"extras\":{\"targetNames\":[\"steer|000\",\"steer|002\",\"idle|000\",\"Key 1\"]},"
			 "\"primitives\":[{\"attributes\":{\"POSITION\":0,\"TEXCOORD_0\":4},\"indices\":1,\"material\":0,"
			 "\"targets\":[{\"POSITION\":2},{\"POSITION\":3},{\"POSITION\":2},{\"POSITION\":3}]}]}],"
			 "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorTexture\":{\"index\":0},\"baseColorFactor\":[1,0.5,1,1]},"
			 "\"alphaMode\":\"MASK\",\"doubleSided\":true}],"
			 "\"textures\":[{\"source\":0}],\"images\":[{\"bufferView\":5,\"mimeType\":\"image/png\"}],"
			 "\"accessors\":["
			 "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[0.01,0.01,0]},"
			 "{\"bufferView\":1,\"componentType\":5123,\"count\":6,\"type\":\"SCALAR\"},"
			 "{\"bufferView\":2,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[0,0,0],\"max\":[0,0,0]},"
			 "{\"bufferView\":3,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"min\":[0.02,0,0],\"max\":[0.02,0,0]},"
			 "{\"bufferView\":4,\"componentType\":5126,\"count\":4,\"type\":\"VEC2\"}],"
			 "\"bufferViews\":["
			 "{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":12},"
			 "{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":48},"
			 "{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":32},{\"buffer\":0,\"byteOffset\":%u,\"byteLength\":%u}],"
			 "\"buffers\":[{\"byteLength\":%u%s%s%s}]}",
			 (unsigned)oPos, (unsigned)oIdx, (unsigned)oZero, (unsigned)oRight, (unsigned)oUv, (unsigned)oPng, (unsigned)pngBytes,
			 (unsigned)s_binBytes, bufferUri ? ",\"uri\":\"" : "", bufferUri ? bufferUri : "", bufferUri ? "\"" : "");
	return Glb(out, json);
}

static unsigned char s_glb[16384];

static void TestLoad(void)
{
	struct NativeHdSkin skin;
	char path[512];
	char error[256];
	size_t size;

	MakeDir("hd");
	size = MakeQuad(s_glb, 3, NULL);
	WriteFile("hd/quad.glb", s_glb, size);
	Path(path, sizeof(path), "hd/quad.glb");
	EXPECT(NativeHdSkin_Load(&skin, path, 0.0f, error, sizeof(error)));
	if (error[0] != '\0')
	{
		printf("quad.glb: %s\n", error);
	}
	EXPECT(skin.vertexCount == 4);
	EXPECT(skin.indexCount == 6);
	// The rest pose, then steer|000, steer|002 and idle|000; "Key 1" is no game frame.
	EXPECT(skin.frameCount == 4);
	if (skin.frameCount == 4)
	{
		EXPECT((strcmp(skin.frames[1].anim, "steer") == 0) && (skin.frames[1].frame == 0));
		EXPECT((strcmp(skin.frames[2].anim, "steer") == 0) && (skin.frames[2].frame == 2));
		EXPECT((strcmp(skin.frames[3].anim, "idle") == 0) && (skin.frames[3].frame == 0));
		// Blender units / 0.01, the node's move included: vertex 3 at (1, 11, 0); steer|002 moves it 2 on x.
		EXPECT(NEAR(skin.positions[3 * 3 + 0], 1.0f) && NEAR(skin.positions[3 * 3 + 1], 11.0f) && NEAR(skin.positions[3 * 3 + 2], 0.0f));
		EXPECT(NEAR(skin.positions[(1 * 4 + 3) * 3 + 0], 1.0f));
		EXPECT(NEAR(skin.positions[(2 * 4 + 3) * 3 + 0], 3.0f) && NEAR(skin.positions[(2 * 4 + 3) * 3 + 1], 11.0f));
		EXPECT(NEAR(skin.boundsMin[1], 10.0f) && NEAR(skin.boundsMax[0], 3.0f));
	}
	EXPECT(NativeHdSkin_FindFrame(&skin, "steer", 2) == 2);
	EXPECT(NativeHdSkin_FindFrame(&skin, "steer", 7) == 2);  // nearest earlier
	EXPECT(NativeHdSkin_FindFrame(&skin, "steer", 1) == 1);
	EXPECT(NativeHdSkin_FindFrame(&skin, "idle", 5) == 3);
	EXPECT(NativeHdSkin_FindFrame(&skin, "jump", 0) == 0);   // not in the file: the rest pose
	EXPECT(skin.drawCount == 1);
	if (skin.drawCount == 1)
	{
		EXPECT((skin.draws[0].firstIndex == 0) && (skin.draws[0].indexCount == 6) && (skin.draws[0].image == 0));
		EXPECT(skin.draws[0].alphaMode == NATIVE_HD_ALPHA_MASK);
		EXPECT(skin.draws[0].doubleSided == 1);
		EXPECT(NEAR(skin.draws[0].color[1], 0.5f));
	}
	EXPECT(skin.indices[5] == 3);
	EXPECT(NEAR(skin.uvs[3 * 2 + 0], 1.0f) && NEAR(skin.uvs[3 * 2 + 1], 0.0f));
	EXPECT(NEAR(skin.colors[0], 1.0f) && NEAR(skin.colors[3], 1.0f));
	EXPECT(skin.imageCount == 1);
	if (skin.imageCount == 1)
	{
		const unsigned char *p = skin.images[0].rgba;
		EXPECT((skin.images[0].width == 2) && (skin.images[0].height == 2));
		EXPECT((p[0] == 255) && (p[1] == 0) && (p[2] == 0) && (p[3] == 255));
		EXPECT((p[4] == 0) && (p[5] == 255));
		EXPECT((p[12] == 255) && (p[15] == 128));
	}
	EXPECT(NativeHdSkin_Bytes(&skin) > 16 * 4 * 4);
	NativeHdSkin_Free(&skin);
	EXPECT((skin.positions == NULL) && (skin.vertexCount == 0));

	// hd_unit 1: one Blender unit per CTR unit.
	EXPECT(NativeHdSkin_Load(&skin, path, 1.0f, error, sizeof(error)));
	EXPECT(NEAR(skin.positions[3 * 3 + 1], 0.11f));
	NativeHdSkin_Free(&skin);

	// A triangle naming a vertex the mesh lacks.
	size = MakeQuad(s_glb, 9, NULL);
	WriteFile("hd/bad_index.glb", s_glb, size);
	Path(path, sizeof(path), "hd/bad_index.glb");
	EXPECT(!NativeHdSkin_Load(&skin, path, 0.0f, error, sizeof(error)) && (error[0] != '\0') && (skin.positions == NULL));
	printf("bad_index.glb: %s\n", error);

	// A buffer named by a path out of the folder.
	size = MakeQuad(s_glb, 3, "../secret.bin");
	WriteFile("hd/path.glb", s_glb, size);
	Path(path, sizeof(path), "hd/path.glb");
	EXPECT(!NativeHdSkin_Load(&skin, path, 0.0f, error, sizeof(error)) && (strstr(error, "beside") != NULL));
	printf("path.glb: %s\n", error);

	// Not glTF, and no file.
	WriteFile("hd/junk.glb", "junk", 4);
	Path(path, sizeof(path), "hd/junk.glb");
	EXPECT(!NativeHdSkin_Load(&skin, path, 0.0f, error, sizeof(error)) && (error[0] != '\0'));
	Path(path, sizeof(path), "hd/none.glb");
	EXPECT(!NativeHdSkin_Load(&skin, path, 0.0f, error, sizeof(error)) && (error[0] != '\0'));
}

static void TestSkins(void)
{
	static unsigned char disc[0x18];
	size_t size = MakeQuad(s_glb, 3, NULL);

	memcpy(disc, "crash", 6);
	MakeDir("mods");
	MakeDir("mods/HD Coco");
	WriteFile("mods/HD Coco/mod.ini", "kind = skin\ncharacter = coco\n", strlen("kind = skin\ncharacter = coco\n"));
	WriteFile("mods/HD Coco/model_hd.glb", s_glb, size);
	MakeDir("mods/HD Crash");
	WriteFile("mods/HD Crash/mod.ini", "kind = skin\ncharacter = crash\nname = HD Crash\nhd = crash.glb\nhd_unit = 0.01\n",
			  strlen("kind = skin\ncharacter = crash\nname = HD Crash\nhd = crash.glb\nhd_unit = 0.01\n"));
	WriteFile("mods/HD Crash/crash.glb", s_glb, size);
	snprintf(g_nativeConfig.modsDir, sizeof(g_nativeConfig.modsDir), "%s/mods", s_root);

	// hd_skins off (the default): a skin with only an HD model is no skin.
	EXPECT(g_nativeConfig.hdSkins == 0);
	strcpy(g_nativeConfig.skins, "HD Coco");
	NativeSkins_Init();
	EXPECT(NativeSkins_Count() == 0);
	EXPECT(NativeSkins_WornHd("coco") == NULL);

	// On: worn, the disc's model kept under it.
	g_nativeConfig.hdSkins = 1;
	strcpy(g_nativeConfig.skins, "HD Crash");
	NativeSkins_Init();
	EXPECT(NativeSkins_Count() == 1);
	EXPECT(NativeSkins_Wears("crash"));
	EXPECT(NativeSkins_ForModel("crash", disc) == disc);
	EXPECT((NativeSkins_WornHd("crash") != NULL) && (NativeSkins_WornHd("crash")->vertexCount == 4));
	EXPECT(NativeSkins_WornHd("cortex") == NULL);
	EXPECT(strcmp(NativeSkins_WornLabel("crash"), "HD CRASH") == 0);
}

int main(int argc, char **argv)
{
	const char *base = (argc > 1) ? argv[1] : ".";
	snprintf(s_root, sizeof(s_root), "%s/native_hd_skins_test", base);
	MAKE_DIR(s_root);
	NativeConfig_SetDefaults(&g_nativeConfig);
	TestLoad();
	TestSkins();
	if (s_failures != 0)
	{
		fprintf(stderr, "native_hd_skins: %d failure(s)\n", s_failures);
		return 1;
	}
	printf("native_hd_skins: ok\n");
	return 0;
}
