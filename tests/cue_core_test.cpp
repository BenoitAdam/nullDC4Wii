// Host test for plugs/ImgReader/cue_core.h (no Wii toolchain needed):
//   c++ -std=c++11 -Iplugs/ImgReader tests/cue_core_test.cpp -o /tmp/cue_test && /tmp/cue_test
#include "cue_core.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// Sector counts of the fake track files, by name.
static bool sizes(const char* name, uint64_t* size, void*)
{
    struct { const char* n; uint32_t sectors; } t[] = {
        { "Game (Track 1).bin", 3000 }, { "Game (Track 2).bin", 2000 },
        { "Game (Track 3).bin", 10000 }, { "Game (Track 4).bin", 4000 },
        { "Game (Track 5).bin", 500 },
    };
    for (size_t i = 0; i < sizeof(t) / sizeof(t[0]); i++)
        if (!strcmp(name, t[i].n)) { *size = (uint64_t)t[i].sectors * 2352; return true; }
    return false;
}

static const char* REDUMP =
    "REM SINGLE-DENSITY AREA\n"
    "FILE \"Game (Track 1).bin\" BINARY\n"
    "  TRACK 01 MODE1/2352\n"
    "    INDEX 01 00:00:00\n"
    "FILE \"Game (Track 2).bin\" BINARY\n"
    "  TRACK 02 AUDIO\n"
    "    INDEX 00 00:00:00\n"
    "    INDEX 01 00:02:00\n"
    "REM HIGH-DENSITY AREA\n"
    "FILE \"Game (Track 3).bin\" BINARY\n"
    "  TRACK 03 MODE1/2352\n"
    "    INDEX 01 00:00:00\n"
    "FILE \"Game (Track 4).bin\" BINARY\n"
    "  TRACK 04 AUDIO\n"
    "    INDEX 00 00:00:00\n"
    "    INDEX 01 00:02:00\n";

int main()
{
    static CueDisc d;

    // a typical Redump GD-ROM sheet
    CHECK(cue_parse(REDUMP, sizes, 0, &d));
    CHECK(d.count == 4);
    CHECK(d.tracks[0].startFad == 150  && d.tracks[0].endFad == 3149 && d.tracks[0].ctrl == 4 && d.tracks[0].offset == 0);
    CHECK(d.tracks[1].startFad == 3300 && d.tracks[1].endFad == 5149 && d.tracks[1].ctrl == 0);
    CHECK(d.tracks[1].offset == 150 * 2352);                    // INDEX 01 is 2 s into the file
    CHECK(d.tracks[2].startFad == 45150 && d.tracks[2].endFad == 55149 && d.tracks[2].ctrl == 4);
    CHECK(d.tracks[3].startFad == 55300 && d.tracks[3].endFad == 59149 && d.tracks[3].offset == 150 * 2352);
    CHECK(!strcmp(d.tracks[2].file, "Game (Track 3).bin"));
    CHECK(d.tracks[0].secSize == 2352);

    // Windows line ends, indentation and tabs
    char crlf[2048];
    size_t n = 0;
    for (const char* s = REDUMP; *s; s++) { if (*s == '\n') crlf[n++] = '\r'; crlf[n++] = *s; }
    crlf[n] = 0;
    CHECK(cue_parse(crlf, sizes, 0, &d));
    CHECK(d.count == 4 && d.tracks[2].startFad == 45150);

    // an unquoted file name, and CATALOG/ISRC/PERFORMER/REM comments in between
    const char* extras =
        "CATALOG 4974365701234\n"
        "REM COMMENT \"made by a tool\"\n"
        "REM SINGLE-DENSITY AREA\n"
        "FILE Game (Track 1).bin BINARY\n";   // unquoted names with spaces cannot be told apart: refused below
    CHECK(!cue_parse(extras, sizes, 0, &d));

    const char* plain =
        "CATALOG 4974365701234\n"
        "REM COMMENT \"made by a tool\"\n"
        "REM SINGLE-DENSITY AREA\n"
        "FILE \"Game (Track 1).bin\" BINARY\n  TRACK 01 MODE1/2352\n    ISRC JPABC1234567\n    INDEX 01 00:00:00\n"
        "FILE \"Game (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    FLAGS DCP\n    INDEX 01 00:00:00\n"
        "REM HIGH-DENSITY AREA\n"
        "FILE \"Game (Track 3).bin\" BINARY\n  TRACK 03 MODE1/2352\n    INDEX 01 00:00:00\n";
    CHECK(cue_parse(plain, sizes, 0, &d));
    CHECK(d.count == 3);
    CHECK(d.tracks[1].startFad == 3150 && d.tracks[1].offset == 0);
    CHECK(d.tracks[2].startFad == 45150);

    // PREGAP (a gap that is not in the file) pushes the track on
    const char* pg =
        "REM SINGLE-DENSITY AREA\n"
        "FILE \"Game (Track 1).bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"
        "FILE \"Game (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    PREGAP 00:02:00\n    INDEX 01 00:00:00\n"
        "REM HIGH-DENSITY AREA\n"
        "FILE \"Game (Track 3).bin\" BINARY\n  TRACK 03 MODE1/2352\n    INDEX 01 00:00:00\n";
    CHECK(cue_parse(pg, sizes, 0, &d));
    CHECK(d.tracks[1].startFad == 3150 + 150 && d.tracks[1].offset == 0);
    CHECK(d.tracks[1].endFad == 5150 + 149);                    // pushed on with it, then cut at the next track?
    CHECK(d.tracks[1].endFad >= d.tracks[1].startFad);

    // refusals, each with a message
    CHECK(!cue_parse("", sizes, 0, &d) && d.error[0]);
    CHECK(!cue_parse("REM SINGLE-DENSITY AREA\nFILE \"Game (Track 1).bin\" BINARY\n TRACK 01 MODE1/2352\n  INDEX 01 00:00:00\n", sizes, 0, &d));
    CHECK(strstr(d.error, "GD-ROM"));                           // a plain CD sheet
    CHECK(!cue_parse("REM SESSION 02\n", sizes, 0, &d) && strstr(d.error, "multi-session"));
    CHECK(!cue_parse("FILE \"Game (Track 9).bin\" BINARY\n", sizes, 0, &d) && strstr(d.error, "cannot open"));
    CHECK(!cue_parse("FILE \"Game (Track 1).bin\" WAVE\n", sizes, 0, &d));
    CHECK(!cue_parse("TRACK 01 MODE1/2352\n", sizes, 0, &d));   // no FILE
    CHECK(!cue_parse("FILE \"Game (Track 1).bin\" BINARY\n TRACK 01 BANANA\n", sizes, 0, &d));
    CHECK(!cue_parse("FILE \"Game (Track 1).bin\" BINARY\n TRACK 100 AUDIO\n", sizes, 0, &d));
    CHECK(!cue_parse("FILE \"Game (Track 1).bin\" BINARY\n TRACK 01 MODE1/2352\n INDEX 02 00:00:00\n", sizes, 0, &d));

    // track 3 not at 45000: refused
    const char* bad3 =
        "REM SINGLE-DENSITY AREA\n"
        "FILE \"Game (Track 1).bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"
        "FILE \"Game (Track 2).bin\" BINARY\n  TRACK 02 AUDIO\n    INDEX 01 00:00:00\n"
        "REM HIGH-DENSITY AREA\n"
        "FILE \"Game (Track 3).bin\" BINARY\n  TRACK 03 MODE1/2352\n    INDEX 01 00:10:00\n";
    CHECK(!cue_parse(bad3, sizes, 0, &d) && strstr(d.error, "45150"));

    // track order is checked: track 2 must be audio
    const char* bad2 =
        "REM SINGLE-DENSITY AREA\n"
        "FILE \"Game (Track 1).bin\" BINARY\n  TRACK 01 MODE1/2352\n    INDEX 01 00:00:00\n"
        "FILE \"Game (Track 2).bin\" BINARY\n  TRACK 02 MODE1/2352\n    INDEX 01 00:00:00\n"
        "REM HIGH-DENSITY AREA\n"
        "FILE \"Game (Track 3).bin\" BINARY\n  TRACK 03 MODE1/2352\n    INDEX 01 00:00:00\n";
    CHECK(!cue_parse(bad2, sizes, 0, &d) && strstr(d.error, "audio"));

    // time parsing
    uint32_t f;
    CHECK(cue_parse_msf("01:02:03", &f) && f == 3 + 75 * (2 + 60));
    CHECK(!cue_parse_msf("01:02", &f));
    CHECK(!cue_parse_msf("bad", &f));

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("cue_core: all checks passed\n");
    return 0;
}
