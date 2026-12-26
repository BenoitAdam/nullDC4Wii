#pragma once
// JIT IDLE SKIP emitter helpers (ported from NotDC-PS3 findings, item 2).
// Needs ppc_emitter.h in scope.
//
// A compiled block that may write guest memory stores the context pointer into
// Sh4Context.jit_idle_work, marking the current turn as work. On the backward
// branch of a pure idle loop, the check hashes the pinned SH4 GPRs; if no work
// was marked and the hash equals that of the previous turn, ppc_cycles is set
// to 0 so the next timeslice poll ends the slice.
struct IdleRegs { u32 ctx, cyc, ta, tb, tc, pin_first, pin_count; };

// One per idle-loop pc, 16-byte aligned so lo + 8 stays inside the 16-bit
// displacement of lwz/stw even when lo is negative.
struct IdleEnt { u32 checks, skips, hash, pc; };

static inline void emit_idle_mark(u32 ctx, u32 work_ofs)
{
	ppc_stw(ctx, ctx, work_ofs);
}

static inline void emit_idle_check(const IdleRegs& g, u32 r11_ofs, u32 work_ofs, const IdleEnt* ent)
{
	const u32 a = (u32)(uintptr_t)ent;
	const s32 lo = (s16)(a & 0xFFFF);
	ppc_addis(g.tc, 0, (a - (u32)lo) >> 16);
	ppc_lwz(g.ta, g.ctx, r11_ofs);
	for (u32 k = 0; k < g.pin_count; k++)
	{
		if (k)
			ppc_rlwinm(g.ta, g.ta, 5, 0, 31);
		ppc_xor(g.ta, g.ta, g.pin_first + k);
	}
	ppc_lwz(g.tb, g.tc, lo + 8);
	ppc_stw(g.ta, g.tc, lo + 8);
	ppc_xor(g.tb, g.tb, g.ta);
	ppc_lwz(g.ta, g.ctx, work_ofs);
	ppc_or(g.ta, g.ta, g.tb);
	ppc_li(g.tb, 0);
	ppc_stw(g.tb, g.ctx, work_ofs);
	ppc_lwz(g.tb, g.tc, lo);
	ppc_addi(g.tb, g.tb, 1);
	ppc_stw(g.tb, g.tc, lo);
	ppc_cmplwi(g.ta, 0);
	ppc_label* busy = ppc_CreateLabel();
	ppc_bcx(BO_FALSE, BI_CR0_EQ, 0, 0, 0);
	ppc_li(g.cyc, 0);
	ppc_lwz(g.tb, g.tc, lo + 4);
	ppc_addi(g.tb, g.tb, 1);
	ppc_stw(g.tb, g.tc, lo + 4);
	busy->MarkLabel();
}
