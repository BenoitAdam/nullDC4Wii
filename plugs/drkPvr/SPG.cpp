/*
    SPG emulation; Scanline/Raster beam registers & interrupts
    H blank interrupts aren't properly emulated
*/

#include "spg.h"
#include "Renderer_if.h"
#include "frame_prof.h"
#include "regs.h"
#include "dc/sh4/sys_gate.h"
#include <ogc/system.h>
#include <unistd.h>
#include "wii/wii_ingame_menu.h" // host poll while the overlay is open

// Game-preset controlled toggle (see wii/game_presets.h, wii/main.cpp).
extern "C" int get_speed_limiter_preset();
#define SPEED_LIMITER() (get_speed_limiter_preset() != 0)

// PVR X-scaler preset (see wii/game_presets.h, wii/main.cpp).
extern "C" int get_x_scaler_preset();
#define X_SCALER() (get_x_scaler_preset() != 0)

// Hardware-like HOLLY IRQ delays (see wii/game_presets.h, wii/main.cpp).
extern "C" int get_render_delay_preset();
extern "C" int get_spg_fix_preset();   // SPG_FIX (wii/main.cpp), see libPvr_UpdatePvr
// Mode 1 (HW-LIKE) only: it delays list-complete IRQs and staggers render-done.
// Mode 2 (FLYCAST) raises list-complete at once, as Flycast does, and only
// moves the single render-done burst (armed in gxRend.cpp StartRender).
#define RENDER_DELAY() (get_render_delay_preset() == 1)

// IFB_PROBE breakdown (wii/dc/sh4/rec_v2/wii_driver.cpp). Self-quiets when the
// preset is off; piggybacks on the once-a-second stats block below so it gets
// the same fflush and the same time base.
extern "C" void ifb_probe_dump(double seconds);
extern "C" void hotblocks_dump(double seconds);
// NotDC-PS3 ports: native NAOMI vertex loops (wii_jit_nlloop.cpp / wii_jit_ndloop.cpp)
// and JIT IDLE SKIP (wii_driver.cpp). Silent until the rule has actually run.
extern "C" void nl_loop_dump(double seconds);
extern "C" void nd_loop_dump(double seconds);
extern "C" void idle_skip_dump(double seconds);
extern "C" void cri_idle_dump(double seconds);   // CRI_IDLE (sh4_interpreter.cpp)
extern "C" void cycle_check_dump();              // JIT_CYCLE_CHECK (wii_driver.cpp)
// GD-ROM read census (plugs/ImgReader/ImgReader.cpp). Silent unless the
// DISC CENSUS preset is on AND the guest actually touched the disc.
extern "C" void disc_census_dump(double seconds);
// C call-out census (dc/sh4/rec_v2/ccall_census.h). Takes vblanks/sec too,
// so it can report the per-FRAME rate dave actually asked for.
extern "C" void ccall_census_dump(double seconds, double vbs);
// Same probe, ARM7 JIT side (plugs/vbaARM/arm7_jit.cpp): exits, cache hits, C helpers.
void arm_jit_census_dump(double seconds);

// ── INFO/STATUS overlay feed ────────────────────────────────────────────────
// The in-game menu's INFO/STATUS page is read-only. FPS and speed are already
// computed once a second in the stats block below; publish the last values so
// wii/wii_ingame_menu.cpp can show them without duplicating the maths.
static float s_ingame_fps   = 0.0f;
static float s_ingame_speed = 0.0f;
extern "C" float get_spg_fps(void)   { return s_ingame_fps; }
extern "C" float get_spg_speed(void) { return s_ingame_speed; }

// Host-side input poll (EXIT FIX = 3; see wii/wii_exit.cpp and
// plugs/drkMapleDevices/drkMapleDevices.cpp ExitCombo_HostPoll()).
//
// The normal exit combo hangs off the Maple DMA the GAME issues, so a game
// that stops polling Maple cannot be reached at all. Driving the same test
// from the scanline counter below covers that: this counter advances for as
// long as the SH4 core executes anything, whatever the guest code is doing.
//
// The scanline tick, not the vblank event, on purpose - a game that programs
// SPG_VBLANK.vbstart past the counter wrap never fires a vblank event either
// (see the [SPG] sync notes further down).
extern "C" int  get_exit_fix_preset();
extern "C" void ExitCombo_HostPoll();
#define EXIT_HOST_POLL() (get_exit_fix_preset() >= 3)

// Scanline ticks between two host polls. ~15.7 kHz scanline rate, so 512 is
// about one poll per displayed frame - the same rate the Maple path polls at
// when the game is healthy, i.e. no extra WPAD_ScanPads() cost in the common
// case beyond what a game already pays.
#define EXIT_HOST_POLL_LINES 512
static u32 s_exit_poll_lines = 0;   // lines since the last poll; SYS GATE plans on it too

u32 spg_InVblank = 0;
s32 spg_ScanlineSh4CycleCounter = 0;
u32 spg_ScanlineCount = 512;
u32 spg_CurrentScanline = (u32)-1;  // Explicit -1 cast, avoids signed/unsigned warning
u32 spg_VblankCount = 0;
u32 spg_VblankCountTotal = 0; // monotonic vblank count since boot, never reset
s32 spg_LineSh4Cycles = 0;
u32 spg_FrameSh4Cycles = 0;

double spg_last_vps = 0;

// ── Frame pacer state (see spg_PaceFrame() below) ───────────────────────────
// Shared with gxRend.cpp's frameskip AUTO; declared in drkPvr.h.
double spg_PaceErrorSec = 0.0;  // cumulative wall-clock deviation from the real-time
                                // schedule at the last vblank (+ = late, - = early)
double spg_PaceFrameSec = 0.0;  // real-time duration of one emulated video frame,
                                // 0 until the SPG has been programmed
static double s_pace_deadline = 0.0; // os_GetSeconds() time this vblank should occur at

// 54 MHz pixel clock (register defines it as 27 MHz, doubled here)
//54 mhz pixel clock (actually, this is defined as 27 .. why ? --drk)

#define PIXEL_CLOCK (27000000) // (54 * 1000 * 1000 / 2)

// Called when SPG registers are updated
void CalculateSync()
{
    u32 pixel_clock = FB_R_CTRL.vclk_div ? PIXEL_CLOCK : PIXEL_CLOCK / 2;

    spg_ScanlineCount = SPG_LOAD.vcount + 1;

    spg_LineSh4Cycles = (u32)(
        (u64)SH4_CLOCK_EFF * (u64)(SPG_LOAD.hcount + 1) / (u64)pixel_clock
    );

    // SCALER_CTL.hscale: the TA renders the scene at DOUBLE width (1280) and
    // the video scaler halves it 2:1 on framebuffer write (horizontal SSAA —
    // Omicron The Nomad Soul, Wacky Races). With the x_scaler preset on, widen
    // the projected canvas to 2x so the 1280-wide geometry maps to the full
    // screen; without it only the left half shows. Preset off keeps the legacy
    // 640 canvas (SCALER_CTL writes don't even resync then — see regs.cpp).
    float scale_x = (X_SCALER() && SCALER_CTL.hscale) ? 2.0f : 1.0f;

    if (SPG_CONTROL.interlace)
    {
        spg_LineSh4Cycles /= 2;
        rend_set_fb_scale(scale_x, 1.0f);
    }
    else
    {
        rend_set_fb_scale(scale_x,
            ((SPG_CONTROL.NTSC == 0 && SPG_CONTROL.PAL == 0) ||
             (SPG_CONTROL.NTSC == 1 && SPG_CONTROL.PAL == 1)) ? 1.0f : 0.5f);
    }

    spg_FrameSh4Cycles = spg_ScanlineCount * spg_LineSh4Cycles;

    // [SPG] diagnostic: dump the sync setup on every mode change. The FPS
    // stats line, the speed limiter and rend_vblank() all key off the
    // scanline counter hitting SPG_VBLANK.vbstart — and the counter wraps at
    // vcount+1. If a game programs vbstart beyond that wrap point, the
    // internal vblank event never fires and the stats go silent while the
    // game itself keeps running (its interrupts use SPG_VBLANK_INT instead).
    // printf("[SPG] sync: vcount=%d hcount=%d interlace=%d NTSC=%d PAL=%d lines=%d line_cycles=%d vbstart=%d vbend=%d%s\n",
    //     (int)SPG_LOAD.vcount, (int)SPG_LOAD.hcount, (int)SPG_CONTROL.interlace,
    //     (int)SPG_CONTROL.NTSC, (int)SPG_CONTROL.PAL,
    //     (int)spg_ScanlineCount, (int)spg_LineSh4Cycles,
    //     (int)SPG_VBLANK.vbstart, (int)SPG_VBLANK.vbend,
    //     (SPG_VBLANK.vbstart >= spg_ScanlineCount) ? "  <-- vbstart OUT OF RANGE, vblank event will NEVER fire!" : "");
    // fflush(stdout); // mode changes are rare; make sure this survives a hard power-off
}

s32 render_end_pending_cycles = 0;

// ── RENDER_DELAY() preset: hardware-like HOLLY IRQ scheduling ────────────────
// Some games (Marvel vs Capcom 2) pace their main loop off the TA list-complete
// and render-done interrupts. Raising them (nearly) instantly makes the game's
// frame scheduler collapse: emulation speed reads >100% while the game only
// submits a handful of renders per second. Real hardware takes time for both
// the TA list processing and the CORE render, so with the preset on we delay:
//   * each list-complete IRQ by 200 SH4 cycles after its END-OF-LIST parameter
//   * render-done ISP / TSP / Video at 800k / 850k / 900k SH4 cycles after
//     STARTRENDER (staggered, like real HW raises them in that order)
// Values come from originaldave_'s emulator (holly.cpp), where they fixed the
// low-FPS games without hurting others. Preset off = legacy instant list IRQs
// and the single VtxCnt*15 (min 50000) render-done burst below. Preset 2
// (FLYCAST) = instant list IRQs and that single burst after
// min(450000 + 100 x TA bytes, 1500000) cycles (gxRend.cpp StartRender).

static const HollyInterruptID s_ListEndIrqID[5] =
{
    holly_OPAQUE,
    holly_OPAQUEMOD,
    holly_TRANS,
    holly_TRANSMOD,
    holly_PUNCHTHRU
};

#define LIST_END_IRQ_DELAY 200

static s32 s_list_irq_cycles[5] = { 0, 0, 0, 0, 0 };
static u32 s_list_irq_active = 0;   // bitmask of lists with a pending IRQ

// Staggered render-done counters, armed by StartRender() (gxRend.cpp) when the
// preset is on; render_end_pending_cycles stays 0 in that mode.
s32 render_isp_pending_cycles = 0;
s32 render_tsp_pending_cycles = 0;
s32 render_vd_pending_cycles  = 0;

// Called from the TA (ta.h) instead of raising the list-complete IRQ directly.
void spg_SchedListEndIrq(u32 list)
{
    if (list >= 5)
        return;     // corrupt/unknown ListType in the EOL parameter: no IRQ

    if (!RENDER_DELAY())
    {
        params.RaiseInterrupt(s_ListEndIrqID[list]);
        return;
    }

    // SYS GATE: the countdown starts at the next slice end, as with the update
    // every slice, and the plan must see it.
    sys_sync();
    s_list_irq_cycles[list] = LIST_END_IRQ_DELAY;
    s_list_irq_active |= 1u << list;
    sys_kick();
}

// ── Frame pacer: one schedule for BOTH speed-control arms ───────────────────
//
// Called once per emulated vblank, from the vblank handler below — a point
// that is reached whether or not anything was drawn. That is what makes the
// measurement usable: the controller gets exactly one sample per *emulated*
// frame, never one per *rendered* frame, so dropping renders cannot starve it.
//
//   running EARLY -> sleep out the surplus            (speed_limiter preset)
//   running LATE  -> publish the lateness in spg_PaceErrorSec, which gxRend's
//                    frameskip AUTO turns into dropped renders
//
// The schedule is ABSOLUTE: s_pace_deadline advances by exactly one frame
// period every vblank and is never re-anchored to the actual wake time, so
// spg_PaceErrorSec is the CUMULATIVE deviation from real time, not a per-frame
// delta. That distinction is the whole point of this rewrite:
//
//   * A per-frame measurement (what frameskip AUTO used to do: "was the last
//     interval slower than one frame period?") reports "fine" the instant one
//     render is dropped, because a skipped frame is cheap. It therefore stops
//     skipping again immediately and settles on a duty cycle whose *average*
//     is still below 100% speed — exactly the symptom of "auto mode just
//     lowers the framerate without restoring speed".
//   * A cumulative error keeps asking for skips until the debt the heavy
//     frames actually built up has been repaid, so the average converges on
//     100%. It is the same absolute-schedule trick the speed limiter below
//     already relied on, now shared with the skipper instead of duplicated.
//
// Anti-windup: the error is CLAMPED to a few frames either way rather than
// forgiven on a fixed window (Yabause zeroes its integrator once a second,
// which bounds how exactly it can hold 100%). Clamping bounds the catch-up
// burst after a stall — a disc load, a debugger break, a mode change — without
// ever forgiving debt that is still repayable.
//
// usleep() overshoot does not accumulate here: the error is re-derived from
// the absolute schedule every vblank, so one frame's overshoot merely shortens
// the next frame's wait. (Re-anchoring to the wake time instead bakes the
// overshoot in permanently — that was the 50 Hz PAL -> ~37 FPS bug.)

#define PACE_MAX_LATE_FRAMES  4.0   // catch-up burst ceiling after a stall/load
#define PACE_MAX_EARLY_FRAMES 1.0   // credit ceiling when running unthrottled


// ---- SYS GATE helpers (ported from NotDC-PS3 plan 5.36/5.42) ----
// These step the line counter with the SAME test as libPvr_UpdatePvr below
// (counter < spg_LineSh4Cycles, not < 0). Keep the two in step: any work added to
// the per-line part of libPvr_UpdatePvr needs its line listed here.

// Lines with an effect beyond SPG_STATUS: interrupts, the vblank edges, vbstart.
static INLINE bool spg_event_line(u32 line, bool spg_fix)
{
	if (spg_fix && SPG_HBLANK_INT.hblank_int_mode == 0 && line == SPG_HBLANK_INT.line_comp_val)
		return true;
	return line == SPG_VBLANK_INT.vblank_in_interrupt_line_number ||
	       line == SPG_VBLANK_INT.vblank_out_interrupt_line_number ||
	       line == SPG_VBLANK.vbstart || line == SPG_VBLANK.vbend;
}

// Every line is an event: HBlank mode 2 interrupts on each.
static INLINE bool spg_every_line(bool spg_fix)
{
	return spg_fix && SPG_HBLANK_INT.hblank_int_mode == 2;
}

// Lines up to the one that runs the host input poll. Only that line is an event; the
// lines before it just count, and spg_slices_run adds them. (NotDC makes every line
// an event here; with exit_fix=3, our cfg default, that doubled the gate's runs.)
static INLINE bool spg_host_poll_on()
{
	return EXIT_HOST_POLL() || InGameMenu_NeedsHostPoll();
}

static INLINE u32 spg_lines_to_poll()
{
	if (!spg_host_poll_on())
		return 0xFFFFFFFFu;
	return s_exit_poll_lines < EXIT_HOST_POLL_LINES ? EXIT_HOST_POLL_LINES - s_exit_poll_lines : 1;
}

static INLINE s32 spg_slices_to_count(s32 cycles, s32 ts, s32 max)
{
	if (cycles <= 0)
		return max;
	const s32 n = (cycles + ts - 1) / ts;
	return n < max ? n : max;
}

// Slice ends up to the next one where libPvr_UpdatePvr does more than move SPG_STATUS, at most max.
s32 spg_slices_to_event(s32 ts, s32 max)
{
	max = spg_slices_to_count(render_end_pending_cycles, ts, max);
	max = spg_slices_to_count(render_isp_pending_cycles, ts, max);
	max = spg_slices_to_count(render_tsp_pending_cycles, ts, max);
	max = spg_slices_to_count(render_vd_pending_cycles,  ts, max);
	for (int i = 0; i < 5; i++)
		if (s_list_irq_active & (1u << i))
			max = s_list_irq_cycles[i] <= 0 ? 1 : spg_slices_to_count(s_list_irq_cycles[i], ts, max);

	const bool spg_fix = get_spg_fix_preset() != 0;
	const bool every = spg_every_line(spg_fix);
	const u32 poll = spg_lines_to_poll();
	s32 c = spg_ScanlineSh4CycleCounter;
	u32 line = spg_CurrentScanline, lines = 0;
	for (s32 n = 1; n < max; n++)
	{
		c -= ts;
		if (c < spg_LineSh4Cycles)
		{
			line = (line + 1) % spg_ScanlineCount;
			c += spg_LineSh4Cycles;
			if (every || ++lines >= poll || spg_event_line(line, spg_fix))
				return n;
		}
	}
	return max;
}

// The line state n event-free slices leave, from spg_slices_quiet for spg_slices_run.
static s32 s_quiet_ctr;
static u32 s_quiet_line, s_quiet_lines, s_quiet_wraps;	// wraps: passes of line 0 (SPG_FIX field bit)

static INLINE bool spg_count_quiet(s32 cycles, s32 run)
{
	return cycles <= 0 || cycles > run;
}

// True when the next n slices end no countdown and reach no event line. Changes nothing the update reads.
bool spg_slices_quiet(s32 ts, s32 n)
{
	const s32 run = ts * n;
	if (s_list_irq_active || !spg_count_quiet(render_end_pending_cycles, run) ||
	    !spg_count_quiet(render_isp_pending_cycles, run) ||
	    !spg_count_quiet(render_tsp_pending_cycles, run) ||
	    !spg_count_quiet(render_vd_pending_cycles, run))
		return false;

	s32 c = spg_ScanlineSh4CycleCounter;
	u32 line = spg_CurrentScanline, lines = 0, wraps = 0;
	if (c - run >= spg_LineSh4Cycles)
		c -= run;	// no line ends in the run
	else
	{
		const bool spg_fix = get_spg_fix_preset() != 0;
		const bool every = spg_every_line(spg_fix);
		const u32 poll = spg_lines_to_poll();
		for (s32 i = 0; i < n; i++)
		{
			c -= ts;
			if (c < spg_LineSh4Cycles)
			{
				line = (line + 1) % spg_ScanlineCount;
				c += spg_LineSh4Cycles;
				if (every || ++lines >= poll || spg_event_line(line, spg_fix))
					return false;
				wraps += line == 0;
			}
		}
	}
	s_quiet_ctr = c;
	s_quiet_line = line;
	s_quiet_lines = lines;
	s_quiet_wraps = wraps;
	return true;
}

// Those n slices as one step, right after a true spg_slices_quiet(ts, n).
void spg_slices_run(s32 ts, s32 n)
{
	const s32 run = ts * n;
	spg_ScanlineSh4CycleCounter = s_quiet_ctr;
	if (s_quiet_lines)
	{
		spg_CurrentScanline = s_quiet_line;
		if (spg_host_poll_on())
			s_exit_poll_lines += s_quiet_lines;
		// The field bit flips once per frame at line 0 (SPG_FIX) or on every line
		// (legacy), as in libPvr_UpdatePvr.
		const bool spg_fix = get_spg_fix_preset() != 0;
		const u32 flips = spg_fix ? s_quiet_wraps : s_quiet_lines;
		SPG_STATUS_type st;
		st.full = SPG_STATUS.full;
		if (!spg_fix || s_quiet_wraps)
			st.fieldnum = SPG_CONTROL.interlace ? ((st.fieldnum ^ flips) & 1) : 0;
		st.vsync    = spg_InVblank;
		st.scanline = s_quiet_line;
		SPG_STATUS.full = st.full;
	}
	if (render_end_pending_cycles > 0) render_end_pending_cycles -= run;
	if (render_isp_pending_cycles > 0) render_isp_pending_cycles -= run;
	if (render_tsp_pending_cycles > 0) render_tsp_pending_cycles -= run;
	if (render_vd_pending_cycles  > 0) render_vd_pending_cycles  -= run;
}

static void spg_PaceFrame()
{
    if (spg_FrameSh4Cycles == 0)
        return;     // SPG not programmed yet: no meaningful frame period

    // Divide by the SAME (effective) clock spg_FrameSh4Cycles was built from,
    // so the target stays the real video period (1/60 NTSC etc.) regardless of
    // the sh4_clock underclock preset — underclocking must not change the
    // refresh rate we pace to.
    const double period = (double)spg_FrameSh4Cycles / (double)SH4_CLOCK_EFF;

    // First vblank, or the video mode changed under us (NTSC<->PAL, interlace,
    // VGA): the old deadline is on the wrong cadence. Start a fresh schedule
    // and report "on time" so the skipper doesn't act on a stale error.
    if (s_pace_deadline == 0.0 ||
        period < spg_PaceFrameSec * 0.99 || period > spg_PaceFrameSec * 1.01)
    {
        spg_PaceFrameSec = period;
        spg_PaceErrorSec = 0.0;
        s_pace_deadline  = os_GetSeconds() + period;
        return;
    }

    double now = os_GetSeconds();
    double err = now - s_pace_deadline;     // + = behind real time

    // ── EARLY arm: cap emulation at real-hardware (100%) speed ──────────────
    // The SH4 thread doesn't VIDEO_WaitVSync() (see gxRend.cpp) so it normally
    // runs as fast as the host CPU allows; light frames push speed past 100%.
    // Sleeping only the surplus never penalizes a frame that is already at or
    // below real speed.
    if (err < 0.0 && SPEED_LIMITER())
    {
        usleep((useconds_t)(-err * 1000000.0));
        now = os_GetSeconds();
        err = now - s_pace_deadline;
    }

    // ── Anti-windup clamp ───────────────────────────────────────────────────
    // Late side bounds the catch-up burst after a stall (a disc load, a mode
    // change, a debugger break). Early side bounds the credit a fast stretch
    // can bank with the limiter off — without it, minutes of menu at 300%
    // would mask the first heavy scene completely.
    const double max_late  =  PACE_MAX_LATE_FRAMES  * period;
    const double max_early = -PACE_MAX_EARLY_FRAMES * period;

    if (err > max_late || err < max_early)
    {
        err = (err > max_late) ? max_late : max_early;
        s_pace_deadline = now - err;   // re-anchor so the next vblank measures
                                       // from the clamp, not from the backlog
    }

    spg_PaceErrorSec = err;
    s_pace_deadline += period;         // next vblank's ideal time
}

// Called from SH4 context each dispatch; updates PVR/TA state
void FASTCALL libPvr_UpdatePvr(u32 cycles)
{
    spg_ScanlineSh4CycleCounter -= (s32)cycles;

    if (spg_ScanlineSh4CycleCounter < spg_LineSh4Cycles)
    {
        // A full scanline has elapsed
        spg_CurrentScanline = (spg_CurrentScanline + 1) % spg_ScanlineCount;
        spg_ScanlineSh4CycleCounter += spg_LineSh4Cycles;

        // Host-side input poll (EXIT FIX >= 3), rate limited in scanlines.
        // Also kept running while the overlay menu is open (or its opening
        // combo is still held), so the menu stays navigable even when a game
        // has stopped polling Maple.
        if (EXIT_HOST_POLL() || InGameMenu_NeedsHostPoll())
        {
            if (++s_exit_poll_lines >= EXIT_HOST_POLL_LINES)
            {
                s_exit_poll_lines = 0;
                ExitCombo_HostPoll();
            }
        }

        // Scanline-triggered interrupts
        if (SPG_VBLANK_INT.vblank_in_interrupt_line_number == spg_CurrentScanline)
            params.RaiseInterrupt(holly_SCANINT1);

        if (SPG_VBLANK_INT.vblank_out_interrupt_line_number == spg_CurrentScanline)
            params.RaiseInterrupt(holly_SCANINT2);

        // Vblank window
        if (SPG_VBLANK.vbstart == spg_CurrentScanline)
            spg_InVblank = 1;

        if (SPG_VBLANK.vbend == spg_CurrentScanline)
            spg_InVblank = 0;

        // SPG_FIX (Flycast spg.cpp, flycastPS3 other_fix.md 3.4): the field bit
        // toggles once per frame, at line 0 -- legacy flipped it every line --
        // and the HBlank IRQ follows SPG_HBLANK_INT: mode 0 at the compare
        // line, mode 2 on every line, mode 1 not emulated (as Flycast). Legacy
        // raised it only at vblank start (below), whatever the register said.
        const bool spg_fix = get_spg_fix_preset() != 0;
        if (spg_fix)
        {
            if (spg_CurrentScanline == 0)
                SPG_STATUS.fieldnum = SPG_CONTROL.interlace ? (~SPG_STATUS.fieldnum & 1) : 0;

            const u32 hmode = SPG_HBLANK_INT.hblank_int_mode;
            if (hmode == 2 || (hmode == 0 && SPG_HBLANK_INT.line_comp_val == spg_CurrentScanline))
                params.RaiseInterrupt(holly_HBLank);
        }
        else
        {
            // Interlaced field toggle
            SPG_STATUS.fieldnum = SPG_CONTROL.interlace ? (~SPG_STATUS.fieldnum & 1) : 0;
        }

        SPG_STATUS.vsync   = spg_InVblank;
        SPG_STATUS.scanline = spg_CurrentScanline;

        // Start of vblank
        if (SPG_VBLANK.vbstart == spg_CurrentScanline)
        {
            spg_VblankCount++;
            spg_VblankCountTotal++;

            // Note: holly_HBLank is actually VBlank on real HW — HBlank not yet emulated
            // (SPG_FIX raises the real HBlank IRQ per SPG_HBLANK_INT above instead.)
            if (!spg_fix)
                params.RaiseInterrupt(holly_HBLank);

            rend_vblank();

            // FRAME_PROF: close the frame here, i.e. AFTER rend_vblank() has
            // done the present (that GP wait is real frame cost) but BEFORE the
            // once-a-second stats block and before spg_PaceFrame(). The limiter
            // pads cheap frames out to exactly one frame period, so a span that
            // included the sleep would show a flat 16.6 ms everywhere and hide
            // the very distribution this is here to measure.
            frame_prof_vblank();

            // Update FPS display every 1 second
            double now = os_GetSeconds();
            double tdiff = now - spg_last_vps;

            if (tdiff > 1.0)
            {
                spg_last_vps = now;

                double spd_fps = FrameCount    / tdiff;
                double spd_vbs = spg_VblankCount / tdiff;
                double spd_cpu = (spd_vbs * spg_FrameSh4Cycles) / 1000000.0;
                double fullvbs = (spd_vbs / spd_cpu) * 200.0;
                double mv      = VertexCount  / 1000.0;
                // Vertices per strip: decides whether the render loop's fixed
                // per-STRIP cost or its per-VERTEX cost is the thing to attack.
                double vps     = StripCount ? (double)VertexCount / StripCount : 0.0;

                // Share of WALL time spent inside DoRender() and inside the TA
                // decoder. ta_kps is the TA call rate, so the per-call cost of
                // the TA bracket itself stays visible instead of hidden.
                double rnd_pct = PERF_TICKS_US(RenderTicks) / 1e6 / tdiff * 100.0;
                // ta: is only measured when the TA_PROFILE preset is on -- the
                // bracket is per 32-byte TA block, so it is not free (see
                // g_ta_profile_preset in wii/main.cpp). Print --.- rather than a
                // misleading 0.0% when nobody measured it. vt:/v/st stay live
                // either way; those are pointer arithmetic once per render.
                char ta_str[48];
                if (g_ta_profile_preset)
                    sprintf(ta_str, "%.1f%%(%.0fk/s)",
                            PERF_TICKS_US(TaPerf.ticks) / 1e6 / tdiff * 100.0,
                            TaPerf.calls / tdiff / 1000.0);
                else
                    sprintf(ta_str, "--.-");

                // Sound split: ARM7 core vs AICA synthesis vs audio pacing
                // sleep. The sleep happens inside the synthesis bracket, so it
                // is taken out of aica% and shown on its own as snd%.
                u64    aica_net = AicaTicks > SndWaitTicks ? AicaTicks - SndWaitTicks : 0;
                double arm_pct  = PERF_TICKS_US(ArmTicks)     / 1e6 / tdiff * 100.0;
                double aica_pct = PERF_TICKS_US(aica_net)     / 1e6 / tdiff * 100.0;
                double snd_pct  = PERF_TICKS_US(SndWaitTicks) / 1e6 / tdiff * 100.0;

                // Part of aica%: the per-voice channel loop, and the average
                // number of voices it stepped per sample (aica_fast only).
                double vox_pct  = PERF_TICKS_US(AicaVoxTicks) / 1e6 / tdiff * 100.0;
                double voices   = AicaSampleCount ? (double)AicaVoiceSum / AicaSampleCount : 0.0;

                VertexCount     = 0;
                StripCount      = 0;
                RenderTicks     = 0;
                TaPerf.ticks    = 0;
                TaPerf.calls    = 0;
                ArmTicks        = 0;
                AicaTicks       = 0;
                SndWaitTicks    = 0;
                AicaVoxTicks    = 0;
                AicaVoiceSum    = 0;
                AicaSampleCount = 0;
                FrameCount      = 0;
                spg_VblankCount = 0;

                // Determine video mode strings
                const char* mode;
                const char* res;

                if (SPG_CONTROL.NTSC == 0 && SPG_CONTROL.PAL == 1)
                {
                    mode = "PAL";
                    res  = SPG_CONTROL.interlace ? "480i" : "240p";
                }
                else if (SPG_CONTROL.NTSC == 1 && SPG_CONTROL.PAL == 0)
                {
                    mode = "NTSC";
                    res  = SPG_CONTROL.interlace ? "480i" : "240p";
                }
                else
                {
                    mode = "VGA";
                    res  = SPG_CONTROL.interlace ? "480i" : "480p";
                }

                char fpsStr[256];

                s_ingame_fps   = (float)spd_fps;
                s_ingame_speed = (float)(spd_cpu * 100.0 / 200.0);

                sprintf(
                    fpsStr,
                    "FPS: %.2f\nSPEED: %.2f%%",
                    spd_fps,
                    spd_cpu * 100.0 / 200.0);

                rend_set_fps_text(fpsStr);

#ifndef TARGET_PSP
                printf(
                    "%3.2f%% VPS:%3.2f(%s%s%3.2f)RPS:%3.2f vt:%4.2fK %4.2fK v/st:%.1f rnd:%.1f%% ta:%s arm:%.1f%% aica:%.1f%% vox:%.1f%%(%.1f) snd:%.1f%%\n",
                    spd_cpu * 100.0 / 200.0, spd_vbs,
                    mode, res, fullvbs,
                    spd_fps,
                    (spd_fps > 0.0 ? mv / spd_fps / tdiff : 0.0),
                    mv / tdiff,
                    vps, rnd_pct, ta_str,
                    arm_pct, aica_pct, vox_pct, voices, snd_pct);
                fflush(stdout); // once per 1s: keep the log tail intact if the Wii is powered off

                ifb_probe_dump(tdiff);   // no-op unless the IFB PROBE preset is on
                hotblocks_dump(tdiff);   // no-op unless the JIT HOTBLOCKS preset is on
                sys_gate_stats(tdiff);   // no-op unless the SYS GATE preset is on
                nl_loop_dump(tdiff);     // no-op until a native NAOMI loop is found
                nd_loop_dump(tdiff);     // same, diffuse loop
                idle_skip_dump(tdiff);   // no-op unless IDLE SKIP checked a loop
                cri_idle_dump(tdiff);    // no-op unless CRI IDLE found the thread
                cycle_check_dump();      // no-op unless JIT CYCLE CHECK compiled new blocks
                ccall_census_dump(tdiff, spd_vbs); // no-op unless JIT CCALLS is on
                strip_dedup_dump(tdiff);           // same, for the STRIP DEDUP census
                arm_jit_census_dump(tdiff);        // same, and only while the ARM7 JIT runs
                frame_prof_dump(tdiff);            // same, for the per-frame p95/p99 tail profiler
                disc_census_dump(tdiff);           // same, for the GD-ROM read census
#endif
                // PSP profiler logging removed for Wii build — not applicable
            }

            // Frame pacing: speed limiter (sleep when early) + the lateness
            // signal frameskip AUTO consumes. One absolute schedule drives
            // both — see spg_PaceFrame() above.
            spg_PaceFrame();

            // FRAME_PROF: reopen the measured span. Everything above this line
            // -- the stats printf, the census dumps, the limiter sleep -- is
            // profiler and pacing overhead, not emulation, and is deliberately
            // outside every sample.
            frame_prof_resume();
        }
    }

    // Deferred render completion interrupt: one burst (legacy, and the
    // RENDER_DELAY=FLYCAST mode, which only arms it with another count)
    if (render_end_pending_cycles > 0)
    {
        render_end_pending_cycles -= (s32)cycles;
        if (render_end_pending_cycles <= 0)
        {
            params.RaiseInterrupt(holly_RENDER_DONE);
            params.RaiseInterrupt(holly_RENDER_DONE_isp);
            params.RaiseInterrupt(holly_RENDER_DONE_vd);
            rend_end_render();
        }
    }

    // RENDER_DELAY() staggered render-done: ISP, then TSP, then Video.
    // rend_end_render() runs with the last (Video) IRQ = true end of render.
    if (render_isp_pending_cycles > 0)
    {
        render_isp_pending_cycles -= (s32)cycles;
        if (render_isp_pending_cycles <= 0)
            params.RaiseInterrupt(holly_RENDER_DONE_isp);
    }

    if (render_tsp_pending_cycles > 0)
    {
        render_tsp_pending_cycles -= (s32)cycles;
        if (render_tsp_pending_cycles <= 0)
            params.RaiseInterrupt(holly_RENDER_DONE);
    }

    if (render_vd_pending_cycles > 0)
    {
        render_vd_pending_cycles -= (s32)cycles;
        if (render_vd_pending_cycles <= 0)
        {
            params.RaiseInterrupt(holly_RENDER_DONE_vd);
            rend_end_render();
        }
    }

    // RENDER_DELAY() deferred list-complete IRQs
    if (s_list_irq_active)
    {
        for (u32 i = 0; i < 5; i++)
        {
            if (!(s_list_irq_active & (1u << i)))
                continue;

            s_list_irq_cycles[i] -= (s32)cycles;
            if (s_list_irq_cycles[i] <= 0)
            {
                s_list_irq_active &= ~(1u << i);
                params.RaiseInterrupt(s_ListEndIrqID[i]);
            }
        }
    }
}

bool spg_Init()
{
    return true;
}

void spg_Term()
{
}

void spg_Reset(bool Manual)
{
    // Drop any in-flight delayed IRQs — a reset mid-render must not fire
    // stale render-done / list-complete interrupts into the fresh state.
    render_end_pending_cycles = 0;
    render_isp_pending_cycles = 0;
    render_tsp_pending_cycles = 0;
    render_vd_pending_cycles  = 0;
    s_list_irq_active = 0;

    // Drop the frame-pacing schedule: the wall-clock deadline built before the
    // reset says nothing about the machine that is about to boot, and holding
    // it would hand the skipper a huge phantom debt on the first vblank.
    s_pace_deadline  = 0.0;
    spg_PaceErrorSec = 0.0;
    spg_PaceFrameSec = 0.0;

    CalculateSync();
    sys_kick();     // SYS GATE: plan again from the reset state
}