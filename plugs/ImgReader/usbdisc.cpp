#include "usbdisc.h"
#include "mmc_core.h"
#include "../libusbcd/usbcd.h"
#include <unistd.h>

// Disc reader for a CD/DVD drive on USB. The drive is driven by plugs/libusbcd
// (SCSI/MMC over USB Bulk-Only Transport); mmc_core.h turns its full TOC into the
// track and session tables cdi.cpp builds from a .cdi header, and sectors come
// back as raw 2352-byte frames that ConvertSector() cuts down to what the GD-ROM
// side asks for, exactly as for a .cdi.
//
// Scope: CD-R / CD-RW / pressed CD, i.e. discs whose TOC the drive can report.
// A real GD-ROM is not handled here.

static MmcDisc      ud;
static TocInfo      ud_toc;
static SessionInfo  ud_ses;
static u32          ud_type;
static bool         ud_open;
static bool         ud_warned;

// Read-ahead: the last chunk the drive returned, in raw frames.
static u8   ud_buf[USBCD_MAX_READ_SECTORS * CD_FRAME_BYTES] ATTRIBUTE_ALIGN(32);
static u32  ud_buf_fad;      // FAD of ud_buf's first frame
static u32  ud_buf_cnt;      // frames held
static u32  ud_next_fad;     // FAD a sequential reader asks for next

extern "C" bool usbdisc_is_path(const char* path)
{
    return path && strcmp(path, USBDISC_PATH) == 0;
}

// ─── table of contents ───────────────────────────────────────────────────────

static void ud_build_tables()
{
    memset(&ud_toc, 0, sizeof(ud_toc));
    memset(&ud_ses, 0, sizeof(ud_ses));

    // tracks[] is indexed by track number - 1, like the other loaders.
    for (int i = 0; i < ud.ntracks; i++)
    {
        const MmcTrack* t = &ud.tracks[i];
        ud_toc.tracks[t->number - 1].FAD     = t->fad;
        ud_toc.tracks[t->number - 1].Control = t->control;
        ud_toc.tracks[t->number - 1].Addr    = 1;
        ud_toc.tracks[t->number - 1].Session = t->session;
    }
    ud_toc.FistTrack        = ud.tracks[0].number;
    ud_toc.LastTrack        = ud.tracks[ud.ntracks - 1].number;
    ud_toc.LeadOut.FAD      = ud.leadOut;
    ud_toc.LeadOut.Control  = 0;
    ud_toc.LeadOut.Addr     = 0;
    ud_toc.LeadOut.Session  = 0;

    for (int s = 0; s < ud.nsessions && ud_ses.SessionCount < 99; s++)
    {
        if (!ud.sessions[s].seen || ud.sessions[s].firstTrack == 0)
            continue;
        u32 fad = 0;
        for (int i = 0; i < ud.ntracks; i++)
            if (ud.tracks[i].number == ud.sessions[s].firstTrack)
                fad = ud.tracks[i].fad;
        ud_ses.SessionStart[ud_ses.SessionCount] = ud.sessions[s].firstTrack;
        ud_ses.SessionFAD[ud_ses.SessionCount]   = fad;
        ud_ses.SessionCount++;
    }
    ud_ses.SessionsEndFAD = ud.leadOut;

    switch (mmc_guess_kind(&ud))
    {
    case MMC_KIND_XA:    ud_type = CdRom_XA;    break;
    case MMC_KIND_EXTRA: ud_type = CdRom_Extra; break;
    default:             ud_type = CdRom;       break;
    }
}

void usbdisc_DriveGetTocInfo(TocInfo* toc, DiskArea area)
{
    memcpy(toc, &ud_toc, sizeof(TocInfo));
    if (area == DoubleDensity)
    {
        // A CD has no high-density area. Same stand-in as cdi.cpp: an in-bounds
        // 0xFF "empty" entry, because ConvToc() indexes tracks[FistTrack-1].
        memset(toc, 0xFF, sizeof(TocInfo));
        toc->FistTrack       = 1;
        toc->LastTrack       = 1;
        toc->LeadOut.FAD     = ud.leadOut;
        toc->LeadOut.Control = 0x04;
        toc->LeadOut.Addr    = 0;
        toc->LeadOut.Session = 0;
    }
}

u32 usbdisc_DriveGetDiscType()
{
    return ud_open ? ud_type : (u32)NoDisk;
}

void usbdisc_GetSessionsInfo(SessionInfo* sessions)
{
    memcpy(sessions, &ud_ses, sizeof(SessionInfo));
}

// ─── open / close ────────────────────────────────────────────────────────────

extern "C" const char* usbdisc_open(void)
{
    if (ud_open && usbcd_is_open())
        return NULL;
    ud_open = false;

    if (usbcd_init() < 0)
        return "USB is not available";

    // A drive that was just plugged in or is still spinning up needs a moment.
    bool found = false;
    for (int i = 0; i < 6 && !found; i++)
    {
        found = usbcd_probe() != 0;
        if (!found)
            usleep(500 * 1000);
    }
    if (!found)
        return "No USB disc drive found";

    // Wait for the disc: "becoming ready" and "media changed" clear by themselves,
    // "no medium" does not.
    int r = USBCD_EIO, nodisc = 0;
    for (int i = 0; i < 40; i++)
    {
        r = usbcd_test_unit_ready();
        if (r == USBCD_OK || r == USBCD_ENODEV)
            break;
        cd_sense_t s = usbcd_last_sense();
        if (r == USBCD_CHECK && s.key == 0x02 && s.asc == 0x3A)
        {
            if (++nodisc >= 4)
                return "No disc in the drive";
        }
        else
            nodisc = 0;
        usleep(500 * 1000);
    }
    if (r != USBCD_OK)
        return "The disc drive is not ready";

    static u8 toc[2048];
    u32 got = 0;
    r = usbcd_read_full_toc(toc, sizeof(toc), &got);
    if (r == USBCD_CHECK)                    // a unit attention is cleared by the first command
        r = usbcd_read_full_toc(toc, sizeof(toc), &got);
    if (r != USBCD_OK)
        return "Could not read the disc's table of contents";

    const char* why = 0;
    if (!mmc_parse_full_toc(toc, got, &ud, &why))
    {
        (printf)("[USBDISC] TOC rejected: %s\n", why ? why : "?");
        return "The disc's table of contents is not usable";
    }

    ud_build_tables();
    ud_buf_cnt  = 0;
    ud_next_fad = 0;
    ud_warned   = false;
    ud_open     = true;

    (printf)("[USBDISC] %s: %d tracks, %d sessions, lead-out FAD %u, disc type 0x%X\n",
             usbcd_name(), ud.ntracks, ud.nsessions, (unsigned)ud.leadOut, (unsigned)ud_type);
    return NULL;
}

extern "C" void usbdisc_close(void)
{
    ud_open = false;
    ud_buf_cnt = 0;
    if (usbcd_is_open())
        usbcd_close();
}

bool usbdisc_init(char* file)
{
    if (!usbdisc_is_path(file))
        return false;
    return usbdisc_open() == NULL;
}

void usbdisc_term()
{
    usbdisc_close();
}

// ─── sector reading ──────────────────────────────────────────────────────────

// One drive command for `n` frames at `fad`, with a few tries for the transient
// states a drive reports after a disc change or a spin-up.
static bool ud_read(u32 fad, u32 n, bool data)
{
    for (int attempt = 0; attempt < 3; attempt++)
    {
        int r = usbcd_read_sectors(fad - 150, n, data, ud_buf);
        if (r == USBCD_OK)
            return true;
        if (r == USBCD_ENODEV)
            return false;
        if (r == USBCD_CHECK)
        {
            cd_sense_t s = usbcd_last_sense();
            if (s.key == 0x03 || s.key == 0x04)   // medium / hardware error: retrying won't help
                return false;
        }
        usleep(200 * 1000);
    }
    return false;
}

// Make ud_buf hold `fad`; `want` is how many frames the caller still needs.
static bool ud_fill(u32 fad, int ti, u32 want)
{
    // Only a reader that keeps going where it stopped gets a full chunk: a
    // random one-sector read should not pull 37 KB over USB.
    u32 n = mmc_chunk(&ud, ti, fad, (fad == ud_next_fad) ? USBCD_MAX_READ_SECTORS : want,
                      USBCD_MAX_READ_SECTORS);
    bool data = (ud.tracks[ti].control & 0x04) != 0;

    ud_buf_cnt = 0;
    if (!ud_read(fad, n, data))
    {
        if (n == 1 || !ud_read(fad, 1, data))   // a bad frame must not cost its neighbours
            return false;
        n = 1;
    }
    ud_buf_fad = fad;
    ud_buf_cnt = n;
    return true;
}

void usbdisc_DriveReadSector(u8* buff, u32 StartSector, u32 SectorCount, u32 secsz)
{
    while (SectorCount)
    {
        u32 fad = StartSector;
        int ti  = ud_open ? mmc_track_at(&ud, fad) : -1;
        bool ok = false;

        if (ti >= 0)
        {
            if (fad < ud_buf_fad || fad >= ud_buf_fad + ud_buf_cnt)
                ud_fill(fad, ti, SectorCount);
            ok = fad >= ud_buf_fad && fad < ud_buf_fad + ud_buf_cnt;
        }

        if (ok)
            ConvertSector(ud_buf + (size_t)(fad - ud_buf_fad) * CD_FRAME_BYTES, buff,
                          CD_FRAME_BYTES, secsz, fad);
        else
        {
            // Outside every track (pregap, gap between sessions) or unreadable.
            memset(buff, 0, secsz);
            if (ti >= 0 && !ud_warned)
            {
                ud_warned = true;
                (printf)("[USBDISC] read error at FAD %u, zero-filled (further ones are not logged)\n",
                         (unsigned)fad);
            }
        }

        buff += secsz;
        StartSector++;
        SectorCount--;
        ud_next_fad = StartSector;
    }
}
