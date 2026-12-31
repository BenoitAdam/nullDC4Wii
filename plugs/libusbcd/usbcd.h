/*
 * usbcd - USB Mass Storage (Bulk-Only Transport) driver for optical drives,
 * speaking SCSI/MMC directly so we can read raw 2352-byte CD sectors.
 *
 * libogc's usbstorage only knows READ(10) on 512/2048-byte blocks; the Dreamcast
 * side needs READ CD and the full TOC. Taken from quatric/vibribbon-wii.
 */
#ifndef USBCD_H
#define USBCD_H

#include <gctypes.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CD_FRAME_BYTES         2352

/* Largest single READ CD request (sectors). Bounded by the MEM2 bounce buffer. */
#define USBCD_MAX_READ_SECTORS 16

/* usbcd_scsi() return codes */
#define USBCD_OK               0
#define USBCD_CHECK            1  /* CHECK CONDITION; see usbcd_last_sense() */
#define USBCD_ENODEV           -1 /* no drive open */
#define USBCD_ETIMEOUT         -2
#define USBCD_EIO              -3 /* transport / protocol failure */
#define USBCD_EINVAL           -4
#define USBCD_EPHASE           -5

typedef struct {
    u8 key, asc, ascq;
} cd_sense_t;

int usbcd_init(void);
int usbcd_probe(void); /* 1 = drive opened, 0 = none found */
bool usbcd_is_open(void);
void usbcd_close(void);
int usbcd_reset(void);
const char *usbcd_name(void);
u16 usbcd_vid(void);
u16 usbcd_pid(void);
bool usbcd_highspeed(void);

/* Generic SCSI passthrough. len must be <= bounce buffer size. */
int usbcd_scsi(const u8 *cdb, int cdblen, void *data, u32 len, bool data_in, u32 timeout_s, u32 *xferred);
cd_sense_t usbcd_last_sense(void);
u32 usbcd_bounce_size(void);

int usbcd_test_unit_ready(void);
int usbcd_inquiry(u8 *peripheral_type);
int usbcd_read_full_toc(u8 *buf, u32 cap, u32 *got);
int usbcd_read_sectors(u32 lba, u32 count, bool data, void *buf);
int usbcd_start_stop(bool loej, bool start);
int usbcd_allow_removal(bool allow);
int usbcd_set_speed(u16 read_kbps);

const char *usbcd_sense_str(cd_sense_t s);

#ifdef __cplusplus
}
#endif

#endif
