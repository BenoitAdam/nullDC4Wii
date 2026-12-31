#pragma once
#include "common.h"

// A burned Dreamcast disc (CD-R: the same self-boot discs a .cdi holds) read
// straight from a USB CD/DVD drive. It is picked from the file browser, which
// passes this name where a disc image path would go; it has no extension and no
// colon so everything that turns the path into a file name (custom .cfg, preset
// lookup) still gets something legal on FAT.
#define USBDISC_PATH "usbdisc"

extern "C" bool        usbdisc_is_path(const char* path);
// Finds the drive, waits for the disc and reads its table of contents.
// Returns NULL when the disc is ready, else a short reason for the player.
extern "C" const char* usbdisc_open(void);
extern "C" void        usbdisc_close(void);

void usbdisc_DriveReadSector(u8 * buff,u32 StartSector,u32 SectorCount,u32 secsz);
void usbdisc_DriveGetTocInfo(TocInfo* toc,DiskArea area);
u32  usbdisc_DriveGetDiscType();
void usbdisc_GetSessionsInfo(SessionInfo* sessions);
bool usbdisc_init(char* file);
void usbdisc_term();
