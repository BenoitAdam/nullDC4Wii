// Native NAOMI diffuse loop (wii_jit_ndloop.h): the JIT's side of the loop
// hook, adapted from NotDC-PS3's ps3_ndloop.cpp. Recognition is by a hash of
// the loop's SH4 code; the runtime gate is the same plain 32-byte TA vertex
// state used by wii_jit_nlloop.cpp.
#include <stdio.h>

#include "types.h"
#include "dc/mem/sh4_mem.h"
#include "dc/mem/sh4_internal_reg.h"   // sq_both
#include "dc/sh4/sh4_registers.h"      // Sh4cntx, r, fr, xf, fpul, sr, fpscr

#include "wii_jit_nlloop.h"
#include "wii_jit_ndloop.h"

extern "C" int get_jit_nl_diffuse_preset();
extern "C" u32* wii_ta_run_begin(u32 dest, u32* room);
extern "C" void wii_ta_run_end(u32 n);

static struct
{
	u32 pc;                    // the function found last
	u32 calls, verts, none, notta;
} s_nd;

static u16 nd_code(u32 a) { return ReadMem16(a); }

// ND_DONE, or which head of the loop the block at pc is; done: the pc where the
// JIT goes on after the last vertex.
extern "C" u32 nd_loop_match(u32 pc, u32* done)
{
	if (!get_jit_nl_diffuse_preset() || ((pc >> 24) & 0x1C) != 0x0C ||
	    (pc & 0x00FFFFFFu) < ND_B_OFS || (pc & 0x00FFFFFFu) > 0x00FFFE00u ||
	    ReadMem16(pc) != 0x6046)
		return ND_DONE;
	u32 at = ND_A;
	if (nl_hash(pc - ND_A_OFS, nd_code, 0, ND_LEN) != ND_HASH)
	{
		at = ND_B;
		if (nl_hash(pc - ND_B_OFS, nd_code, 0, ND_LEN) != ND_HASH)
			return ND_DONE;
	}
	if (s_nd.pc != pc - nd_ofs(at))
	{
		printf("[ndloop] found at %08X: native\n", pc - nd_ofs(at));
		fflush(stdout);
	}
	s_nd.pc = pc - nd_ofs(at);
	*done = s_nd.pc + ND_END_OFS;
	return at;
}

// From the JIT at a head, with the SH4 state in Sh4cntx. Returns 0 (nothing ran,
// the state is as it was), or the cycles used << 2 with 1: next_pc is in
// Sh4cntx, 2: at the loop's end, 3: at this head again.
extern "C" u32 nd_loop_call(u32 cycles, u32 pc, u32 head)
{
	NdRun rv = { 0, head, 0, 0 };
	if (fpscr.SZ && !fpscr.PR && (s32)cycles >= 0)
	{
		u32 room;
		u32* const out = wii_ta_run_begin(r[6] - 32, &room);
		if (out)
		{
			NlState s = { &xf[0], &fr[0], &r[0], (u32*)&sr.T, &fpul };
			rv = nd_run(s, mem_b.data, out, room, (s32)cycles, (u32*)sq_both, head);
		}
		else
			s_nd.notta++;
	}
	if (!rv.v)
	{
		s_nd.none++;
		return 0;
	}
	if (rv.n)
		wii_ta_run_end(rv.n);
	Sh4cntx.jit_idle_work = 1;
	s_nd.calls++;
	s_nd.verts += rv.v;
	if (rv.at == ND_DONE)
		return rv.cycles << 2 | 2;
	next_pc = pc - nd_ofs(head) + nd_ofs(rv.at);
	return rv.cycles << 2 | (rv.at == head ? 3 : 1);
}
