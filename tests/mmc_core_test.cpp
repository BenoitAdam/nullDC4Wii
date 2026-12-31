// Host test for plugs/ImgReader/mmc_core.h (no Wii toolchain needed):
//   c++ -std=c++11 -Wall -Wextra -Iplugs/ImgReader tests/mmc_core_test.cpp -o /tmp/mmc_test && /tmp/mmc_test
#include "mmc_core.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// Builds a READ TOC format-2 reply.
struct Toc
{
    uint8_t buf[4 + 40 * MMC_TOC_DESC];
    int n;
    Toc() : n(0) { memset(buf, 0, sizeof(buf)); }
    void add(uint8_t ses, uint8_t adr, uint8_t ctl, uint8_t point, uint32_t fad, uint8_t pmin = 0xFF, uint8_t psec = 0)
    {
        uint8_t* p = buf + 4 + n * MMC_TOC_DESC;
        p[0] = ses; p[1] = (uint8_t)((adr << 4) | ctl); p[3] = point;
        if (pmin != 0xFF)                    // A0/A1: PMIN carries a track number
        {
            p[8] = pmin; p[9] = psec; p[10] = 0;
        }
        else
        {
            p[8] = (uint8_t)(fad / 75 / 60); p[9] = (uint8_t)(fad / 75 % 60); p[10] = (uint8_t)(fad % 75);
        }
        n++;
        uint32_t len = 2 + n * MMC_TOC_DESC;
        buf[0] = (uint8_t)(len >> 8); buf[1] = (uint8_t)len; buf[2] = 1; buf[3] = ses;
    }
    uint32_t size() const { return 4 + n * MMC_TOC_DESC; }
};

// Dreamcast self-boot CD-R: session 1 = audio track 1, session 2 = XA data track 2.
static void selfboot(Toc& t)
{
    t.add(1, 1, 0, 0xA0, 0, 1, 0x00);
    t.add(1, 1, 0, 0xA1, 0, 1, 0);
    t.add(1, 1, 0, 0xA2, 5150);
    t.add(1, 1, 0, 1, 150);                  // audio
    t.add(1, 5, 0, 0xB0, 99999);             // multisession pointer: must be ignored
    t.add(2, 1, 4, 0xA0, 0, 2, 0x20);        // XA
    t.add(2, 1, 4, 0xA1, 0, 2, 0);
    t.add(2, 1, 4, 0xA2, 61852);
    t.add(2, 1, 4, 2, 16550);                // data
}

static void test_selfboot()
{
    Toc t; selfboot(t);
    MmcDisc d; const char* err = 0;
    CHECK(mmc_parse_full_toc(t.buf, t.size(), &d, &err));
    CHECK(d.ntracks == 2 && d.nsessions == 2);
    CHECK(d.tracks[0].number == 1 && d.tracks[0].fad == 150 && d.tracks[0].endFad == 5150);
    CHECK(d.tracks[0].session == 1 && !(d.tracks[0].control & 4));
    CHECK(d.tracks[1].number == 2 && d.tracks[1].fad == 16550 && d.tracks[1].endFad == 61852);
    CHECK(d.tracks[1].session == 2 && (d.tracks[1].control & 4));
    CHECK(d.sessions[0].firstTrack == 1 && d.sessions[1].firstTrack == 2);
    CHECK(d.sessions[1].type == 0x20);
    CHECK(d.leadOut == 61852);
    CHECK(d.haveDA && d.haveM2 && !d.haveM1);
    CHECK(mmc_guess_kind(&d) == MMC_KIND_XA);
}

static void test_lookup()
{
    Toc t; selfboot(t);
    MmcDisc d; mmc_parse_full_toc(t.buf, t.size(), &d, 0);
    CHECK(mmc_track_at(&d, 100) == -1);          // before the first track
    CHECK(mmc_track_at(&d, 150) == 0);
    CHECK(mmc_track_at(&d, 5149) == 0);
    CHECK(mmc_track_at(&d, 5150) == -1);         // session 1 lead-out
    CHECK(mmc_track_at(&d, 16549) == -1);        // the gap
    CHECK(mmc_track_at(&d, 16550) == 1);
    CHECK(mmc_track_at(&d, 61851) == 1);
    CHECK(mmc_track_at(&d, 61852) == -1);
    CHECK(mmc_chunk(&d, 0, 150, 100, 16) == 16);     // capped by the drive limit
    CHECK(mmc_chunk(&d, 0, 5140, 100, 16) == 10);    // capped by the track end
    CHECK(mmc_chunk(&d, 1, 61851, 4, 16) == 1);
    CHECK(mmc_chunk(&d, 1, 16550, 3, 16) == 3);
}

static void test_data_only()
{
    Toc t;                                       // plain data CD, mode 1
    t.add(1, 1, 4, 0xA0, 0, 1, 0x00);
    t.add(1, 1, 4, 0xA1, 0, 1, 0);
    t.add(1, 1, 4, 0xA2, 90150);
    t.add(1, 1, 4, 1, 150);
    MmcDisc d;
    CHECK(mmc_parse_full_toc(t.buf, t.size(), &d, 0));
    CHECK(d.haveM1 && !d.haveM2 && !d.haveDA);
    CHECK(mmc_guess_kind(&d) == MMC_KIND_CDROM);
    CHECK(d.nsessions == 1 && d.leadOut == 90150);
}

static void test_extra()
{
    Toc t;                                       // CD-Extra: audio, then mode 1 data
    t.add(1, 1, 0, 0xA0, 0, 1, 0x00);
    t.add(1, 1, 0, 0xA1, 0, 1, 0);
    t.add(1, 1, 0, 0xA2, 5150);
    t.add(1, 1, 0, 1, 150);
    t.add(2, 1, 4, 0xA0, 0, 2, 0x00);
    t.add(2, 1, 4, 0xA1, 0, 2, 0);
    t.add(2, 1, 4, 0xA2, 40000);
    t.add(2, 1, 4, 2, 16550);
    MmcDisc d;
    CHECK(mmc_parse_full_toc(t.buf, t.size(), &d, 0));
    CHECK(d.haveDA && d.haveM1 && !d.haveM2);
    CHECK(mmc_guess_kind(&d) == MMC_KIND_EXTRA);
}

static void test_order_and_bad()
{
    // Descriptors out of order still come out sorted by track number.
    Toc t;
    t.add(1, 1, 4, 0xA2, 30000);
    t.add(1, 1, 0, 2, 9000);
    t.add(1, 1, 0, 1, 150);
    MmcDisc d; const char* err = 0;
    CHECK(mmc_parse_full_toc(t.buf, t.size(), &d, &err));
    CHECK(d.tracks[0].number == 1 && d.tracks[0].endFad == 9000 && d.tracks[1].number == 2);
    CHECK(d.sessions[0].firstTrack == 1);                      // no A0: lowest track

    Toc e; MmcDisc x;
    CHECK(!mmc_parse_full_toc(e.buf, 3, &x, &err));            // shorter than the header
    CHECK(!mmc_parse_full_toc(e.buf, e.size(), &x, &err));     // nothing in it

    Toc nolo;                                                  // no lead-out for the session
    nolo.add(1, 1, 4, 1, 150);
    CHECK(!mmc_parse_full_toc(nolo.buf, nolo.size(), &x, &err));
    CHECK(err && strstr(err, "lead-out"));

    Toc dup;                                                   // same track twice
    dup.add(1, 1, 4, 0xA2, 30000);
    dup.add(1, 1, 4, 1, 150);
    dup.add(1, 1, 4, 1, 150);
    CHECK(!mmc_parse_full_toc(dup.buf, dup.size(), &x, &err));

    Toc badmsf;                                                // seconds field 60
    badmsf.add(1, 1, 4, 0xA2, 30000);
    badmsf.add(1, 1, 4, 1, 150);
    badmsf.buf[4 + MMC_TOC_DESC + 9] = 60;
    CHECK(!mmc_parse_full_toc(badmsf.buf, badmsf.size(), &x, &err));

    // A reply the drive cut in the middle of a descriptor reads up to the last whole one.
    Toc s; selfboot(s);
    CHECK(mmc_parse_full_toc(s.buf, 4 + 4 * MMC_TOC_DESC + 5, &x, &err));
    CHECK(x.ntracks == 1 && x.nsessions == 1 && x.leadOut == 5150);
}

int main()
{
    test_selfboot();
    test_lookup();
    test_data_only();
    test_extra();
    test_order_and_bad();
    if (fails) { printf("%d failure(s)\n", fails); return 1; }
    printf("mmc_core_test: all passed\n");
    return 0;
}
