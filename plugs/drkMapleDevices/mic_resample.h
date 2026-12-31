// mic_resample.h - turns the samples of a USB microphone into what the
// Dreamcast microphone sends.
//
// Pure logic, no libogc. A USB mic delivers 16-bit mono at its own rate (often
// 48 kHz); the Dreamcast microphone (Seaman) is sampled at 11025 Hz, or 8000 Hz
// when the game asks for it, so the stream is converted down. Each output sample
// is the average of the input samples that fall in its window, which keeps the
// worst of the aliasing out of speech; if the device is slower than the target
// the last sample is held.
//
// Follows Flycast's microphone (core/hw/maple/maple_devs.cpp, maple_microphone):
// at most 240 samples go to the game per poll, as 16-bit little-endian words.
//
// Host-testable: tests/mic_resample_test.cpp.
#ifndef MIC_RESAMPLE_H
#define MIC_RESAMPLE_H

#include <stdint.h>

#define MIC_DC_RATE_11K   11025
#define MIC_DC_RATE_8K     8000
#define MIC_DC_MAX_SAMPLES  240     // per Get_Sampling_Data

struct MicResampler
{
    uint32_t in_rate, out_rate;
    uint32_t phase;      // in input-rate units, grows by out_rate per input sample
    int32_t  acc;        // sum of the input samples of the current window
    uint32_t cnt;        // how many of them
    int16_t  last;
};

static inline void mic_resample_init(MicResampler* r, uint32_t in_rate, uint32_t out_rate)
{
    r->in_rate  = in_rate ? in_rate : 1;
    r->out_rate = out_rate;
    r->phase = 0;
    r->acc   = 0;
    r->cnt   = 0;
    r->last  = 0;
}

// Most input samples worth reading for `want_out` output samples.
static inline uint32_t mic_resample_input_for(const MicResampler* r, uint32_t want_out)
{
    return (uint32_t)(((uint64_t)want_out * r->in_rate) / (r->out_rate ? r->out_rate : 1)) + 2;
}

// Converts n_in samples; writes at most max_out. Returns the output count.
// Input is consumed whole, so call it with no more than mic_resample_input_for().
static inline uint32_t mic_resample(MicResampler* r, const int16_t* in, uint32_t n_in,
                                    int16_t* out, uint32_t max_out)
{
    uint32_t n_out = 0;

    for (uint32_t i = 0; i < n_in; i++)
    {
        r->acc += in[i];
        r->cnt++;
        r->last = in[i];
        r->phase += r->out_rate;

        while (r->phase >= r->in_rate)
        {
            r->phase -= r->in_rate;
            int16_t v = r->cnt ? (int16_t)(r->acc / (int32_t)r->cnt) : r->last;
            r->acc = 0;
            r->cnt = 0;
            if (n_out < max_out)
                out[n_out++] = v;
        }
    }
    return n_out;
}

// 16-bit samples -> the bytes the game gets: little-endian, low byte first.
static inline void mic_pack_le16(const int16_t* in, uint32_t n, uint8_t* out)
{
    for (uint32_t i = 0; i < n; i++)
    {
        uint16_t u = (uint16_t)in[i];
        out[2 * i]     = (uint8_t)(u & 0xFF);
        out[2 * i + 1] = (uint8_t)(u >> 8);
    }
}

#endif // MIC_RESAMPLE_H
