// The disc's serial number (platform/native_disc_serial.c): SYSTEM.CNF's BOOT line -> SCUS-94426, and CTR's list.

#include "platform/native_disc_serial.h"

#include <stdio.h>
#include <string.h>

static int s_failed;

static void ExpectSerial(const char *label, const char *cnf, const char *wantName, const char *wantSerial)
{
	char name[32];
	char serial[NATIVE_DISC_SERIAL_SIZE];
	int ok = NativeDiscSerial_FromSystemCnf((const unsigned char *)cnf, strlen(cnf), name, sizeof(name), serial, sizeof(serial));
	if (wantSerial == NULL)
	{
		if (ok)
		{
			printf("FAIL %s: read \"%s\" from a SYSTEM.CNF with no serial\n", label, serial);
			s_failed++;
		}
		return;
	}
	if (!ok || (strcmp(name, wantName) != 0) || (strcmp(serial, wantSerial) != 0))
	{
		printf("FAIL %s: got %d \"%s\" \"%s\", want \"%s\" \"%s\"\n", label, ok, ok ? name : "", ok ? serial : "", wantName, wantSerial);
		s_failed++;
	}
}

int main(void)
{
	ExpectSerial("ntsc-u", "BOOT = cdrom:\\SCUS_944.26;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFFF0\r\n", "SCUS_944.26", "SCUS-94426");
	ExpectSerial("pal", "BOOT=cdrom:\\SCES_021.05;1\n", "SCES_021.05", "SCES-02105");
	ExpectSerial("lower case, cdrom0, a folder", "boot = cdrom0:\\EXE\\scps_454.70;1\r\n", "SCPS_454.70", "SCPS-45470");
	ExpectSerial("after other lines", "TCB = 4\r\n  BOOT = cdrom:SCPS_913.28;1\r\n", "SCPS_913.28", "SCPS-91328");
	ExpectSerial("no BOOT line", "TCB = 4\r\nEVENT = 10\r\n", NULL, NULL);
	ExpectSerial("BOOTX is no BOOT", "BOOTX = cdrom:\\SCUS_944.26;1\r\n", NULL, NULL);
	ExpectSerial("no serial name", "BOOT = cdrom:\\PSX.EXE;1\r\n", NULL, NULL);
	ExpectSerial("four digits", "BOOT = cdrom:\\SCUS_944.2;1\r\n", NULL, NULL);
	ExpectSerial("six digits", "BOOT = cdrom:\\SCUS_944.266;1\r\n", NULL, NULL);
	ExpectSerial("empty", "", NULL, NULL);

	// beard's list (2026-12-06): all CTR, only the NTSC-U release plays.
	const char *ctr[] = {"SCUS-94426", "SCPS-45470", "SCPS-10118", "SCPS-91328", "SCPS-91230", "SCES-02105"};
	for (size_t i = 0; i < sizeof(ctr) / sizeof(ctr[0]); i++)
	{
		if (NativeDiscSerial_CtrRelease(ctr[i]) == NULL)
		{
			printf("FAIL %s is CTR\n", ctr[i]);
			s_failed++;
		}
	}
	if ((NativeDiscSerial_CtrRelease("SLUS-00594") != NULL) || (NativeDiscSerial_CtrRelease(NULL) != NULL) ||
	    (strcmp(NativeDiscSerial_CtrRelease(NATIVE_DISC_SERIAL_PLAYS), "NTSC-U") != 0) ||
	    (strcmp(NativeDiscSerial_CtrRelease("SCES-02105"), "PAL") != 0))
	{
		printf("FAIL the CTR list\n");
		s_failed++;
	}

	if (s_failed == 0)
	{
		printf("disc serial: all passed\n");
	}
	return s_failed == 0 ? 0 : 1;
}
