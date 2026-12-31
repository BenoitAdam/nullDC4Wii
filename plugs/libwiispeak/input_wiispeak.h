/* Wii Speak (P-Mic) driver for libogc homebrew.
 *
 * Reimplements the RVL SDK's PMIC library on top of libogc's /dev/usb/oh0
 * wrapper.  Register numbers and the boot sequence were recovered from
 * pmic.a and cross-checked against Dolphin's emulated device.
 *
 * The firmware itself is Nintendo's and is not part of this repository: the caller
 * reads it from a file (see drkMapleMic.cpp).
 */

#ifndef INPUT_WIISPEAK_H
#define INPUT_WIISPEAK_H

#include <gctypes.h>

#ifdef __cplusplus
extern "C" {
#endif

#define WS_VID 0x057E
#define WS_PID 0x0308

/* Sampling frequency (SAMPLER_FREQ). */
#define WS_FREQ_8KHZ  0x0000
#define WS_FREQ_11KHZ 0x0001
#define WS_FREQ_16KHZ 0x0003 /* default */

/* Microphone ADC gain (SAMPLER_GAIN). */
#define WS_GAIN_00dB 0x0000
#define WS_GAIN_15dB 0x0001
#define WS_GAIN_30dB 0x0002
#define WS_GAIN_36dB 0x0003 /* default */

/* Errors.  USB-level failures are returned as-is (always negative). */
#define WS_OK          0
#define WS_ENODEV     -1
#define WS_EINVAL     -2
#define WS_ESTATE     -3
#define WS_EFIRMWARE  -4
#define WS_ENOMEM     -5
#define WS_ETIMEOUT   -6
#define WS_ECANCEL    -7

/* Returns the sample rate in Hz for a WS_FREQ_* constant. */
u32 WS_FreqToHz(u16 freq);

/* Where the boot steps and WS_Diagnose() report go, e.g. WS_SetLog(printf).
 * Nothing is printed until this is set. */
void WS_SetLog(int (*print)(const char *fmt, ...));

/* Polled during WS_Open()'s long waits; returning true abandons the open
 * with WS_ECANCEL. */
void WS_SetCancel(bool (*cancel)(void));

/* Opens the device and boots it with `firmware` (PMIC_FIRM_DATA from the
 * SDK's pmic.a -- see tools/extract_pmic_firmware.py).  The mic ignores every
 * other request until this has completed. */
s32 WS_Open(const void *firmware, u32 firmware_size);

s32 WS_Close(void);

/* Reports (through WS_SetLog) the IOS version, which USB interfaces IOS is offering, and every
 * device it can see.  Call this when WS_Open() reports WS_ENODEV. */
void WS_Diagnose(void);

/* Settings.  Only valid between WS_Open() and WS_Close(). */
s32 WS_SetFreq(u16 freq);
s32 WS_GetFreq(u16 *freq);
s32 WS_SetGain(u16 gain);
s32 WS_SetMute(bool mute);
s32 WS_SetEcReset(bool reset);

/* Acoustic signal processing (echo canceller + AGC).  With it enabled the
 * usable band is capped near 11 kHz even when sampling at 16 kHz, so a plain
 * recorder wants it off. */
s32 WS_SetSignalProcessing(bool enable);

/* Instantaneous send level, as used by the SDK's level meter. */
s32 WS_GetSendLevel(u16 *level);

/* Streaming.  WS_Start() spawns the transfer threads; samples then accumulate
 * in an internal ring buffer until read. */
s32 WS_Start(void);
s32 WS_Stop(void);

/* For experiments, before WS_Open(): IN transfers kept in flight (1 or 2)
 * and whether the OUT (echo-canceller reference) stream runs at all. */
void WS_SetStreams(int in_slots, bool out_stream);

/* For experiments: 0 feeds the OUT stream silence, 1 a 1 kHz tone. */
void WS_SetOutSignal(int mode);

/* For experiments, before WS_Open(): how long to wait after the firmware
 * upload (default 300 ms), and whether to skip the reset before it. */
void WS_SetBoot(int wait_ms, bool skip_reset);

/* For experiments: packets per IN transfer, 1 to 16 (default 8). */
void WS_SetInPackets(int n);

/* For experiments: resubmit isochronous transfers from the completion
 * callback, as the SDK does, instead of from worker threads. */
void WS_SetCallbackMode(bool on);

/* Stops the transfer threads from queueing anything new, without waiting
 * for them or talking to the mic -- for the emergency exit. */
void WS_Quiesce(void);

/* Copies up to `max_samples` host-endian 16-bit mono samples out of the ring
 * buffer and returns how many were taken. */
u32 WS_Read(s16 *dst, u32 max_samples);

/* Samples currently buffered, and the count dropped to overrun since
 * WS_Start().  A non-zero drop count means the consumer is too slow. */
u32 WS_Available(void);
u32 WS_Dropped(void);

/* ---- debugging ---------------------------------------------------------- */

/* Sends one raw 10-byte register command.  With out1/out2 NULL it is a pure
 * write; otherwise the reply is read back. */
s32 WS_RawCommand(u8 reg, u16 arg1, u16 arg2, u16 *out1, u16 *out2);

#define WS_ISO_PACKETS 8
#define WS_ISO_PKTSIZE 32

typedef struct {
	u32 in_calls, in_errors, in_samples;
	u32 out_calls, out_errors;
	s32 last_in_ret, last_out_ret;
	u16 last_sizes[WS_ISO_PACKETS];
	int last_layout;
	/* OUT size table as IOS left it: OHCI condition code in the top
	 * nibble, length below.  Diagnostic. */
	u16 last_out_sizes[WS_ISO_PACKETS];
} ws_stats;

void WS_GetStats(ws_stats *out);

/* Called from the IN worker with every completed transfer, before any
 * interpretation: the ioctl result, the packet size table as IOS left it,
 * and the whole WS_ISO_PACKETS * WS_ISO_PKTSIZE landing buffer. */
typedef void (*ws_iso_tap)(s32 ret, const u16 *sizes, const u8 *buf);
void WS_SetIsoTap(ws_iso_tap tap);

/* How samples are pulled out of an IN transfer.  AUTO uses SLOTS when IOS
 * rewrote the packet sizes and PACKED otherwise. */
#define WS_LAYOUT_AUTO   0
#define WS_LAYOUT_PACKED 1 /* `ret` bytes from the start of the buffer */
#define WS_LAYOUT_SLOTS  2 /* sizes[i] bytes from each 32-byte slot */
void WS_SetLayout(int layout);
int WS_GetLayout(void);

/* Byte-swap every sample (for testing a little-endian device). */
void WS_SetSwap(bool swap);
bool WS_GetSwap(void);

#ifdef __cplusplus
}
#endif

#endif /* INPUT_WIISPEAK_H */
