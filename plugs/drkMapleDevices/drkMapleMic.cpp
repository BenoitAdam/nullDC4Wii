// drkMapleMic.cpp
// Dreamcast microphone (Seaman) from a USB microphone plugged into the Wii.
//
// maple_microphone (dc/maple/maple_devs.cpp) calls Mic_Start() / Mic_Stop() when
// the game switches sampling on and off and Mic_Read() whenever it asks for
// samples. The USB side is plugs/libusbmic (any USB Audio Class microphone, the
// kind that needs no driver on a PC); mic_resample.h converts what it delivers
// (usually 48 kHz) to the 11025 Hz, or 8000 Hz, the game expects.
//
// The microphone is player 1's: one USB mic, one stream.
//
// The USB mic is looked for when the game starts sampling, and again every two
// seconds while it is sampling and none is open, so a mic can be plugged in late.

#include "plugins/plugin_header.h"
#include <gccore.h>
#include <ogc/lwp_watchdog.h>
#include <string.h>
#include <stdio.h>
#include "plugs/libusbmic/input_usbmic.h"
#include "mic_resample.h"

#define MIC_RETRY_MS    2000
#define MIC_IN_MAX      2048        // input samples read per poll, at most

static bool         s_sampling  = false;
static bool         s_eight_khz = false;
static bool         s_open      = false;
static u32          s_lastTry   = 0;
static MicResampler s_rs;
static s16          s_in[MIC_IN_MAX];
static s16          s_out[MIC_DC_MAX_SAMPLES + 2];

static inline u32 now_ms(void)
{
    return (u32)ticks_to_millisecs(gettime());
}

static void mic_open(void)
{
    s_lastTry = now_ms();

    um_info info;
    if (UM_Open(&info) < 0)
        return;
    if (UM_Start() < 0)
    {
        UM_Close();
        return;
    }
    s_open = true;
    mic_resample_init(&s_rs, info.rate, s_eight_khz ? MIC_DC_RATE_8K : MIC_DC_RATE_11K);
    printf("[Mic] %s: %u Hz, %u ch, %u bit -> %u Hz\n", info.name,
           (unsigned)info.rate, (unsigned)info.channels, (unsigned)info.bits,
           (unsigned)(s_eight_khz ? MIC_DC_RATE_8K : MIC_DC_RATE_11K));
}

static void mic_close(void)
{
    if (!s_open)
        return;
    UM_Stop();
    UM_Close();
    s_open = false;
}

// The game switched sampling on (at 8 kHz, or the default 11.025 kHz).
extern "C" void Mic_Start(int eight_khz)
{
    s_eight_khz = eight_khz != 0;
    s_sampling  = true;
    mic_close();           // a rate change restarts the stream at the new rate
    mic_open();
    if (!s_open)
        printf("[Mic] no USB microphone found, will look again\n");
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

    if (!s_open)
    {
        if ((u32)(now_ms() - s_lastTry) < MIC_RETRY_MS)
            return 0;
        mic_open();
        if (!s_open)
            return 0;
    }

    if (max_samples > MIC_DC_MAX_SAMPLES)
        max_samples = MIC_DC_MAX_SAMPLES;

    u32 want_in = mic_resample_input_for(&s_rs, max_samples);
    if (want_in > MIC_IN_MAX)
        want_in = MIC_IN_MAX;

    // The game polls slower than real time when it runs below full speed:
    // keep the delay bounded by dropping the oldest samples, not by growing it.
    u32 avail = UM_Available();
    while (avail > 2 * want_in)
    {
        u32 drop = avail - 2 * want_in;
        if (drop > MIC_IN_MAX)
            drop = MIC_IN_MAX;
        u32 got = UM_Read(s_in, drop);
        if (got == 0)
            break;
        avail -= got;
    }

    u32 n_in  = UM_Read(s_in, want_in);
    u32 n_out = mic_resample(&s_rs, s_in, n_in, s_out, max_samples);
    mic_pack_le16(s_out, n_out, bytes);
    return n_out;
}

// Exit path: stop the transfer thread and release the device.
extern "C" void Mic_Shutdown(void)
{
    s_sampling = false;
    mic_close();
}
