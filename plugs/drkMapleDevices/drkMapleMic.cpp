// drkMapleMic.cpp
// Dreamcast microphone (Seaman) from a microphone plugged into the Wii: a USB
// Audio Class microphone, or a Wii Speak.
//
// maple_microphone (dc/maple/maple_devs.cpp) calls Mic_Start() / Mic_Stop() when
// the game switches sampling on and off and Mic_Read() whenever it asks for
// samples. Two sources feed it:
//   - plugs/libusbmic: any USB Audio Class microphone, the kind that needs no
//     driver on a PC. It delivers at its own rate (usually 48 kHz) and
//     mic_resample.h converts that to the 11025 Hz, or 8000 Hz, the game expects.
//   - plugs/libwiispeak: the Wii Speak (057e:0308). It is not a USB audio device:
//     it takes Nintendo's PMIC firmware at every start, which is not part of this
//     program, so the player puts it next to the program as pmic_firm.bin (the
//     file libwiiinput's `make firmware` pulls out of the RVL SDK's pmic.a). The
//     Wii Speak samples at 8000 or 11025 Hz itself, so nothing is converted.
//
// The microphone is player 1's: one mic, one stream. A Wii Speak, when one is
// attached and the firmware file is there, wins over a USB microphone.
//
// The mic is looked for when the game starts sampling, and again every two
// seconds while it is sampling and none is open, so a mic can be plugged in late.
// A Wii Speak that is attached but will not boot is not retried until the game
// starts sampling again: booting it takes seconds and the game stands still for them.

#include "plugins/plugin_header.h"
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <ogc/usb.h>
#include <malloc.h>
#include <string.h>
#include <stdio.h>
#include "plugs/libusbmic/input_usbmic.h"
#include "plugs/libwiispeak/input_wiispeak.h"
#include "mic_resample.h"

#define MIC_RETRY_MS    2000
#define MIC_IN_MAX      2048        // input samples read per poll, at most

// Where the Wii Speak's firmware is looked for: the program's own folder (the
// loader makes it the current directory). Any size up to this is accepted; the
// firmware from the RVL SDK is 97,480 bytes.
#define PMIC_FIRM_FILE  "pmic_firm.bin"
#define PMIC_FIRM_MAX   (256 * 1024)

enum MicSource { SRC_NONE, SRC_USB, SRC_SPEAK };

static bool         s_sampling  = false;
static bool         s_eight_khz = false;
static MicSource    s_src       = SRC_NONE;
static u32          s_lastTry   = 0;
static bool         s_wsFailed  = false;   // attached Wii Speak that would not boot
static u8*          s_fw        = NULL;    // firmware, kept once read
static u32          s_fwSize    = 0;
static MicResampler s_rs;
static s16          s_in[MIC_IN_MAX];
static s16          s_out[MIC_DC_MAX_SAMPLES + 2];

static inline u32 now_ms(void)
{
    return (u32)ticks_to_millisecs(gettime());
}

// ─── Wii Speak ───────────────────────────────────────────────────────────────

// Is a Wii Speak plugged in? Cheap enough to ask every two seconds.
static bool speak_present(void)
{
    usb_device_entry list[16] ATTRIBUTE_ALIGN(32);
    u8 count = 0;

    memset(list, 0, sizeof(list));
    if (USB_Initialize() < 0)
        return false;
    if (USB_GetDeviceList(list, 16, 0, &count) < 0)
        return false;
    for (u8 i = 0; i < count && i < 16; i++)
        if (list[i].vid == WS_VID && list[i].pid == WS_PID)
            return true;
    return false;
}

static bool load_firmware(void)
{
    if (s_fw)
        return true;

    FILE* f = fopen(PMIC_FIRM_FILE, "rb");
    if (!f)
    {
        printf("[Mic] Wii Speak found, but %s is not next to the program\n", PMIC_FIRM_FILE);
        return false;
    }
    fseek(f, 0, SEEK_END);
    long size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (size <= 0 || size > PMIC_FIRM_MAX)
    {
        printf("[Mic] %s has an odd size (%ld bytes), not used\n", PMIC_FIRM_FILE, size);
        fclose(f);
        return false;
    }
    u8* buf = (u8*)malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, f) != (size_t)size)
    {
        printf("[Mic] could not read %s\n", PMIC_FIRM_FILE);
        free(buf);
        fclose(f);
        return false;
    }
    fclose(f);
    s_fw     = buf;
    s_fwSize = (u32)size;
    printf("[Mic] %s: %u bytes\n", PMIC_FIRM_FILE, (unsigned)s_fwSize);
    return true;
}

static bool speak_open(void)
{
    if (!load_firmware())
    {
        s_wsFailed = true;      // the file will not appear by itself: ask again at the next start
        return false;
    }

    const u16 freq = s_eight_khz ? WS_FREQ_8KHZ : WS_FREQ_11KHZ;
    WS_SetLog(printf);          // a handful of lines per attempt, into the log
    s32 r = WS_Open(s_fw, s_fwSize);
    if (r == WS_OK)
        r = WS_SetFreq(freq);
    if (r == WS_OK)
        r = WS_SetSignalProcessing(false);   // echo canceller and AGC off: plain speech
    if (r == WS_OK)
        r = WS_Start();
    if (r != WS_OK)
    {
        printf("[Mic] Wii Speak did not start (%d)\n", (int)r);
        WS_Close();
        s_wsFailed = true;
        return false;
    }
    mic_resample_init(&s_rs, WS_FreqToHz(freq), s_eight_khz ? MIC_DC_RATE_8K : MIC_DC_RATE_11K);
    printf("[Mic] Wii Speak: %u Hz\n", (unsigned)WS_FreqToHz(freq));
    return true;
}

// ─── USB Audio Class microphone ──────────────────────────────────────────────

static bool usb_open(void)
{
    um_info info;
    if (UM_Open(&info) < 0)
        return false;
    if (UM_Start() < 0)
    {
        UM_Close();
        return false;
    }
    mic_resample_init(&s_rs, info.rate, s_eight_khz ? MIC_DC_RATE_8K : MIC_DC_RATE_11K);
    printf("[Mic] %s: %u Hz, %u ch, %u bit -> %u Hz\n", info.name,
           (unsigned)info.rate, (unsigned)info.channels, (unsigned)info.bits,
           (unsigned)(s_eight_khz ? MIC_DC_RATE_8K : MIC_DC_RATE_11K));
    return true;
}

// ─── source selection ────────────────────────────────────────────────────────

static void mic_open(void)
{
    s_lastTry = now_ms();

    if (!s_wsFailed && speak_present())
    {
        if (speak_open())
        {
            s_src = SRC_SPEAK;
            return;
        }
        // an attached Wii Speak that will not boot: use a USB microphone if there is one
    }
    if (usb_open())
        s_src = SRC_USB;
}

static void mic_close(void)
{
    if (s_src == SRC_USB)
    {
        UM_Stop();
        UM_Close();
    }
    else if (s_src == SRC_SPEAK)
    {
        WS_Stop();
        WS_Close();
    }
    s_src = SRC_NONE;
}

static u32 src_available(void)
{
    return s_src == SRC_SPEAK ? WS_Available() : UM_Available();
}

static u32 src_read(s16* dst, u32 n)
{
    return s_src == SRC_SPEAK ? WS_Read(dst, n) : UM_Read(dst, n);
}

// The game switched sampling on (at 8 kHz, or the default 11.025 kHz).
extern "C" void Mic_Start(int eight_khz)
{
    s_eight_khz = eight_khz != 0;
    s_sampling  = true;
    s_wsFailed  = false;   // a new start is a new chance for a Wii Speak that failed before
    mic_close();           // a rate change restarts the stream at the new rate
    mic_open();
    if (s_src == SRC_NONE)
        printf("[Mic] no microphone found, will look again\n");
}

extern "C" void Mic_Stop(void)
{
    s_sampling = false;
    mic_close();
}

// Up to max_samples (at most 240) 16-bit samples as the bytes the game gets,
// little-endian. Returns how many samples were written. 0 when there is no mic.
extern "C" unsigned int Mic_Read(unsigned char* bytes, unsigned int max_samples)
{
    if (!s_sampling)
        return 0;

    if (s_src == SRC_NONE)
    {
        if ((u32)(now_ms() - s_lastTry) < MIC_RETRY_MS)
            return 0;
        mic_open();
        if (s_src == SRC_NONE)
            return 0;
    }

    if (max_samples > MIC_DC_MAX_SAMPLES)
        max_samples = MIC_DC_MAX_SAMPLES;

    u32 want_in = mic_resample_input_for(&s_rs, max_samples);
    if (want_in > MIC_IN_MAX)
        want_in = MIC_IN_MAX;

    // The game polls slower than real time when it runs below full speed:
    // keep the delay bounded by dropping the oldest samples, not by growing it.
    u32 avail = src_available();
    while (avail > 2 * want_in)
    {
        u32 drop = avail - 2 * want_in;
        if (drop > MIC_IN_MAX)
            drop = MIC_IN_MAX;
        u32 got = src_read(s_in, drop);
        if (got == 0)
            break;
        avail -= got;
    }

    u32 n_in  = src_read(s_in, want_in);
    u32 n_out = mic_resample(&s_rs, s_in, n_in, s_out, max_samples);
    mic_pack_le16(s_out, n_out, bytes);
    return n_out;
}

// Exit path: stop the transfer threads and release the device.
extern "C" void Mic_Shutdown(void)
{
    s_sampling = false;
    mic_close();
}
