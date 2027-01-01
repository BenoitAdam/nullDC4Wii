// Native NAOMI library vertex loops (0.9 specular, 0.8 specular):
// the JIT's side of wii_jit_nlloop.h. The diffuse loop (wii_jit_ndloop.h)
// lives in wii_jit_ndloop.cpp and shares wii_ta_run_begin/wii_ta_run_end.
//
// At compile time a block whose code matches NL_HASH or NL08_HASH is given a
// native-loop hook ahead of ngen_Begin(). At run time that hook calls
// nl_loop_call(), which runs the recognised loop as native PowerPC code into
// a small batch buffer and hands the batch to the Wii's TA decoder via
// libPvr_TaDMA(). When the TA is not in the plain 32-byte vertex state, the
// call returns 0 and the JIT's ordinary code path handles every store-queue
// write instead.
#include <stdio.h>
#include <string.h>

#include "types.h"
#include "dc/mem/sh4_mem.h"
#include "dc/mem/sh4_internal_reg.h"   // sq_both
#include "dc/sh4/sh4_registers.h"      // Sh4cntx, r, fr, xf, fpul, sr, fpscr
#include "dc/sh4/ccn.h"                // mmucr_at, CCN_QACR0/1
#include "plugins/plugin_manager.h"    // libPvr_TaDMA

#include "wii_jit_nlloop.h"

extern "C" int get_jit_nl_loop_preset();
extern "C" int get_jit_nl_loop08_preset();

// TA state gate, defined next to TileAccel in plugs/drkPvr/gxRend.cpp: true
// when TaCmd is ta_main and VerxexDataFP is a 32-byte polygon vertex handler,
// so every ParaType-7 record in the batch consumes exactly one 32-byte entry.
extern "C" int ta_native_vtx32_ready(void);

// ---------------------------------------------------------------------------
// TA batch output. The native loops emit up to NL_ROOM 32-byte records into
// this scratch buffer; wii_ta_run_end() sends them through the same TaCmd state
// machine as a normal TA DMA, preserving TA_PROFILE and [RAW] scene dumps.
// ---------------------------------------------------------------------------
static ALIGN(32) u32 s_nl_batch[NL_ROOM * 8];

// Why wii_ta_run_begin last returned 0, for the "not TA" split of the stats lines:
// 0 = dest is no store queue address of the TA FIFO (or the MMU is on), 1 = QACR sends
// the store queues elsewhere (system RAM, say), 2 = the TA decoder is not in the plain
// 32-byte vertex state.
extern "C" { u32 wii_ta_run_why = 0; }

// Shared with wii_jit_ndloop.cpp.
extern "C" u32* wii_ta_run_begin(u32 dest, u32* room)
{
	const u32 addr = dest & 0x01FFFFFFu;
	wii_ta_run_why = 0;
	if ((dest >> 26) != 0x38 || (dest & 31) || mmucr_at())
		return 0;
	wii_ta_run_why = 1;
	if (CCN_QACR0.Area != 4 || CCN_QACR1.Area != 4)
		return 0;
	wii_ta_run_why = 0;
	if (addr >= 0x00800000u)
		return 0;
	wii_ta_run_why = 2;
	if (!ta_native_vtx32_ready())
		return 0;
	const u32 left = (0x00800000u - addr) / 32;
	*room = left < (u32)NL_ROOM ? left : (u32)NL_ROOM;
	return s_nl_batch;
}

extern "C" void wii_ta_run_end(u32 n)
{
	if (n)
		libPvr_TaDMA(s_nl_batch, n);
}

static u16 code_half(u32 a)     { return ReadMem16(a); }
static u32 code_word(u32 a)     { return ReadMem32(a); }
static u32 table_read(u32 a)    { return ReadMem32(a); }

// ---------------------------------------------------------------------------
// Loop 0.9 / 0.8 specular
// ---------------------------------------------------------------------------
static struct
{
	u32 pc, w0, w1;
	u32 done;                           // NL_DONE (0.9) or NL08_DONE (0.8)
	u32 calls, verts, none, notta, why[3];
} s_nl;

// 0, or the offset of the loop's rts when the block at pc is the head of a
// loop whose row is ON. The address and the game do not matter, only the code.
extern "C" u32 nl_loop_match(u32 pc)
{
	if (((pc >> 24) & 0x1C) != 0x0C || (pc & 0x00FFFFFFu) < NL_BACK ||
	    (pc & 0x00FFFFFFu) > 0x00FFFE00u || ReadMem16(pc) != 0xF6E9)
		return 0;
	const u32 done = get_jit_nl_loop_preset() && nl_hash(pc, code_half) == NL_HASH ? NL_DONE :
	                 get_jit_nl_loop08_preset() && nl_hash(pc, code_half, NL08_BACK, NL08_LEN) == NL08_HASH ? NL08_DONE : 0;
	if (!done)
		return 0;
	if (s_nl.pc != pc)
	{
		printf("[nlloop] found at %08X: native, library 0.%u\n", pc, done == NL_DONE ? 9 : 8);
		fflush(stdout);
	}
	s_nl.pc = pc;
	s_nl.done = done;
	s_nl.w0 = code_word(pc);
	s_nl.w1 = code_word(pc + done);
	return done;
}

// From the JIT at the loop's head, with the SH4 state in Sh4cntx. Returns
// nl_run's result; NL_NONE leaves the state as it was.
extern "C" u32 nl_loop_call(u32 cycles, u32 pc)
{
	// Code written over the loop without an I-cache flush; another copy of the
	// loop is looked up again.
	if ((pc != s_nl.pc || code_word(pc) != s_nl.w0 || code_word(pc + s_nl.done) != s_nl.w1) && !nl_loop_match(pc))
		return NL_NONE;
	if (!fpscr.SZ || fpscr.PR)
		return NL_NONE;
	u32 room, n;
	u32* const out = wii_ta_run_begin(r[6] + 32, &room);
	if (!out)
	{
		s_nl.notta++;
		s_nl.why[wii_ta_run_why]++;
		return NL_NONE;
	}
	NlState s = { &xf[0], &fr[0], &r[0], (u32*)&sr.T, &fpul };
	const u32 rv = s_nl.done == NL_DONE ? nl_run(s, mem_b.data, out, room, (s32)cycles, (u32*)sq_both, table_read, &n) :
	                                      nl08_run(s, mem_b.data, out, room, (s32)cycles, (u32*)sq_both, &n);
	if (!n)
	{
		s_nl.none++;
		return NL_NONE;
	}
	wii_ta_run_end(n);
	Sh4cntx.jit_idle_work = 1;
	s_nl.calls++;
	s_nl.verts += n;
	return rv;
}

// [nlloop] line of the 1 s stats block (SPG.cpp). "to JIT": calls that ran nothing;
// "not TA": those among them where the TA was not in the plain 32-byte vertex state.
extern "C" void nl_loop_dump(double seconds)
{
	if (!s_nl.pc || seconds <= 0.0)
		return;
	if (s_nl.calls | s_nl.none | s_nl.notta)
		printf("[nlloop] %08X vertices=%.0f/s calls=%.0f/s (%.1f each) | to JIT=%.0f/s not TA=%.0f/s (addr %.0f qacr %.0f state %.0f)\n", s_nl.pc,
		       s_nl.verts / seconds, s_nl.calls / seconds, s_nl.calls ? (double)s_nl.verts / s_nl.calls : 0.0,
		       (s_nl.none + s_nl.notta) / seconds, s_nl.notta / seconds,
		       s_nl.why[0] / seconds, s_nl.why[1] / seconds, s_nl.why[2] / seconds);
	s_nl.calls = s_nl.verts = s_nl.none = s_nl.notta = 0;
	s_nl.why[0] = s_nl.why[1] = s_nl.why[2] = 0;
}
