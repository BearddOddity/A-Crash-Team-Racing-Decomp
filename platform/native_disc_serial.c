#include "platform/native_disc_serial.h"

#include <ctype.h>
#include <string.h>

// See include/platform/native_disc_serial.h.

struct NativeDiscSerialRelease
{
	const char *serial;
	const char *region;
};

// beard's list (2026-12-06), the same as launcher/src-tauri/src/disc.rs's CTR_SERIALS.
static const struct NativeDiscSerialRelease s_nativeDiscSerialCtr[] = {
    {"SCUS-94426", "NTSC-U"},
    {"SCES-02105", "PAL"},
    {"SCPS-10118", "NTSC-J"},
    {"SCPS-45470", "NTSC-J"},
    {"SCPS-91230", "NTSC-J"},
    {"SCPS-91328", "NTSC-J"},
};

static int NativeDiscSerial_StartsCI(const char *s, size_t len, const char *prefix)
{
	size_t n = strlen(prefix);
	if (len < n)
	{
		return 0;
	}
	for (size_t i = 0; i < n; i++)
	{
		if (tolower((unsigned char)s[i]) != tolower((unsigned char)prefix[i]))
		{
			return 0;
		}
	}
	return 1;
}

static int NativeDiscSerial_IsSpace(char c)
{
	return (c == ' ') || (c == '\t');
}

// One line of SYSTEM.CNF ("BOOT = cdrom:\SCUS_944.26;1") -> the program's file name, or 0.
static int NativeDiscSerial_BootLine(const char *line, size_t len, char *name, size_t nameSize)
{
	size_t i = 0;
	while ((i < len) && NativeDiscSerial_IsSpace(line[i]))
	{
		i++;
	}
	if (!NativeDiscSerial_StartsCI(line + i, len - i, "BOOT"))
	{
		return 0;
	}
	i += 4;
	while ((i < len) && NativeDiscSerial_IsSpace(line[i]))
	{
		i++;
	}
	if ((i >= len) || (line[i] != '='))
	{
		return 0;
	}
	i++;
	while ((i < len) && NativeDiscSerial_IsSpace(line[i]))
	{
		i++;
	}
	// "cdrom:" or "cdrom0:"
	if (!NativeDiscSerial_StartsCI(line + i, len - i, "cdrom"))
	{
		return 0;
	}
	while ((i < len) && (line[i] != ':'))
	{
		i++;
	}
	if (i >= len)
	{
		return 0;
	}
	i++;
	// The path ends at ';' (the version) or a space; the name is its last part.
	size_t start = i;
	size_t end = i;
	while ((end < len) && (line[end] != ';') && !NativeDiscSerial_IsSpace(line[end]))
	{
		if ((line[end] == '\\') || (line[end] == '/'))
		{
			start = end + 1;
		}
		end++;
	}
	size_t n = end - start;
	if ((n == 0) || (n > 31) || (n >= nameSize))
	{
		return 0;
	}
	for (size_t k = 0; k < n; k++)
	{
		name[k] = (char)toupper((unsigned char)line[start + k]);
	}
	name[n] = '\0';
	return 1;
}

int NativeDiscSerial_FromSystemCnf(const unsigned char *data, size_t size, char *bootName, size_t bootNameSize, char *serial,
                                   size_t serialSize)
{
	char name[32];
	int found = 0;
	size_t at = 0;

	if ((data == NULL) || (bootName == NULL) || (serial == NULL) || (serialSize < 11) || (bootNameSize == 0))
	{
		return 0;
	}
	bootName[0] = '\0';
	serial[0] = '\0';

	while ((at < size) && !found)
	{
		size_t end = at;
		while ((end < size) && (data[end] != '\n') && (data[end] != '\r'))
		{
			end++;
		}
		found = NativeDiscSerial_BootLine((const char *)data + at, end - at, name, sizeof(name));
		at = end + 1;
	}
	if (!found)
	{
		return 0;
	}

	// Four letters, '_' (or '-'), then five digits with a dot among them: SCUS_944.26 -> SCUS-94426.
	for (int k = 0; k < 4; k++)
	{
		if (!isalpha((unsigned char)name[k]))
		{
			return 0;
		}
	}
	if ((name[4] != '_') && (name[4] != '-'))
	{
		return 0;
	}
	char digits[6];
	int count = 0;
	for (const char *c = name + 5; *c != '\0'; c++)
	{
		if (*c == '.')
		{
			continue;
		}
		if (!isdigit((unsigned char)*c) || (count == 5))
		{
			return 0;
		}
		digits[count++] = *c;
	}
	if (count != 5)
	{
		return 0;
	}
	digits[5] = '\0';

	size_t nameLen = strlen(name);
	if (nameLen >= bootNameSize)
	{
		return 0;
	}
	memcpy(bootName, name, nameLen + 1); // the length is checked above (MSVC warns on strcpy)
	memcpy(serial, name, 4);
	serial[4] = '-';
	memcpy(serial + 5, digits, 6);
	return 1;
}

const char *NativeDiscSerial_CtrRelease(const char *serial)
{
	if (serial == NULL)
	{
		return NULL;
	}
	for (size_t i = 0; i < sizeof(s_nativeDiscSerialCtr) / sizeof(s_nativeDiscSerialCtr[0]); i++)
	{
		if (strcmp(serial, s_nativeDiscSerialCtr[i].serial) == 0)
		{
			return s_nativeDiscSerialCtr[i].region;
		}
	}
	return NULL;
}
