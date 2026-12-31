// Host test for plugs/drkMapleDevices/mic_resample.h (no Wii toolchain needed):
//   c++ -std=c++11 -Iplugs/drkMapleDevices tests/mic_resample_test.cpp -o /tmp/mic_test && /tmp/mic_test
#include "mic_resample.h"
#include <stdio.h>
#include <math.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main()
{
    MicResampler r;

    // 48 kHz -> 11025 Hz: one second in gives 11025 samples out (give or take one)
    mic_resample_init(&r, 48000, MIC_DC_RATE_11K);
    static int16_t in[48000], out[12000];
    for (int i = 0; i < 48000; i++) in[i] = 1000;
    uint32_t n = mic_resample(&r, in, 48000, out, 12000);
    CHECK(n >= 11024 && n <= 11026);
    for (uint32_t i = 0; i < n; i++) if (out[i] != 1000) { CHECK(out[i] == 1000); break; }   // DC level is kept

    // 48 kHz -> 8000 Hz: exactly one output per 6 inputs, the average of the six
    mic_resample_init(&r, 48000, MIC_DC_RATE_8K);
    int16_t ramp[12] = { 0, 6, 12, 18, 24, 30, 100, 100, 100, 100, 100, 100 };
    int16_t o2[4];
    n = mic_resample(&r, ramp, 12, o2, 4);
    CHECK(n == 2);
    CHECK(o2[0] == 15);
    CHECK(o2[1] == 100);

    // the window carries over between calls (a stream read in small chunks gives the same samples)
    mic_resample_init(&r, 44100, MIC_DC_RATE_11K);
    static int16_t sig[4410], whole[1200], parts[1200];
    for (int i = 0; i < 4410; i++) sig[i] = (int16_t)(8000 * sin(i * 0.05));
    uint32_t nw = mic_resample(&r, sig, 4410, whole, 1200);
    mic_resample_init(&r, 44100, MIC_DC_RATE_11K);
    uint32_t np = 0;
    for (int off = 0; off < 4410; off += 37)
    {
        uint32_t chunk = (4410 - off) < 37 ? (4410 - off) : 37;
        np += mic_resample(&r, sig + off, chunk, parts + np, 1200 - np);
    }
    CHECK(nw == np);
    for (uint32_t i = 0; i < nw && i < np; i++) if (whole[i] != parts[i]) { CHECK(whole[i] == parts[i]); break; }

    // output is capped at max_out
    mic_resample_init(&r, 48000, MIC_DC_RATE_11K);
    n = mic_resample(&r, in, 48000, out, 240);
    CHECK(n == 240);

    // a slower device than the target: the last sample is held, still one output per period
    mic_resample_init(&r, 8000, MIC_DC_RATE_11K);
    int16_t slow[800], o3[1200];
    for (int i = 0; i < 800; i++) slow[i] = 500;
    n = mic_resample(&r, slow, 800, o3, 1200);
    CHECK(n >= 1101 && n <= 1103);
    for (uint32_t i = 0; i < n; i++) if (o3[i] != 500) { CHECK(o3[i] == 500); break; }

    // the Wii Speak samples at the rate the game asked for: samples pass through unchanged
    mic_resample_init(&r, 11025, MIC_DC_RATE_11K);
    int16_t same[6] = { 1, -2, 300, -400, 5000, -32768 }, o4[6];
    n = mic_resample(&r, same, 6, o4, 6);
    CHECK(n == 6);
    for (int i = 0; i < 6; i++) if (o4[i] != same[i]) { CHECK(o4[i] == same[i]); break; }
    mic_resample_init(&r, 8000, MIC_DC_RATE_8K);
    n = mic_resample(&r, same, 6, o4, 6);
    CHECK(n == 6 && o4[5] == -32768);

    // the input to read for one poll
    mic_resample_init(&r, 48000, MIC_DC_RATE_11K);
    CHECK(mic_resample_input_for(&r, 240) == 240 * 48000 / 11025 + 2);

    // bytes: little-endian, low byte first, negative values as two's complement
    int16_t s[3] = { 0x1234, -2, -32768 };
    uint8_t b[6];
    mic_pack_le16(s, 3, b);
    CHECK(b[0] == 0x34 && b[1] == 0x12);
    CHECK(b[2] == 0xFE && b[3] == 0xFF);
    CHECK(b[4] == 0x00 && b[5] == 0x80);

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("mic_resample: all checks passed\n");
    return 0;
}
