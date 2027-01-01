#pragma once
// Native NAOMI library specular strip loops (0.9 and 0.8), adapted for the Wii.
//
// The SH4 vertex-transform loop is recognised by a hash of its code, then run
// as native PowerPC code that writes 32-byte TA vertex records straight into a
// small batch buffer and feeds them to the Wii's TaCmd state machine. All SH4
// state (FR, FPUL, R, sr.T, SQ) is updated exactly as the interpreted loop
// leaves it, so the JIT can resume at the loop head or at its rts without a
// visible difference.
//
// Wii-specific differences from the PS3 version:
//   * 32-byte D-cache lines: dcbz clears one line, not a 128-byte PPE line.
//   * Output goes to the Wii TA decoder (libPvr_TaDMA), not a raw TA ring.
//   * fmadds / fctiwz / stfiwx / fsel are all native on the 750CL/Broadway.
#include <string.h>
#include "types.h"

// Loop 0.9 (DOA2, Crazy Taxi, Crazy Taxi 2, Power Stone 2, Shenmue II,
// Daytona USA 2001, Fighting Vipers 2, Project Justice).
enum { NL_BACK = 0x1E, NL_LEN = 0xD6, NL_DONE = 0x90, NL_BATCH = 8 };
// Records one call may send. NL_BATCH above is only the width of the inner passes.
// When a call stops here with cycles left, the JIT does the next vertex itself, so
// keep it near what one FAST timeslice (1792 cycles, 20+ per vertex) can use.
enum { NL_ROOM = 64 };
#define NL_HASH 0xCB3F3DD123467E9Dull

// Loop 0.8 (Virtua Fighter 3tb): the same strip walk, but the specular
// highlight is (2*h*h - 1)^2 raised to a power from r8 instead of a table.
enum { NL08_BACK = 2, NL08_LEN = 0x10C, NL08_DONE = 0xC2 };
#define NL08_HASH 0xC6ADF32F779171FCull

// Return modes: nothing ran, still at the loop head, at the loop's rts.
enum { NL_NONE = 0, NL_HEAD = 1, NL_RTS = 2 };

// PowerPC 750CL D-cache: 32-byte lines; dcbz allocates a line in Modified
// state without a read-for-ownership miss, dcbt prefetches one line.
// The libogc rules define GEKKO (-DGEKKO); the compiler itself defines no __GEKKO__.
#if defined(GEKKO) || defined(__GEKKO__)
#define NL_ZERO_LINE(p) __asm__ volatile("dcbz 0,%0" : : "r"(p) : "memory")
#define NL_TOUCH(p)     __asm__ volatile("dcbt 0,%0" : : "r"(p))
static inline f32 nl_sel(f32 a, f32 b, f32 c)
{
	f32 d;
	__asm__("fsel %0,%1,%2,%3" : "=f"(d) : "f"(a), "f"(b), "f"(c));
	return d;
}
// SH4 ftrc: truncate toward zero, saturate to s32 range.
static inline void nl_ftrc(s32* p, f32 a)
{
	f64 t;
	__asm__("fctiwz %0,%1" : "=f"(t) : "f"(a));
	__asm__ volatile("stfiwx %1,0,%2" : "=m"(*p) : "f"(t), "r"(p));
}
#else
#define NL_ZERO_LINE(p) memset((p), 0, 32)
#define NL_TOUCH(p)     ((void)(p))
static inline f32 nl_sel(f32 a, f32 b, f32 c) { return a >= 0.0f ? b : c; }
static inline void nl_ftrc(s32* p, f32 a)
{
	*p = a >= 2147483648.0f ? 0x7FFFFFFF : a >= -2147483648.0f ? (s32)a : (s32)0x80000000;
}
#endif

#define NL_FMA(a, b, c) __builtin_fmaf((a), (b), (c))

// SH4 state by parts: g = R0-R15, f = FR0-FR15, m = XF0-XF15, ul = FPUL,
// t = pointer to sr.T.
struct NlState
{
	const f32* m;
	f32* f;
	u32* g;
	u32* t;
	u32* ul;
};

// FNV-1a over the 16-bit SH4 instructions of the loop body.
static inline u64 nl_hash(u32 pc, u16 (*rd)(u32), u32 back = NL_BACK, u32 len = NL_LEN)
{
	u64 h = 0xCBF29CE484222325ull;
	for (u32 i = 0; i < len; i += 2)
		h = (h ^ rd(pc - back + i)) * 0x100000001B3ull;
	return h;
}

// p is a vertex/stream address in the same 16 MB area as seg (0x0C/0x8C).
static inline bool nl_ok(u32 p, u32 seg)
{
	return ((p ^ seg) & 0xFF000003u) == 0 && (p & 0x00FFFFFFu) <= 0x00FFFF80u;
}

// A native-emitted 32-byte record must be a TA vertex parameter (ParaType 7):
// the TA state gate proves the *current* record is a vertex, and this proves
// every record in the batch is one too before any of them reach the decoder.
static inline bool nl_vtx_pcw(u32 pcw) { return (pcw >> 29) == 7; }

// Runs vertices from the loop head until cycles, room or strips end.
// ram: 16 MB image. out: 32-byte aligned output, room records. sq: sq_both.
// Returns (SH4 cycles used << 2) | NL_RTS/NL_HEAD, or NL_NONE with all SH4
// state untouched.
static inline u32 nl_run(NlState& s, const u8* ram, u32* out, u32 room, s32 cyc, u32* sq, u32 (*slow)(u32), u32* done)
{
	u32* const g = s.g;
	f32* const f = s.f;
	const f32* const m = s.m;
	u32 r3 = g[3], r4 = g[4], r6 = g[6], cur = g[14] - 8;
	const u32 seg = r4 & 0xFF000000u, table = g[8];
	*done = 0;
	if (((seg >> 24) & 0x1C) != 0x0C || seg >= 0xE0000000u || !nl_ok(r4, seg) || !nl_ok(cur, seg) || !r3 || !room)
		return NL_NONE;
#define NL_PTR(a) ((const u32*)(ram + ((a) & 0x00FFFFFFu)))
	if (memcmp(NL_PTR(cur), &f[4], 8) != 0)
		return NL_NONE;

	const f32 m0 = m[0], m1 = m[1], m2 = m[2], m4 = m[4], m5 = m[5], m6 = m[6];
	const f32 m8 = m[8], m9 = m[9], m10 = m[10], m12 = m[12], m13 = m[13], m14 = m[14];
	const f32 l0 = f[12], l1 = f[13], l2 = f[14], amb = f[15], h0 = f[8], h1 = f[9], h2 = f[10];

	const u32* vp[NL_BATCH + 1];
	u32 pcw[NL_BATCH], ucost[NL_BATCH];
	f32 vw[NL_BATCH + 1], vx[NL_BATCH + 1], vy[NL_BATCH + 1], nl[NL_BATCH + 1], nh[NL_BATCH + 1], vi[NL_BATCH];
	f32 iw[NL_BATCH];
	s32 idx[NL_BATCH + 1];
	u32 total = 0, used = 0, r0 = 0, last = 0, lastofs = 0, ln = 0;
	u32* o = out;
	bool fin = false, stop = false, lastlit = false;

	do
	{
		// Walk the strip: each vertex is 32 bytes in the stream, or a flag
		// and an offset back to an earlier vertex.
		const u32 lim = room - total < NL_BATCH ? room - total : (u32)NL_BATCH;
		s32 left = cyc - (s32)used;
		u32 n = 0, c = 0;
		while (n < lim && left >= 0)
		{
			const u32* rec = NL_PTR(r4);
			u32 nr3 = r3 - 1, nr4 = r4, next = r4 - 32, w0 = rec[0], pw = r6;
			// Non-FPU instruction cycles of the JIT's blocks on this path.
			u32 k = 7 + 3, lit = 4;
			bool end = false, chain = false;
			if (!nr3)
			{
				// Last vertex of a strip; bit 7 of the header chains another.
				pw = (u32)((s32)(r6 + 64) >> 1);
				k += (s32)w0 > 0 ? 6 : 4;
				chain = (s32)w0 > 0 && (w0 & 0x80);
				end = !chain;
				if (chain)
				{
					nr3 = rec[1];
					stop = !nr3;
					rec += 2;
					nr4 += 8;
					w0 = rec[0];
				}
			}
			if (end)
				k += 6 + 1;
			else
			{
				const u32 back = (w0 & 1) ^ 1;
				next = nr4 + (back ? 8 + rec[1] : 0);
				nr4 += back ? 8 : 32;
				lit += back;
				k += (chain ? 10 : 8 - back) + 2;
			}
			if (stop || !nl_ok(nr4, seg) || (!end && !nl_ok(next, seg)))
			{
				stop = true;
				break;
			}
			NL_TOUCH(NL_PTR(nr4) + 24);
			NL_TOUCH(NL_PTR(next));
			vp[n] = NL_PTR(cur);
			last = cur;
			pcw[n] = pw;
			ucost[n] = lit;
			n++;
			c += k;
			left -= (s32)k;
			r0 = w0;
			r3 = nr3;
			r4 = nr4;
			r6 += 32;
			cur = next;
			if (end)
			{
				fin = true;
				break;
			}
		}
		if (!n)
			break;
		ln = n;
		vp[n] = vp[n - 1];

		// Two vertices at a time so the FMAs interleave on the in-order core.
		for (u32 i = 0; i < n; i += 2)
		{
			const f32* const a = (const f32*)vp[i];
			const f32* const b = (const f32*)vp[i + 1];
			const f32 ax = a[0], bx = b[0], ay = a[1], by = b[1], az = a[2], bz = b[2];
			const f32 an = a[4], bn = b[4], ao = a[5], bo = b[5], am = a[3], bm = b[3];
			f32 aw = m0 * ax, aX = m1 * ax, aY = m2 * ax, al = l0 * an, ah = h0 * an;
			f32 bw = m0 * bx, bX = m1 * bx, bY = m2 * bx, bl = l0 * bn, bh = h0 * bn;
			aw = NL_FMA(m4, ay, aw); aX = NL_FMA(m5, ay, aX); aY = NL_FMA(m6, ay, aY);
			al = NL_FMA(l1, ao, al); ah = NL_FMA(h1, ao, ah);
			bw = NL_FMA(m4, by, bw); bX = NL_FMA(m5, by, bX); bY = NL_FMA(m6, by, bY);
			bl = NL_FMA(l1, bo, bl); bh = NL_FMA(h1, bo, bh);
			aw = NL_FMA(m8, az, aw); aX = NL_FMA(m9, az, aX); aY = NL_FMA(m10, az, aY);
			al = NL_FMA(l2, am, al); ah = NL_FMA(h2, am, ah);
			bw = NL_FMA(m8, bz, bw); bX = NL_FMA(m9, bz, bX); bY = NL_FMA(m10, bz, bY);
			bl = NL_FMA(l2, bm, bl); bh = NL_FMA(h2, bm, bh);
			aw += m12; aX += m13; aY += m14;
			bw += m12; bX += m13; bY += m14;
			vw[i] = aw; vx[i] = aX; vy[i] = aY; nl[i] = al; nh[i] = ah;
			vw[i + 1] = bw; vx[i + 1] = bX; vy[i + 1] = bY; nl[i + 1] = bl; nh[i + 1] = bh;
			nl_ftrc(&idx[i], ah);
			nl_ftrc(&idx[i + 1], bh);
		}

		for (u32 i = 0; i < n; i++)
		{
			if (!nl_vtx_pcw(pcw[i]))
				return NL_NONE;
			u32* const d = o + i * 8;
			if (((uintptr_t)d & 31) == 0)
				NL_ZERO_LINE(d);
			const f32 q = 1.0f / vw[i];
			const u32 tu = vp[i][6], tv = vp[i][7];
			const f32 li = nl_sel(nl[i], amb + nl[i], amb);
			d[0] = pcw[i];
			d[4] = tu;
			d[5] = tv;
			((f32*)d)[6] = li;
			((f32*)d)[1] = vx[i] * q;
			((f32*)d)[2] = vy[i] * q;
			((f32*)d)[3] = q;
			iw[i] = q;
			vi[i] = li;
		}

		// Specular highlight: a power table, read above index 309 and only
		// when the vertex is lit.
		for (u32 i = 0; i < n; i++)
		{
			s32 bits;
			memcpy(&bits, &nl[i], 4);
			u32 v = 0;
			lastlit = bits > 0;
			if (lastlit)
			{
				c += ucost[i];
				if (idx[i] > 309)
				{
					const u32 a = table + ((u32)idx[i] << 2);
					v = nl_ok(a, seg) ? *NL_PTR(a) : slow(a);
					c++;
				}
			}
			o[i * 8 + 7] = v;
			lastofs = v;
		}
		used += c;
		total += n;
		o += n * 8;
	}
	while (!fin && !stop && total < room && (s32)used <= cyc);

	if (!total)
		return NL_NONE;

	// SH4 state at the last vertex.
	const u32 i = ln - 1;
	memcpy(&f[0], NL_PTR(last + 24), 8);
	f[2] = vi[i];
	memcpy(&f[3], &lastofs, 4);
	if (fin)
	{
		f[4] = vw[i];
		f[5] = vx[i] * iw[i];
	}
	else
		memcpy(&f[4], NL_PTR(cur), 8);
	f[6] = vy[i] * iw[i];
	f[7] = iw[i];
	f[11] = NL_FMA(0.0f, nl[i], nh[i]);
	g[0] = lastlit ? (u32)idx[i] << 2 : r0;
	if (lastlit)
		*s.ul = (u32)idx[i];
	else
		memcpy(s.ul, &f[15], 4);
	g[7] = pcw[i];
	g[1] = last + 24;
	g[3] = r3;
	g[4] = r4;
	g[5] += total * 32;
	g[14] = fin ? cur : cur + 8;
	// The store queues hold the last two records; r6 is the last one's address.
	g[6] = r6;
	for (u32 k = total > 1 ? 2 : 1; k--;)
		memcpy(&sq[((r6 - k * 32) & 0x20) >> 2], o - (k + 1) * 8, 32);
	*s.t = fin;
	*done = total;
	return (used << 2) | (fin ? NL_RTS : NL_HEAD);
#undef NL_PTR
}

// Bits of a float above zero, as SH4 fcmp/gt sees it (NaN is not positive).
static inline bool nl08_pos(s32 bits) { return (u32)(bits - 1) < 0x7F800000u; }

// NAOMI 0.8 variant: r8 selects the highlight exponent (0 = no highlight).
static inline u32 nl08_run(NlState& s, const u8* ram, u32* out, u32 room, s32 cyc, u32* sq, u32* done)
{
	u32* const g = s.g;
	f32* const f = s.f;
	const f32* const m = s.m;
	u32 r3 = g[3], r4 = g[4], r6 = g[6], cur = g[14] - 8;
	const u32 seg = r4 & 0xFF000000u, e = g[8];
	*done = 0;
	if (((seg >> 24) & 0x1C) != 0x0C || seg >= 0xE0000000u || !nl_ok(r4, seg) || !nl_ok(cur, seg) || !room ||
	    (e & 3) || e > 40)
		return NL_NONE;
#define NL_PTR(a) ((const u32*)(ram + ((a) & 0x00FFFFFFu)))
	if (memcmp(NL_PTR(cur), &f[4], 8) != 0)
		return NL_NONE;

	const f32 m0 = m[0], m1 = m[1], m2 = m[2], m4 = m[4], m5 = m[5], m6 = m[6];
	const f32 m8 = m[8], m9 = m[9], m10 = m[10], m12 = m[12], m13 = m[13], m14 = m[14];
	const f32 l0 = f[12], l1 = f[13], l2 = f[14], amb = f[15], h0 = f[8], h1 = f[9], h2 = f[10];
	const u32 ehigh = 1 + (e == 8 ? 1 : 2);

	const u32* vp[NL_BATCH + 1];
	u32 pcw[NL_BATCH], ucost[NL_BATCH];
	f32 vw[NL_BATCH + 1], vx[NL_BATCH + 1], vy[NL_BATCH + 1], nl[NL_BATCH + 1], nh[NL_BATCH + 1], vi[NL_BATCH];
	f32 iw[NL_BATCH], vv[NL_BATCH];
	f32 vt[NL_BATCH + 1] = { 0 }, vc[NL_BATCH + 1] = { 0 };
	u32 total = 0, used = 0, w0 = 0, last = 0, ln = 0;
	const u32* lrec = 0;
	u32* o = out;
	bool fin = false, stop = false, chain = false, back = false;

	do
	{
		const u32 lim = room - total < NL_BATCH ? room - total : (u32)NL_BATCH;
		s32 left = cyc - (s32)used;
		u32 n = 0, c = 0;
		while (n < lim && left >= 0)
		{
			const u32* rec = NL_PTR(r4);
			u32 nr3 = r3 - 1, nr4 = r4, next = r4, nw = rec[0], pw = r6 + 32;
			u32 k = 7 + 2 + 4, lit = 0;
			const bool tail = !nr3;
			bool end = false, ch = false, bk = false;
			if (tail)
			{
				pw = 0xFFFFFFFFu;
				k += 4 + 6 + ((s32)nw > 0 ? 3 : 0);
				ch = (s32)nw > 0 && (nw & 0x80);
				end = !ch;
				if (ch)
				{
					nr3 = rec[1];
					rec += 2;
					nr4 += 8;
					nw = rec[0];
				}
			}
			if (end)
			{
				k += 2;
				next = r4 + 4;
				if ((s32)nw > 0)
				{
					nr3 = rec[1];
					next += 4;
				}
			}
			else
			{
				bk = !(nw & 1);
				next = nr4 + (bk ? 8 + rec[1] : 0);
				nr4 += bk ? 8 : 32;
				k += tail ? 4 + (bk ? 4 : 0) : 3 + 3 + (bk ? 5 : 4);
				lit = !tail && bk;
			}
			if (stop || !nl_ok(nr4, seg) || (!end && !nl_ok(next, seg)))
			{
				stop = true;
				break;
			}
			NL_TOUCH(NL_PTR(nr4) + 24);
			NL_TOUCH(NL_PTR(next));
			vp[n] = NL_PTR(cur);
			last = cur;
			pcw[n] = pw;
			ucost[n] = lit;
			n++;
			c += k;
			left -= (s32)k;
			w0 = nw;
			lrec = rec;
			chain = ch;
			back = bk;
			r3 = nr3;
			r4 = nr4;
			r6 += 32;
			cur = next;
			if (end)
			{
				fin = true;
				break;
			}
		}
		if (!n)
			break;
		ln = n;
		vp[n] = vp[n - 1];

		for (u32 i = 0; i < n; i += 2)
		{
			const f32* const a = (const f32*)vp[i];
			const f32* const b = (const f32*)vp[i + 1];
			const f32 ax = a[0], bx = b[0], ay = a[1], by = b[1], az = a[2], bz = b[2];
			const f32 an = a[4], bn = b[4], ao = a[5], bo = b[5], am = a[3], bm = b[3];
			f32 aw = m0 * ax, aX = m1 * ax, aY = m2 * ax, al = l0 * an, ah = h0 * an;
			f32 bw = m0 * bx, bX = m1 * bx, bY = m2 * bx, bl = l0 * bn, bh = h0 * bn;
			aw = NL_FMA(m4, ay, aw); aX = NL_FMA(m5, ay, aX); aY = NL_FMA(m6, ay, aY);
			al = NL_FMA(l1, ao, al); ah = NL_FMA(h1, ao, ah);
			bw = NL_FMA(m4, by, bw); bX = NL_FMA(m5, by, bX); bY = NL_FMA(m6, by, bY);
			bl = NL_FMA(l1, bo, bl); bh = NL_FMA(h1, bo, bh);
			aw = NL_FMA(m8, az, aw); aX = NL_FMA(m9, az, aX); aY = NL_FMA(m10, az, aY);
			al = NL_FMA(l2, am, al); ah = NL_FMA(h2, am, ah);
			bw = NL_FMA(m8, bz, bw); bX = NL_FMA(m9, bz, bX); bY = NL_FMA(m10, bz, bY);
			bl = NL_FMA(l2, bm, bl); bh = NL_FMA(h2, bm, bh);
			aw += m12; aX += m13; aY += m14;
			bw += m12; bX += m13; bY += m14;
			vw[i] = aw; vx[i] = aX; vy[i] = aY; nl[i] = al; nh[i] = ah;
			vw[i + 1] = bw; vx[i + 1] = bX; vy[i + 1] = bY; nl[i + 1] = bl; nh[i + 1] = bh;
			f32 au = ah * ah, bu = bh * bh;
			au += au;
			bu += bu;
			au -= 1.0f;
			bu -= 1.0f;
			vc[i] = nl_sel(-ah, -1.0f, au);
			vc[i + 1] = nl_sel(-bh, -1.0f, bu);
			vt[i] = au * au;
			vt[i + 1] = bu * bu;
		}

		for (u32 i = 0; i < n; i++)
		{
			if (!nl_vtx_pcw(pcw[i]))
				return NL_NONE;
			u32* const d = o + i * 8;
			if (((uintptr_t)d & 31) == 0)
				NL_ZERO_LINE(d);
			const f32 q = 1.0f / vw[i];
			const u32 tu = vp[i][6], tv = vp[i][7];
			const f32 li = nl_sel(nl[i], amb + nl[i], amb);
			d[0] = pcw[i];
			d[4] = tu;
			d[5] = tv;
			((f32*)d)[6] = li;
			((f32*)d)[1] = vx[i] * q;
			((f32*)d)[2] = vy[i] * q;
			((f32*)d)[3] = q;
			iw[i] = q;
			vi[i] = li;
		}

		if (e)
		{
			// Raise (2h^2 - 1)^2 to the power in the loop's own product order.
			f32 a0 = vt[0], a1 = vt[1], a2 = vt[2], a3 = vt[3], a4 = vt[4], a5 = vt[5], a6 = vt[6], a7 = vt[7];
			f32 b0 = a0, b1 = a1, b2 = a2, b3 = a3, b4 = a4, b5 = a5, b6 = a6, b7 = a7;
#define NL_MUL(a, b) (a##0 *= b##0, a##1 *= b##1, a##2 *= b##2, a##3 *= b##3, a##4 *= b##4, a##5 *= b##5, a##6 *= b##6, a##7 *= b##7)
			switch (e)
			{
			case 12: NL_MUL(b, b); NL_MUL(a, b); break;
			case 20: NL_MUL(b, b); NL_MUL(b, b); NL_MUL(a, b); break;
			case 24: NL_MUL(b, b); NL_MUL(a, b); NL_MUL(a, b); break;
			case 28: NL_MUL(b, b); NL_MUL(a, b); NL_MUL(b, b); NL_MUL(a, b); break;
			case 40: NL_MUL(a, a); __attribute__((fallthrough));
			case 36: NL_MUL(a, a); __attribute__((fallthrough));
			case 32: NL_MUL(a, a); __attribute__((fallthrough));
			case 16: NL_MUL(a, a); __attribute__((fallthrough));
			case 8:  NL_MUL(a, a); break;
			}
#undef NL_MUL
			vv[0] = nl_sel(vc[0], a0, 0.0f); vv[1] = nl_sel(vc[1], a1, 0.0f);
			vv[2] = nl_sel(vc[2], a2, 0.0f); vv[3] = nl_sel(vc[3], a3, 0.0f);
			vv[4] = nl_sel(vc[4], a4, 0.0f); vv[5] = nl_sel(vc[5], a5, 0.0f);
			vv[6] = nl_sel(vc[6], a6, 0.0f); vv[7] = nl_sel(vc[7], a7, 0.0f);
		}
		else
			memset(vv, 0, sizeof(vv));
		for (u32 i = 0; i < n; i++)
		{
			s32 lb, hb, cb;
			memcpy(&lb, &nl[i], 4);
			memcpy(&hb, &nh[i], 4);
			memcpy(&cb, &vc[i], 4);
			((f32*)o)[i * 8 + 7] = vv[i];
			if (nl08_pos(lb))
				c += ucost[i];
			if (e)
				c += 1 + (nl08_pos(hb) ? 3 : 0) + (nl08_pos(cb) ? ehigh : 0);
		}
		used += c;
		total += n;
		o += n * 8;
	}
	while (!fin && !stop && total < room && (s32)used <= cyc);

	if (!total)
		return NL_NONE;

	const u32 i = ln - 1;
	const u32* const v = NL_PTR(last);
	const f32 h = NL_FMA(0.0f, nl[i], nh[i]);
	f32 f11 = h;
	memcpy(&f[0], v + 4, 8);
	if (e)
	{
		f[0] = 1.0f;
		f11 = h * h;
		if (h > 0.0f)
		{
			f11 = f11 + f11 - 1.0f;
			if (f11 > 0.0f)
			{
				f11 *= f11;
				if (e == 12 || e == 20 || e == 24 || e == 28)
					f11 *= f11;
				if (e == 20 || e == 28)
					f11 *= f11;
			}
		}
	}
	f[2] = chain ? 0.0f : vi[i];
	f[3] = vv[i];
	if (fin)
	{
		f[4] = vw[i];
		f[5] = vx[i] * iw[i];
	}
	else
		memcpy(&f[4], NL_PTR(cur), 8);
	f[6] = vy[i] * iw[i];
	f[7] = iw[i];
	f[11] = f11;
	if (chain && back)
	{
		*s.ul = lrec[1];
		memcpy(&f[6], lrec + 2, 8);
	}
	else
		memcpy(s.ul, &f[15], 4);
	g[0] = !fin && !chain && e && h > 0.0f ? e + 80 : w0;
	g[1] = fin || chain ? 0xFFFFFFFFu : v[6];
	g[2] = v[7];
	g[3] = r3;
	g[4] = r4;
	g[5] += total * 32;
	g[14] = fin ? cur : cur + 8;
	g[6] = fin ? r6 + 32 : r6;
	for (u32 k = total > 1 ? 2 : 1; k--;)
		memcpy(&sq[((r6 - k * 32) & 0x20) >> 2], o - (k + 1) * 8, 32);
	*s.t = fin ? (s32)w0 > 0 : chain && back;
	*done = total;
	return (used << 2) | (fin ? NL_RTS : NL_HEAD);
#undef NL_PTR
}
