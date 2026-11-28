#include "platform/native_mods.h"

#include "platform/native_config.h"
#include "platform/native_log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// NOTE: kept free of SDL and game headers so tests can build it alone.

// Each replacing file is read whole at start, so a load never fails halfway (a file moved or locked later).
static unsigned char *s_nativeModBytes[NATIVE_MODS_MAX_ENTRIES];
static unsigned int s_nativeModSizes[NATIVE_MODS_MAX_ENTRIES];
static int s_nativeModCount;

static long NativeMods_FileSize(const char *path)
{
	FILE *file = fopen(path, "rb");
	long size;

	if (file == NULL)
	{
		return -1;
	}
	if (fseek(file, 0, SEEK_END) != 0)
	{
		fclose(file);
		return -1;
	}
	size = ftell(file);
	fclose(file);
	return size;
}

// "042=levels\tracks\proto8\1P\data.lev" -> 42 and "levels/tracks/proto8/1P/data.lev". 0 for comments and blanks.
static int NativeMods_ParseListLine(char *line, int *index, char **path)
{
	char *eq;
	char *end;
	long number;

	while ((*line == ' ') || (*line == '\t'))
	{
		line++;
	}
	if ((*line == '#') || (*line == ';') || (*line == '\0'))
	{
		return 0;
	}
	eq = strchr(line, '=');
	if (eq == NULL)
	{
		return 0;
	}
	*eq = '\0';
	number = strtol(line, &end, 10);
	if ((end == line) || (number < 0) || (number >= NATIVE_MODS_MAX_ENTRIES))
	{
		return 0;
	}
	*path = eq + 1;
	end = *path + strlen(*path);
	while ((end > *path) && ((end[-1] == '\r') || (end[-1] == '\n') || (end[-1] == ' ') || (end[-1] == '\t')))
	{
		*--end = '\0';
	}
	for (char *c = *path; *c != '\0'; c++)
	{
		if (*c == '\\')
		{
			*c = '/';
		}
	}
	*index = (int)number;
	return **path != '\0';
}

static void NativeMods_Take(int index, const char *path)
{
	const long size = NativeMods_FileSize(path);
	unsigned char *bytes;
	FILE *file;

	if ((size <= 0) || (index < 0) || (index >= NATIVE_MODS_MAX_ENTRIES))
	{
		return;
	}
	bytes = (unsigned char *)malloc((size_t)size);
	file = fopen(path, "rb");
	if ((bytes == NULL) || (file == NULL) || (fread(bytes, 1, (size_t)size, file) != (size_t)size))
	{
		Platform_Log("[CTR Mods] can't read %s: the disc's file stays\n", path);
		free(bytes);
		if (file != NULL)
		{
			fclose(file);
		}
		return;
	}
	fclose(file);
	if (s_nativeModBytes[index] == NULL)
	{
		s_nativeModCount++;
	}
	free(s_nativeModBytes[index]);
	s_nativeModBytes[index] = bytes;
	s_nativeModSizes[index] = (unsigned int)size;
}

static void NativeMods_ScanMod(const char *mod, char **listPaths)
{
	char path[1024];

	for (int i = 0; i < NATIVE_MODS_MAX_ENTRIES; i++)
	{
		if ((listPaths[i] != NULL) && (snprintf(path, sizeof(path), "%s/%s/%s", g_nativeConfig.modsDir, mod, listPaths[i]) < (int)sizeof(path)) &&
			(NativeMods_FileSize(path) > 0))
		{
			NativeMods_Take(i, path);
			continue;
		}
		snprintf(path, sizeof(path), "%s/%s/bigfile/%03d.bin", g_nativeConfig.modsDir, mod, i);
		if (NativeMods_FileSize(path) > 0)
		{
			NativeMods_Take(i, path);
		}
	}
}

void NativeMods_Init(void)
{
	static char *listPaths[NATIVE_MODS_MAX_ENTRIES];
	char line[1024];
	char names[sizeof(g_nativeConfig.mods)];
	FILE *list;
	int before;

	if (g_nativeConfig.mods[0] == '\0')
	{
		return;
	}

	snprintf(line, sizeof(line), "%s/bigfile.txt", g_nativeConfig.modsDir);
	list = fopen(line, "rb");
	if (list != NULL)
	{
		while (fgets(line, sizeof(line), list) != NULL)
		{
			int index;
			char *path;
			if (NativeMods_ParseListLine(line, &index, &path) && (listPaths[index] == NULL))
			{
				listPaths[index] = (char *)malloc(strlen(path) + 1);
				if (listPaths[index] != NULL)
				{
					strcpy(listPaths[index], path);
				}
			}
		}
		fclose(list);
	}
	else
	{
		Platform_Log("[CTR Mods] no %s/bigfile.txt: mods are read by index only (bigfile/NNN.bin)\n", g_nativeConfig.modsDir);
	}

	strcpy(names, g_nativeConfig.mods);
	for (char *name = strtok(names, ",;"); name != NULL; name = strtok(NULL, ",;"))
	{
		char *end;
		while ((*name == ' ') || (*name == '\t'))
		{
			name++;
		}
		end = name + strlen(name);
		while ((end > name) && ((end[-1] == ' ') || (end[-1] == '\t')))
		{
			*--end = '\0';
		}
		// A mod is a folder name, never a path out of mods/.
		if ((*name == '\0') || (strstr(name, "..") != NULL) || (strchr(name, '/') != NULL) || (strchr(name, '\\') != NULL) ||
			(strchr(name, ':') != NULL))
		{
			continue;
		}
		before = s_nativeModCount;
		NativeMods_ScanMod(name, listPaths);
		Platform_Log("[CTR Mods] %s: replaces %d more file(s)\n", name, s_nativeModCount - before);
	}

	for (int i = 0; i < NATIVE_MODS_MAX_ENTRIES; i++)
	{
		free(listPaths[i]);
		listPaths[i] = NULL;
	}
	Platform_Log("[CTR Mods] %d BIGFILE file(s) replaced\n", s_nativeModCount);
}

int NativeMods_Size(int index, unsigned int *size)
{
	if ((index < 0) || (index >= NATIVE_MODS_MAX_ENTRIES) || (s_nativeModBytes[index] == NULL))
	{
		return 0;
	}
	*size = s_nativeModSizes[index];
	return 1;
}

int NativeMods_Read(int index, void *dst, unsigned int size)
{
	if ((index < 0) || (index >= NATIVE_MODS_MAX_ENTRIES) || (s_nativeModBytes[index] == NULL) || (dst == NULL) ||
		(size > s_nativeModSizes[index]))
	{
		return 0;
	}
	memcpy(dst, s_nativeModBytes[index], size);
	return 1;
}

int NativeMods_Count(void)
{
	return s_nativeModCount;
}
