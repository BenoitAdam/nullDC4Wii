#pragma once
// CRI_IDLE preset (ported from NotDC-PS3, dc/sh4/rec_v2/idle_wait.h).
// The idle thread of CRI's ADXM library spins for ever:
//     for (;;) { if (*stop == 1) sleep(*thread); else { *in = 1; run(); *in = 0; } }
// run() calls each used entry of a server table. Most turns find nothing to do,
// but every turn stores, so no pure-loop rule can skip it. The decoder finds the
// loop's head by its exact code; cri_turn() then times each turn, and a turn as
// short as the shortest recent one did nothing and skips CRI_SLICES timeslices.
// The next interrupt drops what is left of the skip (wii_driver.cpp mainloop).
#include "types.h"

#define CRI_LOOP_WORDS  14
#define CRI_RUN_WORDS   18
#define CRI_TIMED_WORDS 46

// The loop, from its head: { opcode, mask }. Literal offsets are free.
static const u16 cri_loop[CRI_LOOP_WORDS][2] = {
	{ 0xD200, 0xFF00 }, { 0x6022, 0xFFFF }, { 0x8801, 0xFFFF }, { 0x8B03, 0xFFFF }, { 0x4C0B, 0xFFFF }, { 0x64B2, 0xFFFF },
	{ 0xAFF8, 0xFFFF }, { 0x0009, 0xFFFF }, { 0xD300, 0xFF00 }, { 0xB000, 0xF000 }, { 0x23D2, 0xFFFF }, { 0xD200, 0xFF00 },
	{ 0xAFF2, 0xFFFF }, { 0x22E2, 0xFFFF } };

// The plain run(): a walk over a 16-entry table.
static const u16 cri_run[CRI_RUN_WORDS][2] = {
	{ 0x2FE6, 0xFFFF }, { 0x2FD6, 0xFFFF }, { 0x2FC6, 0xFFFF }, { 0xD400, 0xFF00 }, { 0x4F22, 0xFFFF }, { 0x9C00, 0xFF00 },
	{ 0x6E43, 0xFFFF }, { 0xA008, 0xFFFF }, { 0x3C4C, 0xFFFF }, { 0x6DE3, 0xFFFF }, { 0x62D2, 0xFFFF }, { 0x2228, 0xFFFF },
	{ 0x8902, 0xFFFF }, { 0x62D2, 0xFFFF }, { 0x420B, 0xFFFF }, { 0x54D1, 0xFFFF }, { 0x7E08, 0xFFFF }, { 0x3EC2, 0xFFFF } };

// The timed run(): reads TMU0 around a 32-entry table. Code Veronica, Skies of
// Arcadia, Sonic Adventure 2, Jet Set Radio, Quake 3 and more. Literal loads
// (Dnxx, 9nxx) match on the opcode and register only.
static const u16 cri_run_timed[CRI_TIMED_WORDS] = {
	0x2FE6, 0x2FD6, 0x2FC6, 0x2FB6, 0x2FA6, 0x2F96, 0x2F86, 0x4F22, 0xDD00, 0x4D0B, 0x0009, 0xD300, 0x4D0B, 0x2302, 0xD200,
	0x6E03, 0x6022, 0x8801, 0x8B02, 0xD100, 0x410B, 0x0009, 0x4D0B, 0x0009, 0xD300, 0x6503, 0x6C03, 0x430B, 0x64E3, 0xD200,
	0x420B, 0x6403, 0x9300, 0x6403, 0x3433, 0x8B07, 0xD500, 0xD200, 0xD100, 0x21E2, 0x22C2, 0x6352, 0x334C, 0x2532, 0x4D0B,
	0x0009 };

// 1 (plain run) or 2 (timed run) when this 4-opcode block is the loop's head, else 0.
// run() is read only once all 14 words of the loop match.
static inline int cri_idle_rule(u32 addr, u32 opcodes, u16 (*read16)(u32))
{
	if (opcodes != 4)
		return 0;
	for (u32 i = 0; i < CRI_LOOP_WORDS; i++)
		if ((read16(addr + i * 2) & cri_loop[i][1]) != cri_loop[i][0])
			return 0;

	// Word 9 is the "bsr run": a signed 12-bit word displacement from bsr + 4.
	const u32 bsr = addr + 18;
	const u32 run = bsr + 4 + (u32)((s32)((u32)read16(bsr) << 20) >> 19);
	u32 i = 0;
	while (i < CRI_RUN_WORDS && (read16(run + i * 2) & cri_run[i][1]) == cri_run[i][0])
		i++;
	if (i == CRI_RUN_WORDS)
		return 1;

	for (i = 0; i < CRI_TIMED_WORDS; i++)
	{
		const u16 w = read16(run + i * 2), t = cri_run_timed[i];
		const bool literal = (t >> 12) == 0xD || (t >> 12) == 0x9;
		if ((literal ? (w & 0xFF00) : w) != t)
			return 0;
	}
	return 2;
}

// The thread also decodes sound and video: only a turn near the shortest of the
// last 0.5 to 1 s did nothing.
#define CRI_WINDOW 100000000u
#define CRI_SLICES 16      // timeslices an idle turn skips, as IDLE_SHINOBI's debt
#define CRI_LONG   24      // a turn of this many slices is never idle

struct CriTurn { u32 last, start, low, low_old, valid; };

// now: SH4 cycles (wraps; only differences are used). slice: cycles in one.
// Returns the slices to skip. A dispatched interrupt clears valid.
static inline u32 cri_turn(CriTurn& c, u32 now, u32 slice)
{
	const u32 d = now - c.last;
	const bool timed = c.valid && d < CRI_LONG * slice;
	if (now - c.start > CRI_WINDOW)
	{
		c.low_old = c.start ? c.low : 0xFFFFFFFFu;
		c.low = 0xFFFFFFFFu;
		c.start = now | 1;
	}
	c.valid = 1;
	u32 skip = 0;
	if (timed)
	{
		if (d < c.low)
			c.low = d;
		const u32 low = c.low < c.low_old ? c.low : c.low_old;
		if (d <= low + low / 4 + 64)
			skip = CRI_SLICES;
	}
	c.last = now + skip * slice;
	return skip;
}
