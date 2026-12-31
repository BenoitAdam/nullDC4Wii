// cue_core.h - Redump Dreamcast cue sheets (GD-ROM: one .bin per track + a .cue).
//
// Pure parsing, no libogc and no file access of its own: the caller says how big
// a track file is. It works out where every track starts on the disc the way
// Flycast does (core/imgread/cue.cpp, cue_parse):
//   - the disc starts at FAD 150; each FILE adds its size in sectors
//   - "REM HIGH-DENSITY AREA" moves to FAD 45000 + 150, where track 3 must start
//   - INDEX 01 gives the track's start inside its file, so the sectors stored
//     before it (the pregap in INDEX 00) are skipped by the file offset
//   - PREGAP lines (a gap that is not in the file) push the track on
//   - a track ends where the next begins
// Only GD-ROM dumps are taken: a cue sheet without HIGH-DENSITY AREA, or with
// REM SESSION, is refused with a message.
//
// Host-testable: tests/cue_core_test.cpp.
#ifndef CUE_CORE_H
#define CUE_CORE_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>

#define CUE_MAX_TRACKS  99
#define CUE_NAME_MAX    256
#define CUE_ERR_MAX     96
#define CUE_HD_FAD      (45000 + 150)

struct CueTrack
{
    uint32_t startFad;          // first FAD of INDEX 01 (LBA + 150)
    uint32_t endFad;            // last FAD of the track
    uint32_t secSize;           // bytes per sector in the file
    uint32_t offset;            // byte offset of INDEX 01 in the file
    uint8_t  ctrl;              // 4 = data, 0 = audio
    char     file[CUE_NAME_MAX];// file name as written in the cue sheet
};

struct CueDisc
{
    int      count;
    CueTrack tracks[CUE_MAX_TRACKS];
    char     error[CUE_ERR_MAX];
};

// Size in bytes of a track file; false when it cannot be read.
typedef bool (*CueFileSizeFn)(const char* name, uint64_t* size, void* ctx);

static inline uint32_t cue_sector_size(const char* type)
{
    if (!strcmp(type, "AUDIO"))      return 2352;
    if (!strcmp(type, "CDG"))        return 2352;
    if (!strcmp(type, "MODE1/2048")) return 2048;
    if (!strcmp(type, "MODE1/2352")) return 2352;
    if (!strcmp(type, "MODE2/2336")) return 2336;
    if (!strcmp(type, "MODE2/2352")) return 2352;
    if (!strcmp(type, "CDI/2336"))   return 2336;
    if (!strcmp(type, "CDI/2352"))   return 2352;
    return 0;
}

// mm:ss:ff -> frames
static inline bool cue_parse_msf(const char* s, uint32_t* out)
{
    int m = 0, sec = 0, f = 0;
    if (sscanf(s, "%d:%d:%d", &m, &sec, &f) != 3 || m < 0 || sec < 0 || f < 0)
        return false;
    *out = (uint32_t)(f + 75 * (sec + 60 * m));
    return true;
}

static inline const char* cue_skip_ws(const char* p)
{
    while (*p && isspace((unsigned char)*p))
        p++;
    return p;
}

// Next whitespace-separated token; returns the rest of the line, or NULL at its end.
static inline const char* cue_token(const char* p, char* tok, size_t size)
{
    p = cue_skip_ws(p);
    if (!*p)
        return NULL;
    size_t n = 0;
    while (*p && !isspace((unsigned char)*p))
    {
        if (n + 1 < size)
            tok[n++] = *p;
        p++;
    }
    tok[n] = 0;
    return p;
}

// A file name, quoted or not.
static inline const char* cue_filename(const char* p, char* name, size_t size)
{
    p = cue_skip_ws(p);
    if (!*p)
        return NULL;
    size_t n = 0;
    if (*p == '"')
    {
        p++;
        while (*p && *p != '"')
        {
            if (n + 1 < size)
                name[n++] = *p;
            p++;
        }
        if (*p != '"')
            return NULL;
        p++;
    }
    else
    {
        while (*p && !isspace((unsigned char)*p))
        {
            if (n + 1 < size)
                name[n++] = *p;
            p++;
        }
    }
    name[n] = 0;
    return p;
}

static inline bool cue_fail(CueDisc* d, const char* msg)
{
    snprintf(d->error, sizeof(d->error), "%s", msg);
    return false;
}

static inline bool cue_parse(const char* text, CueFileSizeFn sizeFn, void* ctx, CueDisc* d)
{
    memset(d, 0, sizeof(*d));

    uint32_t currentFad  = 150;
    uint32_t fileStart   = 0;
    uint64_t fileSize    = 0;
    uint32_t secSize     = 0;     // of the current TRACK, 0 = none since the FILE
    uint32_t pregap      = 0;
    bool     inFile      = false;
    bool     hd          = false;
    bool     trackType   = false; // current TRACK is audio
    char     fileName[CUE_NAME_MAX] = { 0 };

    const char* p = text;
    char line[512];
    while (*p)
    {
        size_t n = 0;
        while (*p && *p != '\n')
        {
            if (n + 1 < sizeof(line))
                line[n++] = *p;
            p++;
        }
        if (*p == '\n')
            p++;
        line[n] = 0;

        char tok[64];
        const char* q = cue_token(line, tok, sizeof(tok));
        if (!q)
            continue;

        if (!strcmp(tok, "REM"))
        {
            q = cue_token(q, tok, sizeof(tok));
            if (!q)
                continue;
            if (!strcmp(tok, "SESSION"))
                return cue_fail(d, "multi-session cue sheets are not supported");
            if (!strcmp(tok, "HIGH-DENSITY"))
            {
                currentFad = CUE_HD_FAD;
                hd = true;
            }
            else if (strcmp(tok, "SINGLE-DENSITY"))
                continue;         // some other REM comment: ignore it
            // a new area starts a new file and track context
            inFile = false;
            fileStart = 0;
            secSize = 0;
        }
        else if (!strcmp(tok, "FILE"))
        {
            q = cue_filename(q, fileName, sizeof(fileName));
            if (!q || !fileName[0])
                return cue_fail(d, "bad FILE line");
            if (!(q = cue_token(q, tok, sizeof(tok))) || strcmp(tok, "BINARY"))
                return cue_fail(d, "FILE must be BINARY");
            if (!sizeFn(fileName, &fileSize, ctx))
                return cue_fail(d, "cannot open a track file");
            inFile    = true;
            fileStart = currentFad;
            secSize   = 0;
        }
        else if (!strcmp(tok, "PREGAP"))
        {
            if (!(q = cue_token(q, tok, sizeof(tok))) || !cue_parse_msf(tok, &pregap))
                return cue_fail(d, "bad PREGAP");
        }
        else if (!strcmp(tok, "TRACK"))
        {
            char type[32];
            int num = 0;
            if (!(q = cue_token(q, tok, sizeof(tok))) || (num = atoi(tok)) <= 0 || num > CUE_MAX_TRACKS)
                return cue_fail(d, "bad TRACK number");
            if (!cue_token(q, type, sizeof(type)))
                return cue_fail(d, "bad TRACK line");
            if (!inFile)
                return cue_fail(d, "TRACK outside a FILE");
            bool first = (secSize == 0);
            secSize = cue_sector_size(type);
            if (secSize == 0)
                return cue_fail(d, "unknown track sector type");
            trackType = !strcmp(type, "AUDIO") || !strcmp(type, "CDG");
            if (first)
                currentFad += (uint32_t)(fileSize / secSize);
        }
        else if (!strcmp(tok, "INDEX"))
        {
            if (!(q = cue_token(q, tok, sizeof(tok))))
                return cue_fail(d, "bad INDEX line");
            int idx = atoi(tok);
            if (idx == 1)
            {
                uint32_t indexFad = 0;
                if (!inFile || secSize == 0)
                    return cue_fail(d, "INDEX outside a TRACK");
                if (!(q = cue_token(q, tok, sizeof(tok))) || !cue_parse_msf(tok, &indexFad))
                    return cue_fail(d, "bad INDEX time");
                if (d->count >= CUE_MAX_TRACKS)
                    return cue_fail(d, "more than 99 tracks");

                CueTrack* t = &d->tracks[d->count];
                t->startFad = fileStart + indexFad;
                t->endFad   = currentFad - 1;
                t->ctrl     = trackType ? 0 : 4;
                t->secSize  = secSize;
                t->offset   = indexFad * secSize;
                snprintf(t->file, sizeof(t->file), "%s", fileName);
                if (pregap > 0)
                {
                    t->startFad += pregap;
                    t->endFad   += pregap;
                    pregap = 0;
                }
                if (d->count >= 1)
                {
                    CueTrack* prev = &d->tracks[d->count - 1];
                    if (t->startFad - 1 < prev->endFad)
                        prev->endFad = t->startFad - 1;
                }
                d->count++;
            }
            else if (idx != 0)
                return cue_fail(d, "only INDEX 00 and 01 are supported");
        }
    }

    if (d->count == 0)
        return cue_fail(d, "no tracks in the cue sheet");
    if (!hd)
        return cue_fail(d, "not a GD-ROM dump (no REM HIGH-DENSITY AREA)");
    if (d->count < 3)
        return cue_fail(d, "a GD-ROM needs at least 3 tracks");
    if (d->tracks[0].ctrl != 4)
        return cue_fail(d, "track 1 must be a data track");
    if (d->tracks[1].ctrl != 0)
        return cue_fail(d, "track 2 must be an audio track");
    if (d->tracks[2].ctrl != 4)
        return cue_fail(d, "track 3 must be a data track");
    if (d->tracks[2].startFad != CUE_HD_FAD)
        return cue_fail(d, "track 3 must start at FAD 45150");
    return true;
}

#endif // CUE_CORE_H
