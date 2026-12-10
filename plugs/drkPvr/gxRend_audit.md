# Audit — `plugs/drkPvr/gxRend.cpp`

Read-only review. No code was changed, no build was run.
All references are `plugs/drkPvr/gxRend.cpp:<line>` unless stated otherwise.

Date: 2026-12-09

---

## Method & scope

This was a targeted audit, not a linear read of all 16,257 lines. Sampled high-risk
regions: preset/macro plumbing (1–430), XFB software overlay (1480–1779),
present/flip sync (2250–2509), texture cache (2510–3099, 5571–5930),
depth/fog + vertex decode (3360–4300), palette/CLUT (4599–4778),
`SetTextureParams` (5924–7669), split-screen/compose (~8178–9350),
`DoRender` (9398–12290), `StartRender_inner` (14530–15417), and the census/debug
blocks (8600–8800, 13700–14500, 15950–16030).

The single most important structural observation: this file is not "large because
the renderer is large" — it is large because **~2,900 lines of `DoRender`, ~1,745
lines of `SetTextureParams`, and ~890 lines of `StartRender_inner`** each fuse
per-preset decode/cache selection, the GX pipeline, and a large amount of
census/diagnostic code into one function body. Most of the risk below is a
consequence of that.

---

## HIGH — memory-safety / correctness

### 1. `bump_alloc` can overrun `vram_buffer` on a single large allocation — 2620–2633

```cpp
if (s_bump_offset + total > BUMP_TOTAL) s_bump_offset = 0;   // 2625
...
s_bump_offset += total;                                       // 2631
```

When an allocation doesn't fit, the offset is reset to 0 — but the allocation is
then performed unconditionally. `BUMP_TOTAL` is 14 MB (2524) while `vram_buffer`
is exactly `VRAM_SIZE * 2` = 16 MB (`dc/mem/_vmem.cpp:600–602`). A texture whose
`total` exceeds the remaining space after the reset (worst case a full-VRAM 16 bpp
decode plus the 64-byte descriptor) writes past the end of the buffer. In practice
a single >14 MB decode is rare, but this is the one path with no hard guard.

**Suggestion:** after the reset, if `total > BUMP_TOTAL` (or `>` arena limit),
refuse the allocation — return `nullptr`/a known-safe dummy and let the caller
fall back to the skimp slot or skip the bind. Log it once behind
`DEBUG_MESSAGE()`. Whatever mechanism you choose must ship as a preset/`OPT_*`
row per the project convention, not a bare `#define`.

### 2. `fast_bump_alloc` has the same single-allocation hole, and PLUS's arena is only 4 MB — 2770–2825

The wrap branch resets `s_fast_bump_offset = 0` (2820) and then always writes
`total` bytes from `abase` (2831–2836). Two distinct hazards:

- **PLUS arena:** `plus_tex_arena_size` is a hard 4 MB
  (`dc/mem/_vmem.cpp:661,694`). Any single decode whose `total > 4 MB` overruns a
  MEM2 block with unrelated allocations on the other side.
- **FAST/NORMAL:** limit is `FAST_BUMP_TOTAL` = 14 MB into the 16 MB
  `vram_buffer`, same margin issue as #1.

Also note the `TEX_WRAP_GUARD` fallback at 2811 returns `&d[1]` from
`skimp_slot(tex_addr)` — that inherits finding #3.

**Suggestion:** same guard as #1, applied after the reset and before the write.
For PLUS this matters more because the arena is small.

### 3. `skimp_slot` writes the descriptor 64 B *before* an address-derived pixel slot, with no headroom at the top of VRAM — 2515–2521

```cpp
u32 cache_offset = tex_addr * 2;
...
return (TextureCacheDesc*)&vram_buffer[cache_offset] - 1;  // descriptor at offset-64
```

Pixel data lands at `cache_offset` and runs for the decoded size. For a texture
near the top of the 8 MB DC address space, `tex_addr*2` is near the 16 MB end of
`vram_buffer`, so the descriptor (offset−64) and/or pixels run off the end. This
is the known `CACHE_VERY_FAST` overrun the comments elsewhere refer to (see the
2782–2785 JSR note). At present it is accepted behaviour for VERY_FAST, but it is
also reached as the `TEX_WRAP_GUARD` fallback under FAST/NORMAL/PLUS (#2), so its
blast radius is wider than the name suggests.

**Suggestion:** clamp `cache_offset` so `cache_offset + decoded_bytes` (and
`cache_offset − 64`) stays inside `vram_buffer`; when it can't, route to the bump
arena or skip the bind. At minimum, add an assertion in debug builds so a future
preset change can't silently turn this into a heap overwrite on real hardware.
Ship the clamp as a preset so the known-fast path is preserved.

---

## MEDIUM — correctness risk / maintainability

### 4. `tex_shape_key`: the block comment contradicts the code it documents — 2858–2882

Lines 2858–2866 argue at length that **only bits 21–25** are dropped and **bit 26
(ScanOrder) must stay** in the key. The code at 2879 does the opposite for the
index-only path:

```cpp
key &= ~(0x3Fu << 21); // ... bit 26 is PalSelect bit 5, not a real ScanOrder flag
```

and 2880 records the old behaviour as a comment. This is a live contradiction: a
future reader who "fixes" the code to match the prose reintroduces exactly the
scrambled-atlas bug the prose warns about, or vice versa. Either the prose above
needs to describe the final decision (and why bit 26 is actually safe to drop for
index-only decodes), or the code should match the prose.

**Suggestion:** collapse into one authoritative explanation next to the code;
delete the "old :" line. This is a doc-only change, appropriate to do directly.

### 5. Cache-lookup helpers trust internal offsets with no bounds assertion — 2597–2618 (`hash_map_find`)

`pixel_out = &vram_buffer[off + desc_sz]` (2611) and `return &vram_buffer[off]`
(2612) use a stored `bump_offset` with zero validation. Correct today because
`hash_map_insert` and `bump_alloc` share the same arena, but any future bug that
leaves a stale `s_texmap` entry (a reset path that misses the map, a wrap that
reuses offsets) turns into a wild pointer into `vram_buffer`. A cheap
`assert(off + desc_sz + pixel_sz <= BUMP_TOTAL)` in debug builds would catch that
class of regression. Same reasoning for `fast_map_locate`/`fast_bump_alloc`.

### 6. Preset getters are called inside hot paths

The `*_FIX()`/`TEXTURE_*()` macros expand to `get_*_preset()` calls (extern "C",
defined in `wii/main.cpp`). `CLAUDE.md` requires reading presets **once per frame
into a cached value**, never per-vertex/per-polygon. Some of these are bound
inside the per-strip/per-bind path (`SetTextureParams`), and a few appear inside
`DoRender`'s per-polygon loop. Even when the getters are trivial, on PPC these are
non-inlined cross-TU calls in the hottest loop in the emulator.

**Suggestion:** snapshot the handful of presets that `SetTextureParams`/`DoRender`
consult into file-static ints at the top of `DoRender` (or on preset change), and
have the `*_FIX()` macros read those. Keep the getters at the boundary only.

### 7. Census/diagnostic code is interleaved with the render path, not quarantined

There are large always-compiled diagnostic systems living inside the hot
functions: `[TET]` (`s_tet_*`, 5926+, 13700–14250), `[TOYR]` (14300–14500),
`[AS]` copy-engine probes (8584–8800), `[VPS]` (15950–16030), plus dozens of
static counters (2659–2687). Most increments are `DEBUG_MESSAGE()`-gated at
runtime, which is good, but the code volume makes
`SetTextureParams`/`DoRender`/`StartRender_inner` hard to review and easy to
break, and the static-counter resets/handshakes add real coupling (e.g.
`g_texc_wraps_frame` feeds `s_plus_arena_ok`).

**Suggestion:** move the diagnostics behind a single file-scope runtime gate
consolidated into one header section, and factor the per-subsystem printers
(`toyr_*`, `tet_*`, `vps_*`, `as_dbg_*`) into their own translation unit or at
least a clearly delimited block at the bottom of the file. Purely mechanical, no
behaviour change, but it makes the three monoliths reviewable.

---

## LOW — cleanup / hardening

### 8. Dead code

- **Duplicate vertex decoder, fully commented out** at ~3704–3778 (the live
  `decode_pvr_vertex` is at 3650). Remove the block; it's ~75 lines of stale
  duplicate that will drift from the real decoder.
- **`SetupPaletteForTexture` computes a palette index and throws it away** —
  4599–4613:

  ```cpp
  (void)palette_index;   // 4609
  // sceGuClut* calls commented out
  ```

  Either wire up the CLUT/TLUT upload (if that's still the plan) or delete the
  function and its callers; right now it's a no-op that suggests work is
  happening.

### 9. Unbounded `sprintf` into fixed stack buffers (debug-only)

- `char rgn[40]` + `sprintf(rgn, "%u..%u,%u..%u", ...)` — 15986–15991.
- `buf[128]` — 8625–8633 (max ~96 used, safe).
- `tcs[64]` / `rcs[112]` — 16007–16024 (safe in practice).

None of these are reachable from untrusted input, so this is hardening, not a
live bug. But `rgn[40]` is the only one with no margin if region coordinates ever
exceed ~4 digits. Prefer `snprintf` throughout the debug printers; it's free on
this toolchain.

### 10. Minor doc drift worth a pass

- Magic sentinel `0xDEADBEEF` (6519 and the VQ fingerprint paths) is used as both
  a cache-validity marker and a content test; document that it is a *sentinel
  written into guest VRAM*, so a game legitimately writing that word is
  indistinguishable — worth a one-line comment.
- `#define TEXMAP_SIZE 512` (2544) vs `FASTMAP_SIZE 2048` (2724): comments are
  consistent, but the two near-identical open-addressing implementations
  (`hash_map_*` vs `fast_map_*`) invite divergence. Consider one templated helper
  over the slot-count/empty-sentinel; purely internal.

---

## What is already in good shape (so you don't "fix" it)

- Bounds math in the XFB overlay helpers (`DrawXfbPixelPair`/`DrawXfbFillRect`,
  1480–1779) correctly clamps to `rmode->fbWidth`/`xfbHeight`.
- `stride_src_pitch` (2914–2933) already uses `u64` for the span/bounds check and
  falls back to declared width — good pattern to copy into the allocators.
- `hash_map_insert`'s full-table case is handled gracefully (drop → re-decode),
  as documented.
- The `[TOYR]` `fl[80]` `strcat` chain (14468–14478) is safe: worst case ~51
  chars.
- No `malloc`/`new` in the render path; all caches are BSS/static as intended.

---

## Suggested next steps (in priority order)

1. **#1–#3 allocator guards** — the only findings that can corrupt memory. Ship
   each as a preset + `OPT_*` row (per `CLAUDE.md`) so the user can A/B on
   hardware; default OFF, log the refusal.
2. **#4 `tex_shape_key` comment** — doc-only, do immediately to prevent a future
   "fix" regression.
3. **#6 preset snapshot** — small, measurable win in the per-bind path;
   verifiable via existing `[TET]` bind counters and FPS.
4. **#7 diagnostic quarantine** and **#8 dead code** — mechanical maintainability
   wins; do after the above so diffs stay reviewable.
5. **#5/#9 hardening** — debug-only asserts + `snprintf`; low risk.
