/*
 * SH4 Interpreter — Dreamcast / Wii port
 *
 * Runtime accuracy preset (get_accuracy_int_preset()):
 *   0 = Fast     — timeslice 1792, loose peripheral polling
 *   1 = Balanced — timeslice  896, moderate peripheral polling
 *   2 = Accurate — timeslice  448, original peripheral polling (default)
 *
 * All timing-sensitive values (timeslice, CPU_RATIO, cascade thresholds)
 * are selected at the start of Sh4_int_Run() so a preset change takes
 * effect on the next Run() call without any restart required.
 */

#include "types.h"

#include "sh4_interpreter.h"
#include "dc/sh4/rec_v2/ccall_census.h"
#include "sh4_opcode_list.h"
#include "sh4_registers.h"
#include "sh4_if.h"
#include "dc/pvr/pvr_if.h"
#include "dc/aica/aica_if.h"
#include "plugs/vbaARM/arm_aica.h"  // ARM7 CPU tick (vbaARM)
#include "dmac.h"
#include "dc/mem/sb.h"   // SB_C2DSTAT/SB_C2DLEN/SB_C2DST for the [DMA] probe
#include "dc/gdrom/gdrom_if.h"
#include "dc/maple/maple_if.h"
#include "intc.h"
#include "tmu.h"
#include "dc/mem/sh4_mem.h"
#include "ccn.h"
#include "sh4_sched.h"   // SCHED preset: unified cycle-deadline event scheduler
#include "sys_gate.h"
#include "dc/sh4/rec_v2/idle_cri.h"   // CRI_IDLE preset: turn timing

// SCHED preset accessor (wii/main.cpp). When on, migrated completion/IRQ events
// fire through sh4_sched (deadline-ordered) instead of at their own cascade tier.
extern "C" int get_sched_preset();
extern "C" int get_sys_gate_preset();
extern "C" int get_sys_gate_batch_preset();
// #include <gccore.h>  // Uncomment for Wii VIDEO_WaitVSync() frame limiter
#include <time.h>
#include <float.h>

// -------------------------------------------------------------------------
// Opcode field helpers
// -------------------------------------------------------------------------
#define GetN(op) (((op) >> 8) & 0xf)
#define GetM(op) (((op) >> 4) & 0xf)

// -------------------------------------------------------------------------
// Run flag — volatile: may be cleared from an interrupt/other thread on Wii
// -------------------------------------------------------------------------
volatile bool sh4_int_bCpuRun = false;

// -------------------------------------------------------------------------
// Sin / cos lookup table
//   [0x00000 .. 0x0FFFF] — full circle (sin values)
//   [0x10000 .. 0x13FFF] — wraparound copy to avoid a branch on cos lookup
// -------------------------------------------------------------------------
f32 sin_table[0x10000 + 0x4000];

// -------------------------------------------------------------------------
// Active timing parameters — set at the top of Sh4_int_Run() from preset
// -------------------------------------------------------------------------
static s32 s_timeslice     = SH4_TIMESLICE_ACCURATE;
static s32 s_cpu_ratio     = SH4_CPU_RATIO_ACCURATE;
static u32 s_medium_period = SH4_MEDIUM_ACCURATE;
static u32 s_slow_period   = SH4_SLOW_ACCURATE;
static u32 s_vslow_period  = SH4_VSLOW_ACCURATE;

// Selects all timing parameters from the current accuracy preset.
// Called once at the start of each Run() so changes take effect immediately.
static void ApplyAccuracyPreset()
{
	const int preset = get_accuracy_int_preset();

	if (preset == 0)  // Fast
	{
		s_timeslice     = SH4_TIMESLICE_FAST;
		s_cpu_ratio     = SH4_CPU_RATIO_FAST;
		s_medium_period = SH4_MEDIUM_FAST;
		s_slow_period   = SH4_SLOW_FAST;
		s_vslow_period  = SH4_VSLOW_FAST;
		printf("Sh4: accuracy preset = FAST (timeslice %d)\n", s_timeslice);
	}
	else if (preset == 1)  // Balanced
	{
		s_timeslice     = SH4_TIMESLICE_BALANCED;
		s_cpu_ratio     = SH4_CPU_RATIO_BALANCED;
		s_medium_period = SH4_MEDIUM_BALANCED;
		s_slow_period   = SH4_SLOW_BALANCED;
		s_vslow_period  = SH4_VSLOW_BALANCED;
		printf("Sh4: accuracy preset = BALANCED (timeslice %d)\n", s_timeslice);
	}
	else  // Accurate (default)
	{
		s_timeslice     = SH4_TIMESLICE_ACCURATE;
		s_cpu_ratio     = SH4_CPU_RATIO_ACCURATE;
		s_medium_period = SH4_MEDIUM_ACCURATE;
		s_slow_period   = SH4_SLOW_ACCURATE;
		s_vslow_period  = SH4_VSLOW_ACCURATE;
		printf("Sh4: accuracy preset = ACCURATE (timeslice %d)\n", s_timeslice);
	}
}

// Public wrappers so the recompiler can latch the same preset values.
// The JIT mainloop is emitted ONCE (first run) with the timeslice baked in,
// so the preset must be applied before ngen_mainloop() emits it — see
// recSh4_Run() in rec_v2/driver.cpp.
void Sh4_ApplyAccuracyPreset()
{
	ApplyAccuracyPreset();
}

s32 sh4_GetTimeslice()
{
	return s_timeslice;
}

// -------------------------------------------------------------------------
// Sh4_int_Run
// -------------------------------------------------------------------------
void Sh4_int_Run()
{
	// Latch timing parameters for this run session
	ApplyAccuracyPreset();

	sh4_int_bCpuRun = true;

	s32 l = s_timeslice;

	do
	{
		// Inner loop: dispatch one timeslice worth of opcodes
		do
		{
			const u32 op = ReadMem16(next_pc);
			next_pc += 2;

			OpPtr[op](op);
			l -= s_cpu_ratio;
		} while (l > 0);

		l += s_timeslice;

		// Peripheral update cascade (TMU, PVR, AICA, DMA, GDRom, Maple …)
		UpdateSystem();

		// ----------------------------------------------------------------
		// Wii frame limiter — uncomment to lock to 60 Hz vsync.
		// VIDEO_WaitVSync() must sit OUTSIDE the inner opcode loop
		// (already the case here) so we yield rather than spin-wait.
		//
		// #include <gccore.h>
		// VIDEO_WaitVSync();
		// ----------------------------------------------------------------

	} while (sh4_int_bCpuRun);

	sh4_int_bCpuRun = false;
}

// -------------------------------------------------------------------------
// Sh4_int_Stop
// -------------------------------------------------------------------------
void Sh4_int_Stop()
{
	if (sh4_int_bCpuRun)
		sh4_int_bCpuRun = false;
}

// -------------------------------------------------------------------------
// Sh4_int_Step  (debugger)
// -------------------------------------------------------------------------
void Sh4_int_Step()
{
	if (sh4_int_bCpuRun)
	{
		printf("Sh4 Is running, can't step\n");
		return;
	}

	const u32 op = ReadMem16(next_pc);
	next_pc += 2;
	ExecuteOpcode(op);
}

// -------------------------------------------------------------------------
// Sh4_int_Skip  (debugger)
// -------------------------------------------------------------------------
void Sh4_int_Skip()
{
	if (sh4_int_bCpuRun)
	{
		printf("Sh4 Is running, can't Skip\n");
		return;
	}

	next_pc += 2;
}

// -------------------------------------------------------------------------
// Sh4_int_Reset
// -------------------------------------------------------------------------
void Sh4_int_Reset(bool /*Manual*/)
{
	if (sh4_int_bCpuRun)
	{
		printf("Sh4 Is running, can't Reset\n");
		return;
	}

	next_pc = 0xA0000000u;

	// Integer registers
	memset(r,      0, sizeof(r));
	memset(r_bank, 0, sizeof(r_bank));

	// Control / system registers
	gbr = ssr = spc = sgr = dbr = vbr = 0;
	mach = macl = pr = fpul = 0;

	sr.SetFull(0x700000F0u);
	old_sr = sr;
	UpdateSR();

	// FPU registers
	// NOTE: xf[] (shadow FP bank) intentionally NOT cleared here.
	// The BIOS initializes xf[] before game code runs. Clearing it
	// corrupts the matrix/vector state and causes a black frame on boot.
	memset(fr, 0, sizeof(fr));

	fpscr.full = 0x00040001u;
	old_fpscr  = fpscr;
	UpdateFPSCR();

	// SCHED preset: drop any in-flight deadline requests and zero the scheduler
	// clock so a reset never fires a stale completion into fresh state. Harmless
	// (and cheap) when the preset is off — the list is empty until events
	// register, and nothing ticks it.
	sh4_sched_reset();

	// SYS GATE: drop skipped slices of the old state; the next slice end plans again.
	Sh4cntx.sys_elapsed = 0;
	Sh4cntx.sys_due = 0;

	printf("Sh4 Reset\n");
}

// -------------------------------------------------------------------------
// GenerateSinCos
// -------------------------------------------------------------------------
void GenerateSinCos()
{
	printf("Generating sincos tables ...\n");

	char* path = GetEmuPath("data/fsca-table.bin");
	FILE* tbl  = fopen(path, "rb");
	free(path);

	if (!tbl)
		die("fsca-table.bin is missing!");

	fread(sin_table, sizeof(f32), 0x8000, tbl);
	fclose(tbl);

	// Endian-swap the loaded half (no-op on big-endian / Wii)
	for (int i = 0; i < 0x8000; i++)
		(u32&)sin_table[i] = host_to_le<4>((u32&)sin_table[i]);

	// Mirror: second half of the unit circle (sin is antisymmetric)
	sin_table[0x8000] = 0.0f;                    // sin(π) == 0 exactly
	for (int i = 0x8001; i < 0x10000; i++)
		sin_table[i] = -sin_table[i - 0x8000];

	// Overlap region for cos: copy [0..0x3FFF] → [0x10000..0x13FFF]
	for (int i = 0x10000; i < 0x14000; i++)
		sin_table[i] = sin_table[i & 0xFFFF];
}

// -------------------------------------------------------------------------
// Init / Term
// -------------------------------------------------------------------------
void Sh4_int_Init()
{
	BuildOpcodeTables();
	GenerateSinCos();
}

void Sh4_int_Term()
{
	Sh4_int_Stop();
	printf("Sh4 Term\n");
}

bool Sh4_int_IsCpuRunning()
{
	return sh4_int_bCpuRun;
}

// -------------------------------------------------------------------------
// Delay-slot helpers
// -------------------------------------------------------------------------
void ExecuteDelayslot()
{
	const u32 op = IReadMem16(next_pc);
	next_pc += 2;
	if (op != 0)
		ExecuteOpcode(op);
}

void ExecuteDelayslot_RTE()
{
	// Restore SR status bits directly from SSR (raw copy, no SetFull).
	// This matches original nullDC: only status is copied here; T is
	// restored separately when the caller processes the full SR write.
	// UpdateSR() is called by the RTE opcode handler after this returns.
	sr.status = ssr & 0x700083F2;
	ExecuteDelayslot();
}

// -------------------------------------------------------------------------
// Update cascade
//
//  UpdateSystem()   — every s_timeslice SH4 cycles  (called from run loop)
//  MediumUpdate()   — every s_medium_period calls   (AICA, DMA)
//  SlowUpdate()     — every s_slow_period calls     (GDRom)
//  VerySlowUpdate() — every s_vslow_period calls    (Maple, RTC)
//
//  The period masks use the latched s_* values so they scale automatically
//  with the active accuracy preset.
// -------------------------------------------------------------------------
s32 rtc_cycles  = 0;
u32 update_cnt  = 0;
u32 gcp_timer   = 0;

void FASTCALL VerySlowUpdate()
{
	gcp_timer++;
	rtc_cycles -= (s_timeslice * (s32)s_vslow_period);
	if (rtc_cycles <= 0)
	{
		rtc_cycles += SH4_CLOCK_EFF; // effective clock: 1 RTC second per emulated second, stays synced to video under underclock
		settings.dreamcast.RTC++;
	}
	maple_Update(s_timeslice * s_vslow_period);
}

void FASTCALL SlowUpdate()
{
	// GDROM_DELAY: this tier cadence IS the drive clock. Credit the elapsed
	// cycles before the transfer, so the budget it spends matches emulated time.
	gdrom_CreditCycles(s_timeslice * s_slow_period);
	UpdateGDRom();

	if (!(update_cnt & (s_vslow_period - 1)))
		VerySlowUpdate();
}

void FASTCALL MediumUpdate()
{
	UpdateAica(s_timeslice * s_medium_period);
	UpdateArm(s_timeslice * s_medium_period);  // ARM7 tick — same cycle count, arm_aica.cpp divides by arm_sh4_bias (8)
	UpdateDMA();

	if (!(update_cnt & (s_slow_period - 1)))
		SlowUpdate();
}

int FASTCALL UpdateSystem()
{
	// SYS GATE (interpreter path): keep behavior coherent if gate is enabled.
	// Only run the peripheral cascade when due; still dispatch pending interrupts.
	if (g_sys_gate_on)
	{
		Sh4cntx.sys_elapsed++;
		if (Sh4cntx.sys_elapsed >= Sh4cntx.sys_due)
		{
			if (UpdateSystem_gate())
				return UpdateINTC();
			return 0;
		}
		// Not due: no peripheral step, but an already-pending interrupt must still fire.
		if (UpdateINTC_pending())
			return UpdateINTC();
		return 0;
	}

	if (!(update_cnt & (s_medium_period - 1)))
		MediumUpdate();

	update_cnt++;

	UpdateTMU(s_timeslice);
	UpdatePvr(s_timeslice);
	UpdateAicaDma(s_timeslice);     // deferred AICA G2-DMA completion IRQ (DMA_FIX)

	// SCHED preset: advance the deadline scheduler and fire due completion/IRQ
	// events (Stage 2 migrations) in true hardware order. Before UpdateINTC so a
	// fired completion's IRQ is picked up in this same timeslice. No-op when off
	// or when nothing is scheduled.
	if (get_sched_preset())
		sh4_sched_tick(s_timeslice);

	return UpdateINTC();
}

// -------------------------------------------------------------------------
// Split form of UpdateSystem() for the recompiler's static GPR allocation.
//
// The peripheral cascade (Medium/TMU/Pvr) and the interrupt-pending check
// touch NO SH4 GPRs, so the JIT can run them on its hot path WITHOUT flushing
// its pinned registers. UpdateSystem_no_event() does exactly that work and
// returns nonzero only when an interrupt must actually be dispatched.
//
// Only on that (rare) nonzero result does the JIT flush its GPRs, call
// UpdateSystem_handle_event() — which runs the GPR-touching Do_Interrupt /
// register-bank swap — and reload. This keeps the expensive flush/reload off
// the common per-timeslice path.
//
// Invariant: _no_event() must perform every side effect of UpdateSystem()
// EXCEPT the UpdateINTC() interrupt dispatch, and _handle_event() must perform
// exactly that dispatch — so calling _no_event() then (conditionally)
// _handle_event() is behaviourally identical to a single UpdateSystem().
// -------------------------------------------------------------------------
int FASTCALL UpdateSystem_no_event()
{
	CCALL(CC_TIMESLICE);
	if (!(update_cnt & (s_medium_period - 1)))
		MediumUpdate();

	update_cnt++;

	UpdateTMU(s_timeslice);
	UpdatePvr(s_timeslice);
	UpdateAicaDma(s_timeslice);     // deferred AICA G2-DMA completion IRQ (DMA_FIX)

	// SCHED preset: advance the deadline scheduler and fire due completion/IRQ
	// events (Stage 2 migrations) in true hardware order. Before the pending
	// check so a fired completion's IRQ is seen this timeslice. No-op when off.
	if (get_sched_preset())
		sh4_sched_tick(s_timeslice);

	return UpdateINTC_pending();
}

// CRI_IDLE preset: the timing of the CRI idle thread's turns (rec_v2/idle_cri.h).
static CriTurn s_cri;
static u32 s_cri_turns, s_cri_skips, s_cri_low;

int FASTCALL UpdateSystem_handle_event()
{
	// An interrupt drops the rest of a skip (wii_driver.cpp mainloop), and its
	// own time is not the thread's: do not time the turn it cut.
	s_cri.valid = 0;
	return UpdateINTC();
}

// From the JIT at the head of the CRI idle thread's loop, with the cycles left
// in the slice. Returns them less the slices an idle turn skips.
// sys_elapsed is the slices SYS GATE has not run yet (0 with the gate off), so
// "now" is right with the gate on or off. Touches no SH4 register.
extern "C" s32 cri_idle_turn(s32 cycles)
{
	const u32 slice = (u32)s_timeslice;
	const u32 now = (update_cnt + (u32)Sh4cntx.sys_elapsed) * slice - (u32)cycles;
	const u32 skip = cri_turn(s_cri, now, slice);
	s_cri_turns++;
	if (!skip)
		return cycles;
	s_cri_skips++;
	s_cri_low = s_cri.low;
	return cycles - (s32)(skip * slice);
}

// [criidle] line of the 1 s stats block (SPG.cpp). Silent until the thread runs.
extern "C" void cri_idle_dump(double seconds)
{
	if (!s_cri_turns || seconds <= 0.0)
		return;
	printf("[criidle] turns=%.0f/s skips=%.0f/s | idle turn %u cycles\n", s_cri_turns / seconds,
	       s_cri_skips / seconds, s_cri_low);
	s_cri_turns = s_cri_skips = 0;
}

// ---- SYS GATE + BATCH (ported from NotDC-PS3 plan 5.36/5.42) ----
// The JIT counts slice ends in Sh4cntx.sys_elapsed and calls UpdateSystem_gate()
// once the count reaches Sh4cntx.sys_due. Presets sys_gate / sys_gate_batch;
// both flags stay false until ngen_mainloop() calls sys_gate_install().
bool g_sys_gate_on = false;
bool g_sys_batch_on = false;

extern s32 aica_dma_delay_cycles; // aica_if.cpp

static INLINE void sys_slice()
{
	CCALL(CC_TIMESLICE);
	if (!(update_cnt & (s_medium_period - 1)))
		MediumUpdate();

	update_cnt++;

	UpdateTMU(s_timeslice);
	UpdatePvr(s_timeslice);
	UpdateAicaDma(s_timeslice);

	// Keep SCHED ordering identical to the legacy path.
	if (get_sched_preset())
		sh4_sched_tick(s_timeslice);
}

enum { GR_MED, GR_TMU, GR_SPG, GR_DMA, GR_SCHED, GR_KICK, GR_N };
static const char* const k_gate_why[GR_N] = { "med", "tmu", "spg", "dma", "sched", "kick" };
static u32 s_gate_runs, s_gate_slices, s_gate_syncs, s_gate_kicks, s_gate_why[GR_N];
static s32 s_gate_plan;
static u32 s_gate_plan_why;

// Slice ends up to the next one that must run the update. Medium period bounds it.
static s32 sys_plan()
{
	if (get_sched_preset())
	{
		s_gate_plan_why = GR_SCHED;
		return 1; // SCHED owns deadlines; don't skip slices while it is on.
	}
	const s32 ts = s_timeslice;
	const u32 m = s_medium_period;
	s32 n = (s32)(((m - (update_cnt & (m - 1))) & (m - 1)) + 1);
	u32 why = GR_MED;
	s32 t = g_sys_batch_on ? tmu_slices_to_event_fast(ts, n) : tmu_slices_to_event(ts, n);
	if (t < n) { n = t; why = GR_TMU; }
	t = spg_slices_to_event(ts, n);
	if (t < n) { n = t; why = GR_SPG; }
	t = aica_dma_slices_to_event(ts, n);
	if (t < n) { n = t; why = GR_DMA; }
	s_gate_plan_why = why;
	return n;
}

u32 g_gate_batches, g_gate_batch_slices, g_gate_batch_miss;

static bool sys_slices_quiet(s32 n)
{
	const u32 m = s_medium_period, u = update_cnt & (m - 1);
	const s32 ts = s_timeslice;
	if (u == 0 || u + (u32)n > m || get_sched_preset() || !spg_slices_quiet(ts, n) ||
	    !aica_dma_slices_quiet(ts, n) || !tmu_slices_quiet_run(ts, n))
	{
		g_gate_batch_miss++;
		return false;
	}
	aica_dma_slices_run(ts, n);
	spg_slices_run(ts, n);
	update_cnt += (u32)n;
	g_gate_batches++;
	g_gate_batch_slices += (u32)n;
	return true;
}

// Run skipped slices + this one, then plan the next due point.
int FASTCALL UpdateSystem_gate()
{
	s32 k = Sh4cntx.sys_elapsed;
	s_gate_runs++;
	s_gate_slices += (u32)k;
	s_gate_why[k < s_gate_plan ? (u32)GR_KICK : s_gate_plan_why]++;
	Sh4cntx.sys_elapsed = 0;
	// The last slice stays whole: the plan puts the event there.
	if (g_sys_batch_on && k > 2 && sys_slices_quiet(k - 1))
		k = 1;
	while (k-- > 0)
		sys_slice();
	s_gate_plan = sys_plan();
	Sh4cntx.sys_due = s_gate_plan;
	return UpdateINTC_pending();
}

void sys_gate_sync_slow()
{
	s32 k = Sh4cntx.sys_elapsed;
	if (k <= 0)
		return;
	s_gate_syncs++;
	s_gate_slices += (u32)k;
	Sh4cntx.sys_elapsed = 0;
	Sh4cntx.sys_due -= k;
	s_gate_plan -= k;
	if (g_sys_batch_on && k > 1 && sys_slices_quiet(k))
		k = 0;
	while (k-- > 0)
		sys_slice();
}

void sys_gate_kick_slow()
{
	s_gate_kicks++;
	Sh4cntx.sys_due = 0;
}

s32 sys_gate_pending_slow()
{
	return Sh4cntx.sys_elapsed;
}

void sys_gate_install()
{
	g_sys_gate_on = get_sys_gate_preset() != 0;
	g_sys_batch_on = get_sys_gate_batch_preset() != 0;
	Sh4cntx.sys_elapsed = 0;
	Sh4cntx.sys_due = g_sys_gate_on ? 1 : 0; // force an initial plan/update
	s_gate_plan = 0;
	s_gate_runs = s_gate_slices = s_gate_syncs = s_gate_kicks = 0;
	for (u32 i = 0; i < GR_N; i++) s_gate_why[i] = 0;
	g_gate_batches = g_gate_batch_slices = g_gate_batch_miss = 0;
	tmu_gate_install();
}

void sys_gate_stats(double secs)
{
	if (!g_sys_gate_on || secs <= 0.0)
		return;
	char buf[256];
	int n = snprintf(buf, sizeof(buf), "[gate] slices=%.0f/s runs=%.0f/s syncs=%.0f/s kicks=%.0f/s |",
	                 s_gate_slices / secs, s_gate_runs / secs, s_gate_syncs / secs, s_gate_kicks / secs);
	for (u32 i = 0; i < GR_N && n < (int)sizeof(buf); i++)
		n += snprintf(buf + n, sizeof(buf) - n, " %s %.0f", k_gate_why[i], s_gate_why[i] / secs);
	if (g_sys_batch_on && n < (int)sizeof(buf))
		snprintf(buf + n, sizeof(buf) - n, " | batch runs=%.0f/s slices=%.0f/s miss=%.0f/s", g_gate_batches / secs,
		         g_gate_batch_slices / secs, g_gate_batch_miss / secs);
	printf("%s\n", buf);
	s_gate_runs = s_gate_slices = s_gate_syncs = s_gate_kicks = 0;
	for (u32 i = 0; i < GR_N; i++) s_gate_why[i] = 0;
	g_gate_batches = g_gate_batch_slices = g_gate_batch_miss = 0;
}

// -------------------------------------------------------------------------
// Cache reset stub (no cache emulation in the interpreter)
// -------------------------------------------------------------------------
void sh4_int_resetcache() { }

// -------------------------------------------------------------------------
// Get_Sh4Interpreter — fills the vtable used by the rest of the emulator
// -------------------------------------------------------------------------
void Get_Sh4Interpreter(sh4_if* rv)
{
	rv->Run          = Sh4_int_Run;
	rv->Stop         = Sh4_int_Stop;
	rv->Step         = Sh4_int_Step;
	rv->Skip         = Sh4_int_Skip;
	rv->Reset        = Sh4_int_Reset;
	rv->Init         = Sh4_int_Init;
	rv->Term         = Sh4_int_Term;
	rv->IsCpuRunning = Sh4_int_IsCpuRunning;
	rv->ResetCache   = sh4_int_resetcache;
}
