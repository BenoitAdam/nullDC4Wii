#pragma once
// SYS GATE + BATCH (ported from NotDC-PS3 plan 5.36/5.42).
// The JIT counts timeslice ends and runs the peripheral update only when a due event is reached.
// Read/write hooks keep skipped slices invisible to guest register reads/writes.
// Presets sys_gate / sys_gate_batch; sys_gate_install() enables it for the JIT main loop.
#include "types.h"

struct Sh4Context;

extern bool g_sys_gate_on;

void sys_gate_sync_slow();
void sys_gate_kick_slow();
s32  sys_gate_pending_slow();

// Before a write that changes a deadline: run skipped slices so they see old state.
static inline void sys_sync() { if (g_sys_gate_on) sys_gate_sync_slow(); }
// After that write: force a replan at next slice end.
static inline void sys_kick() { if (g_sys_gate_on) sys_gate_kick_slow(); }
// Slice ends not yet run, for reads that derive values without running updates (TCNT, SPG_STATUS).
static inline s32 sys_pending() { return g_sys_gate_on ? sys_gate_pending_slow() : 0; }

// Slice ends until module's next event, at most max (each is 1..max).
s32 tmu_slices_to_event(s32 ts, s32 max);
s32 spg_slices_to_event(s32 ts, s32 max);
s32 aica_dma_slices_to_event(s32 ts, s32 max);

// SYS GATE BATCH: run n skipped slices as one step per module when none holds an event.
extern bool g_sys_batch_on;
s32  tmu_slices_to_event_fast(s32 ts, s32 max);
// The checks change nothing the update reads; each *_run needs its true check first.
bool tmu_slices_quiet_run(s32 ts, s32 n);
bool spg_slices_quiet(s32 ts, s32 n);
void spg_slices_run(s32 ts, s32 n);
bool aica_dma_slices_quiet(s32 ts, s32 n);
void aica_dma_slices_run(s32 ts, s32 n);

void tmu_gate_install();
void sys_gate_install();
void sys_gate_stats(double secs);
int  UpdateSystem_gate(); // Wii: performs skipped slices + returns UpdateINTC_pending() style result