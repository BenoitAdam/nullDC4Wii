#pragma once
// Native NAOMI library diffuse strip loop, adapted for the Wii.
// Sibling of wii_jit_nlloop.h: the same strip walk, but vertices arrive in
// FV4/FV8 from the JIT's ftrv sequence, with no specular highlight table.
// Includes wii_jit_nlloop.h for NL_FMA, NL_ZERO_LINE, NL_TOUCH, nl_sel, NlState.
#include "wii_jit_nlloop.h"

// ND_LEN bytes from the function start must have the hash. Heads, in bytes from
// there: the two halves of the loop (A: vertex in FV4, B: vertex in FV8).
// ND_END_OFS: the fschg before the last pref, where the JIT goes on.
enum { ND_LEN = 0x154, ND_A_OFS = 0x28, ND_B_OFS = 0x7E, ND_END_OFS = 0x14C, ND_BATCH = 8, ND_STOP = 1 };
#define ND_HASH 0x92C5104D85ECB369ull
enum { ND_DONE, ND_A, ND_B };

// What a run did: SH4 cycles, where the SH4 is now, records sent, vertices done.
struct NdRun { u32 cycles, at, n, v; };

// The loop's integer registers, T, and the head the SH4 is at.
struct NdWalk { u32 r0, r1, r2, r3, r4, r5, r6, r14, t, at; };

static inline u32 nd_ofs(u32 at) { return at == ND_A ? ND_A_OFS : at == ND_B ? ND_B_OFS : ND_END_OFS; }

// len bytes at a, all in main RAM without a wrap of the 16 MB image.
static inline bool nd_ok(u32 a, u32 len)
{
	return ((a >> 26) & 7) == 3 && a < 0xE0000000u && (a & 0x00FFFFFFu) + len <= 0x01000000u;
}

#define ND_RD(a) (*(const u32*)(ram + ((a) & 0x00FFFFFFu)))
#define ND_PTR(a) ((const f32*)(ram + ((a) & 0x00FFFFFFu)))

// One vertex's integer work from a head, as the SH4 does it. Returns the next
// vertex's data, 0 after the strips' last vertex, or ND_STOP with w unchanged
// (a bad pointer or no room). pcw: the record's word 0; uv: the vertex's UV.
static inline u32 nd_step(NdWalk& w, const u8* ram, bool room, u32* pcw, u32* uv, u32* cyc)
{
	const bool a = w.at == ND_A;
	const u32 cur = a ? w.r14 : w.r1;
	if (!nd_ok(w.r4, 8) || !nd_ok(cur, 8) || ((w.r4 | cur) & 3))
		return ND_STOP;
	const u32 w0 = ND_RD(w.r4), w1 = ND_RD(w.r4 + 4);
	const bool last = a ? w.r3 == 1 : w.t != 0;
	const bool chain = last && (s32)w0 > 0 && (w0 & 0x80), fin = last && !chain;
	u32 r0 = w0, r2 = w.r2, r3 = w.r3 - a, r4 = w.r4 + 8, c = a ? 4 : 3, nx = 0;
	if (last)
	{
		// The strip's last vertex; a header with bit 7 starts the next strip.
		r2 = (u32)((s32)w.r6 >> 1);
		c += 4;
		if ((s32)w0 > 0)
		{
			r3 = w1;
			c += 3;
		}
		if (chain)
		{
			if (!nd_ok(r4, 8))
				return ND_STOP;
			r0 = ND_RD(r4);
			nx = r0 & 1 ? r4 : r4 + 8 + ND_RD(r4 + 4);
			r4 += r0 & 1 ? 32 : 8;
			c += r0 & 1 ? 9 : 5;
		}
		else
			c += 8;
	}
	else
	{
		nx = w0 & 1 ? w.r4 : r4 + w1;
		r4 += w0 & 1 ? 24 : 0;
		c += w0 & 1 ? 6 : 3;
	}
	if (!fin && (!nd_ok(nx, 24) || (nx & 3) || !room))
		return ND_STOP;
	*pcw = r2;
	*uv = cur;
	w.r0 = r0;
	w.r3 = r3;
	w.r5 += 32;
	if (fin)
	{
		// The record stays in the store queue; the JIT's pref sends it.
		w.r2 = r2;
		w.r6 -= 32;
		w.at = ND_DONE;
		if (a)
			w.r1 = cur;
		else
			w.r14 = w1;
		*cyc = c;
		return 0;
	}
	w.r2 = w.r6 - 32;
	w.r4 = r4;
	w.r6 += 32;
	if (a)
	{
		w.r1 = nx + 24;
		w.r3 = r3 - 1;
		w.t = w.r3 == 0;
		w.at = ND_B;
	}
	else
	{
		w.r14 = nx + 24;
		w.at = ND_A;
	}
	*cyc = c + 10;
	return nx;
}

// One row of the JIT's ftrv XMTRX,FVn, for the vertex (x, y, z, 1) at p.
static inline f32 nd_row(f32 a, f32 b, f32 c, f32 d, const f32* p)
{
	return NL_FMA(d, 1.0f, NL_FMA(c, p[2], NL_FMA(b, p[1], a * p[0])));
}

// The JIT's fipr FV12,FV0.
static inline f32 nd_dot(f32 l0, f32 l1, f32 l2, f32 amb, f32 a0, f32 a1, f32 a2, f32 a3)
{
	return NL_FMA(amb, a3, NL_FMA(l2, a2, NL_FMA(l1, a1, l0 * a0)));
}

// The ambient, plus the product when it is above 0 (not for a NaN), without a branch.
static inline f32 nd_light(f32 amb, f32 dot) { return nl_sel(dot, nl_sel(-dot, amb, amb + dot), amb); }

static inline void nd_put(u32* d, u32 pcw, f32 x, f32 y, f32 q, u32 u, u32 v, f32 li)
{
	f32* const e = (f32*)d;
	d[0] = pcw;
	e[1] = x;
	e[2] = y;
	e[3] = q;
	d[4] = u;
	d[5] = v;
	e[6] = li;
	d[7] = 0;
}

// From a head until the cycles, the room or the strips end. out: the TA stream,
// 32-byte aligned; room: its records. The strip walk goes first, a batch at a
// time; then the vertices, two a turn, straight into the stream.
static inline NdRun nd_run(NlState& s, const u8* ram, u32* out, u32 room, s32 cyc, u32* sq, u32 at)
{
	const f32* const f = s.f;
	const f32* const m = s.m;
	u32* const g = s.g;
	NdRun rv = { 0, at, 0, 0 };
	NdWalk w = { g[0], g[1], g[2], g[3], g[4], g[5], g[6], g[14], *s.t, at };
	if ((w.r6 >> 26) != 0x38 || (w.r6 & 31) || (at != ND_A && at != ND_B) || cyc < 0)
		return rv;
	const f32 m0 = m[0], m1 = m[1], m2 = m[2], m4 = m[4], m5 = m[5], m6 = m[6];
	const f32 m8 = m[8], m9 = m[9], m10 = m[10], m12 = m[12], m13 = m[13], m14 = m[14];
	const f32 l0 = f[12], l1 = f[13], l2 = f[14], amb = f[15];

	// The first vertex is in the state: its transformed vector at the head, its normal in FV0.
	const u32 sv = at == ND_A ? 4 : 8;
	const f32 sw = f[sv], sx = f[sv + 1], sy = f[sv + 2];
	u32 pcw, uv0, used;
	u32 next = nd_step(w, ram, room != 0, &pcw, &uv0, &used);
	if (next == ND_STOP)
		return rv;
	bool fin = !next;
	bool stop = false;
	if (!nl_vtx_pcw(pcw))
		return rv;
	f32 dot = nd_dot(l0, l1, l2, amb, f[0], f[1], f[2], f[3]), li = nd_light(amb, dot);
	{
		u32* const d = fin ? sq + ((w.r6 & 32) >> 2) : out;
		if (!fin && ((uintptr_t)d & 31) == 0)
			NL_ZERO_LINE(d);
		const f32 q = 1.0f / sw;
		nd_put(d, pcw, sx * q, sy * q, q, ND_RD(uv0), ND_RD(uv0 + 4), li);
	}
	// dl, dm: the data of the last vertex and the one before it (0: the state's); ls: the last one's head.
	u32 n = !fin, v = 1, dl = 0, dm = 0, ls = at;

	while (!fin && !stop && (s32)used <= cyc)
	{
		u32 dp[ND_BATCH], pw[ND_BATCH];
		u32* dst[ND_BATCH];
		u32 k = 0;
		do
		{
			const u32 side = w.at;
			u32 uv, c;
			const u32 nx = nd_step(w, ram, n + k < room, &pw[k], &uv, &c);
			if (nx == ND_STOP)
			{
				stop = true;
				break;
			}
			if (!nl_vtx_pcw(pw[k]))
				return rv;
			fin = !nx;
			dst[k] = fin ? sq + ((w.r6 & 32) >> 2) : out + (n + k) * 8;
			if (!fin)
			{
				if (((uintptr_t)dst[k] & 31) == 0)
					NL_ZERO_LINE(dst[k]);
				NL_TOUCH(ND_PTR(nx));
			}
			dp[k++] = next;
			dm = dl;
			dl = next;
			ls = side;
			next = nx;
			used += c;
		}
		while (!fin && k < ND_BATCH && (s32)used <= cyc);

		// Each vertex's normal is FV0 = (n1, n2, n0 + FR2 - FR2, 0): the light
		// before it only passes on a NaN.
		u32 i = 0;
		for (; i + 1 < k; i += 2)
		{
			const f32* const a = ND_PTR(dp[i]);
			const f32* const b = ND_PTR(dp[i + 1]);
			const f32 aw = nd_row(m0, m4, m8, m12, a), bw = nd_row(m0, m4, m8, m12, b);
			const f32 qa = 1.0f / aw, qb = 1.0f / bw;
			const f32 ax = nd_row(m1, m5, m9, m13, a), bx = nd_row(m1, m5, m9, m13, b);
			const f32 ay = nd_row(m2, m6, m10, m14, a), by = nd_row(m2, m6, m10, m14, b);
			const u32 au = ((const u32*)a)[6], av = ((const u32*)a)[7], bu = ((const u32*)b)[6], bv = ((const u32*)b)[7];
			const f32 ad = nd_dot(l0, l1, l2, amb, a[4], a[5], (li - li) + a[3], 0.0f);
			const f32 al = nd_light(amb, ad);
			dot = nd_dot(l0, l1, l2, amb, b[4], b[5], (al - al) + b[3], 0.0f);
			li = nd_light(amb, dot);
			nd_put(dst[i], pw[i], ax * qa, ay * qa, qa, au, av, al);
			nd_put(dst[i + 1], pw[i + 1], bx * qb, by * qb, qb, bu, bv, li);
		}
		if (i < k)
		{
			const f32* const a = ND_PTR(dp[i]);
			const f32 aw = nd_row(m0, m4, m8, m12, a);
			const f32 q = 1.0f / aw;
			const f32 ax = nd_row(m1, m5, m9, m13, a), ay = nd_row(m2, m6, m10, m14, a);
			const u32 au = ((const u32*)a)[6], av = ((const u32*)a)[7];
			dot = nd_dot(l0, l1, l2, amb, a[4], a[5], (li - li) + a[3], 0.0f);
			li = nd_light(amb, dot);
			nd_put(dst[i], pw[i], ax * q, ay * q, q, au, av, li);
		}
		n += k - fin;
		v += k;
	}

	// The SH4 state as the loop leaves it: the last vertex's vector as its tail
	// leaves it, at a head the next one's too.
	f32 fo[16];
	memcpy(fo, f, 64);
	f32 lw = sw, lx = sx, ly = sy;
	if (dl)
	{
		const f32* const p = ND_PTR(dl);
		lw = nd_row(m0, m4, m8, m12, p);
		lx = nd_row(m1, m5, m9, m13, p);
		ly = nd_row(m2, m6, m10, m14, p);
	}
	const f32 lq = 1.0f / lw;
	f32* const fl = &fo[fin || ls == ND_A ? 4 : 8];
	fl[0] = lw;
	fl[1] = lx * lq;
	fl[2] = ly * lq;
	fl[3] = lq;
	fo[3] = 0.0f;
	if (!fin)
	{
		const f32* const p = ND_PTR(next);
		f32* const fn = &fo[ls == ND_A ? 8 : 4];
		for (u32 j = 0; j < 4; j++)
			fn[j] = nd_row(m[j], m[4 + j], m[8 + j], m[12 + j], p);
		memcpy(&fo[0], p + 4, 8);
		fo[2] = (li - li) + p[3];
	}
	else
	{
		fo[0] = 0.0f;
		if (dl)
			memcpy(&fo[1], ND_PTR(dl) + 5, 4);
		fo[2] = li;
		if (ls == ND_B)
		{
			// B copies FV8 to FV4 first.
			fo[8] = lw;
			fo[9] = lx;
		}
		else if (dl)
		{
			// FV8 keeps the vertex before, as its tail left it.
			f32 pw = sw, px = sx;
			if (dm)
			{
				pw = nd_row(m0, m4, m8, m12, ND_PTR(dm));
				px = nd_row(m1, m5, m9, m13, ND_PTR(dm));
			}
			fo[8] = pw;
			fo[9] = px * (1.0f / pw);
		}
		memcpy(&fo[10], ND_PTR(dl ? dl + 24 : uv0), 8);
	}
	memcpy(s.f, fo, 64);
	memcpy(s.ul, &fo[15], 4);
	*s.t = w.at == ND_B ? w.t : dot > 0.0f;
	g[0] = w.r0; g[1] = w.r1; g[2] = w.r2; g[3] = w.r3; g[4] = w.r4; g[5] = w.r5; g[6] = w.r6; g[14] = w.r14;

	// The store queues hold the last two records: the last one at r6, the
	// strips' last vertex already in it.
	const u32 qa = (w.r6 & 32) >> 2, qb = qa ^ 8;
	if (fin)
	{
		if (n)
			memcpy(&sq[qb], out + (n - 1) * 8, 32);
	}
	else
	{
		memcpy(&sq[qa], out + (n - 1) * 8, 32);
		if (n > 1)
			memcpy(&sq[qb], out + (n - 2) * 8, 32);
	}
	rv.cycles = used;
	rv.at = w.at;
	rv.n = n;
	rv.v = v;
	return rv;
}
#undef ND_PTR
#undef ND_RD
