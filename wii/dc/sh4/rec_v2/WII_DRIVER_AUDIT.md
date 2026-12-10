# Audit — `wii/dc/sh4/rec_v2/wii_driver.cpp`

Static read-only audit. **Not built, not run, not tested on Dolphin or hardware.**
No files were modified.

## Verdict

No confirmed functional bugs. The file is heavily commented and internally
consistent; every fixed-shape / bit-numbering / ABI assumption I could test
checked out. The findings below are all **risk-only or minor-observation** items,
not known defects.

## Confirmed-correct invariants (spot-verified)

**Carry/flag bit numberings** — `emit_T_to_ca` (1091), `emit_ca_to_T` (1102),
`emit_ov_to_T` (1112), `emit_cr0_bit_to_rarg0` (1033) all match the IBM-vs-value
mapping documented at 1065–1117:

- `emit_T_to_ca`: `rlwinm t,t,29,2,2` → T (value 0) → XER[CA] (value 29). ✓
- `emit_ca_to_T`: `rlwinm t,t,3,31,31` → value 29 → value 0. ✓
- `emit_ov_to_T`: `rlwinm t,t,2,31,31` → OV (IBM 1 = value 30) → value 0. ✓
- `emit_cr0_bit_to_rarg0(k)`: `mfcr` then `rlwinm …,(k+1),31,31` — CR0 bit `k`
  (value `29-(k-2)`) lands in value bit 0. Verified for LT/GT/EQ. ✓

**JIT_CR0 exit hand-off** (1243–1291, `emit_t_to_cr0` 1054): per-path constant-T
write plus direct CR0 branch. Traced the `invert`/`want` truth table for both
`BET_Cond_0/1` — correct, and `cr0_live` only becomes true for the last op because
`t_exit_cr0` requires `i+1==size` (3099–3104). ✓

**T-forwarding** (`t_in_rarg0`, 748, 3087–3092, 1268–1273, 3778):
latched-and-cleared at the top of every op, so any intervening op (incl.
`shop_ifb`) invalidates the forward. `binop_end` stores T to context before
flagging it, so context memory stays coherent. ✓

**Static/dynamic link sites** — `DoStatic` emits the fixed `addis`/`ori`/`bl`
3-word site (1200–1212) matching `LR-12` (5137); dynamic-IC site `LR-4` and
`*site == ic_site_bl_word(site)` pre-check (4907–4937) match.
`ngen_LinkBlock_Static` guards the whole 3-word site, not just the `bl`
(4871–4903). ✓

**ColdFrag slow paths** (`FlushCold` 2301–2381, registrations 3357, 3418, 3643,
3692):

- `fdreg==0xFF` set on every registration (s_cold slot reuse hazard handled). ✓
- kind 1 (read pair) returns `rrv0:rrv1` = high:low, matching the inline fast path
  (3351–3354). ✓
- kind 2/3 preserve `rarg0` (addr) and `rarg2:rarg3` (data) to the C call: the
  pair-write fast path only clobbers `r0`/`rarg1` before the forward `beq`
  (3600–3646), so the slow `WriteMem64` gets addr in r3 and data in r5:r6. ✓
- 16-bit `beq` range guard present (2310–2311). ✓

**WriteMem64 / ReadMem64 ABI** — confirmed against `dc/mem/_vmem.h:96` /
`_vmem.cpp:290`: `_vmem_WriteMem64(u32 addr, u64 data)`; on this EABI the u64
lands in the even/odd pair **r5:r6** (r4 skipped), return u64 in **r3:r4**. The
code's comments at 2368, 3605, 4305 all match. ✓ (resolved the open question.)

**Fastmem emitter ↔ decoder symmetry** (3235–3423 emit vs 2589–2901 decode):
scalar EA=`rarg1`(r4), pair EA=`rarg2`(r5); read/write and scalar/pair
discriminated by opcode + `rt`/`dd`. `fm_find_areg` mask (2583) decodes
correctly: `(i & 0xFC1FFFFF) == (0x54000000 | ea<<16 | 0x00FE)` matches
`rlwinm rEA,RS,0,3,31,Rc=0` and returns RS. Float shapes (`lfs`48/`stfs`52)
mirror the integer ones and are deliberately *not* gated on the preset at decode
time (2740–2750) — correct, since a site can outlive a preset toggle. The
`(addr>>24)*4` idiom `rlwinm r0,addr,10,22,29` checks out numerically. ✓

**`sh4_mac_l/w` saturation call** (4292–4330): args r3..r7 = a,b,oldl,oldh,srs
exactly match the declared `extern "C" void sh4_mac_l(u32,u32,u32,u32,u32)`
(`shil.cpp:257`); the `andi.`/`beq` on SR.S bit is correct, and the result is
stored before the call. ✓

**Mainloop prologue** (4990–5017): `stac_alloc_size = 8+20*4`; LR saved at
`size+4`, r13..r31 at `size-4-i*4`. Confirmed against real devkitPPC output
(`stwu 1,-40(1) … stw 0,44(1)` ⇒ LR at `frame+4`) — frame layout is correct. ✓

## Risk-only observations (not defects)

1. **`fm_find_areg` 3-insn backward scan** (2578–2587). It matches *any*
   `rlwinm rEA,RS,0,3,31` in the 3 instructions before a fault site. The load's
   `ra`/`rt`/`dd` are also checked, so a false positive needs a coincidental
   prior `rlwinm` writing the same EA scratch with identical SH/MB/ME. Very
   unlikely, but it is a heuristic, not a proof. If a mis-decode ever *did*
   happen here it would build a wrong trampoline in DSI context (panic, not a
   slow path), so it's the single sharpest edge in the fastmem path.

2. **`s_cold[1024]` has no hard bound check** (2296, increments at
   3357/3418/3643/3692). Safety rests on the 16 KB `emit_FreeSpace()` compile
   bail (2293–2295) × the "each mem op's fast path is ≥~8 insns" estimate.
   Current shapes make overflow geometrically impossible (fastmem pair ops use
   trampolines, not `s_cold`), but a future short fast-path shape would silently
   overrun. A `verify(s_cold_n < 1024)` would make it self-checking.

3. **Mainloop has no exit path** (5082–5117 epilogue and the `sh4_int_bCpuRun`
   check are both commented out; `ppc_jump(loop_no_update)` at 5079 is
   unconditional). This is documented as an investigated dead end, and the
   frame/callee-save restore is only skipped because the loop never returns —
   correct as long as emulation is only ever torn down by reset/power-off, never
   by returning out of `ngen_mainloop`. Worth confirming that's still the
   intended shutdown model.

4. **`shop_and` with a u16 immediate uses record-form `andi.`** (3885),
   clobbering CR0. Harmless today because `shop_and` is neither a compare nor a
   last-op CR0 hand-off target, but it does mean CR0 is not preserved across an
   `and imm`.

5. **Lazy allocations never freed**: `s_hb`/`s_hb_hits` (`malloc` 2003–2004) and
   the `s_ifb_sites`/`s_hb` registries are allocated once and never released.
   Benign (one-time MEM1 cost). The probe counters are intentionally persistent
   across cache clears, and `s_hb_n`/`s_ifb_site_n` reset with their buffers
   retained — intentional.

6. **`shop_ifb` allow-list (1696–1763)** — spot-checked `ldc SR` (full bank,
   1749), `lds FPSCR` (GPR+Rn, float file, 1741), `fcnvds/fcnvsd` (float-only,
   1753), `mac.l/w`, `rotcl/cr`, `div1`. The union-flush rationale is sound and
   the encodings are right; the residual risk is purely that a handler's actual
   GPR/FPU touch set must match its entry — that's an A/B-hardware question
   (preset defaults off), unprovable statically.

## Minor notes

- `FlushCold` kind 3 relies on untouched `rarg2:rarg3`/`rarg0` across the fast
  path; the ordering is currently correct and commented, but it is a fragile
  coupling between emitter and slow path — any added scratch use above the `beq`
  would silently corrupt `WriteMem64`'s data or address.
- The stale-static-link diagnostic path (`[LINK] …`, 4877–4892) correctly
  patches-anyway only when the guard is off and flushes its own bounded log —
  good hardware-debug ergonomics.

## Test status

Static read only — **not built, not run, not tested on Dolphin or hardware.**
The `WriteMem64` ABI claim and the stack-frame layout were verified against
source/compiler output; the rest is reasoning over the emitter/decoder pairs. No
edits were made.
