// mmc_core.h - what a real CD-R in a USB drive looks like to the Dreamcast side.
//
// Pure parsing, no libogc and no USB: usbdisc.cpp hands in the reply to the MMC
// command READ TOC / PMA / ATIP with format 2 (the "full TOC": one 11-byte
// descriptor per Q-channel point, read from the lead-in of every session) and gets
// back the same things cdi.cpp works out from a .cdi header:
//   - tracks with their start FAD (= absolute MSF frame count, LBA + 150), their
//     control nibble, their session, and the FAD they end at
//   - one entry per session: first track, start FAD, lead-out FAD
//   - what kind of disc it is (data only, CD-ROM XA, or audio + data), by the
//     same rule cdi.cpp uses (devcast's GuessDiscType)
// A Dreamcast self-boot CD-R is two sessions: session 1 audio, session 2 the XA
// data track that holds IP.BIN, so the session table is what lets the boot ROM
// find it.
//
// Host-testable: tests/mmc_core_test.cpp.
#ifndef MMC_CORE_H
#define MMC_CORE_H

#include <stdint.h>
#include <string.h>

#define MMC_MAX_TRACKS    99
#define MMC_MAX_SESSIONS  99
#define MMC_TOC_DESC      11        // bytes per full-TOC descriptor

struct MmcTrack
{
    uint32_t fad;       // first FAD of the track (LBA + 150)
    uint32_t endFad;    // first FAD after it (next track, or the session's lead-out)
    uint8_t  number;    // 1..99
    uint8_t  control;   // Q-channel control nibble, bit 2 set = data
    uint8_t  session;   // 1-based
};

struct MmcSession
{
    uint8_t  firstTrack;
    uint8_t  type;      // A0 PSEC: 0x00 CD-DA / CD-ROM, 0x10 CD-i, 0x20 CD-ROM XA
    uint32_t leadOut;   // FAD of the session's lead-out
    bool     seen;
};

struct MmcDisc
{
    int        ntracks;                 // sorted by track number
    MmcTrack   tracks[MMC_MAX_TRACKS];
    int        nsessions;               // highest session number seen
    MmcSession sessions[MMC_MAX_SESSIONS];  // index = session number - 1
    uint32_t   leadOut;                 // lead-out of the last session
    bool       haveM1, haveM2, haveDA;
};

enum MmcKind { MMC_KIND_CDROM = 0, MMC_KIND_XA = 1, MMC_KIND_EXTRA = 2 };

// MSF -> FAD. FAD counts frames from 00:00:00, so it is already LBA + 150.
static inline bool mmc_msf_to_fad(uint8_t m, uint8_t s, uint8_t f, uint32_t* fad)
{
    if (m > 99 || s > 59 || f > 74)
        return false;
    *fad = ((uint32_t)m * 60 + s) * 75 + f;
    return true;
}

// Parse a READ TOC format-2 reply of `got` bytes. Returns false (with *err set to
// a short reason) when the reply cannot describe a disc. A reply cut short by the
// drive is read as far as it goes.
static inline bool mmc_parse_full_toc(const uint8_t* r, uint32_t got, MmcDisc* d, const char** err)
{
    const char* dummy;
    if (!err) err = &dummy;
    *err = 0;
    memset(d, 0, sizeof(*d));

    if (got < 4) { *err = "TOC reply too short"; return false; }
    uint32_t len = ((uint32_t)r[0] << 8) | r[1];       // bytes after these two
    uint32_t have = got - 2;
    if (len > have) len = have;                        // truncated reply
    uint32_t n = (len >= 2 ? len - 2 : 0) / MMC_TOC_DESC;

    for (uint32_t i = 0; i < n; i++)
    {
        const uint8_t* p = r + 4 + i * MMC_TOC_DESC;
        uint8_t ses = p[0], adr = p[1] >> 4, ctl = p[1] & 0x0F, point = p[3];
        uint32_t fad;
        if (adr != 1)                       // only mode-1 Q: skips B0/C0 etc.
            continue;
        if (ses < 1 || ses > MMC_MAX_SESSIONS)
            continue;
        MmcSession* s = &d->sessions[ses - 1];
        if (ses > d->nsessions) d->nsessions = ses;
        s->seen = true;

        if (point == 0xA0)
        {
            s->firstTrack = p[8];
            s->type = p[9];
        }
        else if (point == 0xA2)
        {
            if (!mmc_msf_to_fad(p[8], p[9], p[10], &fad)) { *err = "bad lead-out time"; return false; }
            s->leadOut = fad;
        }
        else if (point >= 1 && point <= 99)
        {
            if (!mmc_msf_to_fad(p[8], p[9], p[10], &fad)) { *err = "bad track time"; return false; }
            if (d->ntracks >= MMC_MAX_TRACKS) { *err = "too many tracks"; return false; }
            MmcTrack* t = &d->tracks[d->ntracks++];
            t->fad = fad; t->number = point; t->control = ctl; t->session = ses;
        }
    }

    if (d->ntracks == 0) { *err = "no tracks in TOC"; return false; }

    // Sort by track number (insertion sort, at most 99 entries) and refuse repeats.
    for (int i = 1; i < d->ntracks; i++)
    {
        MmcTrack k = d->tracks[i];
        int j = i - 1;
        while (j >= 0 && d->tracks[j].number > k.number) { d->tracks[j + 1] = d->tracks[j]; j--; }
        d->tracks[j + 1] = k;
    }
    for (int i = 1; i < d->ntracks; i++)
        if (d->tracks[i].number == d->tracks[i - 1].number) { *err = "repeated track"; return false; }

    // A session without an A0 point starts at its lowest track.
    for (int i = d->ntracks - 1; i >= 0; i--)
    {
        MmcSession* s = &d->sessions[d->tracks[i].session - 1];
        if (s->firstTrack == 0 || s->firstTrack > d->tracks[i].number)
            s->firstTrack = d->tracks[i].number;
    }

    // Where each track ends: the next track, or the lead-out if it closes a session.
    for (int i = 0; i < d->ntracks; i++)
    {
        MmcTrack* t = &d->tracks[i];
        bool last = (i + 1 == d->ntracks) || (d->tracks[i + 1].session != t->session);
        const MmcSession* s = &d->sessions[t->session - 1];
        if (last)
        {
            if (s->leadOut <= t->fad) { *err = "session without lead-out"; return false; }
            t->endFad = s->leadOut;
        }
        else
        {
            t->endFad = d->tracks[i + 1].fad;
        }
        if (t->endFad <= t->fad) { *err = "tracks out of order"; return false; }
    }
    d->leadOut = d->sessions[d->tracks[d->ntracks - 1].session - 1].leadOut;

    // Kinds of track on the disc, the way cdi.cpp counts them.
    for (int i = 0; i < d->ntracks; i++)
    {
        const MmcTrack* t = &d->tracks[i];
        if (!(t->control & 0x04))
            d->haveDA = true;
        else if (d->sessions[t->session - 1].type == 0x20)
            d->haveM2 = true;
        else
            d->haveM1 = true;
    }
    return true;
}

// devcast GuessDiscType, as cdi.cpp has it.
static inline MmcKind mmc_guess_kind(const MmcDisc* d)
{
    if (d->haveM1 && !d->haveDA && !d->haveM2) return MMC_KIND_CDROM;
    if (d->haveM2)                              return MMC_KIND_XA;
    if (d->haveDA && d->haveM1)                 return MMC_KIND_EXTRA;
    return MMC_KIND_CDROM;
}

// Index of the track holding `fad`, or -1 (inside a lead-in/-out or a gap, or
// before the first track).
static inline int mmc_track_at(const MmcDisc* d, uint32_t fad)
{
    for (int i = d->ntracks - 1; i >= 0; i--)
        if (fad >= d->tracks[i].fad)
            return fad < d->tracks[i].endFad ? i : -1;
    return -1;
}

// How many sectors one drive command may ask for from `fad`: `want`, but no more
// than `max` and never across the end of the track (the next one can be another
// mode, and across a session gap the drive would fail the whole read).
static inline uint32_t mmc_chunk(const MmcDisc* d, int track, uint32_t fad, uint32_t want, uint32_t max)
{
    uint32_t room = d->tracks[track].endFad - fad;
    if (want > max) want = max;
    return want < room ? want : room;
}

#endif
