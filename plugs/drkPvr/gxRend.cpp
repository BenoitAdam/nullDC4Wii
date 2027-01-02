// Wii Rendering

#include <cstdio>

// RUNTIME - PRESET SELECTION

// This is defined in main.cpp
extern "C" int get_accuracy_int_preset();

// Helper macros to check current accuracy mode
#define FAST() (get_accuracy_int_preset() == 0)
#define BALANCED() (get_accuracy_int_preset() == 1)
#define ACCURATE() (get_accuracy_int_preset() == 2)

// This is defined in main.cpp
extern "C" int get_graphism_preset();

// Helper macros to check current graphism mode. GRAPHICS is now ONLY the
// texture filter: the old HIGH/EXTRA levels bundled a fixed LOD bias / bias
// clamp / aniso set on top of NORMAL, and those three are separate user
// presets now (get_gx_preset / get_lod_bias_preset / get_aniso_preset below).
#define LOW() (get_graphism_preset() == 0)
#define NORMAL() (get_graphism_preset() != 0)

// GX texture-LOD extras: the biasclamp + edgelod pair of GX_InitTexObjLOD().
// 0 = GX_DISABLE (default), 1 = GX_ENABLE.
extern "C" int get_gx_preset();
#define GX_LOD_EXTRAS() (get_gx_preset() == 1)

// Texture LOD bias step (index into s_lod_bias_steps) and anisotropy step
// (index into s_aniso_steps). Both default to their no-op entry.
extern "C" int get_lod_bias_preset();
extern "C" int get_aniso_preset();

// FULLSCREEN or 4:3 (4:3 still has bugs in some games)
extern "C" int get_ratio_preset();

#define ORIGINAL() (get_ratio_preset() == 0)
#define FULLSCREEN() (get_ratio_preset() == 1)
#define RATIO_AUTO() (get_ratio_preset() == 2)

// Effective "fill the full framebuffer width" decision, shared by the 3D
// viewport framing and the 2D framebuffer blit. Legacy modes honor the manual
// ORIGINAL/FULLSCREEN choice; RATIO_AUTO() reads the console's aspect setting
// (SKILL.md §3: query CONF_GetAspectRatio instead of hardcoding a TV shape):
//   * 4:3 console  -> the TV shows all 640 px as 4:3, so DC content fills width.
//   * 16:9 console -> the TV stretches 640 to 16:9, so pillarbox to a 4:3
//                     sub-rect to keep correct proportions.
// A CONF error (<0) is treated as not-4:3 -> pillarbox, a safe fallback.
#define RATIO_FULL_WIDTH() (RATIO_AUTO() ? (CONF_GetAspectRatio() == CONF_ASPECT_4_3) : FULLSCREEN())

// ADVANCED ALPHA (may be slower but haven't really noticed any difference)
extern "C" int get_advanced_alpha_preset();
#define ADVANCED_ALPHA() (get_advanced_alpha_preset() == 1)

bool use_adv_alpha = ADVANCED_ALPHA(); // compute once

// This is defined in main.cpp
extern "C" int get_debug_message();
#define DEBUG_MESSAGE() (get_debug_message() == 1)

extern "C" int get_debug_loop();

// debug_log_framebuffer2d: "would the 2D FRAMEBUFFER preset do anything here?"
// See fb2d_log_candidate() above StartRender() for what it prints and why it
// cannot simply be the existing DEBUG_MESSAGE() lines.
extern "C" int get_debug_fb2d();
#define DEBUG_FB2D() (get_debug_fb2d() == 1)

// debug_skip_tex: drop every strip that samples ONE texture, by VRAM byte
// address (0 = off). A bisection aid, not a fix — the same technique that
// finally cracked the Hokuto no Ken layering hunt, where skipping the VQ strips
// made the "missing" sprites appear and proved they were being overdrawn rather
// than lost. Take an address straight off a [SCN] census line (addr=......),
// put it in the cfg as `debug_skip_tex=0x52C000`, and the in-game menu row
// toggles it so a scene can be A/B'd without a rebuild.
//
// Answers, without any guessing: is element X missing/dim because something is
// painted over it (skip the suspect -> X appears correctly), or because X
// itself is drawn wrong (skip everything around it -> X is still wrong)?
extern "C" int get_debug_skip_tex();
#define DEBUG_SKIP_TEX() ((u32)get_debug_skip_tex())

// Puyo Puyo 4 addresses identified with this tool (2026-09-04), kept as a
// worked example of what a bisection session produces:
//   0x52C000 = score board      0x694000 = CPU character
//   0x058000 = background       0x118000 = the two PLAYFIELDS  <- the culprit
// (a hardcoded `#define DEBUG_SKIP_TEX() (0x118000)` is the quickest way to
// test one address without touching the cfg — just restore this line after.)

// ── layer_back_tex: one named texture is a BACKDROP, not an overlay ─────────
// For a 2D game that submits its playfield backdrop LATE in the translucent
// list, at the same depth as the sprites already standing in it. Painter order
// then paints the backdrop over its own contents; since it is alpha-blended the
// sprites don't vanish, they just go dim — "I can see the puyos behind the
// translucent grid".
//
// Puyo Puyo 4 does exactly this: `118000` (ARGB4444 256x512, blend 4/5) is
// submitted around strip #039 as two quads, x=0..256 and x=384..640 — the two
// playfields — long after the puyos standing in them (which come from the
// `554000` sprite atlas, ~#028-#032). Proof: the next-piece puyos in the middle
// column (x=256..384, the gap between the two quads) render bright while the
// ones inside the fields are dimmed — same texture, same blend, the only
// difference is whether a 118000 quad covers them.
//
// Why keyed on a texture ADDRESS rather than inferred: the whole scene sits at
// ONE depth (W=10000 for every strip), so there is no depth signal to sort on,
// and the backdrop is indistinguishable from an ordinary sprite by blend, list,
// format or size. LAYER_SORT()'s heuristic tiers (VQ, palette bank) don't match
// it either. The Hokuto no Ken hunt spent v1..v11 proving that guessing a
// signature for this class of bug does not converge; naming the texture does,
// costs one compare per strip, and cannot mis-fire on another game.
//
//   0 = off. Otherwise the VRAM byte address, e.g. layer_back_tex=0x118000,
//   taken straight off a [SCN] census addr= field. debug_skip_tex above is the
//   tool for finding WHICH address: hide one and see what stops being covered.
//
// Implies the translucent sort (it IS a tier rule, so the sort has to run).
// Matching strips get tier 4 — above every LAYER_SORT() tier — so they draw
// first and everything else composites on top in its normal submission order.
// Up to LAYER_BACK_TEX_MAX addresses: one game can have more than one backdrop
// (Puyo Puyo 4 has the two gameplay playfields at 0x118000 AND a separate plate
// on the intro/main screen), and one slot cannot express that. Written in the
// cfg as a comma list, `layer_back_tex=0x118000,0x054000`; a single address
// still works, it is a list of one. Slot 0 is what the boot dump prints.
#define LAYER_BACK_TEX_MAX 4
extern "C" int get_layer_back_tex();        // slot 0 only
extern "C" int get_layer_back_tex_n(int i); // slot i, 0 when unset
#define LAYER_BACK_TEX() ((u32)get_layer_back_tex())

// -- layer_front_tex: one named texture is an OVERLAY, not scenery -----------
// The exact mirror of layer_back_tex above, for the opposite symptom: a
// texture that BELONGS on top gets buried by whatever the game submits after
// it. Same 2D failure mode read the other way round -- the HUD plate, the
// score panel, the frame around the playfield goes out EARLY in the
// translucent list, at the same depth as the sprites that follow it, so
// painter order paints the sprites over it. Symptom: "the interface is behind
// the characters" / "the panel is half-eaten by the sprites".
//
// Two things differ from the backdrop case, both on purpose:
//
//  1. A front match wins OUTRIGHT, not just at equal depth. layer_back_tex's
//     tier 4 only reorders strips that share a far_w, because a backdrop that
//     is genuinely farther away already sorts correctly. "On top" has no such
//     luck: an overlay submitted at an arbitrary W would keep whatever depth
//     order it had and the preset would silently do nothing. So front strips
//     are a global last group in trans_strip_cmp() -- still a strict weak
//     ordering (front-vs-front and rest-vs-rest keep the full depth/tier/
//     submission comparison), just with the front group pinned after all of
//     the rest.
//
//  2. Drawing last is not the same as being visible. Depth still gets a vote,
//     and an overlay parked behind the scene in Z fails GEQUAL no matter how
//     late it is issued. Front strips are therefore drawn GX_ALWAYS with
//     Z-write off, reusing the same per-strip override + restore hud_pass
//     uses further down. That is the whole statement of the preset: this
//     texture goes on top, nothing hides it, and it hides nothing after it.
//
// Everything else matches layer_back_tex: up to LAYER_FRONT_TEX_MAX VRAM byte
// addresses as a comma list (`layer_front_tex=0x52C000,0x694000`), taken off a
// [SCN] census addr= field, found with debug_skip_tex (hide one address at a
// time and see what stops being covered), and it implies the translucent sort
// because it IS a tier rule. Address-keyed for the same reason: at one shared
// depth an overlay is indistinguishable from an ordinary sprite by blend,
// format or size, so no heuristic finds it.
//
// Scope caveat, same as every tier rule here: this reorders the TRANSLUCENT
// list only. A texture the game draws in the OP or PT list is not in this
// sort's range and naming it here does nothing.
#define LAYER_FRONT_TEX_MAX 4
extern "C" int get_layer_front_tex();        // slot 0 only
extern "C" int get_layer_front_tex_n(int i); // slot i, 0 when unset
#define LAYER_FRONT_TEX() ((u32)get_layer_front_tex())

// puyo_hack: Puyo Puyo 4's own two backdrop addresses, folded into the
// layer_back_tex list above when this per-game switch (page 6, PUYO HACK) is
// on. Cfg/menu never carries a raw hex address for this game -- the addresses
// are hardcoded here, right next to the getter that gates them, the same way
// HOKUTO_DEBRIS_TEX_ADDR_* sit next to HOKUTO_HACK() further down this file.
// See where they're defined (near trans_strip_cmp()) for what each one is.
extern "C" int get_puyo_hack_preset();
#define PUYO_HACK() (get_puyo_hack_preset() == 1)

// Specific debug for FMV
int fmv_debug = 0;

// Frame skipping
extern "C" int get_frameskip_preset();

#define NO_FRAMESKIP() (get_frameskip_preset() == 0)
#define FRAMESKIP_1() (get_frameskip_preset() == 1)
#define FRAMESKIP_2() (get_frameskip_preset() == 2)
#define FRAMESKIP_AUTO() (get_frameskip_preset() == 3)
#define FRAMESKIP_AUTO_MAX() (get_frameskip_preset() == 4)

// 4BPP palette texture management
extern "C" int get_4bpp_preset();

#define TEXTURE_4BPP_I4_STUB() (get_4bpp_preset() == 0) // I4 Stub // 34 FPS VMU Menu Daytona
#define TEXTURE_4BPP_OPTIMIZED() (get_4bpp_preset() == 1) // 4BPP Optimized // 34 FPS VMU Menu Daytona (untested)
#define TEXTURE_4BPP_CI4_FAST() (get_4bpp_preset() == 2) // CI4 (supposed to be fast) // 34 FPS VMU Menu Daytona
#define TEXTURE_4BPP_CI4() (get_4bpp_preset() == 3) // CI4 (supposed to be accurate) // 27 FPS VMU Menu Daytona
#define TEXTURE_4BPP_RGB565() (get_4bpp_preset() == 4) // RGB565 // 33 FPS VMU Menu Daytona (worse display)

// 8BPP palette texture management
extern "C" int get_8bpp_preset();

#define TEXTURE_8BPP_I8_STUB() (get_8bpp_preset() == 0) // I8 Stub
#define TEXTURE_8BPP_OPTIMIZED() (get_8bpp_preset() == 1) // 8BPP Optimized
#define TEXTURE_8BPP_CI8_FAST() (get_8bpp_preset() == 2) // CI8 (supposed to be fast)
#define TEXTURE_8BPP_CI8() (get_8bpp_preset() == 3)      // CI8 (supposed to be accurate)
#define TEXTURE_8BPP_RGB565() (get_8bpp_preset() == 4) // RGB565

// Jojo's Bizarre Adventure texture-cache fix: TLUT-reupload-skip + CACHE_FAST
extern "C" int get_jojo_fix_preset();
#define JOJO_FIX() (get_jojo_fix_preset() != 0)

// CI4/CI8 palettes (TLUTs) come from a per-render converted copy of the whole
// palette RAM instead of a 16-slot staging ring. The GP reads a TLUT from
// memory only when it reaches the load in the FIFO; once the CPU runs more than
// 16 palette changes ahead (any game that stops being CPU-bound - SF3 3rd
// Strike under tex_cache=normal_plus), the ring is rewritten under it and
// draws pick up another draw's colours. See tlut_mirror_get().
extern "C" int get_tlut_fix_preset();
#define TLUT_FIX() (get_tlut_fix_preset() != 0)

// A palettised TCW (PixelFmt 5/6) has no StrideSel/ScanOrder: bits 21-26 are
// PalSelect, so bits 25/26 are PalSelect bits 4/5. The texture cache read them
// as StrideSel+ScanOrder anyway, so any 4BPP texture on palette bank 48-63 (8BPP:
// bank 3) was taken for a dynamic stride surface and NEVER cached: re-decoded on
// every bind. Super Puzzle Fighter's 256x256 background (bank 61) was decoded 104
// times per render, ~1.3 ms each under ci4_fast: 7 FPS. i4_stub hid it (its
// "decode" writes nothing). On: palette textures are never stride surfaces.
// See stride_dyn in SetTextureParams().
extern "C" int get_pal_stride_fix_preset();
#define PAL_STRIDE_FIX() (get_pal_stride_fix_preset() != 0)

// VQ textures decoded to GX_TF_CMPR (DXT1) instead of 16bpp — see
// texture_VQ_CMPR(). 4 bits/texel instead of 16, which is what lets a VQ
// texture fit its address-derived cache slot instead of needing the overflow
// arena. 565 source only.
//
// UNPROVEN IDEA - extending this to 1555, and why it is not here.
// 1555 is 1-bit alpha, which is exactly what CMPR's second block mode carries:
// when the two endpoints compare c0 <= c1 the palette becomes c0, c1,
// (c0+c1)/2, and index 3 = TRANSPARENT. So punch-through VQ (foliage, fences,
// chain-link, signage) could shrink to 4 bits/texel too and fit its slot,
// instead of falling back to the overflow arena the way it does now.
//
// It was written and it REGRESSED on hardware - Power Stone 2 in particular.
// Prime suspect: a texel the DC marks transparent loses its RGB. CMPR index 3
// is transparent BLACK, while RGB5A3 keeps the colour alongside alpha 0, and a
// polygon drawn with TSP.IgnoreTexA displays that colour - so a punch-through
// texture gains black where it used to show colour. Power Stone 2 is full of
// punch-through effects, which fits. Not confirmed; it could equally be the
// endpoint-ordering issue noted above encode_cmpr_block().
//
// The work is parked on branch `vq_cmpr_1555` (encode_cmpr_block_a1() plus the
// case 0/7 wiring). Do not revive it without a way to tell IgnoreTexA polygons
// apart, or without first proving the regression is something else.
extern "C" int get_vq_cmpr_preset();
#define VQ_CMPR() (get_vq_cmpr_preset() == 1)

// Vertex-color Intensity (Gouraud) (cars in Crazy Taxi 1)
extern "C" int get_vertex_color_preset();
#define VERTEX_COLOR() (get_vertex_color_preset() != 0)

// wii/main.cpp: hands the boot logger over to us. See InitRenderer's freopen.
extern "C" void wii_boot_log_stop();

// Texture cache management
extern "C" int get_texture_cache_preset();

#define CACHE_VERY_FAST()   (get_texture_cache_preset() == 0) // Original nullDC4Wii/SKMP algorithm.
#define CACHE_FAST()        (get_texture_cache_preset() == 1) // Persistent bump-allocated cache (original, no shape-resize safety)
#define CACHE_NORMAL()      (get_texture_cache_preset() == 2) // Persistent bump-allocated cache (correct sizing, cross-frame, shape-resize safe)
#define CACHE_QUALITY()     (get_texture_cache_preset() == 3) // Quality with enhancements
#define CACHE_EXTRA()       (get_texture_cache_preset() == 4) // Perfect Result (to the cost of FPS) — For Debug only
#define CACHE_EXTRA_DEBUG() (get_texture_cache_preset() == 5) // Pure bump allocation, always re-decode — For Debug only
#define CACHE_VERY_FAST_PLUS() (get_texture_cache_preset() == 6) // VERY_FAST slots, sized fallback, content-validated
#define CACHE_NORMAL_PLUS()    (get_texture_cache_preset() == 7) // NORMAL arena, validated by VRAM page write stamps

// CACHE_NORMAL_PLUS sits between NORMAL and QUALITY.
//
// NORMAL (and FAST, VERY_FAST, VERY_FAST_PLUS) decide a cached texture is still
// good by looking at ONE word of it: the 0xDEADBEEF sentinel written over its
// first word after the decode (VQ: the first codebook word ^ the first index
// byte). The game rewriting that word is the only change they can see. A game
// that uploads into the MIDDLE of a texture is invisible to them, and 2D
// fighters do exactly that: their sprite pages are atlases the game refills
// tile by tile with the current animation frame, and the first tile is rarely
// the one that changed. The cache keeps drawing last frame's tiles beside this
// frame's - characters "move like a puzzle" (Street Fighter III 3rd Strike,
// Guilty Gear X). QUALITY is immune only because it re-decodes every texture
// it binds, every frame, which is also why it is slow.
//
// NORMAL_PLUS keeps NORMAL's persistent arena (so a static texture is decoded
// once, not once per frame) and replaces the one-word check with the real
// question - "was any byte this texture is decoded from written since it was
// decoded?":
//
//  1. Every VRAM write path the emulator owns stamps the 2 KB page it lands on
//     with the current render epoch (dc/pvr/vram_track.h): the 32-bit area
//     handlers, store-queue and DMA block copies into either area, the TA
//     direct-texture path, the YUV converter, and our own RTT copy-back.
//     DoRender() advances the epoch once per render.
//  2. A texture records the epoch it was decoded at. A bind re-decodes it when
//     any page under its source span (codebook, mip chain and all - see
//     tex_src_span()) carries a stamp >= that epoch. Two-level stamps keep this
//     at one or two loads for a texture nothing touched, and it runs once per
//     texture per render (wcheck), not once per bind.
//  3. The one path no hook sees: SH4 stores straight into the direct-mapped
//     64-bit area (JIT, interpreter and FASTMEM all write vram.data with no
//     handler). An 8-probe content fingerprint over the span backstops it -
//     much wider than NORMAL's one word, and the DEBUG MESSAGE audit below
//     counts whatever still slips past it (stale= in the [TEXC] line).
//  4. NO sentinel is written. Once a texture can be re-decoded because a
//     neighbouring tile changed, a sentinel left over its first word would be
//     decoded as two garbage texels; and nothing needs it any more.
//
// It also takes VERY_FAST_PLUS fix 1 (stride surfaces sized for the 512-wide
// decode, so they cannot overrun a neighbour in the persistent arena). NORMAL
// itself is left exactly as it was, for the presets tuned against it.

// CACHE_VERY_FAST_PLUS sits between VERY_FAST and FAST.
//
// Measured on Buggy Heat gameplay, 60 frames, same scene:
//   very_fast : 33960 binds,    0 decodes  (100% cached)
//   normal    : 34239 binds, 4437 decodes  ( 87% cached, 73/frame)
//   plus v4   : 19670 binds, 2593 decodes  ( 86% cached, 43/frame), 170 arena
//               wraps, 85% of binds routed to the arena — v4 carved the arena
//               out of vram_buffer, which shrank the slot address range and
//               pushed most textures into a 4 MB arena that could not hold them.
//               v5 gives the arena its own MEM2 block so the slot range is whole
//               again, and gives up on the arena entirely if it still thrashes.
// VERY_FAST is not really a cache: slot = vram_buffer[tex_addr * 2] gives every
// DC address a permanent private home (8 MB of VRAM spread over 16 MB of
// buffer), so there is no lookup, no capacity limit and no eviction. The 14 MB
// FAST/NORMAL arena cannot hold a real scene's decoded textures, so it evicts
// and re-decodes forever. 73 decodes a frame at roughly 330k cycles each is the
// whole FPS gap; no amount of tuning the lookup was ever going to close it.
//
// So PLUS keeps VERY_FAST's slot for every texture that provably fits it, and
// routes only the ones that would overrun into a sized bump arena living in its
// own MEM2 block (see tex_arena_base()). If that arena is absent or proves too
// small for the scene, PLUS uses the slot for everything and accepts VERY_FAST's
// overrun — never the thrash. On top of that it fixes three things VERY_FAST
// and FAST/NORMAL respectively get wrong:
//
//  1. STRIDE ALLOCATION SIZE. A stride-selected scan-order texture does not
//     decode at its declared width: norm_text() and the YUV path both raise w
//     to 512 first. But `decode_bytes` is computed from 8<<TexU, so the slot is
//     under-allocated by up to 16x and the decoder writes straight past its
//     end. In the PER-FRAME arenas (QUALITY/EXTRA) that overrun lands in space
//     the allocator has not handed out yet, so the next texture decoded that
//     frame simply overwrites it and nothing is ever visibly wrong. In the
//     PERSISTENT FAST/NORMAL arena it lands on a neighbour that was cached on
//     an earlier frame and will NOT be re-decoded — permanently corrupting its
//     pixels and its descriptor. A clobbered descriptor then fails its own
//     validity check forever, so it re-decodes every draw and can overrun the
//     NEXT neighbour in turn. That cascade is why 2D menus (which are exactly
//     what stride textures are used for) look wrong AND run slowly on
//     FAST/NORMAL while being fine on VERY_FAST and QUALITY.
//  2. STRIDE SURFACES ARE VALIDATED BY CONTENT, not by shape. VERY_FAST and
//     QUALITY end their validity check with !(StrideSel && ScanOrder), i.e.
//     they never cache these at all — correct, because shape_key only
//     describes the FORMAT and cannot notice that the game repainted the
//     surface, but expensive, because every draw re-converts 512*h texels.
//     PLUS hashes 8 words spread across the surface instead (see
//     stride_fingerprint()) and re-decodes only when the hash moves, so static
//     menu art caches and animated art still refreshes. No sentinel is written
//     for these: on a scan-order surface it lands on visible top-left pixels.
//  3. SENTINEL ADDRESS. FAST/NORMAL write the 0xDEADBEEF sentinel at
//     `tex_addr`, which the twiddled/YUV/4BPP/8BPP decoders have by then
//     advanced past the small mip levels (twidle_tex() does
//     `tex_addr += OtherMipPoint[...]`). The validity check reads `ptex_skmp`,
//     still pointing at the ORIGINAL address, so no mipmapped non-VQ texture
//     ever registers a hit — and the stomp lands in the full-size mip level
//     the decoder actually samples, which is visible corruption. VERY_FAST is
//     immune (it writes through the saved `ptex_skmp`); PLUS does the same.
//
// FAST and NORMAL are deliberately left exactly as they were, so the game
// presets tuned against them keep the behaviour they were tested with.
#define CACHE_NORMAL_FAMILY() (CACHE_NORMAL() || CACHE_VERY_FAST_PLUS() || CACHE_NORMAL_PLUS())

// Per Polygon Z Write
extern "C" int get_ppz_write_preset();

#define PER_POLYGON_Z_WRITE() (get_ppz_write_preset() == 1) // Fix Test-drive 6 draw distance

// DecalAlpha shading fix (cars in Crazy Taxi 1)
extern "C" int get_decal_alpha_preset();
#define DECAL_ALPHA_FIX() (get_decal_alpha_preset() == 1)

// Decal shading (decal_fix)
//
// TSP.ShadInstr 0 is Decal: PIXRGB = TEXRGB (+ offset), PIXA = TEXA. The
// vertex colour plays no part at all, so a game may send any value there.
// Flycast's shader does exactly `color = texcol` for it. This renderer put
// GX_MODULATE (texture x vertex colour) on every textured strip, so a Decal
// surface came out as texture x whatever the game left in the colour slot.
//
// Soldier of Fortune (2026-11-09 [SIG] census) sends 0x00000000 there: ~1150
// opaque world strips (Decal, Src One/Dst Zero) and ~1150 translucent lightmap
// strips (Decal, Src Zero/Dst OtherColor, i.e. framebuffer *= lightmap) per
// frame. Modulate turned both into black, so the base walls were black and the
// lightmap pass then multiplied the whole level by zero. Only the ModulateAlpha
// strips (characters, lamp) survived.
//
// ON puts GX_REPLACE (texture colour and alpha, no rasterised colour) on stage
// 0 for ShadInstr 0, which is the hardware rule. Offset colour and fog stages
// read CPREV after it, as they do after MODULATE. OFF = legacy MODULATE.
extern "C" int get_decal_fix_preset();
#define DECAL_FIX() (get_decal_fix_preset() == 1)

// Float vertex colour clamp (float_color_fix)
//
// The TA's floating colour formats (Col_Type 1: vertex types 1, 5, 6) carry
// unclamped floats, and the PVR saturates them to 0..255 - a negative
// component is 0. FLCOL() converted straight to u32: the compiler emits
// fctiwz, so -0.1 becomes 0xFFFFFFE7, and the "> 255" test then turns it into
// 255. A component pushed below zero (subtractive light, a fade past black)
// came out at FULL brightness instead of black.
//
// ON converts to s32 and clamps both ends. NaN gives 0x80000000, so 0.
// Tried for Resident Evil Code Veronica (intro cell visible before the
// lighter is lit): did NOT fix it. The [flcol] lines in /ndclog.txt tell whether
// the game uses float colours at all, and whether one was ever negative.
extern "C" int get_float_color_fix_preset();
#define FLOAT_COLOR_FIX() (get_float_color_fix_preset() == 1)

// TA arena fix (ta_arena_fix) -- GitHub issue #16, "GFX FIFO: Unknown Opcode"
// after a stretch of mad vertices (18 Wheeler, Castlevania HALL, Demolition
// Racer, Magforce Racing, Moho, NHL 2K, South Park Rally, Test Drive 6 2P).
//
// Every strip is recorded as lists[i].ptr = curVTX at its first vertex, then
// overwritten with count = curVTX - ptr at its last. reset_vtx_state() rewinds
// curVTX/curLST to the arena start after each render, but a STARTRENDER can
// arrive while the TA is in the MIDDLE of a strip (the game's render-done or
// vblank interrupt kicks the render while the main loop is still feeding the
// next list -- timing-dependent, hence JIT-only / HALL-only / 2P-only). The
// open strip then ends against lists[0].ptr, which still holds the previous
// frame's lists[0] COUNT: count = (curVTX - (Vertex*)0x8000000x) is a huge
// number. Flagged, the draw loop masks it to 15 bits and every later strip of
// the frame is drawn from the wrong offset (mad vertices). Unflagged, it goes
// straight to GX_Begin(), whose count is a u16: GX expects (count & 0xFFFF)
// vertices, the loop sends them all, the FIFO desyncs, and drawVTX walks off
// into wild memory (the "Unknown Pointer" lines in the Dolphin logs).
// Separately, nothing bounds lists[]/listModes[] at all (the only cap is 38K
// vertices, checked at polygon headers only), and right behind them in BSS
// sit s_texmap, listTileClip and gp_fifo -- the GX FIFO itself.
//
// ON (default): reset_vtx_state() carries an open strip (and the polygon
// header in effect) to the start of the fresh arena so it ends with a real
// count; every arena gets a hard stop (vertex writes past the end land in a
// 4-slot sink, strips/headers past the end are dropped until the next header
// resets the arena, like the 38K vertex cap); a strip whose count is negative
// or above the draw loop's 0x7FFF mask is dropped. NotDC (PS3) has the same
// caps (MAX_VTX/MAX_STRIPS/MAX_PARAMS). Fires print one [ARENA] line each
// (rate limited) to /ndclog.txt. OFF = legacy, no checks.
extern "C" int get_ta_arena_fix_preset();
#define TA_ARENA_FIX() (get_ta_arena_fix_preset() == 1)

// TA context fix (ta_ctx_fix) -- issue #16's second half: geometry vanishing
// and coming back, one frame at a time, exactly when ta_arena_fix logs
// "RESET MID-STRIP" (Magforce Racing log, 2026-11-09).
//
// The real PVR double-buffers: the TA writes the list it is building at
// TA_ISP_BASE while a render reads the finished one at PARAM_BASE, so a game
// may start building frame N+1 (TA_LIST_INIT) and only then STARTRENDER frame
// N. This renderer has ONE flat buffer and renders everything accumulated:
// that render draws N plus the head of N+1 (doubled/misplaced objects), and the
// next one draws only N+1's tail (missing objects) -- a mid-strip render is just
// the visible symptom of landing inside N+1.
//
// ON (default): every TA_LIST_INIT marks where the new list starts in the
// buffer (cursors, the list boundaries and depth range of the data before it,
// and its context = TA_ISP_BASE & 0xF00000, Flycast's key). A STARTRENDER whose
// PARAM_BASE & 0xF00000 names a different context than the list being built
// renders only what lies before the mark; the new list's head is then moved to
// the start of the fresh buffer and keeps building there. Anything else (same
// context, no mark, RTT_KEEP_LIST / RTT_CARRY_OVERLAY in play) = legacy, so a
// game that never builds ahead never takes this path. OFF = legacy.
extern "C" int get_ta_ctx_fix_preset();
#define TA_CTX_FIX() (get_ta_ctx_fix_preset() == 1)

// Scene log (scene_log, options page 8 LOGS) -- the [SCN]/[SIG] pass logger,
// formerly the compile-time SCENE_DEBUG_LOG. Read once per frame into
// g_scene_log_cached (see the reset in reset_vtx_state's neighbour and
// glob_param_bdc, which needs it to keep listTileClip[] per polygon).
extern "C" int get_scene_log_preset();
#define SCENE_LOG() (get_scene_log_preset() != 0)

// VBlank framebuffer fix (vbl_fb_fix) -- Toy Racer flicker, 2026-11-10.
//
// VBlank() blits the VRAM framebuffer at FB_R_SOF1 to screen whenever its first
// pixel no longer holds FB_PRESENT_MAGIC ("the CPU drew this frame"). 3D renders
// never write their picture back to VRAM, so that blit shows a stale image, and
// when it fires in the same vblank as a 3D present the two alternate every
// vblank. Toy Racer with split_screen=both did exactly that: per vblank one
// 20-strip pass (PARAM_BASE 000000) + one 1138-strip pass (400000), and the
// [TOYR] fc counter rose by TWO per pair, the second being VBlank()'s
// PresentFramebuffer() (the only other FrameCount++ that can fire there). The
// marker was missing because the composer stamps the FIRST pass's FB_W_SOF1,
// not the buffer the game then scans out (most likely; [TOYR] vfb= confirms).
//
// ON (default): a vblank with a 3D frame presented since the previous one, or
// with a composed frame still waiting in the EFB, never blits VRAM; it re-arms
// the marker at FB_R_SOF1 instead, so only a CPU write AFTER this vblank counts
// -- Flycast's render_called + per-vblank framebuffer watch. Pure CPU-drawn
// games never present a 3D frame and keep the legacy path. OFF = legacy.
extern "C" int get_vbl_fb_fix_preset();
#define VBL_FB_FIX() (get_vbl_fb_fix_preset() == 1)

// VBlank flip fix (vbl_flip_fix) -- Toy Racer black screen, 2026-11-10.
//
// Every 3D render used to go to the screen the moment it finished. The PVR does
// not work that way: a render only writes a framebuffer, and the display shows
// whatever that framebuffer holds when it is scanned out. A game that renders
// twice per vblank (Toy Racer: a 20-strip pass from PARAM_BASE 000000, then 0.4
// ms later the whole scene from 400000) therefore had BOTH presented, and with
// ASYNC_RENDER() it was worse: the second render's DoRender() opens with
// gx_sync_pending(), which flipped the display to the first, near-empty, black
// frame, and the scene's own flip only came at the next vblank ~16 ms later --
// so the black frame was the one on screen almost all the time.
//
// ON (default): a finished 3D frame (DoRender's display tail, composed frames)
// is copied into the back XFB but not flipped. A later render in the same vblank
// waits for the GPU and copies over the same back buffer; VBlank() flips what is
// there and swaps buffers -- the last render of the vblank wins, like scanout.
// Other present paths (2D blit, reset) still flip a waiting frame first. As a
// side effect the non-async path becomes double-buffered too. OFF = legacy:
// every render flips as soon as it is done.
extern "C" int get_vbl_flip_fix_preset();
#define VBL_FLIP_FIX() (get_vbl_flip_fix_preset() == 1)

// 2D Framebuffer Rendering
extern "C" int get_framebuffer_2d();

#define FRAMEBUFFER_2D() (get_framebuffer_2d() == 1) // Can get worse or better fps/visuals

// FMV Format Selection
extern "C" int get_fmv_format_preset();

#define FMV_FORMAT_CMPR()   (get_fmv_format_preset() == 0)
#define FMV_FORMAT_RGBA8()  (get_fmv_format_preset() == 1)
#define FMV_FORMAT_RGB565() (get_fmv_format_preset() == 2)
// TEV: the one format here that is not a CPU colour conversion at all. The
// other three all run the full BT.601 matrix per pixel on the PPC and then
// pack the result (CMPR even runs a DXT1 block encoder on top). TEV instead
// splits the YUYV source into two RAW planes — an I8 luma plane and a
// half-width IA8 chroma plane — which is pure byte shuffling, and hands the
// matrix to Hollywood's TEV combiner (see tev_yuv_setup_full()). Per FMV
// pixel the CPU goes from ~7 multiplies + 3 clamps + a pack down to one
// masked OR, and the GPU does the colour for free inside the fragment
// pipeline it was already running for that quad.
//
// Two side effects worth knowing about:
//   + the chroma plane is bilinearly INTERPOLATED by the TX unit, which the
//     CPU paths never did (they duplicate one U/V pair across each pixel
//     pair), so horizontal chroma edges are smoother than rgb565/cmpr;
//   - colour lands in the EFB at 8 bits/channel but the TEV accumulator runs
//     at half scale with 8-bit coefficients, so expect ~1-2 LSB of rounding
//     drift versus the CPU matrix. Not visible on video, and still better
//     than the 5/6/5 quantisation rgb565 and cmpr end at.
//
// It costs 2 bytes/texel like rgb565 (w*h luma + w*h chroma), i.e. 4x cmpr.
#define FMV_FORMAT_TEV()    (get_fmv_format_preset() == 3)

// Twiddled YUV422 texture decode fix. Only touches the TWIDDLED YUV422 source
// path (static YUV artwork); planar/scan-order sources — which is what the YUV
// converter produces for real FMV — are already correct and are left alone.
// See yuv_tw_fetch() for the layout and for what the legacy path got wrong.
extern "C" int get_yuv_twiddle_fix_preset();
#define YUV_TW_FIX() (get_yuv_twiddle_fix_preset() == 1)

// YUV422 source pitch: how the REAL per-row pixel pitch (and row count) of a
// YUV422 source is decided. It can be smaller than the declared power-of-two
// texture size. See the case-3 YUV branch in SetTextureParams.
//   0 = off    : always decode at the declared width (pre-"fmv fixed" behaviour)
//   1 = auto   : use the real size only for textures the YUV converter wrote
//   2 = always : take the size from TA_YUV_TEX_CTRL for every YUV422 texture
//                (the ec67c40 behaviour, kept for A/B: it blacks out games
//                 that leave that register unprogrammed)
//   3 = texctl : auto, PLUS the actual hardware stride rule wherever
//                TCW.StrideSel is set - see stride_src_pitch(). Applies to the
//                planar RGB path (norm_text) as well as YUV, and is the only
//                mode in which either of them stops guessing 512.
extern "C" int get_yuv_stride_preset();
#define YUV_STRIDE_AUTO()   (get_yuv_stride_preset() == 1 || get_yuv_stride_preset() == 3)
#define YUV_STRIDE_ALWAYS() (get_yuv_stride_preset() == 2)
#define STRIDE_TEXCTL()     (get_yuv_stride_preset() == 3)

// Blend mode: per-polygon TSP SrcInstr/DstInstr blending (necessary for Resident Evil 3)
extern "C" int get_blend_mode_preset();
#define BLEND_MODE() (get_blend_mode_preset() == 1)

// Force vertex alpha opaque for both ARGB1555 (fmt0) and RGB565 (fmt1).
// Off: only ARGB1555 (fmt0) is forced opaque; RGB565 (fmt1) uses vertex alpha as-is.
extern "C" int get_rgb565_opaque_alpha_preset();
#define RGB565_OPAQUE_ALPHA() (get_rgb565_opaque_alpha_preset() == 1)

// Blend FPS boost: under ADVANCED_ALPHA()+BLEND_MODE(), skip the alpha-test/
extern "C" int get_blend_fps_boost_preset();
#define BLEND_FPS_BOOST() (get_blend_fps_boost_preset() == 1)

// Translucent-list depth WRITE (see the g_trans_zwrite_preset note in
// wii/main.cpp). The TR range inherits the frame-wide
// GX_SetZMode(GX_TRUE, GX_GEQUAL, GX_TRUE), so the FIRST translucent strip
// submitted at a near depth stamps the Z buffer and depth-rejects every
// farther translucent strip behind it -- one near full-screen quad can hide
// the whole rest of the list. Real PVR2 blends the translucent list instead
// of using it as occluders. Depth TESTING is always kept, so opaque geometry
// drawn earlier still occludes translucent geometry behind it.
//
//   1 = on   legacy (default), bit-for-bit what the renderer did before this
//            preset existed.
//   0 = off  always drop the write, so translucent strips paint in
//            submission order and never occlude each other.
//
// DEBUG ONLY. `off` hides the Dreamcast BIOS boot logo, which needs the
// depth ordering this removes. It was written for Fighting Vipers 2's SEGA
// screen and turned out NOT to be the fix there either (that was
// sprite_color + vtx_alpha), so it survives only as an investigation tool
// for the next scene where translucent strips occlude each other wrongly.
//
// An AUTO mode keyed on ISP_FEED_CFG bit 0 (regs.h: "Translucent polygon
// sort mode") was tried and removed: nothing in the tree ever writes that
// register -- regs.cpp sets the reset value 0x00402000 and that is all -- so
// it read 0 in every scene and behaved identically to ON on hardware.
extern "C" int get_trans_zwrite_preset();
extern "C" const char* get_matched_preset_name(); // [LOGO] probe only
#define TRANS_NO_ZWRITE() (get_trans_zwrite_preset() == 0)

// Vertex alpha on ARGB1555 surfaces. The legacy rule rewrites vertex alpha to
// 0xFF for EVERY ARGB1555 polygon regardless of TSP.UseAlpha -- a deliberate
// hack for Test Drive 6's ARGB1555 cutout font, where games leave vertex
// alpha at 0 and rely on the TEXTURE alpha to gate visibility.
//
// It also destroys any game that FADES via vertex alpha on such a surface:
// ARGB1555 has only 1 bit of texture alpha, so a fade has to live in the
// 8-bit vertex/sprite-header alpha, and forcing that opaque pins the overlay
// permanently on screen. That is Fighting Vipers 2's SEGA screen, where a
// full-screen fade overlay covered everything behind it.
//
// 1 = honour TSP.UseAlpha and nothing else (the hardware's own rule).
// 0 = legacy (default): keep the Test Drive 6 hack, which other games need.
extern "C" int get_vtx_alpha_preset();
#define VTX_ALPHA_HONOR() (get_vtx_alpha_preset() == 1)

// TSP.IgnoreTexAlpha (ignore_tex_alpha)
//
// Hardware rule, TSP Instruction Word bit 19: when IgnoreTexAlpha is set the
// texture's alpha channel is REPLACED BY 1.0 before shading. The texel alpha
// bits become don't-care on that surface, which is exactly why an artist
// leaves them cleared there - nothing is meant to read them.
//
// This renderer never implemented it. TEV stage 0 is GX_MODULATE, whose alpha
// half is always texA * rasA, so an ARGB1555 texel with its alpha bit at 0
// reaches the blender with alpha 0. Under the translucent list's usual
// SrcAlpha/One blend that adds nothing at all and the surface renders as
// whatever sits behind it - black, on a black background. Headhunter's
// ARGB1555 VQ panels (isp=FA800008 tsp=849804ED / 849824ED, ShadInstr =
// ModulateAlpha, IgnoreTexA = 1, blend SrcAlpha/One) are exactly that case.
//
// ON rewires stage 0's alpha input per strip to what the hardware produces
// once texA is pinned to 1:
//   ShadInstr 0/1 (Decal, Modulate)      alpha = texA          -> constant 1.0
//   ShadInstr 2/3 (DecalAlpha, ModAlpha) alpha = baseA * texA  -> rasA
// and the ARGB1555 "force vertex alpha opaque" hack is skipped for those
// strips: with the texture alpha gone the vertex alpha is the ONLY alpha the
// polygon has, so overriding it would throw the game's own fade away.
//
// Not covered: under DECAL_ALPHA_FIX() a ShadInstr==2 strip still mixes with
// the real texA in its COLOUR (GX_DECAL), where the hardware would use 1.0 and
// so show the texture flat. That is a separate change in the colour half and
// is deliberately left out until a game is seen to need it.
//
// Default OFF: this changes the alpha of every IgnoreTexA polygon in every
// game, and plenty of them look right today by accident.
extern "C" int get_tex_alpha_preset();
#define IGNORE_TEX_ALPHA() (get_tex_alpha_preset() == 1)

// PCW.ListType blending (pcw_list)
//
// Our TA files a polygon into the list that was open when it arrived: a list
// opens only when CurrentList is None, i.e. after an End Of List parameter
// (ta.h, ParamType_Polygon_or_Modifier_Volume). A game that changes
// PCW.ListType WITHOUT ending the previous list therefore has its translucent
// polygons appended to the opaque list, and nothing in DoRender ever calls
// GX_SetBlendMode for them - the opaque segment runs GX_BM_NONE.
//
// Headhunter's menu does exactly that. A [LOGO] capture of the broken screen:
//
//   census  range OP=18 TR=0 PT=1 | pcw.lt 0=3 1=0 2=16 3=0 4=0
//   draw#003 ... trans=0 ... blend=-1/-1 ... (tsp=849824ED src=4 dst=1)
//
// Sixteen polygons declare ListType=Translucent, the translucent RANGE is
// empty, and blend=-1/-1 means no blend factor was ever issued. Those polys
// are additive overlays (SrcAlpha/One) on ARGB1555 VQ art that is 55-70%
// opaque BLACK - so they paint black rectangles instead of adding light.
// That is the "panel renders black" bug, exactly.
//
//   1 = honour PCW.ListType for the BLEND state: a polygon that says
//       Translucent gets its TSP SrcInstr/DstInstr even when it was filed
//       outside the translucent range, and one that does not gets GX_BM_NONE.
//   2 = also drop its depth WRITE, the way the translucent list does.
//       Needs ppz_write or isp_depth_func on (that is the block it rides).
//
// Requires blend_mode=on (default). Default OFF: it changes the blend state
// of every mis-filed polygon in every game, and plenty of them are opaque by
// accident today.
//
// This treats the symptom in the renderer. Whether the TA should have opened
// the list at all is a separate question - see the [TALIST] probe below.
extern "C" int get_pcw_list_preset();
#define PCW_LIST() (get_pcw_list_preset())

// Sprite base colour. A Sprite (PCW.ParaType 5) carries ONE packed Base
// Colour in its header that applies to all four corners -- sprites have no
// per-vertex colour. AppendSpriteVertexA hardcoded 0xFFFFFFFF and
// AppendSpriteParam read only OffsCol, so TA_SpriteParam::BaseCol was parsed
// and thrown away: every sprite in every game drew with WHITE vertex colour.
// With TSP.ShadInstr = ModulateAlpha (colour = texture x vertex) that turns a
// black sprite into a white one -- which is exactly Fighting Vipers 2's SEGA
// screen, where a full-screen black sprite came out as a white plate covering
// the whole display.
// Default OFF: this changes the colour of every sprite in every game.
extern "C" int get_sprite_color_preset();
#define SPRITE_COLOR() (get_sprite_color_preset() == 1)

// Punch-through list fix
extern "C" int get_punch_through_preset();
#define PUNCH_THROUGH_FIX() (get_punch_through_preset() == 1)

// layer_sort preset: layer-tiered translucent sort for games that submit
// their whole 2D scene at ONE depth and rely on PVR per-pixel autosort.
// Game-agnostic: strips are tiered by RENDER STATE only (see the tclass
// classifier in the draw loop) -- full-screen untextured REPLACE plates draw
// first, then VQ stage art, then 8bpp sprites on palette bank 32-47, then
// everything else in submission order. Implies TRANS_SORT() (it is the same
// machinery, tiered at equal depth) and overrides AUTOSORT() (peeling cannot
// separate layers that share one depth).
extern "C" int get_layer_sort_preset();
#define LAYER_SORT() (get_layer_sort_preset() == 1)

// hokuto_hack preset: Hokuto no Ken's hardcoded VRAM texture addresses, layered
// on top of LAYER_SORT() (which it needs -- it only refines the tier-2 order,
// so it does nothing on its own). Those addresses are that game's stage 1/2
// debris tiles: state-based tiering cannot tell them apart from the fighters
// (same format + blend), so they are identified by address and pushed behind
// the rest of the tier, and one tile that must never be seen is pushed behind
// everything. Address lists are per-scene AND per-game -- keep this OFF for
// anything but Hokuto no Ken. See hokuto_is_debris_tex() below.
extern "C" int get_hokuto_hack_preset();
#define HOKUTO_HACK() (get_hokuto_hack_preset() == 1)

// hokuto_hack debug: flip to 1, rebuild, and play up to the next stage's
// battle to capture a [HOKUTO_STAGE] log the same way of stage 1 and 2
#define HOKUTO_DEBUG_LOG 0

// Multi-pass render debug ([SS] lines, see ss_dump_pass() just above
// StartRender). Flip to 1, rebuild, play up to the scene, capture, flip back
// to 0. Compile-time on purpose: the capture must not depend on getting a menu
// preset right, and it is a printf storm if left on. Dumps a burst of
// consecutive PVR render passes whenever a bit-24 (RTT) pass shows up, each
// with its FB_W_* / clip registers and a per-strip line (screen bbox, depth,
// texture, blend, user tile clip) — i.e. exactly which pass owns the scope
// view, the HUD, and the crosshair, and where each lands on screen. Also emits
// an unconditional [SS] alive heartbeat, so silence is distinguishable from
// "the logger never ran".
// Enabling it only ADDS the listTileClip[] store (normally split_screen-gated);
// nothing about the actual rendering changes, so the capture is honest.
// Off now that the Silent Scope capture is in and the pass structure is known
// (see RTT_KEEP_LIST below). Flip to 1 and rebuild to re-arm it for the next
// multi-pass game; nothing else needs changing.
#define SCOPE_DEBUG_LOG 0

// [RTT] probe: is the render-to-texture pass actually producing pixels? Prints
// one line per ~120 RTT passes with how many strips it drew/skipped, their
// screen bbox, the EFB source rect it lifted, how many of those pixels were
// non-zero, and the first word it wrote into emulated VRAM. It also poisons the
// grab buffer with 0xA5A5 first, so "poison=<all>" cleanly means GX_CopyTex
// never wrote RAM while "nonzero=0 poison=0" means the EFB really was black.
// Compile-time, not DEBUG_MESSAGE()-gated, on purpose: the per-strip bbox scan
// and the 64K-pixel sweep are far too expensive to leave in a shipping build,
// and at 0 none of it is compiled at all. Flip to 1 to re-arm.
//
// NOTE (Dolphin): THREE settings on the Hacks tab can each independently make
// every EFB read-back come back empty, no matter how correct this code is.
// Uncheck all three before concluding anything about render-to-texture — or
// about AUTOSORT()'s depth snapshot — there:
//   * "Store EFB Copies to Texture Only"  (copies never reach emulated RAM)
//   * "Skip EFB Access from CPU"          (CPU reads of the EFB are dropped)
//   * "Defer EFB Copies to RAM"           (copies sit in the texture cache and
//     are flushed later, so a copy->DrawDone->read in the same batch sees
//     nothing). This one is ON by default and it is the one that cost a whole
//     debugging session in 2026-09: it produced a perfectly consistent "the Z
//     copy never lands" result across five captures, MEM1 and MEM2 alike.
// Also set Texture Cache Accuracy to Safe (on Fast, Dolphin can miss that a
// snapshot texture changed between peels and hand the TEV a stale one) and turn
// OFF "Fast Depth Calculation" (depth peeling needs exact depth: the draw pass
// re-rasterizes the same geometry and relies on GX_EQUAL matching bit for bit).
#define RTT_DEBUG_LOG 0

// ── [LOGO] boot/2D-screen probe ────────────────────────────────────────────
// Built for the "SEGA logo screen is solid white" class of bug (first seen in
// Fighting Vipers 2): the audio plays, the render pass runs, but every pixel
// comes out white instead of a black plate with one textured logo quad on it.
//
// Four different faults produce that, and the screen alone cannot tell them
// apart. One capture answers all four:
//
//   1. Does the pass reach the 3D path at all, or is the screen a 2D
//      framebuffer blit / an RTT pass / a skipped frame?
//        -> [LOGO] pass= header, plus the [PATH] lines (armed with this probe)
//   2. Is the BACKGROUND white? The BG plane's v0 colour goes straight to
//      GX_SetCopyClear, so it paints the whole screen wherever nothing else
//      covers it -- a bad decode there IS a white screen, with or without a
//      correct logo drawn on top of it.
//        -> [LOGO] bg lines
//   3. Is the logo strip submitted, and where does it land? A quad that should
//      be a small logo but spans 0..640 x 0..480 explains the white on its
//      own, and so does a UV range that collapsed onto a single texel (which
//      is the failure mode to expect from a broken 16-bit UV decode, and this
//      polygon has uv_16bit set).
//        -> [LOGO] #nnn (submitted) / draw#nnn (what GX was actually told)
//   4. Is the TEXTURE the logo, or a white/blank/garbage block?
//        -> [LOGO] tex= line + ASCII thumbnail, sampled straight out of
//           emulated VRAM with the same twiddle/mip/endian rules the real
//           decoder uses, so it is independent of the texture cache and of
//           whichever tex_cache preset is selected.
//
// Compile-time on purpose, exactly like SCOPE_DEBUG_LOG: the capture must not
// depend on getting a menu preset right, and the per-strip vertex scans plus
// the texture sampling are far too expensive to leave in a shipping build.
// Flip back to 0 and rebuild once the capture has been read.
//
// Output lands in /ndclog.txt on the SD card (InitRenderer freopens stdout
// there) -- nothing appears on screen. Every dump ends in fflush, so powering
// the console off on the stuck screen still leaves a readable tail.
// Capture taken and read (Headhunter, 2026-09-19): the panels are filed in the
// OPAQUE range with blend=-1/-1, see the PCW_LIST() doc. Back to 0; the
// triggers below stay armed so re-flipping this is a one-line job.
#define LOGO_DEBUG_LOG 0

// Schedule, counted in RENDER PASSES rather than frames: a scene that stalls
// or frame-skips stops advancing FrameCount, and a frame-clocked probe would
// go quiet exactly where it is needed. Passes always tick.
#define LOGO_HEAD_PASSES 2    // dump every one of the first N passes (boot)
#define LOGO_EVERY       30   // then one pass in every N ...
#define LOGO_LAST_PASS   0    // ... up to here. 0 closes the periodic window
                              //     entirely, leaving ONLY the boot head and
                              //     the signature trigger. That is what keeps
                              //     a hunt for a mid-game surface down to a
                              //     readable log instead of an SD card full
                              //     of gameplay frames.
#define LOGO_HEARTBEAT   600  // proof-of-life line, always, even while quiet
#define LOGO_MAX_STRIPS  48   // per-strip lines per dumped pass
#define LOGO_MAX_DECODED 2    // decoded-texture grids per dumped pass (the
                              // second expensive sampler, see logo_dump_decoded)
#define LOGO_SIG_FIRST_PASS 0 // ignore signature matches before this pass. The
                              // knob to reach for when the budget below burns
                              // itself on the intro: a TSP word is a MATERIAL,
                              // and plenty of games use the same one in a menu
                              // and in the scene you actually care about. Set
                              // it to roughly 60 * (seconds until the broken
                              // screen) and the capture lands there instead.
#define LOGO_CENSUS_EVERY 180 // inventory of the materials on screen, every N
                              // passes, printed whether or not the signature
                              // fired. The knob that makes a capture useful
                              // even when the hunt finds nothing: a trigger
                              // can miss, a census cannot - it says what IS
                              // there. 0 = off.
#define LOGO_CENSUS_MAX   80  // total censuses per boot (each is <= 20 lines)
#define LOGO_CENSUS_SLOTS 14  // distinct materials listed per census
#define LOGO_SIG_MAX     8    // TOTAL passes the signature may trigger, ever.
                              // A hunted surface that stays on screen would
                              // otherwise dump every frame for as long as it
                              // is visible; eight passes is plenty and the
                              // budget is announced when it runs out.
#define LOGO_MAX_TEX     6    // texture thumbnails per dumped pass (the
                              // expensive part: COLS*ROWS VRAM samples each)
#define LOGO_TEX_COLS    48
#define LOGO_TEX_ROWS    20

// VRAM address of the texture being hunted (0 = no signature trigger).
// Any pass whose parameter list references it is dumped IN FULL whatever
// the schedule above says, and its strip + thumbnail are printed even past
// the per-pass caps -- so the capture does not depend on the sampling
// happening to land on the right frame, and does not go missing because
// the scene submitted fifty strips ahead of the interesting one.
//
// 0x036500 is the SEGA logo in Fighting Vipers 2 (512x512 ARGB1555, the
// polygon a PVR viewer reports as isp=82400000 tsp=949004F6). Change it to
// whatever the viewer reports for the next screen under investigation.
// Two slots, because a bug report usually names more than one surface and a
// second run just to move the address wastes a whole test cycle. Either may be
// 0 (= unused); both readings of each are accepted (see logo_is_hunted_tex).
//
// BOTH OFF, and the first Headhunter capture is why. VRAM gets reused: at
// boot, the address a mid-game panel will later live at held the SEGA logo's
// artwork, the hunt fired on THAT polygon (tsp=2080046D, ignA=0 - nothing to
// do with the panel), and the eight-pass dump budget was spent before the
// game even started. The scene under investigation produced heartbeats and
// nothing else. A texture address is not an identity, it is a location.
// Use these only for a surface whose address you have confirmed IN a capture.
#define LOGO_TRIGGER_TEX  0
#define LOGO_TRIGGER_TEX2 0

// Trigger on the polygon's TSP word too, not just its texture address. A PVR
// viewer reports both, and the TSP is the more durable key of the two: it is
// the material state, bit-identical on every run, while the texture address
// moves with whatever the game last uploaded to that VRAM slot. Hunting by
// address alone silently finds nothing the moment the upload shifts, which
// looks exactly like "the surface is never drawn".
// 0 = slot unused.
//
// Armed for the two Headhunter panels: ModulateAlpha, IgnoreTexA=1, blend
// SrcAlpha/One - they differ only in FilterMode (Point vs Bilinear).
#define LOGO_TRIGGER_TSP  0x849804ED
#define LOGO_TRIGGER_TSP2 0x849824ED

// Field predicate: match the CLASS of polygon rather than one exact word.
// An exact TSP is still brittle - the same material drawn at a different size
// or filter setting is a different word - so this is the trigger that is
// actually expected to fire, with the two constants above kept as a bonus.
//   1 = additive + texture-alpha-ignoring  (SrcAlpha/One, IgnoreTexA)
//   2 = a 256x256 ARGB1555 VQ surface with IgnoreTexA
//   3 = either (default)
// Deliberately does NOT test pcw.ListType: the first capture showed Headhunter
// polygons carrying ListType=2 while our TA had them in the OPAQUE list range,
// so that field cannot be trusted as a filter here.
// Checked against the boot screens in that capture: nothing there matches
// (they are ignA=0, or ignA=1 with dst=5 on a non-VQ 8x8), so the budget
// survives to the scene that matters.
#define LOGO_TRIGGER_FIELDS 3
// Which bits have to match. All of them by default; clear a field here (e.g.
// 0xFFFF9FFF to ignore FilterMode) to catch a whole family of polygons rather
// than the exact two a viewer happened to screenshot.
#define LOGO_TRIGGER_TSP_MASK 0xFFFFFFFFu

#if LOGO_DEBUG_LOG
// Set by logo_dump_pass() at the top of StartRender and read by the probes
// further down the frame (render-path lines, BG plane, per-strip GX state), so
// a pass is either fully logged or fully silent -- never half of each.
static bool s_logo_dump_now = false;
// (plain unsigned rather than u32: this block sits above the typedefs)
static unsigned s_logo_draw_n = 0; // per-pass counter for the draw-time lines
static unsigned s_logo_dec_n  = 0; // per-pass counter for decoded-texture grids
static unsigned s_logo_sig_used = 0; // signature-triggered passes so far (LOGO_SIG_MAX)
#define LOGO_ARMED() (s_logo_dump_now)
#else
#define LOGO_ARMED() (false)
#endif

// ── SCENE_DEBUG_LOG: "is anything being drawn at all, during ordinary
//    gameplay" probe ──────────────────────────────────────────────────────
// Unlike [SS] (triggered by a bit-24 pass) and [LOGO] (triggered by a boot
// window + a specific texture address), this is for a game that goes BLANK
// well into ordinary gameplay, with no known trigger to key off — so it just
// samples StartRender passes periodically, forever, for as long as the game
// runs. First target: Puyo Puyo 4/Fever, reported "can't see anything during
// gameplay" (suspected the same class of bug as the Hokuto no Ken
// missing-graphics hunt — see project memory). One capture answers:
//   1. Does StartRender even run while the screen is blank, and how often is
//      FB_W_SOF1 bit 24 (RTT/2D) set vs a plain 3D pass? -> [SCN] heartbeat
//      line, unconditional, even while the burst dump below is quiet. Also
//      turn on the existing "Debug Message" menu option for this capture —
//      it prints the precise RTT / RTT-carry / 2D-after-3D / 2D-blit / 3D
//      branch StartRender actually took on each pass, which this probe does
//      not duplicate.
//   2. Is any geometry submitted at all? VtxCnt==0 forever means the loss is
//      upstream of the renderer (TA/list parsing), not in gxRend.cpp.
//      -> heartbeat's strips=/vtx= fields.
//   3. If strips exist, where do they land and what do they look like
//      (texture addr/fmt, blend, alpha, first vertex colour)? All-off-screen,
//      all-zero-alpha or all-clear-colour geometry reads as "blank" on a real
//      TV despite being submitted correctly. -> [SCN] per-strip lines.
// RUNTIME since 2026-11-10 (World Series Baseball 2K2, all-black menu): the
// logger is always compiled in (SCENE_DEBUG_LOG 1) and switched by the
// `scene_log` preset -- options page 8 (LOGS) row SCENE LOG, or scene_log=on in
// game_presets.cfg. Off, the cost is one cached-bool test per StartRender plus
// one per polygon header; the bbox scan only runs inside a burst. No rebuild
// needed to arm it any more; the other two probes above stay compile-time.
//
// Round 3 (2026-09-04) found what it was re-armed for. Puyo21.txt caught
// the intro/main screen's THIRD layering bug in one 9-strip frame: `054000`
// (ARGB1555 1024x512, full-screen) is the LAST strip submitted, col=FFFFFFFF
// (opaque at the source — not an alpha-forcing bug, `vtx_alpha=on` correctly
// did nothing), while the other 8 strips are small UI/logo pieces mid fade-in
// (col alpha 00/77/FF across the frame) that should sit ON TOP of it.
// Submission order buries them under the backdrop every frame instead — the
// same shape as the `118000` gameplay-playfield bug, different screen. Fixed
// by adding `054000` as a second `layer_back_tex` slot; its own address
// convention got proven twice now: Deecy's "Address: 0000A800" is the RAW
// pre-shift TexAddr, `0xA800<<3 = 0x54000`, exact match to the census line.
// What all three rounds on this game established, so the next capture does
// not have to re-derive it:
//   * TRat=0 with lt=0 strips at the END of the walk = the game opens its
//     TRANSLUCENT list first and its OPAQUE list last -> `list_order`.
//   * The two `118000` quads (x=0..256 and x=384..640) are the PLAYFIELDS, and
//     they are submitted after the puyos standing in them -> `layer_back_tex`.
//   * The whole scene sits at one depth, W=10000 for every strip, so nothing
//     depth-based (trans_sort, autosort) can order this content.
//   * `col=` in the per-strip line is the vertex colour BEFORE any alpha
//     forcing — read it before blaming `vtx_alpha` a second time.
// (see feedback-quiet-diagnostics in project memory: turn scene_log back off once
// it has answered its question.)
// 2026-11-05, F1 World Grand Prix II (garbage gameplay frame, split_screen no
// help): the header now also prints the clip / write / region / scaler
// registers and each strip carries its user tile clip (tc=). One Dolphin capture
// answered it: every frame is a 256x256 bit-24 mirror pass (W_SOF1=01462740,
// XCLIP/YCLIP 0..255, 776 strips) then the display pass. With
// render_to_texture=off the mirror pass is dropped but its list is NOT consumed,
// so the display pass drew 776 + 3329 strips: the rear-view camera's geometry
// painted into the top-left of the screen. Fix = render_to_texture=on (preset,
// no code). Safe to re-arm for the next game.
// 2026-11-09, Soldier of Fortune (most world textures black): the per-strip
// lines now also carry off/gou/fog/mip/clr/spc/tsp/tcw/uv range, and every burst
// ends with [SIG] lines: strips grouped by full render state with blk=1
// (vertex-0 RGB zero) / a0=1 (vertex-0 alpha zero) flags. One capture answered
// it: ~1150 OP + ~1150 TR (lightmap, Src Zero/Dst OtherColor) strips per frame
// are ShadInstr 0 = Decal with col=00000000, and this renderer modulated Decal by
// the vertex colour -> DECAL_FIX() (GX_REPLACE). Safe to re-arm.
// 2027-01-01, Resident Evil Code Veronica (intro cell should be black until the
// lighter is lit): the 400-pass burst landed on the scene BEFORE the cell, and
// the 160-strip cap hid every translucent strip. Now a cut (strip count jumps by
// more than a quarter) or switching SCENE LOG on also dumps single passes, at the
// SCN_CHASE offsets; TR strips are listed past the cap; and each dump prints
// [SCN] FOG / LIGHT / MODVOL / BG lines. (modvol= in SUMMARY is always 0: the TA
// decoder drops modifier volumes before they reach lists[]; read MODVOL instead.)
#define SCENE_DEBUG_LOG 1 // compiled in; runtime-gated by SCENE_LOG()

#define SCN_BURST        4    // passes per burst (consecutive passes are nearly
                              // identical; 4 is plenty and keeps the SD log small)
#define SCN_QUIET_PASSES 400  // render passes of quiet between bursts
#define SCN_CHASE_GAP    220  // min passes between two cut-triggered series
#define SCN_MAX_TR       120  // TR strips listed past SCN_MAX_STRIPS
#define SCN_HEARTBEAT    120  // proof-of-life line every N passes, always
#define SCN_RAW_BLOCKS   96   // [RAW] 32-byte TA blocks dumped unparsed per burst
#define SCN_MAX_STRIPS   160 // per-strip lines per dumped pass. Was 40, which
                              // truncated Puyo Puyo's ~73-strip frames right
                              // where the interesting geometry lives: a strip
                              // drawn ON TOP of everything is by definition the
                              // LAST one submitted, so a head-only cap hides
                              // exactly the strip you are hunting.

// Where the [SS] output goes. InitRenderer() normally does
// freopen("/ndclog.txt", "w", stdout) the moment the renderer starts, so EVERY
// printf from gameplay onward disappears into a file on the SD card — which is
// why nothing shows up in Dolphin's log window during the scene: the messages
// you can see are the ones printed BEFORE the renderer inits (menu, presets).
//   1 = skip that redirect while SCOPE_DEBUG_LOG is on, leaving stdout where
//       libogc put it. Dolphin then shows [SS] live, which is how you test.
//   0 = keep the redirect; read /ndclog.txt off the SD card afterwards.
#define SCOPE_LOG_TO_CONSOLE 1

// Offset (specular) color
extern "C" int get_offset_color_preset();
#define OFFSET_COLOR_FIX() (get_offset_color_preset() == 1)

// 2D sprite seam fix — half-texel UV inset so GX_LINEAR filtering never samples
// past a sprite's own edge texels (the wrap/neighbour bleed that shows up as thin
// black "seam" lines between 2D tiles). GX_NEAR hides it for free by not
// interpolating; this keeps LINEAR. Applied per strip on the CPU by shrinking the
// strip's actual UV rectangle inward half a texel on every side — so it works for
// full-texture sprites (UV 0..1) AND atlas sub-rects, unlike a global tex matrix.
extern "C" int get_seam_fix_preset();
#define SEAM_FIX() (get_seam_fix_preset() == 1)

// ── FOG() ─────────────────────────────────────────────────────────────────
// PVR2 fog. Real hardware fogs every pixel in the TSP stage, before the
// blending unit, and each polygon picks its own mode through TSP.FogCtrl:
//   0 = Look Up Table   fog coefficient = FOG_TABLE[] sampled with the pixel's
//                       W scaled by FOG_DENSITY; colour = FOG_COL_RAM
//   1 = Per Vertex      fog coefficient = the vertex's OFFSET COLOUR ALPHA
//                       (the game computes the ramp itself); colour = FOG_COL_VERT
//   2 = No Fog          polygon is not fogged
//   3 = LUT Mode 2      the LUT coefficient becomes the pixel's ALPHA and the
//                       pixel's colour is replaced by FOG_COL_RAM outright
//                       ("fog as a blended layer", rare)
// None of that existed here: FogCtrl was decoded into the TSP struct and never
// read, so foggy games rendered with hard, un-hazed geometry and horizons that
// pop in (racers and anything outdoors).
//
// GX has a fog unit, but it derives its coefficient from the fragment's screen
// Z through a fixed linear/exponential curve, which cannot express an arbitrary
// 128-entry PVR table, and this renderer's projection is rebuilt every frame
// from the scene's own W range (see vtx_min_Z/vtx_max_Z) so its start/end
// planes would have to be re-derived per frame on top of that. So fog is
// evaluated per VERTEX on the CPU instead — inside the strip walk that is
// already submitting the vertices — and the coefficient rides into the pipeline
// in the ALPHA of the CLR1 vertex attribute, which is exactly where real PVR
// per-vertex fog keeps it. One extra TEV stage then performs the blend the TSP
// would have done:  colour = lerp(stage_result, fog_colour, CLR1.alpha).
// The ramp is Gouraud-interpolated across the strip rather than evaluated per
// pixel; for the smooth distance ramps fog is actually used for that is
// visually the same thing (mode 1 IS per-vertex on hardware too) and it costs
// no fill rate.
//
// Cost: +4 bytes/vertex (the CLR1 attribute is forced on even when
// OFFSET_COLOR_FIX() is off), one extra TEV stage on fogged polygons only, and
// a table lookup per vertex of a LUT-fogged strip (integer, ~10 ops, no libm).
// Polygons with FogCtrl==2 fall back to the exact legacy stage count.
//
// Off by default: it changes the colour of every fogged polygon in the scene,
// so it is a per-game opt-in like every other renderer preset here.
extern "C" int get_fog_preset();
#define FOG() (get_fog_preset() == 1)
// FOG_INDEX (wii/main.cpp): fog table indexed by density/W, see FogTableLookup().
extern "C" int get_fog_index_preset();

// Translucent depth sort
extern "C" int get_trans_sort_preset();
#define TRANS_SORT() (get_trans_sort_preset() == 1)

// autosort preset: REAL per-pixel PVR autosort (order-independent
// transparency) via GX depth peeling. Value = max translucent depth LAYERS
// peeled per frame: 0 = off (legacy), 1..4 = on. Unlike TRANS_SORT() (a
// per-STRIP painter sort, wrong wherever strips interleave in depth or
// intersect), this reproduces what the PVR ISP actually does: each pixel
// composites its translucent fragments strictly back-to-front, regardless
// of submission order.
//
// GX has no programmable shaders, so each layer costs a full extra walk of
// the TR list (see the AUTOSORT machinery above DoRender):
//   select pass  color writes off, Z func LESS over a near-initialized Z
//                buffer -> Z ends holding the farthest not-yet-peeled
//                fragment per pixel. "Not yet peeled" is enforced by a TEV
//                16-bit depth compare (GX_TEV_COMP_GR16_GT) between the
//                fragment's own screen depth (projective texgen through a
//                1024-texel ramp texture) and a Z snapshot of the previous
//                peel (two 8-bit EFB Z copies, bits 23:16 + 15:8), with an
//                alpha-test kill. Peel 0 compares >= against the OPAQUE
//                depth instead, so fragments behind opaque geometry never
//                consume a layer (and coplanar decals still pass).
//   draw pass    normal textured/blended walk with Z func EQUAL, write off:
//                only the selected layer's fragments rasterize (identical
//                geometry rasterizes to identical Z), each with its own
//                TSP blend mode -- correct even for mixed blend modes,
//                which no front-to-back scheme can do on this hardware.
// Co-planar fragments (equal 24-bit Z) pass EQUAL together and blend in
// submission order, matching the painter tie-break real games expect.
//
// Costs and limits:
//   * ~2N walks of the TR geometry + 2 EFB Z copies per layer: heavy. Use
//     small N (2-3) and only in games that really need per-pixel sorting.
//   * Fragment depth is quantized to the 1024-texel ramp (about 10 bits of
//     the Z range): layers closer than 1/1024 of the depth range to the
//     PREVIOUS peel are dropped, not re-sorted (biased-down ramp; dropping
//     beats infinite re-selection). 2D stacks at EXACTLY equal depth are
//     safe (drawn together via EQUAL); "almost equal" sub-epsilon stacks
//     belong to trans_sort/layer_sort instead.
//   * Layers beyond N per pixel are dropped (farthest N win).
//   * Needs the Z24 EFB (rmode->aa off) and MEM2 buffers (~700 KB).
//   * RTT frames keep the legacy path. layer_sort overrides this preset
//     (those games stack everything at ONE depth, peeling can't help).
//     Recommended companions: punch_through=on (PT occludes TR correctly),
//     depth_clip=1 (default; keeps the near-parked Z init off-plane).
extern "C" int get_autosort_preset();
#define AUTOSORT() (get_autosort_preset())
// TEX_WRAP_GUARD: 0 = legacy (the persistent texture arena resets to offset 0
// the moment a decode does not fit, whenever that happens), 1 = drain the GP
// before recycling it mid-frame. See fast_bump_alloc().
extern "C" int get_tex_wrap_guard_preset();
#define TEX_WRAP_GUARD() (get_tex_wrap_guard_preset())
// TEX_CLAMP_FIX: 0 = legacy (a cached texture keeps the clamp/flip wrap mode of
// whichever polygon decoded it first), 1 = re-apply the binding polygon's own
// TSP wrap mode on every bind. See SetTextureParams().
extern "C" int get_tex_clamp_fix_preset();
#define TEX_CLAMP_FIX() (get_tex_clamp_fix_preset())

// INF_VTX (wii/main.cpp; flycastPS3 other_fix.md 3.7, Flycast is_vertex_inf):
// a TA vertex with 1/W = +inf comes out of vert_base() with W = 0 and x/y =
// inf*0 = NaN, and used to go to GX as such (Soul Calibur's opaque list:
// spikes and garbage triangles). Those vertices are dropped and the strip is
// cut around them. Cached once per frame in reset_vtx_state().
extern "C" int get_inf_vtx_preset();
#define INF_VTX_FIX() (get_inf_vtx_preset())

// FAR_CLAMP (wii/main.cpp): vert_base() floors the PVR's 1/W at 0.0001, so every
// vertex beyond W = 10000 shares one depth (Maximum Speed: 56-70% of a frame).
// On: floor 0.00001 (W <= 100000, DoRender's 128K sanity cap still passes).
// Applied through g_vert_z_clamp, refreshed once per frame in reset_vtx_state().
extern "C" int get_far_clamp_preset();
#define FAR_CLAMP() (get_far_clamp_preset())

// ── STRIP_DEDUP: skip the work a strip repeats from the strip before it ─────
// A game that draws many copies of ONE model -- ChuChu Rocket's mouse mania is
// the case this was built for, hundreds of identical mice -- submits one
// polygon parameter header per copy, and every one of those headers carries the
// same TSP/TCW. The renderer never learns that they are the same object: it
// only ever sees a stream of vertices the game already transformed. But it can
// see that a header is bit-identical to the one it last acted on, and
// everything SetTextureParams() does is a pure function of that header. So the
// repeat has nothing left to compute -- the texture is already in TEXMAP0, the
// palette already in TLUT0, stage 0 already holds the right op.
//   0 = off (legacy: every textured strip re-runs the full bind).
//   1 = census only. State is applied exactly as in legacy, NOTHING is skipped,
//       but the redundancy is counted and dumped once a second so mode 2's
//       ceiling is known before mode 2 is trusted. Read that dump first: a
//       scene whose params never repeat back-to-back has nothing to win here,
//       and the dump says so in one line.
//   2 = skip. A textured strip whose TSP+TCW equal the last bind's returns from
//       SetTextureParams() immediately.
// Mode 2 is a real behaviour change, hence off by default: it assumes the VRAM
// texels at that address did not change since the last bind. Inside one render
// that is what every texture cache preset here already assumes, but a game that
// rewrites a texture between two strips sharing a TCW would keep the stale one.
// See texbind_cache_invalidate() below for everything that drops the key.
extern "C" int get_strip_dedup_preset();
#define STRIP_DEDUP() (get_strip_dedup_preset())

// ── list_order: honour PVR list-type render order, not TA submission order ──
// Real PVR2 sorts every polygon into a per-tile OPAQUE / PUNCH-THROUGH /
// TRANSLUCENT list and renders them OP -> PT -> TR, no matter which order the
// game handed the lists to the TA. This renderer keeps one flat strip buffer
// and walks it in SUBMISSION order, with TransLST/PTLST marking where each
// list opened -- which silently assumes the game submits OP first. A game that
// opens the translucent list first and its opaque list afterwards therefore
// gets its opaque geometry drawn LAST, painting over the whole scene.
//
// Puyo Puyo 4 (Puyo Puyo DA!) does exactly that: the gameplay sprites go out
// as the TR list, then the two opaque full-screen background plates
// (ARGB1555 512x512 at 058000 + 256x512 at 0D8000, SrcInstr=One/DstInstr=Zero)
// follow in the OPAQUE list -- so the background covers the game after the
// first frames. The [SCN] census shows this as TRat=0 with lt=0 strips at the
// END of the walk.
//
//   0 = off  legacy submission-order walk (bit-identical for every game whose
//            opaque list opens before its translucent one -- the condition
//            below simply never fires, so this is a no-op for them).
//   1 = on   when the opaque list opened AFTER the translucent one, its range
//            is drawn as its own segment FIRST, then the rest of the frame.
//
// Only the plain (no punch-through split, no autosort peel) walk is reordered:
// those two paths already rebuild the segment list from the same cursors and
// are not needed by the games this fixes (Puyo Puyo submits no PT list at all).
extern "C" int get_list_order_preset();
#define LIST_ORDER() (get_list_order_preset() == 1)

// Render-to-texture. May behave differently depending on FRAMEBUFFER_2D()
//
//   0 = off     legacy. A bit-24 (RTT) render is dropped, but its geometry is
//               left sitting in the vertices/lists buffers, so the NEXT display
//               render draws it too — an accident, not a feature (see the
//               RTT_CARRY_OVERLAY() note below for why it misbehaves).
//   1 = on      real RTT: render the pass at the target size and copy the EFB
//               back into VRAM at FB_W_SOF1 so the game samples it as a texture.
//   2 = overlay the pass is still not rendered to a texture, but its geometry is
//               deliberately carried into the next display frame and drawn LAST
//               as a flat overlay. This is the mode-0 accident made correct —
//               see RTT_CARRY_OVERLAY().
//   3 = keep    real RTT like 1, but the render does NOT consume the TA list —
//               see RTT_KEEP_LIST().
extern "C" int get_render_to_texture_preset();
#define RENDER_TO_TEXTURE() (get_render_to_texture_preset() == 1 || \
                             get_render_to_texture_preset() == 3)

// render_to_texture=3 ("keep list"): on real hardware a render does NOT consume
// the TA list. The ISP/TSP walk the tile arrays that the TA built; those stay
// valid until TA_LIST_INIT. So a game can render ONE accumulated list twice
// with different FB_W_SOF1 + FB_X_CLIP/FB_Y_CLIP — first into a texture, then
// to the display — and the second render legitimately draws everything,
// including the geometry the first one already consumed.
//
// Silent Scope's sniper scope is built exactly this way, and the [SS] capture
// spells it out. One frame is:
//   * ~477 strips submitted: translucent scene extras, then the scope disc
//     (22 triangle wedges fanning out from screen centre 320,240 at W=1.6,
//     textured from 554000 — the RTT target itself, i.e. last frame's image),
//     then the 24x-magnified world confined by a mode-2 User Tile Clip to
//     tiles 0..8 (the 288x288 corner the 256x256 texture is lifted from);
//   * RENDER_START with FB_W_SOF1=01554000, XCLIP/YCLIP 0..255 -> the magnified
//     world lands in the scope texture;
//   * ~864 MORE strips submitted: the ordinary 1x world;
//   * RENDER_START with FB_W_SOF1=00200000, XCLIP 0..639 -> the WHOLE list
//     (both halves) goes to the screen: disc first at W=1.6, magnified corner
//     next, normal world last and farther, so the disc survives the GEQUAL
//     painter compare and the corner is overdrawn.
// Resetting the vertex buffers after the RTT pass loses the first half, so the
// disc never reaches the display — the exact "global view, no crosshair" that
// render_to_texture=on produced.
//
// The two renders are NOT meant to draw the same thing, and the game says which
// is which: the half destined for the texture carries a mode-2 (INSIDE) user
// tile clip confining it to the target window; the on-screen half (HUD, reticle,
// the disc itself) carries none. So this mode also SPLITS the shared list on
// that flag — the RTT render draws only the tile-clipped strips, the display
// render draws everything except the tile-clipped ones it already consumed.
// Without the split the magnified half lands in the screen's top-left corner and
// Z-fights the real scene (same W values, different XY — unwinnable), which is
// precisely what the tile clip was there to prevent.
//
// Kept separate from mode 1 because a game that DOES re-init the TA between its
// RTT pass and its display pass relies on the reset; mode 1 is untouched.
// split_screen is NOT needed here: this mode reads listTileClip[] itself.
#define RTT_KEEP_LIST() (get_render_to_texture_preset() == 3)

// render_to_texture=2 (overlay / "carry"): for a game whose scope, mirror or
// picture-in-picture pass we cannot render to a texture, draw that pass's
// geometry on top of the next display frame instead of silently leaking it.
//
// Mode 0 already leaks it, which is why some games (Silent Scope's sniper
// crosshair) show *something* with RTT off — but the leak is broken in three
// ways, all of which this mode fixes:
//   * The next pass's StartList() overwrites TransLST/PTLST/TransVTX/..., so
//     the carried pass's TR and PT strips are re-classified as opaque and drawn
//     first, in the wrong blend state. Here the carried boundaries are snapshot
//     at the drop and replayed on their own segment.
//   * The carried geometry is drawn BEFORE the scene, with Z-write on, so the
//     scene overdraws whatever does not win the GEQUAL painter compare — the
//     "crosshair survives, its black surround does not" symptom. Here it is
//     drawn last, re-parked onto the near plane, GX_ALWAYS + no Z-write.
//   * Its vertices feed the frame's dynamic vtx_min_Z / vtx_max_Z tracking, so
//     a scope pass at a completely different depth compresses the scene's whole
//     Z range. Here the range is reset at the drop, so the display frame tracks
//     only its own geometry.
#define RTT_CARRY_OVERLAY() (get_render_to_texture_preset() == 2)

// Render-done timing (see SPG.cpp): 0 = legacy single burst after VtxCnt*15
// (min 50k) cycles, 1 = hardware-like staggered ISP/TSP/Video at 800k/850k/900k,
// 2 = FLYCAST (flycastPS3 other_fix.md 2.4, Flycast spg.cpp scheduleRenderDone):
// one burst after min(450000 + 100 x TA bytes, 1500000) cycles. Read once per
// render in StartRender().
extern "C" int get_render_delay_preset();

// RENDER_DELAY=FLYCAST: a TA_LIST_INIT since the last StartRender. Without one
// the render re-walks a list that was already rendered -- Flycast finds no TA
// context for it and raises render-done after 4096 cycles.
static bool s_rd_list_init = false;

// Split-screen multiplayer. The Dreamcast offers TWO ways to confine a player's
// camera to its half of the screen and games pick either one, so this preset
// carries two independent mechanisms:
//
//   1 TILE CLIP  — the game draws BOTH viewports in ONE render pass and tags
//                  each player's polygons with a User Tile Clip rect. Handled
//                  per strip by apply_tile_clip() (Daytona USA, confirmed).
//                  With it off the two cameras render fullscreen on top of each
//                  other and you mostly see player 1.
//
//   2 MULTI-PASS — the game issues ONE RENDER_START PER VIEWPORT into the same
//                  framebuffer, each restricted to its band of it (FB_X_CLIP /
//                  FB_Y_CLIP, the region array, or a bumped FB_W_SOF1). The
//                  legacy path presents every RENDER_START as a finished frame,
//                  so the display alternates player 1 / player 2 / player 1 —
//                  the "heavy flickering, it shows one screen then the other"
//                  symptom (Le Mans 24 Hours, Demolition Racer, Disney's
//                  Magical Racing Tour). SPLIT_COMPOSE() instead scissors each
//                  partial pass into its own band of the EFB, leaves the EFB
//                  alone between passes, and presents ONE assembled frame.
//
//   3 BOTH       — for a game that uses per-poly tile clips inside multi-pass
//                  renders.
//
// See the split_compose_* block above DoRender() for the composition itself.
extern "C" int get_split_screen_preset();
#define SPLIT_SCREEN()  (get_split_screen_preset() == 1 || get_split_screen_preset() == 3)
#define SPLIT_COMPOSE() (get_split_screen_preset() == 2 || get_split_screen_preset() == 3)

// GX mipmap generation
extern "C" int get_mipmap_preset();
#define MIPMAP_OFF()       (get_mipmap_preset() == 0) // Fast
#define MIPMAP_FAST()      (get_mipmap_preset() == 1) // Slow
#define MIPMAP_TRILINEAR() (get_mipmap_preset() == 2) // Slower

// 1. FIXED DEPTH: Use FIXED_DEPTH_TIGHT (2) for fine Z-precision.
//    Paired with HUD_PASS (1 or 2), this completely eliminates 3D Z-fighting
//    without clipping the UI.
extern "C" int get_fixed_depth_preset();
#define FIXED_DEPTH_OFF()   (get_fixed_depth_preset() == 0) // legacy dynamic range tracking
#define FIXED_DEPTH_WIDE()  (get_fixed_depth_preset() == 1) // fixed [0.0001 .. 100000] (safe, coarse Z)
#define FIXED_DEPTH_TIGHT() (get_fixed_depth_preset() == 2) // fixed [0.1 .. 25000] (finer Z, extremes clip)

// 1b. LEGACY DEPTH: reproduce the depth pipeline exactly as it stood at commit
//     1bb8c27 ("Optimize vertex processing with fixed-depth projection"), the
//     last state where Buggy Heat rendered its intro logo, its VMU screen and
//     gameplay all correctly. Three things differ from today and all three are
//     restored together, because that combination is what was verified - not
//     any one of them in isolation:
//       1. fixed planes NEAR=0.001 / FAR=10000 (FAR extended by 1.001)
//       2. vert_base clamps 1/W at 0.001f, not 0.0001f (see g_vert_z_clamp)
//       3. no per-vertex min/max tracking anywhere, and none of the newer
//          DEPTH_CLIP_MARGIN / HUD_PASS vertex fixups, which did not exist yet
//     Overrides FIXED_DEPTH_*(). Not a superset of FIXED_DEPTH_WIDE/TIGHT: the
//     clamp change (2) is what those presets cannot express, and it is why
//     fixed_depth alone never reproduced 1bb8c27.
extern "C" int get_legacy_depth_preset();
#define LEGACY_DEPTH() (get_legacy_depth_preset() == 1)

// 2. DEPTH CLIP: Use DEPTH_CLIP_MARGIN (1) to prevent near-plane clipping
//    or DEPTH_CLIP_NOCLIP (2) if running on Dolphin.
extern "C" int get_depth_clip_preset();
#define DEPTH_CLIP_OFF()    (get_depth_clip_preset() == 0) // legacy: XF clipping on, no near margin
#define DEPTH_CLIP_MARGIN() (get_depth_clip_preset() == 1) // pad vtx_min_Z by 0.1% so the nearest layer can't sit exactly on the near plane
#define DEPTH_CLIP_NOCLIP() (get_depth_clip_preset() == 2) // GX_SetClipMode(GX_CLIP_DISABLE): behave like Dolphin, out-of-range Z clamps instead of clipping

// 3. HUD PASS: Re-parks near-clipped HUD geometry back onto the near plane.
//    Mode 1 (OVERLAY) = GX_ALWAYS, Z-write OFF (Safest default).
//    Mode 2 (PROTECT) = GX_ALWAYS, Z-write ON (For HUDs being drawn over).
extern "C" int get_hud_pass_preset();
#define HUD_PASS() (get_hud_pass_preset())

// 4. ISP DEPTH FUNC: Set to 1 (Honor DepthMode on Opaque/PT lists) so 3D objects 
//    respect hardware Z-tests while Translucent objects fall back to PVR autosort.
extern "C" int get_isp_depth_func_preset();
#define ISP_DEPTH_FUNC() (get_isp_depth_func_preset())

// 5. PER-POLYGON Z-WRITE: Forces depth updates on depth-tested polygons.
extern "C" int get_isp_cull_preset();
#define ISP_CULL() (get_isp_cull_preset())

// Async render: don't block the CPU in GX_DrawDone() at the end of a 3D display
// frame. The frame is queued with GX_SetDrawDone() and the wait + VIDEO flip
// are deferred to the next render/present entry (gx_sync_pending), so the SH4
// core emulates the next frame while the GPU draws this one. Costs one frame
// of display latency; RTT passes stay fully synchronous (the game reads the
// result back immediately).
extern "C" int get_async_render_preset();
#define ASYNC_RENDER() (get_async_render_preset() == 1)

// TMEM cache: skip the unconditional per-frame GX_InvalidateTexAll() in
// DoRender and instead invalidate only when a texture is actually (re)decoded
// (see SetTextureParams) — unchanged textures then stay resident in the GPU's
// 1MB TMEM cache across frames instead of being re-fetched from main RAM
// every frame, freeing texture fill rate.
extern "C" int get_tmem_cache_preset();
#define TMEM_CACHE() (get_tmem_cache_preset() == 1)

// Background polygon (ISP_BACKGND_T) rendering: barycentrically extrapolate
// the 3 background vertices into a full-screen quad (see DoRender) instead of
// only using v0's color for the EFB clear. Needed for games whose background
// carries real gradient/texture data (Who Wants to Be a Millionaire), but the
// extra per-frame texture bind + polygon draw costs FPS in games that don't
// need it — off by default until enabled per-game.
extern "C" int get_bg_poly_preset();
#define BG_POLY_FIX() (get_bg_poly_preset() == 1)

// Forced canvas width for 240p modes. Some low-res games (Street Fighter
// III: 384, the CPS3 arcade width) draw their scene narrower than 640 and
// pad the rest of the framebuffer with filler polygons, so neither any PVR
// register (glob tile clip and FB_R_SIZE both read 640) nor measuring the
// submitted geometry reveals the real scene width. This forces it per-game;
// applied only in non-interlaced NTSC/PAL (240p) video modes so interlaced
// boot/logo screens keep the normal 640 canvas. 0 = off (legacy).
extern "C" int get_canvas_width_preset();
#define CANVAS_WIDTH() (get_canvas_width_preset())

// PVR vertical (Y) scaler - SCALER_CTL.vscalefactor, bits 15-0, the "Y" half of
// the "X & Y scaler control" register whose hscale bit X_SCALER() handles over
// in SPG.cpp. 6.10 fixed point, 0x400 = 1.0. A factor above 1.0 means the CORE
// renders the scene that many times TALLER and the video scaler shrinks it back
// down on framebuffer write (vertical SSAA / flicker filter); below 1.0 it
// renders shorter and the scaler stretches. Either way the projected canvas
// height must follow or only a slice of the scene reaches the screen - the
// vertical twin of the Omicron / Wacky Races "left half only" bug. 0 = off
// (legacy: the factor is ignored and the canvas stays at the video-mode
// height).
extern "C" int get_y_scaler_preset();
#define Y_SCALER() (get_y_scaler_preset() == 1)

// PVR horizontal (H) scaler at video output - VO_CONTROL.pixel_double, bit 8.
// Set by the low-res video modes: the framebuffer holds a HALF-width (320)
// image and the video DAC emits every pixel twice to fill the 640-pixel line,
// so the scene is submitted in a 320-wide screen space. With the bit ignored
// that scene is projected into a 640 canvas and fills only its left half. This
// is the register-driven counterpart of CANVAS_WIDTH() above (which exists for
// games like SF3 that render narrow WITHOUT setting the bit), so an explicit
// forced canvas width wins over it. 0 = off (legacy: bit ignored).
extern "C" int get_h_scaler_preset();
#define H_SCALER() (get_h_scaler_preset() == 1)

extern "C" int get_dino_crisis_inventory_hack_preset();
#define DINO_CRISIS_INVENTORY_HACK() (get_dino_crisis_inventory_hack_preset() == 1)

// 6. NATIVE POLYGON OFFSET (GX depth bias). Real hardware note: GX has no
//    glPolygonOffset-style register — no programmable shaders means there is
//    no way to nudge a fragment's post-transform Z from the pixel pipeline.
//    The real-hardware equivalent is a Z-TEXTURE in ADD mode (GX_SetZTexture):
//    every fragment drawn while it's bound gets a constant bias added to its
//    depth before the Z test/write, which is exactly a slope-independent
//    "units" depth bias. Applied to the Punch-Through (PT) list, since that's
//    where the Dreamcast pipes co-planar decals / shadows / road-markings
//    that PVR's tile order used to just sort "for free". 0 = off (legacy).
//    1..N = bias strength tier, see s_poly_offset_bias_w[] in DoRender().
extern "C" int get_poly_offset_preset();
#define POLY_OFFSET() (get_poly_offset_preset()) // 0, 1 2 or 3

// 7. REVERSED DEPTH MAPPING — NOTE: already the case in this renderer.
//    The projection built in DoRender() (p5/p6, see the algorithm comment
//    above the Mtx44 mtx) maps W=vtx_min_Z (near) -> viewport z 1.0 and
//    W=vtx_max_Z (far) -> viewport z 0.0 (see as_setup_frame()'s "0=far
//    1=near" note), paired with GX_SetZMode(..., GX_GEQUAL, ...) — i.e. the
//    24-bit integer Z buffer already spends most of its precision near the
//    camera, the way the PVR's 32-bit float W-buffer does natively. There is
//    no separate toggle added for this; kept here only so the numbered list
//    matches the mitigation write-up this file gets compared against.

// 8. SUB-PASS DEPTH-ONLY CLEAR: re-park the whole Z buffer at a given W
//    (near or far) WITHOUT touching color, so a geometry group drawn right
//    after (e.g. HUD_PASS() PROTECT-mode 3D overlays) starts from a known,
//    clean depth baseline instead of whatever the main scene left behind.
//    GX has no partial/depth-only EFB clear outside of a real copy-out, so
//    this is implemented the same way AUTOSORT() already parks the Z buffer:
//    a full-canvas quad, color/alpha writes off, Z func ALWAYS, Z write on.
//    0 = off (legacy, single shared depth pass — the current default).
extern "C" int get_subpass_zclear_preset();
#define SUBPASS_ZCLEAR() (get_subpass_zclear_preset() == 1)


int frame_counter;

#include "config.h"
#include "gxRend.h"
#include <gccore.h>
#include <ogc/conf.h> // CONF_GetAspectRatio() for RATIO_AUTO()
#include <malloc.h>
#include <stdlib.h> // qsort, for TRANS_SORT()
#include "regs.h"
#include "wii/wii_audio.h"
#include "wii/wii_ingame_menu.h" // in-game overlay menu state
#include <stdio.h> // needed for log
#include "frame_prof.h" // FRAME_PROF per-frame tail profiler

// FRAME_PROF: every blocking wait on the GP in this file goes through one of
// these two, so the gxw column is the WHOLE GPU stall rather than a sample of
// it -- which matters because the waits taken OUTSIDE DoRender() (StartRender,
// PresentFramebuffer) are exactly the ones a render-time average hides. Both
// compile to the bare GX call plus a not-taken branch while the preset is off.
// [TET] accumulators (Sega Tetris slowdown probe, 2026-11-09; the report is
// tet_census_pass() above StartRender, gated by if(1) there). Unconditional and
// independent of FRAME_PROF so one preset-free run answers "where does a heavy
// frame go". Plain adds: one per DoRender, one per GP wait, one per texture
// decode, one per bind -- nothing per strip or per vertex.
static u64 s_tet_gxw   = 0;   // ticks blocked on the GP, every wait in this file
static u64 s_tet_rend  = 0;   // ticks inside DoRender() (includes its decodes + waits)
static u64 s_tet_dec_t = 0;   // ticks decoding textures (the cache-miss path)
static u32 s_tet_dec   = 0;   // texture decodes (cache misses)
static u32 s_tet_binds = 0;   // SetTextureParams() calls (one per param header)
static u32 s_tet_drawn = 0;   // DoRender() runs
static u32 s_toyr_vbl  = 0;   // [TOYR] VBlank() calls, for passes-per-vblank cadence
static u32 s_toyr_vfb  = 0;   // [TOYR] VBlank() VRAM framebuffer blits (PresentFramebuffer)
static u32 s_toyr_cmp  = 0;   // [TOYR] split_compose_present() frames actually shown
static u32 s_toyr_gate = 0;   // [TOYR] VBL_FB_FIX() vblanks that skipped the VRAM blit
static u32 s_toyr_vrep = 0;   // [TOYR] VBL_FLIP_FIX() frames replaced before their vblank flip
// VBL_FB_FIX(): a 3D frame went to the display since the last VBlank(). Set by
// every 3D present (DoRender's display tail, split_compose_present, 2D-after-3D),
// read and cleared by VBlank(). Plain store, nothing per strip.
static bool s_vbl_3d_present = false;
#define TET_TICKS()       gettime()
#define TET_REND_DONE(dt) do { s_tet_rend += (dt); s_tet_drawn++; } while (0)

static INLINE void fp_GX_DrawDone()     { FP_T0(t); const u64 _tt = TET_TICKS(); GX_DrawDone();     s_tet_gxw += TET_TICKS() - _tt; FP_ACC(gxw, t); }
static INLINE void fp_GX_WaitDrawDone() { FP_T0(t); const u64 _tt = TET_TICKS(); GX_WaitDrawDone(); s_tet_gxw += TET_TICKS() - _tt; FP_ACC(gxw, t); }

// The FIFO is the command buffer for the GX hardware. 
// 256KB is a standard size for most homebrew applications. May need more for NullDC4Wii to avoid FIFO error ?
#define DEFAULT_FIFO_SIZE (256 * 1024)

// Regions the YUV converter has actually written - dc/pvr/pvr_if.cpp.
// Declared here rather than with the preset block at the top of the file:
// that block sits above every #include, so u32 does not exist yet up there.
extern "C" int yuv_conv_lookup(u32 addr, u32 *out_w, u32 *out_h);

// CACHE_NORMAL_PLUS: VRAM page write stamps, kept by dc/ (see the macro block
// at the top of this file).
#include "dc/pvr/vram_track.h"
#include "dc/sh4/sys_gate.h" // SYS GATE sync/kick around the render-done countdowns

using namespace TASplitter;

u8 *vram_buffer;

// CACHE_VERY_FAST_PLUS overflow arena, handed to us by _vmem_reserve(). PLUS
// keeps VERY_FAST's address-derived slots, which need every byte of
// vram_buffer, so the arena for textures that cannot fit such a slot lives in
// its own MEM2 block. Null when MEM2 was too tight to spare one — PLUS then
// uses the slot for everything, i.e. it behaves exactly like VERY_FAST.
u8 *plus_tex_arena = 0;
u32 plus_tex_arena_size = 0;

// Double buffering setup: frameBuffer[0] and [1] prevent screen tearing.
static void *frameBuffer[2] = {NULL, NULL};
static GXRModeObj *rmode;
static u8 gp_fifo[DEFAULT_FIFO_SIZE] __attribute__((aligned(32)));
static int fb = 0; // Current framebuffer index

// ============================================================================
// SOFTWARE XFB FPS TEXT RENDERER
// ============================================================================

extern char fps_text[512];
extern "C" int get_show_fps_overlay();

// Grey level of the in-game overlay menu's checkerboard dots, in percent
// (defined in wii/main.cpp). 0 = black dots, 100 = white dots.
extern "C" int get_ingame_menu_stipple_gray_pct();

// 5x7 bitmap font used by the software FPS overlay.
static u8 GetXfbFontRow(char character, int row)
{
  if (row < 0 || row >= 7)
    return 0;

  if (character >= 'a' && character <= 'z')
    character = character - 'a' + 'A';

  static const u8 letters[26][7] =
  {
    {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // A
    {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E}, // B
    {0x0F, 0x10, 0x10, 0x10, 0x10, 0x10, 0x0F}, // C
    {0x1E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x1E}, // D
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F}, // E
    {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10}, // F
    {0x0F, 0x10, 0x10, 0x17, 0x11, 0x11, 0x0F}, // G
    {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11}, // H
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x1F}, // I
    {0x01, 0x01, 0x01, 0x01, 0x11, 0x11, 0x0E}, // J
    {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11}, // K
    {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F}, // L
    {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11}, // M
    {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11}, // N
    {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // O
    {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10}, // P
    {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D}, // Q
    {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11}, // R
    {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E}, // S
    {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04}, // T
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E}, // U
    {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04}, // V
    {0x11, 0x11, 0x11, 0x15, 0x15, 0x15, 0x0A}, // W
    {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11}, // X
    {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04}, // Y
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F}  // Z
  };

  static const u8 numbers[10][7] =
  {
    {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E}, // 0
    {0x04, 0x0C, 0x14, 0x04, 0x04, 0x04, 0x1F}, // 1
    {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F}, // 2
    {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E}, // 3
    {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02}, // 4
    {0x1F, 0x10, 0x10, 0x1E, 0x01, 0x01, 0x1E}, // 5
    {0x0E, 0x10, 0x10, 0x1E, 0x11, 0x11, 0x0E}, // 6
    {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08}, // 7
    {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E}, // 8
    {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x01, 0x0E}  // 9
  };

  if (character >= 'A' && character <= 'Z')
    return letters[character - 'A'][row];

  if (character >= '0' && character <= '9')
    return numbers[character - '0'][row];

  switch (character)
  {
    case ' ':
      return 0x00;

    case ':':
    {
      static const u8 glyph[7] =
      {
        0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00
      };
      return glyph[row];
    }

    case '.':
    {
      static const u8 glyph[7] =
      {
        0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C
      };
      return glyph[row];
    }

    case '-':
    {
      static const u8 glyph[7] =
      {
        0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00
      };
      return glyph[row];
    }

    case '/':
    {
      static const u8 glyph[7] =
      {
        0x01, 0x02, 0x02, 0x04, 0x08, 0x08, 0x10
      };
      return glyph[row];
    }

    case '%':
    {
      static const u8 glyph[7] =
      {
        0x19, 0x19, 0x02, 0x04, 0x08, 0x13, 0x13
      };
      return glyph[row];
    }

    case '(':
    {
      static const u8 glyph[7] =
      {
        0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02
      };
      return glyph[row];
    }

    case ')':
    {
      static const u8 glyph[7] =
      {
        0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08
      };
      return glyph[row];
    }

    case '=':
    {
      static const u8 glyph[7] =
      {
        0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00, 0x00
      };
      return glyph[row];
    }

    case '>':
    {
      static const u8 glyph[7] =
      {
        0x08, 0x04, 0x02, 0x01, 0x02, 0x04, 0x08
      };
      return glyph[row];
    }

    default:
      return 0x00;
  }
}


// Writes one pair of horizontal pixels into the Wii framebuffer.
static void DrawXfbPixelPair(
  u32 *pixels,
  u32 framebuffer_width,
  u32 framebuffer_height,
  int x,
  int y,
  u32 color)
{
  if (pixels == NULL)
    return;

  if (x < 0 || y < 0)
    return;

  if ((u32)x >= framebuffer_width)
    return;

  if ((u32)y >= framebuffer_height)
    return;

  x &= ~1;

  const u32 words_per_row = framebuffer_width / 2;
  const u32 word_x = (u32)x / 2;

  if (word_x >= words_per_row)
    return;

  pixels[((u32)y * words_per_row) + word_x] = color;
}


// Fills a rectangle with one packed YUY2 pixel-pair colour. The menu panel is
// small, so the per-pair call is plenty fast.
static void DrawXfbFillRect(
  void *xfb,
  int x,
  int y,
  int width,
  int height,
  u32 color)
{
  if (xfb == NULL || rmode == NULL || width <= 0 || height <= 0)
    return;

  u32 *pixels = (u32 *)xfb;
  const u32 framebuffer_width = rmode->fbWidth;
  const u32 framebuffer_height = rmode->xfbHeight;
  const int x0 = x & ~1;

  for (int row = y; row < y + height; row++)
    for (int column = x0; column < x + width; column += 2)
      DrawXfbPixelPair(
        pixels,
        framebuffer_width,
        framebuffer_height,
        column,
        row,
        color);
}


// Fills a rectangle with a 2x2-pixel checkerboard: 2 pixels flat grey, 2 pixels
// left completely untouched (the game), and every other ROW is offset by one
// block so the grey blocks form a chessboard instead of vertical stripes. No
// blending.
//
// YUY2 packs two horizontal pixels in one 32-bit word, and they SHARE the U/V
// chroma bytes ([Y0][U][Y1][V] = bits 31..24 / 23..16 / 15..8 / 7..0 on the
// big-endian Wii). So the grey unit is one whole word, written with neutral
// chroma (0x80/0x80) and the grey luma in BOTH Y bytes — guaranteed grey — and
// the next word is left byte-for-byte as the game wrote it.
static void DrawXfbStippleRect(
  void *xfb,
  int x,
  int y,
  int width,
  int height,
  u32 gray_luma)
{
  if (xfb == NULL || rmode == NULL || width <= 0 || height <= 0)
    return;

  u32 *pixels = (u32 *)xfb;
  const u32 framebuffer_width = rmode->fbWidth;
  const u32 framebuffer_height = rmode->xfbHeight;
  const u32 words_per_row = framebuffer_width / 2;
  const int x0 = x & ~1;
  const u32 start_word = (u32)x0 / 2;
  const u32 gray = (gray_luma & 0xFFu);
  const u32 gray_word = (gray << 24) | (gray << 8) | 0x00800080u; // Y0=Y1=gray, U=V=0x80

  for (int row = y; row < y + height; row++)
  {
    if (row < 0 || (u32)row >= framebuffer_height)
      continue;

    for (int column = x0; column < x + width; column += 2)
    {
      if (column < 0 || (u32)column >= framebuffer_width)
        continue;

      const u32 word_x = (u32)column / 2;
      if (word_x >= words_per_row)
        continue;

      // 2x2 checkerboard: even blocks (from the panel's left edge) are grey,
      // odd blocks are left exactly as-is, and adding the row flips the phase
      // every other row so a grey block is diagonally adjacent to the next one
      // (chessboard) instead of lining up into vertical stripes.
      if (((word_x - start_word + (u32)row) & 1u) == 0)
        pixels[((u32)row * words_per_row) + word_x] = gray_word;
    }
  }
}


// Draws one 5x7 character into the framebuffer.
static void DrawXfbCharacter(
  u32 *pixels,
  u32 framebuffer_width,
  u32 framebuffer_height,
  int start_x,
  int start_y,
  char character,
  u32 color)
{
  for (int row = 0; row < 7; row++)
  {
    const u8 row_bits = GetXfbFontRow(character, row);

    for (int column = 0; column < 5; column++)
    {
      const u8 bit_mask = (u8)(1 << (4 - column));

      if ((row_bits & bit_mask) == 0)
        continue;

      const int pixel_x = start_x + (column * 2);
      const int pixel_y = start_y + (row * 2);

      DrawXfbPixelPair(
        pixels,
        framebuffer_width,
        framebuffer_height,
        pixel_x,
        pixel_y,
        color);

      DrawXfbPixelPair(
        pixels,
        framebuffer_width,
        framebuffer_height,
        pixel_x,
        pixel_y + 1,
        color);
    }
  }
}


// Draws a complete text string into the framebuffer.
static void DrawXfbString(
  void *xfb,
  int start_x,
  int start_y,
  const char *text)
{
  if (xfb == NULL || rmode == NULL || text == NULL)
    return;

  u32 *pixels = (u32 *)xfb;

  const u32 framebuffer_width = rmode->fbWidth;
  const u32 framebuffer_height = rmode->xfbHeight;

  const u32 white_pair = 0xEB80EB80;
  const u32 black_pair = 0x10801080;

  const int character_advance = 12;
  const int line_advance = 18;

  int draw_x = start_x;
  int draw_y = start_y;

  for (int index = 0; index < 511; index++)
  {
    const char character = text[index];

    if (character == '\0')
      break;

    if (character == '\n')
    {
      draw_x = start_x;
      draw_y += line_advance;
      continue;
    }

    if (draw_x + 10 >= (int)framebuffer_width)
    {
      draw_x = start_x;
      draw_y += line_advance;
    }

    if (draw_y + 14 >= (int)framebuffer_height)
      break;

    DrawXfbCharacter(
      pixels,
      framebuffer_width,
      framebuffer_height,
      draw_x + 2,
      draw_y + 2,
      character,
      black_pair);

    DrawXfbCharacter(
      pixels,
      framebuffer_width,
      framebuffer_height,
      draw_x,
      draw_y,
      character,
      white_pair);

    draw_x += character_advance;
  }
}


// Draws the current live FPS string.
static void DrawXfbFpsText(void *xfb)
{
  if (xfb == NULL)
    return;

  if (!get_show_fps_overlay())
    return;

  if (fps_text[0] == '\0')
    return;

  DrawXfbString(
    xfb,
    20,
    20,
    fps_text);
}


// Width of a string in the 5x7 software font, excluding the trailing shadow.
static int XfbTextWidth(const char *text)
{
  int length = 0;

  while (text[length] != '\0')
    length++;

  return (length > 0) ? (length * 12 - 2) : 0;
}


// On-screen keyboard (wii/wii_ingame_menu.cpp, osk_core.h): a framed panel with
// the lines InGameMenu_OskLine() gives, centred, same software XFB path and the
// same stippled background as the overlay menu below.
static void DrawXfbOsk(void *xfb)
{
  const int framebuffer_width  = (int)rmode->fbWidth;
  const int framebuffer_height = (int)rmode->xfbHeight;

  char lines[12][80];
  int  count = 0;
  int  widest = 0;
  while (count < 12 && InGameMenu_OskLine(count, lines[count], (int)sizeof(lines[count])) >= 0)
  {
    const int w = XfbTextWidth(lines[count]);
    if (w > widest)
      widest = w;
    count++;
  }
  if (count == 0)
    return;

  const int pitch = 22;
  int panel_width  = widest + 40;
  if (panel_width > framebuffer_width - 16)
    panel_width = framebuffer_width - 16;
  int panel_height = 20 + count * pitch + 8;
  if (panel_height > framebuffer_height - 8)
    panel_height = framebuffer_height - 8;

  int panel_x = ((framebuffer_width - panel_width) / 2) & ~1;
  int panel_y = (framebuffer_height - panel_height) / 2;
  if (panel_x < 0) panel_x = 0;
  if (panel_y < 0) panel_y = 0;

  const u32 border_color = 0xC080C080;
  int gray_pct = get_ingame_menu_stipple_gray_pct();
  if (gray_pct < 0)   gray_pct = 0;
  if (gray_pct > 100) gray_pct = 100;
  const u32 gray_luma = (u32)gray_pct * 255u / 100u;

  DrawXfbFillRect(xfb, panel_x, panel_y, panel_width, 2, border_color);
  DrawXfbFillRect(xfb, panel_x, panel_y + panel_height - 2, panel_width, 2, border_color);
  DrawXfbFillRect(xfb, panel_x, panel_y, 2, panel_height, border_color);
  DrawXfbFillRect(xfb, panel_x + panel_width - 2, panel_y, 2, panel_height, border_color);
  DrawXfbStippleRect(xfb, panel_x + 2, panel_y + 2, panel_width - 4, panel_height - 4, gray_luma);

  for (int i = 0; i < count; i++)
  {
    const int x = panel_x + (panel_width - XfbTextWidth(lines[i])) / 2;
    DrawXfbString(xfb, x, panel_y + 12 + i * pitch, lines[i]);
  }
}


// Draws the in-game overlay menu over the framebuffer. Same software XFB path
// as the FPS text: the game is still running behind it.
//
// The panel is data-driven from wii/wii_ingame_menu.h: the top level is
// CONTINUE / GENERAL / GRAPHICS / DEPTH / WIDTH/SCALE / AUDIO / CORE GPU /
// DISC/GD-ROM / FIXES / LOGS / HACKS / CPU TIMING / CONFIG / INFO/STATUS / EXIT,
// and each submenu lists a small set of frame-live renderer/audio presets
// (AUDIO itself opens a nested AICA submenu). Up/Down moves, Left/Right changes
// the highlighted value, A selects, B backs out or closes. Pages longer than
// the panel scroll to keep the highlight visible.
static void DrawXfbIngameMenu(void *xfb)
{
  if (xfb == NULL || rmode == NULL)
    return;

  if (!InGameMenu_IsOpen())
    return;

  if (InGameMenu_OskActive())
  {
    DrawXfbOsk(xfb);
    return;
  }

  const int framebuffer_width  = (int)rmode->fbWidth;
  const int framebuffer_height = (int)rmode->xfbHeight;

  int row_count = InGameMenu_GetRowCount();
  if (row_count < 1)
    return;

  const int selected = InGameMenu_GetSelectedRow();

  // 5x7 font drawn at 2x is 14 px tall, so 18 px is the comfortable pitch.
  // Pages longer than the screen (the 15-row top level, and HACKS/LOGS) are
  // shown through a scroll window: pick the best pitch, then compute how many
  // rows actually fit and window around the selection.
  const bool in_submenu = !InGameMenu_IsTopLevel();
  const char *desc = InGameMenu_GetRowDescription(selected);
  const char *max_desc = in_submenu ? InGameMenu_GetMaxDescription() : desc;
  const bool has_desc = (desc != NULL && desc[0] != '\0');

  int row_pitch = 18;
  int header = 40;
  int footer = has_desc ? 64 : (in_submenu ? 42 : 28); // room for desc + hint inside panel
  int visible = row_count;
  const int max_height = framebuffer_height - 8;
  while (header + visible * row_pitch + footer > max_height && row_pitch > 16)
    row_pitch--;
  if (header + visible * row_pitch + footer > max_height)
  {
    header = 32;
    footer = has_desc ? 60 : (in_submenu ? 36 : 20);
    while (header + visible * row_pitch + footer > max_height && row_pitch > 14)
      row_pitch--;
  }

  // Capacity with the final margins/pitch, and the first visible row so the
  // highlighted one can never scroll off the top or bottom.
  visible = (max_height - header - footer) / row_pitch;
  if (visible < 3)
    visible = 3;
  if (visible > row_count)
    visible = row_count;

  int first = 0;
  if (row_count > visible)
  {
    first = selected - visible / 2;
    if (first < 0)                    first = 0;
    if (first > row_count - visible)  first = row_count - visible;
  }

  int panel_width = 420;
  if (max_desc != NULL && max_desc[0] != '\0')
  {
    int needed = XfbTextWidth(max_desc) + 28;
    if (needed > panel_width)
      panel_width = needed;
  }
  if (panel_width > framebuffer_width - 16)
    panel_width = framebuffer_width - 16;
  if (panel_width < 200)
    panel_width = 200;

  int panel_height = header + visible * row_pitch + footer;
  if (panel_height > max_height)
    panel_height = max_height;

  int panel_x = ((framebuffer_width - panel_width) / 2) & ~1;
  int panel_y = (framebuffer_height - panel_height) / 2;

  if (panel_x < 0)
    panel_x = 0;
  if (panel_y < 0)
    panel_y = 0;

  // Packed YUY2 pairs, same convention as DrawXfbString(): neutral chroma,
  // only the luma byte changes.
  const u32 border_color = 0xC080C080; // light grey
  const u32 bar_color    = 0x60806080; // dark grey selection bar

  // Panel background: a 2x2-pixel checkerboard of grey / untouched blocks (YUY2
  // chroma is shared per pixel pair, so the unit is a 32-bit word = 2 pixels).
  // The grey level comes from g_ingame_menu_stipple_gray_pct (wii/main.cpp).
  //
  // IMPORTANT: the border used to be drawn by filling the WHOLE panel with
  // border_color and then painting the interior over it. That wiped the game
  // behind the panel before the stripes ran, so the "untouched" 2-pixel blocks
  // showed that opaque grey instead of the game — which is why the panel never
  // looked transparent. Draw a real 2-pixel frame instead and leave the interior
  // to the stripe fill.
  int gray_pct = get_ingame_menu_stipple_gray_pct();
  if (gray_pct < 0)   gray_pct = 0;
  if (gray_pct > 100) gray_pct = 100;
  const u32 gray_luma = (u32)gray_pct * 255u / 100u;

  DrawXfbFillRect(xfb, panel_x, panel_y, panel_width, 2, border_color);                     // top
  DrawXfbFillRect(xfb, panel_x, panel_y + panel_height - 2, panel_width, 2, border_color); // bottom
  DrawXfbFillRect(xfb, panel_x, panel_y, 2, panel_height, border_color);                   // left
  DrawXfbFillRect(xfb, panel_x + panel_width - 2, panel_y, 2, panel_height, border_color); // right

  DrawXfbStippleRect(xfb, panel_x + 2, panel_y + 2, panel_width - 4, panel_height - 4, gray_luma);

  const char *title = InGameMenu_Title();
  DrawXfbString(
    xfb,
    panel_x + (panel_width - XfbTextWidth(title)) / 2,
    panel_y + 10,
    title);

  const int label_x = panel_x + 26;
  const int row_x   = panel_x + 16;
  const int row_w   = panel_width - 32;
  const int value_right = panel_x + panel_width - 14;
  const int rows_y = panel_y + header;

  for (int j = 0; j < visible; j++)
  {
    const int i = first + j;

    const int y = rows_y + j * row_pitch;
    const int kind = InGameMenu_GetRowKind(i);

    if (i == selected)
      DrawXfbFillRect(xfb, row_x, y - 2, row_w, row_pitch, bar_color);

    if (i == selected)
      DrawXfbString(xfb, panel_x + 10, y, ">");

    const char *label = InGameMenu_GetRowLabel(i);
    DrawXfbString(xfb, label_x, y, label);

    const char *value = InGameMenu_GetRowValue(i);
    if (value != NULL && value[0] != '\0')
    {
      int value_x;
      if (kind == INGAME_MENU_ROW_SUBMENU)
        value_x = label_x + XfbTextWidth(label) + 12; // "GENERAL >" as one unit
      else
        value_x = value_right - XfbTextWidth(value);  // options: right column

      if (value_x < label_x)
        value_x = label_x;

      DrawXfbString(xfb, value_x, y, value);
    }
  }

  // Scroll cue: a small "..." on the side that has more rows. There is no
  // arrow glyph in the software font. The "more below" cue sits on the footer
  // line (right edge, opposite the centred hint) instead of under the last row
  // so it can never overlap that row's right-aligned value.
  {
    const int cue_x = panel_x + panel_width - 12 - XfbTextWidth("...");
    if (first > 0)
      DrawXfbString(xfb, cue_x, panel_y + 10, "...");
    if (first + visible < row_count)
      DrawXfbString(xfb, cue_x, panel_y + panel_height - 18, "...");
  }

  const int sel_kind = InGameMenu_GetRowKind(InGameMenu_GetSelectedRow());
  const char *hint;
  if (InGameMenu_IsTopLevel() || sel_kind == INGAME_MENU_ROW_SUBMENU)
    hint = "A SELECT  B BACK";
  else if (sel_kind == INGAME_MENU_ROW_ACTION)
    hint = "A RUN  B BACK";
  else if (sel_kind == INGAME_MENU_ROW_INFO)
    hint = "B BACK";
  else
    hint = "L/R CHANGE  B BACK";

  const int content_bottom = rows_y + visible * row_pitch;
  int hint_y = content_bottom + 4;
  if (has_desc)
  {
    // Keep description close to the last option, with a small gap before hint.
    int desc_y = content_bottom + 2;
    hint_y = desc_y + 16;

    const int max_hint_y = panel_y + panel_height - 18;
    if (hint_y > max_hint_y)
    {
      const int shift = hint_y - max_hint_y;
      hint_y -= shift;
      desc_y -= shift;
    }
    if (desc_y < content_bottom + 2)
      desc_y = content_bottom + 2;

    DrawXfbString(
      xfb,
      panel_x + (panel_width - XfbTextWidth(desc)) / 2,
      desc_y,
      desc);
  }
  else
  {
    const int max_hint_y = panel_y + panel_height - 18;
    if (hint_y > max_hint_y)
      hint_y = max_hint_y;
  }

  DrawXfbString(
    xfb,
    panel_x + (panel_width - XfbTextWidth(hint)) / 2,
    hint_y,
    hint);
}


// Every present path that used to draw only the FPS text calls this instead.
static void DrawXfbStatusOverlays(void *xfb)
{
  DrawXfbFpsText(xfb);
  DrawXfbIngameMenu(xfb);
}

// ── ASYNC_RENDER() state ─────────────────────────────────────────────────────
// s_gx_pending is true while a queued 3D frame (GX_SetDrawDone after its
// GX_CopyDisp) has not been waited on / presented yet. gx_sync_pending() must
// run before the CPU touches anything the GPU may still be reading — i.e. at
// the top of DoRender() (texture bump slots get re-decoded in place) and at
// the entry of every other present path, so the deferred VIDEO flip is applied
// before that path programs its own.
static bool s_gx_pending = false;
static int  s_gx_pending_fb = 0;
// VBL_FLIP_FIX(): the queued async frame was queued WITHOUT swapping fb (it sits
// in frameBuffer[fb], the back buffer, and a later render of the same vblank
// copies over it). Whoever flips it swaps fb afterwards.
static bool s_gx_pending_vf = false;
// VBL_FLIP_FIX(): its vblank came while the GPU was still drawing it, so it is
// the frame that should be on screen -- the next render flips it first (legacy
// behaviour) instead of replacing it. Without this, a game that starts its
// render just before the vblank would never get a frame on screen at all.
static bool s_gx_pending_due = false;
// VBL_FLIP_FIX(), non-async path: a finished frame (copy complete, FPS text
// drawn) waits in frameBuffer[fb] for VBlank() to flip it.
static bool s_vf_pending = false;

// Set from the GX draw-done interrupt (callback registered in InitRenderer).
// Lets VBlank() apply the deferred flip without blocking when the GPU already
// finished — closes the "game renders once then idles" case where the last
// queued frame would otherwise never reach the screen.
static volatile bool s_gx_done_irq = false;

static void gx_drawdone_cb(void)
{
  s_gx_done_irq = true;
}

// VBL_FLIP_FIX(), non-async: put the waiting back buffer on screen, swap.
static void vf_flip_now()
{
  VIDEO_SetNextFramebuffer(frameBuffer[fb]);
  VIDEO_Flush();
  fb ^= 1;
  s_vf_pending = false;
}

static void gx_sync_pending()
{
  if (s_vf_pending)
    vf_flip_now(); // a non-async VBL_FLIP_FIX frame goes out before this path's own
  if (!s_gx_pending)
    return;
  fp_GX_WaitDrawDone(); // GPU finished the queued frame's draws + display copy

  DrawXfbStatusOverlays(frameBuffer[s_gx_pending_fb]);

  VIDEO_SetNextFramebuffer(frameBuffer[s_gx_pending_fb]);
  VIDEO_Flush();
  s_gx_pending = false;
  s_gx_pending_due = false;
  if (s_gx_pending_vf)
  {
    fb ^= 1;        // VBL_FLIP_FIX(): it was queued in the back buffer, swap now
    s_gx_pending_vf = false;
  }
}

// DoRender()'s own entry. The GPU must be idle before this render re-decodes
// texture slots, but under VBL_FLIP_FIX() a finished frame waiting for its
// vblank must NOT be flipped here: this render may be the one that replaces it
// (two renders in one vblank -- only the last reaches the screen). A frame
// queued by the legacy path is flipped exactly as before.
static void gx_sync_for_render()
{
  if (s_gx_pending && s_gx_pending_vf && !s_gx_pending_due)
  {
    fp_GX_WaitDrawDone(); // idle GPU; the frame stays queued for VBlank()
    return;
  }
  if (s_gx_pending)
  {
    gx_sync_pending();    // legacy async frame, or a VBL_FLIP_FIX one whose
    return;               // vblank already passed: flip now, as before
  }
  // s_vf_pending (non-async VBL_FLIP_FIX): its copy completed at the tail,
  // nothing to wait for; VBlank() flips it unless this render replaces it.
}

// Non-blocking flavor, called every vblank: apply the queued frame's flip only
// if the GPU already signalled draw-done; otherwise leave it deferred (the
// next gx_sync_pending() or vblank picks it up).
static void gx_present_if_done()
{
  if (s_vf_pending)
    vf_flip_now(); // VBL_FLIP_FIX(), non-async: the vblank is the flip point
  if (s_gx_pending && s_gx_done_irq)
  {
    DrawXfbStatusOverlays(frameBuffer[s_gx_pending_fb]);

    VIDEO_SetNextFramebuffer(frameBuffer[s_gx_pending_fb]);
    VIDEO_Flush();
    s_gx_pending = false;
    s_gx_pending_due = false;
    if (s_gx_pending_vf)
    {
      fb ^= 1;      // VBL_FLIP_FIX(): queued in the back buffer, swap now
      s_gx_pending_vf = false;
    }
  }
  else if (s_gx_pending && s_gx_pending_vf)
  {
    s_gx_pending_due = true; // its vblank is now: the next render must show it, not replace it
  }
}

// Set once at startup or when preset changes
static u8 min_filt, mag_filt, bias_clamp, edge_lod, aniso;
static f32 lod_bias;

// LOD bias steps offered by the menu / lod_bias= preset key, in menu order.
// Index 3 (0.0f) is the hardware default and a true no-op.
static const f32 s_lod_bias_steps[5] = { -1.0f, -0.75f, -0.5f, 0.0f, 0.5f };

// Anisotropy steps offered by the menu / aniso= preset key, in menu order
// (0X / 2X / 4X). Hollywood's TX unit only implements GX_ANISO_1/2/4, so 4X is
// the end of the scale - there is no 8X mode on this GPU to expose.
static const u8 s_aniso_steps[3] = { GX_ANISO_1, GX_ANISO_2, GX_ANISO_4 };

void ApplyGraphismPreset() {
  // GRAPHICS: texture filter only. LOW = GX_NEAR (point sampling, the right
  // choice for 240p games whose art is already at output resolution),
  // NORMAL = GX_LINEAR (bilinear).
  if (LOW()) { min_filt = GX_NEAR;   mag_filt = GX_NEAR;   }
  else       { min_filt = GX_LINEAR; mag_filt = GX_LINEAR; }

  // LOD BIAS: added to the computed LOD before the mip/filter decision.
  // Negative sharpens (samples a larger level than the footprint asks for),
  // positive blurs.
  int lod_idx = get_lod_bias_preset();
  if (lod_idx < 0 || lod_idx > 4) lod_idx = 3; // 0.0f
  lod_bias = s_lod_bias_steps[lod_idx];

  // ANISOTROPIC: extra TX filter cycles per texel (one per level of aniso).
  int aniso_idx = get_aniso_preset();
  if (aniso_idx < 0 || aniso_idx > 2) aniso_idx = 0; // GX_ANISO_1 = off
  aniso = s_aniso_steps[aniso_idx];

  // GX: biasclamp + edgelod, the two GX_DISABLE/GX_ENABLE arguments of
  // GX_InitTexObjLOD(). libogc requires edgelod whenever biasclamp is set OR
  // maxaniso is GX_ANISO_2/GX_ANISO_4, so aniso forces edgelod on by itself -
  // that is a hardware requirement, not an override of the user's GX choice
  // (which still owns biasclamp).
  bias_clamp = GX_LOD_EXTRAS() ? GX_ENABLE : GX_DISABLE;
  edge_lod   = (GX_LOD_EXTRAS() || aniso != GX_ANISO_1) ? GX_ENABLE : GX_DISABLE;
}

// Macro to convert ABGR (standard for some PC/PVR formats) to RGBA/Other
// #define ABGR8888(x) ((x & 0xFF00FF00) | ((x >> 16) & 0xFF) | ((x & 0xFF) << 16)) // already defined elsewhere
/*
  Texture Format Conversion Notes:
  FMT: 1555 DTP    -> RGB5A3 DP
     4444 DTP    -> RGB5A3 DP
     8888 P      -> 8888 P
     565  DTP    -> 565 DP
     YUV  DT     -> ? 565 is possibe but LQ ...
*/

// Macros for extracting color channels from Dreamcast-specific pixel formats.
#define ABGR4444_A(x) ((x) >> 12)
#define ABGR4444_R(x) ((x >> 8) & 0xF)
#define ABGR4444_G(x) ((x >> 4) & 0xF)
#define ABGR4444_B(x) ((x) & 0xF)

#define ABGR0565_R(x) ((x) >> 11)
#define ABGR0565_G(x) ((x >> 5) & 0x3F)
#define ABGR0565_B(x) ((x) & 0x1F)

#define ABGR1555_A(x) ((x >> 15))
#define ABGR1555_R(x) ((x >> 10) & 0x1F)
#define ABGR1555_G(x) ((x >> 5) & 0x1F)
#define ABGR1555_B(x) ((x) & 0x1F)
#define MAKE_555A3

// May need that later ?
// #define ABGR1555_VQ(x) (x)  // Keep the original 1555 value, alpha bit intact
// or
// #define ABGR1555_VQ(x) ((x) & 0x8000 ? (x) : 0x8000) // Make transparent pixels fully transparent (alpha=1, RGB=0)

#define MAKE_565(r, g, b, a)
#define MAKE_1555(r, g, b, a)
#define MAKE_4444(r, g, b, a)

// Dreamcast = ABGR
// Wii GX = RGB
// These macros swap R and B to correct the color output.

// RGB565 (DC: R5G6B5) → GX RGB565: identical layout, no conversion needed
#define ABGR0565(x) (x)

// Old AGBR1555(x) definition (incorrect, faster ?). Check alpha0.39 for the preset switch
// #define ABGR1555(x) ((x) & 0x8000 ? (x) : 0x0000) // Works together with the coding routing introduced in alpha 0.13 (alpha_fmt stuff)
// New AGBR1555(x) definition :
#define ABGR1555(x) ((x) & 0x8000 ? (x) : \
    ((((x) >> 11) & 0xFu) << 8) | ((((x) >> 6) & 0xFu) << 4) | (((x) >> 1) & 0xFu))

// ARGB4444 (DC: A4 R4 G4 B4) → GX RGB5A3
// ARGB4444 has 4 alpha (transparency) bits, Wii's RGB5A3 has 3 bits.
// Truncate A4 → A3, keep R4 G4 B4, force bit15=0 (blended mode).
#define ABGR4444(x) ( 0x0000u                             \
    | ((((x) & 0xF000u) >> 1) & 0x7000u)  /* A4 → A3 */  \
    | ((x) & 0x0FFFu) )                   /* R4 G4 B4 */

// ABGR8888 → RGBA8888: swap R (bits 16-23) and B (bits 0-7)
#define ABGR8888(x) ( ((x) & 0xFF00FF00u)          \
                    | (((x) & 0x00FF0000u) >> 16)   \
                    | (((x) & 0x000000FFu) << 16) )

#define colclamp(low, hi, val) \
  {                            \
    if (val < low)             \
      val = low;               \
    if (val > hi)              \
      val = hi;                \
  }


// Vertex structure used to feed the Wii's GX pipeline.
struct Vertex
{
  float u, v;        // Texture coordinates
  unsigned int col;  // Vertex color (base)
  unsigned int spc;  // Offset (specular) color, same ABGR layout as col.
                     // Always written by the decode handlers (0 when the poly
                     // has no offset color or OFFSET_COLOR_FIX() is off), only
                     // submitted to GX when OFFSET_COLOR_FIX() is on.
  float x, y, z;     // 3D coordinates
};

// Structures to manage the internal drawing lists and state 
// passed from the Dreamcast's Tile Accelerator.
struct VertexList
{
  union
  {
    Vertex *ptr;
    s32 count;
  };
};

struct PolyParam
{
  PCW pcw;
  ISP_TSP isp;

  TSP tsp;
  TCW tcw;
};

#if LOGO_DEBUG_LOG
// [LOGO] probe (see LOGO_DEBUG_LOG at the top): DoRender's inline probes run
// above the probe block that defines these.
extern u32 g_vtx_reset_seq;                                 // reset_vtx_state()
static INLINE bool logo_is_hunted_tex(const PolyParam *pp); // LOGO_TRIGGER_TEX
static INLINE bool logo_is_hunted(const PolyParam *pp);     // + LOGO_TRIGGER_TSP
// SetTextureParams records every bind; the per-strip draw dump reads the last
// one back. "What the game wrote" (logo_dump_texture, raw VRAM) and "what the
// TX unit will actually sample" are two different questions, and only the
// second one can clear - or convict - the decoder and the texture cache.
static void logo_note_texbind(const PolyParam *mod, GXTexObj *obj, int cache_hit);
static void logo_dump_decoded(const char *what);
#define LOGO_NOTE_TEXBIND(m, o, h) logo_note_texbind((m), (o), (h))
#else
// Gate off: SetTextureParams' two hook sites compile away to nothing.
#define LOGO_NOTE_TEXBIND(m, o, h) ((void)0)
#endif

struct TextureCacheDesc
{
  GXTexObj  tex;
  // CACHE_NORMAL_PLUS bookkeeping. These three words were a `GXTlutObj pal`
  // that nothing ever read or wrote (TLUTs load from the ring in
  // SetTextureParams), so the struct keeps its 64 bytes and skimp_slot()'s
  // address-derived layout does not move by a byte.
  u32  wepoch;          // vram_wepoch of the render that decoded this slot
  u32  wcheck;          // vram_wepoch of the last render that found it clean
  u32  waudit;          // DEBUG_MESSAGE(): hash of the whole source at decode (0 = none)
  u32  addr;            // orig_tex_addr this slot holds (0 = empty)
  bool has_pal;
  u32  vq_codebook_w0;  // VQ fingerprint (cb_w0 ^ idx_w0); NORMAL_PLUS: tex_src_fingerprint()
  u32  slot_size;       // bump allocator: total bytes of this allocation
  u32  shape_key;       // CACHE_FAST/CACHE_NORMAL: non-address TCW/TSP bits (format/scan/stride/mip/size)
};
static_assert(sizeof(TextureCacheDesc) == 64, "skimp_slot() layout depends on this size");

// -- CACHE_VERY_FAST: direct nullDC4Wii slot -------------------------------------
// Slot position = vram_buffer[tex_addr * 2] - O(1), no lookup.
//
static INLINE TextureCacheDesc* skimp_slot(u32 tex_addr)
{
  u32 cache_offset = tex_addr * 2;
  cache_offset = (cache_offset + 31) & ~31u;
  if (cache_offset < 64) cache_offset = 64;
  return (TextureCacheDesc*)&vram_buffer[cache_offset] - 1;
}

// CACHE_EXTRA_DEBUG / CACHE_EXTRA / CACHE_QUALITY: per-frame bump allocator
static const u32 BUMP_TOTAL = 14u * 1024u * 1024u; // 14 MB bump arena

static u32 s_bump_offset = 0;
static void bump_reset() { s_bump_offset = 0; }

// ── O(1) Hash Map for CACHE_QUALITY bump_find ─────────────────────────────────
//
// Layout:
//   - 512 slots, power-of-two so index = hash & (TEXMAP_SIZE-1).
//   - Each slot stores the tex_addr key and the byte offset inside
//     vram_buffer[] where the TextureCacheDesc for that entry lives.
//     The pixel data immediately follows the descriptor (same layout as
//     bump_alloc), so pixel_out is trivially derived from the offset.
//   - TEXMAP_EMPTY (0xFFFFFFFF) marks a free slot. tex_addr 0xFFFFFFFF
//     is not a valid DC texture address (masked by VRAM_MASK = 0x7FFFFF),
//     so there is no false-positive risk.
//   - Collision resolution: linear probing — simple, cache-friendly, and
//     zero extra allocation. The probe wraps around with & mask.
//   - Reset cost: memset of 512*8 = 4 KB — fast on PPC with dcbz.

#define TEXMAP_SIZE  512u           // must be power-of-two
#define TEXMAP_MASK  (TEXMAP_SIZE - 1u)
#define TEXMAP_EMPTY 0xFFFFFFFFu    // sentinel: slot is free

struct TexMapSlot
{
  u32 key;          // tex_addr stored here, TEXMAP_EMPTY if free
  u32 bump_offset;  // byte offset of TextureCacheDesc in vram_buffer[]
};

// Static array: ~4 KB, lives in BSS — no heap, no malloc.
static TexMapSlot s_texmap[TEXMAP_SIZE];

// Knuth multiplicative hash — fast single-multiply on PowerPC.
// DC tex_addr is already a multiple of 8 (TexAddr<<3), so we shift
// right by 3 first to spread entropy into the low bits before hashing.
static INLINE u32 texmap_hash(u32 addr)
{
  return ((addr >> 3) * 2654435761u) >> (32u - 9u); // 9 bits → 0..511
}

// Clear the map in O(TEXMAP_SIZE). Called every frame and on full reset.
static void hash_map_reset()
{
  // memset to 0xFF fills every key field with TEXMAP_EMPTY (0xFFFFFFFF).
  memset(s_texmap, 0xFF, sizeof(s_texmap));
}

// Insert a newly allocated descriptor into the map.
// 'bump_off' is the byte offset returned by bump_alloc (s_bump_offset
// before the allocation advances).
static INLINE void hash_map_insert(u32 tex_addr, u32 bump_off)
{
  u32 idx = texmap_hash(tex_addr) & TEXMAP_MASK;
  // Linear probe: find first free slot.
  // In practice the map is reset every frame so load factor stays low.
  u32 probe = 0;
  while (s_texmap[idx].key != TEXMAP_EMPTY && probe < TEXMAP_SIZE)
  {
    idx = (idx + 1u) & TEXMAP_MASK;
    probe++;
  }
  // If map is somehow full (shouldn't happen with 512 slots per frame)
  // just silently drop the insert; bump_find will return nullptr and
  // the texture will be re-decoded — correct, just not cached this call.
  if (probe < TEXMAP_SIZE)
  {
    s_texmap[idx].key         = tex_addr;
    s_texmap[idx].bump_offset = bump_off;
  }
}

// O(1) replacement for the old O(n) bump_find linear scan.
static INLINE TextureCacheDesc* hash_map_find(u32 orig_tex_addr, u32 **pixel_out)
{
  u32 desc_sz = (sizeof(TextureCacheDesc) + 31) & ~31u;
  u32 idx     = texmap_hash(orig_tex_addr) & TEXMAP_MASK;

  u32 probe = 0;
  while (probe < TEXMAP_SIZE)
  {
    u32 k = s_texmap[idx].key;
    if (k == TEXMAP_EMPTY)
      return nullptr;  // empty slot → key not present
    if (k == orig_tex_addr)
    {
      u32 off = s_texmap[idx].bump_offset;
      *pixel_out = (u32*)&vram_buffer[off + desc_sz];
      return (TextureCacheDesc*)&vram_buffer[off];
    }
    idx = (idx + 1u) & TEXMAP_MASK;
    probe++;
  }
  return nullptr;  // full table, not found (should never happen)
}

static TextureCacheDesc* bump_alloc(u32 pixel_bytes, u32 **pixel_out)
{
  u32 desc_sz   = (sizeof(TextureCacheDesc) + 31) & ~31u;
  u32 pixel_sz  = (pixel_bytes + 31) & ~31u;
  u32 total     = desc_sz + pixel_sz;
  if (s_bump_offset + total > BUMP_TOTAL) s_bump_offset = 0;
  u32 alloc_off            = s_bump_offset;   // capture before advancing
  TextureCacheDesc *d      = (TextureCacheDesc*)&vram_buffer[alloc_off];
  *pixel_out               = (u32*)&vram_buffer[alloc_off + desc_sz];
  memset(d, 0, desc_sz);
  d->slot_size             = total;
  s_bump_offset           += total;
  return d;
}

// ── CACHE_FAST / CACHE_NORMAL: persistent bump arena + hash map ───────────────
//
// Fixes the "puzzled" texture corruption from the old skimp_slot scheme (decoded
// size could overrun into the next address's slot) by giving every texture an
// allocation sized to what it actually decodes to — the same allocator shape
// CACHE_QUALITY uses. Unlike CACHE_QUALITY's arena/map, this one is NEVER cleared
// on a per-frame basis (tex_frame_reset() only touches s_bump_offset/s_texmap
// above), so a static texture still skips re-decoding on every later frame —
// that cross-frame skip is what makes CACHE_FAST/CACHE_NORMAL fast. Reuses the
// same 16 MB vram_buffer budget as everything else; only one cache preset is
// ever active at a time, so there is no real sharing conflict, just a 14 MB
// sub-budget like CACHE_QUALITY's BUMP_TOTAL.
//
// Freshness is NOT implied by "found in the map" the way it is for CACHE_QUALITY
// (which redecodes every texture every frame): the caller still runs the usual
// CACHE_FAST/CACHE_NORMAL sentinel/shape-key (or VQ fingerprint) check against
// whatever this map returns before trusting it.
// Texture-cache instrumentation counters. Declared up here because
// fast_bump_alloc() below bumps the wrap counter; they are read and printed
// once a second by tex_frame_reset(). The two headline counts (binds/decodes)
// are always incremented because the in-game INFO/STATUS page shows the cache
// hit percentage; every other breakdown counter is gated behind DEBUG_MESSAGE()
// at its increment site. g_texc_wraps_frame also drives the always-on
// s_plus_arena_ok give-up valve below.
static u32 g_texc_binds   = 0;
static u32 g_texc_decodes = 0;
static u32 g_texc_frames  = 0;
// Why each decode happened, so a single log line says where the work is going.
static u32 g_texc_m_stride = 0; // dynamic stride surface, contents changed
static u32 g_texc_m_new    = 0; // slot is not holding this address (first use / evicted)
static u32 g_texc_m_sent   = 0; // sentinel gone: the game overwrote the texture
static u32 g_texc_m_shape  = 0; // shape_key or VQ fingerprint mismatch
static u32 g_texc_m_dirty  = 0; // NORMAL_PLUS: a VRAM page under the texture was written
static u32 g_texc_stale    = 0; // NORMAL_PLUS audit: a HIT whose source had changed anyway
static u32 g_texc_wraps    = 0; // persistent arena filled and discarded every entry
static u32 g_texc_mapfull  = 0; // 2048-slot map full: texture cannot be cached at all
static u32 g_texc_arena    = 0; // PLUS binds that did not fit their skimp slot
// ...and which formats those were, so the fix aims at the right one.
static u32 g_texc_a_vq     = 0; // VQ: 2 bits/texel source -> 16 bits decoded
static u32 g_texc_a_pal    = 0; // CI4/CI8 decoded to 16bpp (the OPTIMIZED presets)
static u32 g_texc_a_oth    = 0; // anything else
static u32 g_texc_wraps_frame = 0; // arena wraps inside the current frame — NOT
                                   // DEBUG_MESSAGE()-gated, see comment above
static u32 g_texc_allocs   = 0; // arena allocations, i.e. distinct slots handed out
static u32 g_texc_alloc_kb = 0; // KB handed out — tells us how big the arena must be
static u32 g_texc_cached_pct = 0; // last once-a-second hit percentage (INFO/STATUS)
extern "C" int get_texc_cached_pct(void) { return (int)g_texc_cached_pct; }
static u32 s_plus_wrap_frames = 0; // consecutive frames in which the arena wrapped
static u32 g_texc_wrapskip = 0;    // TEX_WRAP_GUARD: allocations sent to the skimp
                                   // slot rather than overwrite a live arena byte
static u32 g_texc_drains   = 0;    // TEX_WRAP_GUARD: mid-frame GP drains taken so
                                   // that a wrap could recycle the arena safely

// TEX_WRAP_GUARD bookkeeping: at most one mid-frame GP drain per frame. A second
// exhaustion inside the same frame means the arena cannot hold one frame's
// working set at all, and draining once per texture from there would stall the
// pipe on every decode.
static bool s_fast_drained_frame = false;

// Returned in *alloc_off_out when the guard refused the allocation and handed
// back an address-derived skimp slot instead: that is not an arena offset, so it
// must never be written into s_fastmap.
#define FAST_ALLOC_SKIMP 0xFFFFFFFFu

static const u32 FAST_BUMP_TOTAL = 14u * 1024u * 1024u; // 14 MB, mirrors BUMP_TOTAL

// Which block the persistent bump arena lives in. FAST/NORMAL use the front of
// vram_buffer, as they always have. PLUS cannot: skimp_slot() spreads DC
// addresses across the whole 16 MB (tex_addr * 2 over 8 MB of VRAM), so an
// arena carved out of the same buffer both overwrites slots and shrinks the
// address range the scheme depends on. PLUS uses its own MEM2 block instead.
static INLINE u8* tex_arena_base()
{
  return (CACHE_VERY_FAST_PLUS() && plus_tex_arena) ? plus_tex_arena : vram_buffer;
}
static INLINE u32 tex_arena_limit()
{
  return (CACHE_VERY_FAST_PLUS() && plus_tex_arena) ? plus_tex_arena_size
                                                    : FAST_BUMP_TOTAL;
}

// Cleared for the rest of the session if the arena turns out too small to hold
// the scene (it wrapped again and again, re-decoding everything each time).
// Thrashing it is strictly worse than accepting VERY_FAST's slot overrun, so
// PLUS stops routing to it and behaves like VERY_FAST from then on.
static bool s_plus_arena_ok = true;

static u32 s_fast_bump_offset = 0;

#define FASTMAP_SIZE  2048u // power-of-two; larger than TEXMAP_SIZE since this map
#define FASTMAP_MASK  (FASTMAP_SIZE - 1u) // persists across many frames instead of one
#define FASTMAP_EMPTY 0xFFFFFFFFu

static TexMapSlot s_fastmap[FASTMAP_SIZE]; // ~16 KB, lives in BSS

static void fast_cache_reset()
{
  s_fast_bump_offset   = 0;
  s_fast_drained_frame = false;
  memset(s_fastmap, 0xFF, sizeof(s_fastmap));
}

// Single linear probe that returns either the slot already holding tex_addr
// (*found = true) or the first free slot where it could be inserted
// (*found = false) — standard open-addressing lookup-or-insertion-point.
static INLINE u32 fast_map_locate(u32 tex_addr, bool *found)
{
  u32 idx = texmap_hash(tex_addr) & FASTMAP_MASK;
  u32 probe = 0;
  while (probe < FASTMAP_SIZE)
  {
    u32 k = s_fastmap[idx].key;
    if (k == tex_addr)      { *found = true;  return idx; }
    if (k == FASTMAP_EMPTY) { *found = false; return idx; }
    idx = (idx + 1u) & FASTMAP_MASK;
    probe++;
  }
  *found = false;
  if (DEBUG_MESSAGE()) g_texc_mapfull++;
  return FASTMAP_SIZE; // table completely full (shouldn't happen at 2048 slots)
}

// Allocates `pixel_bytes` worth of room (descriptor+pixels), sized exactly like
// CACHE_QUALITY's bump_alloc. Wraps (discarding every existing entry) if it
// doesn't fit — rare with a 14 MB budget reused across many frames of texture
// churn, and safe: a wrap means every previously handed-out offset may now be
// overwritten, so every old map entry must be dropped, not just the new one.
static TextureCacheDesc* fast_bump_alloc(u32 pixel_bytes, u32 **pixel_out,
                                         u32 *alloc_off_out, u32 tex_addr)
{
  u32 desc_sz  = (sizeof(TextureCacheDesc) + 31) & ~31u;
  u32 pixel_sz = (pixel_bytes + 31) & ~31u;
  u32 total    = desc_sz + pixel_sz;
  u8 *abase = tex_arena_base(); // FAST/NORMAL: vram_buffer. PLUS: its own block.

  if (s_fast_bump_offset + total > tex_arena_limit())
  {
    if (TEX_WRAP_GUARD())
    {
      // Why the legacy reset below is unsafe mid-frame:
      //
      // The arena is persistent, and wrapping is how it recycles. But the FIFO
      // streams: while the CPU decodes the texture for one strip, the GP is
      // still rasterizing strips handed to it earlier in this same walk. Every
      // byte those earlier strips sample is live, and resetting the offset to 0
      // decodes straight over the bottom of the arena while they are read.
      //
      // That is not theoretical: a 3328 KB PLUS arena (2026-09-13) wrapped
      // mid-frame in Jet Set Radio under tex_cache=very_fast+ / vq_cmpr=on and
      // corrupted its textures. s_plus_arena_ok only gives up after 8 wrapping
      // frames, so wraps 1-7 corrupt first.
      //
      // The bottom of the arena is the worst possible place to assume is free.
      // Entries allocated on earlier frames live there, and a cache HIT binds
      // one without re-decoding it, so those old bytes carry nearly every bind
      // in the frame - Jet Set Radio measures ~20000 binds/s against ~25
      // decodes/s. An earlier-frame entry is not idle just because the frame it
      // was decoded on has ended; it is idle when the GP says so.
      //
      // So ask the GP. Draining here makes every byte handed out so far provably
      // dead and the wrap provably safe, and costs one pipeline stall at a rate
      // the [TEXC] line measures in wraps per SECOND, not per frame.
      if (!s_fast_drained_frame)
      {
        fp_GX_DrawDone(); // GP is finished with every texture bound so far
        s_fast_drained_frame = true;
        if (DEBUG_MESSAGE()) g_texc_drains++;
      }
      else
      {
        // Second exhaustion in one frame: the working set does not fit the arena
        // at all, and draining per texture from here would stall the pipe on
        // every decode. Hand back the address-derived skimp slot instead -
        // CACHE_VERY_FAST's behaviour - and let s_plus_arena_ok retire the arena
        // if the scene keeps this up.
        if (DEBUG_MESSAGE()) g_texc_wrapskip++;
        TextureCacheDesc *d = skimp_slot(tex_addr);
        *pixel_out     = (u32*)&d[1];
        *alloc_off_out = FAST_ALLOC_SKIMP;
        // Deliberately NOT memset: skimp slots are address-derived and
        // persistent, so one that already holds this texture stays a cache hit,
        // exactly as under CACHE_VERY_FAST. The caller's validity check decides.
        return d;
      }
    }
    s_fast_bump_offset = 0;
    memset(s_fastmap, 0xFF, sizeof(s_fastmap));
    if (DEBUG_MESSAGE()) g_texc_wraps++;
    g_texc_wraps_frame++; // feeds s_plus_arena_ok — always on, see declaration
    FP_BUMP(n_wrap);      // FRAME_PROF: a wrap re-decodes the whole working set
  }
  if (DEBUG_MESSAGE())
  {
    g_texc_allocs++;
    g_texc_alloc_kb += total >> 10;
  }
  u32 alloc_off       = s_fast_bump_offset;
  TextureCacheDesc *d = (TextureCacheDesc*)&abase[alloc_off];
  *pixel_out          = (u32*)&abase[alloc_off + desc_sz];
  memset(d, 0, desc_sz);
  d->slot_size        = total;
  s_fast_bump_offset += total;
  *alloc_off_out       = alloc_off;
  return d;
}

// ── Unified cache interface ───────────────────────────────────────────────────
static void tex_cache_init()
{
  s_bump_offset = 0;
  hash_map_reset();
  fast_cache_reset();
}

// CACHE_FAST/CACHE_NORMAL shape_key helper: for index-only GX formats (CI4/CI8 via the
// Fast/Normal presets), the decoded buffer holds palette *indices*, not
// colors — PalSelect only picks which bank the separately-managed TLUT
// samples (see the palette setup block above), so most of it must NOT be
// part of the shape key. Otherwise the same texture redrawn with a
// different PalSelect (e.g. one glyph atlas recolored per character) is
// wrongly treated as a different texture and the whole buffer gets
// redecoded on every single draw, even within the same frame.
//
// BUT: union TCW's PAL.PalSelect (bits 21-26) overlaps the exact same bits
// as NO_PAL.StrideSel/Reserved/ScanOrder (see ta_structs.h) — PalSelect's
// top bit (bit 26, weight 32) IS the ScanOrder bit the decode switch reads
// via mod->tcw.NO_PAL.ScanOrder to choose twiddled vs linear decoding.
// Dropping that bit too would let a PalSelect change that crosses the
// 0-31/32-63 boundary reuse an index buffer decoded under the *other*
// scan-order interpretation — scrambled output. So only bits 21-25 (the
// bank-within-half selector, which doesn't affect decode shape) are
// dropped; bit 26 stays in the key.
//
// JOJO_FIX()-gated: this masking is what lets a glyph atlas recolored per
// character hit the cache instead of redecoding every draw (Jojo's Bizarre
// Adventure). Off by default — every other game keeps the plain shape_key
// (full PalSelect included) it always had.
static INLINE u32 tex_shape_key(PolyParam *mod, u32 pixel_fmt)
{
  u32 key = (mod->tcw.full & ~0x1FFFFFu) ^ (mod->tsp.full & 0x3Fu);
  if (!JOJO_FIX()) return key;
  bool index_only = (pixel_fmt == 5) ? (TEXTURE_4BPP_CI4_FAST() || TEXTURE_4BPP_CI4())
                  : (pixel_fmt == 6) ? (TEXTURE_8BPP_CI8_FAST() || TEXTURE_8BPP_CI8())
                  : false;
  if (index_only) key &= ~(0x3Fu << 21); // drop all PalSelect bits 21-26: palette decode never reads ScanOrder (bit 26 is PalSelect bit 5, not a real ScanOrder flag)
  // old : if (index_only) key &= ~(0x1Fu << 21); // drop PalSelect bits 21-25 only, keep bit 26 (ScanOrder)
  return key;
}

// CACHE_VERY_FAST_PLUS change 2 (v3): content fingerprint for a stride-selected
// scan-order surface. VERY_FAST and QUALITY refuse to cache these at all, since
// they are the dynamically redrawn 2D/menu surfaces and no shape_key can notice
// that the game repainted one. Refusing to cache is correct but expensive: each
// draw re-decodes pitch*h texels. Instead, hash 8 words spread across the source
// span the decoder will actually read (pitch px wide, 16bpp) and re-decode only
// when that changes -- ~8 VRAM reads against a full surface conversion. Static
// menu art then caches; genuinely animated art still re-decodes, as it must.
//
// See stride_fp_pitch() below for the `pitch` argument.

// The real per-row SOURCE pitch, in texels, of a scan-order (planar) texture.
//
// TCW.StrideSel means the rows of this surface are packed at the pitch the game
// programmed into TEXT_CONTROL[4:0] - in units of 32 texels - instead of at the
// declared power-of-two width. The polygon still samples a declared w x h
// region: every UV in the strip is relative to THAT, so the stride is a source
// pitch and must never be written back into w. Doing so is what made the old
// blind "w = 512" tear an FMV frame into repeating slices.
//
// Returns w unchanged for any texture this rule does not apply to, so callers
// can use it unconditionally. Only reached under STRIDE_TEXCTL(); the other
// yuv_stride modes keep the legacy 512 guess verbatim.
//
// `base`/`h` are only for the bounds guard: a pitch WIDER than the sampled
// width is legal (the polygon is a window into a wider surface) but makes the
// decoder walk (h-1)*sr + w texels from base, which can be more than the
// surface actually holds. vram is exactly VRAM_SIZE with no slack behind it, so
// a pitch that would read off the end falls back to the declared width - a
// sheared texture beats an out-of-bounds read on real hardware.
static INLINE u32 stride_src_pitch(const PolyParam *mod, u32 w, u32 h, u32 base)
{
  // StrideSel only exists on a non-palettised TCW, and the stride rule only
  // applies to non-twiddled (scan-order) surfaces - it is meaningless for a
  // twiddled one, whose rows are not linear in the first place.
  if (!(mod->tcw.NO_PAL.StrideSel && mod->tcw.NO_PAL.ScanOrder))
    return w;
  u32 sr = (TEXT_CONTROL & 31) * 32;
  // 0 = the game never programmed the register. The declared width is the only
  // honest answer then; a 0 pitch would collapse every row onto row 0.
  if (!sr)
    return w;
  if (sr > w)
  {
    u64 span = ((u64)(h - 1) * sr + w) * 2u;   // 16bpp
    if ((u64)base + span > (u64)VRAM_SIZE)
      return w;
  }
  return sr;
}

// The pitch stride_fingerprint() must probe with: whatever norm_text() will
// actually decode this surface at under the current mode, so the probes track
// the bytes the decoder reads and nothing else - 512 under the legacy modes,
// the real stride_src_pitch() under STRIDE_TEXCTL(). Get this wrong and the
// probes drift off the surface onto bytes the decoder never looks at, which
// makes the cache re-decode on unrelated changes (or miss real ones).
static INLINE u32 stride_fp_pitch(const PolyParam *mod, u32 w, u32 h, u32 base)
{
  return STRIDE_TEXCTL() ? stride_src_pitch(mod, w, h, base) : 512u;
}

static INLINE u32 stride_fingerprint(u32 base, u32 h, u32 pitch)
{
  u32 span = pitch * h * 2u;     // bytes norm_text() reads for this surface
  u32 step = span >> 3;          // 8 evenly spaced probes
  u32 fp   = span;
  for (u32 i = 0; i < 8u; i++)
  {
    u32 off = (base + step * i) & (VRAM_MASK & ~3u);
    fp = fp * 31u + *(u32*)&params.vram[off];
  }
  return fp;
}

// CACHE_VERY_FAST_PLUS hit-rate diagnostic. Two u32 increments on the texture
// path (unconditional, so no preset getter call in the hot loop) and one line
// per second in /ndclog.txt — but ONLY while that experimental preset is
// selected, so nothing else in the build gets noisier. Reading it: a low
// cached% means the cache is still missing and re-decoding, so the cost is in
// texture conversion; a high cached% with bad FPS means the decode path is
// fine and the time is going somewhere else entirely.

static int s_last_cache_preset = -1;
static int s_last_fmv_format   = -1;
static int s_last_graphism     = -1;

static void p4_render_tick(); // [P4] palette-texture census window, defined above SetTextureParams()

static void tex_frame_reset()
{
  // The cache preset can change from the in-game menu. Every offset already in
  // s_fastmap was handed out by the previous preset's allocator, and PLUS uses
  // a different region of vram_buffer than FAST/NORMAL do, so carrying them
  // over would decode straight into another preset's memory.
  {
    int cp = get_texture_cache_preset();
    if (cp != s_last_cache_preset)
    {
      s_last_cache_preset = cp; fast_cache_reset();
      s_plus_arena_ok = true; s_plus_wrap_frames = 0;
    }
  }
  // Same story for fmv_format. It decides whether a YUV422 slot holds RGB
  // pixels or a raw I8+IA8 plane pair (fmv_format=tev), and the bind path
  // reads the CURRENT preset rather than anything stored per slot, so a slot
  // decoded under the old value would be reinterpreted as the new one and
  // draw garbage until the game happened to rewrite that VRAM. Only YUV
  // textures actually change meaning, but the cache has no per-format index,
  // so drop it wholesale — this fires once, on the frame the menu closes.
  {
    int ff = get_fmv_format_preset();
    if (ff != s_last_fmv_format)
    {
      s_last_fmv_format = ff;
      fast_cache_reset();
    }
  }
  // GRAPHICS (LOW/NORMAL) is the texture filter, which GX_InitTexObjLOD() bakes
  // into each texture object when it is decoded -- not on every bind. Changing
  // it from the in-game menu therefore needs ApplyGraphismPreset() to refresh
  // min_filt/mag_filt AND a cache drop, so already-decoded textures are rebuilt
  // with the new filter instead of keeping the old one forever. Fires once, on
  // the frame the value changes; every other video preset re-applies it at init.
  {
    int gp = get_graphism_preset();
    if (gp != s_last_graphism)
    {
      s_last_graphism = gp;
      ApplyGraphismPreset();
      fast_cache_reset();
    }
  }
  // Deciding whether the overflow arena is worth keeping. A scene load wraps it
  // a few times while the new working set streams in — that is a burst, and
  // tripping on it (as an earlier version did, at >=2 wraps in one frame) threw
  // away the arena on every race start for no reason. Real thrash is a working
  // set that does not fit, and it looks different: it wraps frame after frame
  // after frame. Give up on that, and on a single frame that wraps the whole
  // arena many times over, but ride out a burst.
  if (g_texc_wraps_frame) s_plus_wrap_frames++;
  else                    s_plus_wrap_frames = 0;
  if (s_plus_wrap_frames >= 8 || g_texc_wraps_frame >= 8) s_plus_arena_ok = false;
  g_texc_wraps_frame = 0;

  // TEX_WRAP_GUARD(): a new frame starts here, so the one mid-frame GP drain a
  // wrap is allowed to spend is available again. (This does NOT reset the arena
  // - it is persistent across frames by design.)
  s_fast_drained_frame = false;

  p4_render_tick();   // [P4] window report + per-render re-decode table reset

  bump_reset();       // reset arena for new frame
  hash_map_reset();   // clear hash map — O(4 KB memset), fast on PPC
  // params.vram sentinels survive across frames.

  // Texture-cache report, once a second, for whichever preset is active. The
  // binds/decodes headline pair always runs so INFO/STATUS has a live figure;
  // the detailed breakdown counters are DEBUG_MESSAGE()-gated at their
  // increment sites, and only the printf itself is gated here.
  if (++g_texc_frames >= 60)
  {
    u32 cached_pct = g_texc_binds ? (100u * (g_texc_binds - g_texc_decodes)) / g_texc_binds : 0u;
    g_texc_cached_pct = cached_pct;
    if (DEBUG_MESSAGE())
    {
      printf("[TEXC] p%d %uf binds=%u dec=%u (%u%% cached, %u/frame) miss: stride=%u new=%u sent=%u shape=%u dirty=%u | stale=%u wraps=%u mapfull=%u arena=%u(vq=%u pal=%u oth=%u) allocs=%u allocKB=%u plusarena=%u wrapskip=%u drains=%u\n",
             get_texture_cache_preset(), g_texc_frames, g_texc_binds, g_texc_decodes,
             cached_pct, g_texc_decodes / g_texc_frames,
             g_texc_m_stride, g_texc_m_new, g_texc_m_sent, g_texc_m_shape, g_texc_m_dirty,
             g_texc_stale, g_texc_wraps, g_texc_mapfull, g_texc_arena,
             g_texc_a_vq, g_texc_a_pal, g_texc_a_oth,
             g_texc_allocs, g_texc_alloc_kb, s_plus_arena_ok ? 1u : 0u, g_texc_wrapskip,
             g_texc_drains);
      fflush(stdout); // log is freopen'd to SD; without this the tail is lost
    }
    g_texc_frames = g_texc_binds = g_texc_decodes = 0;
    g_texc_m_stride = g_texc_m_new = g_texc_m_sent = g_texc_m_shape = 0;
    g_texc_m_dirty = g_texc_stale = 0;
    g_texc_wraps = g_texc_mapfull = g_texc_arena = g_texc_wrapskip = g_texc_drains = 0;
    g_texc_a_vq = g_texc_a_pal = g_texc_a_oth = 0;
    g_texc_allocs = g_texc_alloc_kb = 0;
  }
}


// VBlank() is defined after PresentFramebuffer()/ShouldSkipFrame() below, so it
// can present the VRAM framebuffer on vblanks where no PVR render occurred.

// Static arrays for vertex data to avoid frequent heap allocations.
// Limited by the Wii's MEM1/MEM2 availability.
Vertex ALIGN16 vertices[42*1024]; // Wii memory limit
VertexList ALIGN16 lists[8*1024];
PolyParam ALIGN16 listModes[8*1024];
// Per-param user tile clip, parallel to listModes (same index). Kept OUT of
// PolyParam so the hot 16-byte param struct stays cache-aligned in the TA
// decode and draw loops. Written at decode time and read at draw time only
// when SPLIT_SCREEN() is on (g_split_screen_cached) — zero cost otherwise.
u32 listTileClip[8*1024]; // 32KB BSS

Vertex *curVTX = vertices;
VertexList *curLST = lists;
VertexList *TransLST = 0;
// Punch-through list boundary, plus the vertex/param cursors captured when the
// TR and PT lists start: lists/vertices/listModes are parallel streams that
// can only be walked from a known cursor, and PUNCH_THROUGH_FIX() draws the PT
// range out of submission order (OP → PT → TR).
VertexList *PTLST = 0;
Vertex *TransVTX = 0;
PolyParam *TransMod = 0;
Vertex *PT_VTX = 0;
PolyParam *PT_Mod = 0;
// LIST_ORDER(): same bookkeeping for the OPAQUE list. Only ever consulted when
// the game opened the opaque list AFTER the translucent one — real PVR renders
// OP -> PT -> TR per tile whatever order the TA received the lists in, while
// this renderer's flat buffer is walked in submission order. See the macro doc.
VertexList *OpaqueLST = 0;
Vertex *OpaqueVTX = 0;
PolyParam *OpaqueMod = 0;
PolyParam *curMod = listModes;
bool global_regd;

// ── TA_ARENA_FIX() state (see the macro doc at the top of the file) ──────────
// Arena capacities, in elements.
#define TA_VTX_N ((s32)(sizeof(vertices)  / sizeof(vertices[0])))
#define TA_LST_N ((s32)(sizeof(lists)     / sizeof(lists[0])))
#define TA_MOD_N ((s32)(sizeof(listModes) / sizeof(listModes[0])))
// Longest open strip reset_vtx_state() moves to the fresh arena start. Real
// strips are a few dozen vertices; anything longer just restarts there.
#define TA_CARRY_MAX 4096
// Highest address a vertex write may START at: the arena's last 4 slots are a
// sink (a sprite writes curVTX[0..3]). 0xFFFFFFFF = preset off, never fires.
// Refreshed in reset_vtx_state() like the other cached preset flags, so the
// per-vertex check is one load and one compare, no preset call.
u32  g_ta_vtx_stop     = 0xFFFFFFFFu;
bool g_ta_arena_cached = false;
// An arena filled up: every strip is dropped (its vertices reclaimed) until
// the arena resets -- at the render, or at the next polygon header past the
// 38K vertex cap. Only ever set while the preset is on.
bool g_ta_full = false;
// A strip is open in the TA decoder (StartPolyStrip seen, EndPolyStrip not
// yet). Kept unconditionally (two byte stores per strip); only read by
// reset_vtx_state() under the preset.
bool g_ta_strip_open = false;

// ── TA_CTX_FIX() state (see the macro doc at the top of the file) ────────────
// Where the list a TA_LIST_INIT started sits in the buffer, and everything
// DoRender() needs to render the data BEFORE it on its own. Taken at every
// TA_LIST_INIT that finds strips already in the buffer; dropped by every
// reset_vtx_state() (the buffer it points into is gone).
struct TaCtxMark
{
  bool        valid;
  u32         inits;     // TA_LIST_INITs since the buffer last reset
  VertexList *lst;       // first strip / vertex / header of the new list
  Vertex     *vtx;
  PolyParam  *mod;
  VertexList *trans_lst, *pt_lst, *op_lst;   // older data's list boundaries
  Vertex     *trans_vtx, *pt_vtx, *op_vtx;
  PolyParam  *trans_mod, *pt_mod, *op_mod;
  float       zmin, zmax;                    // older data's depth range
};
static TaCtxMark g_ta_mark;
static u32  g_ta_build_ctx = 0;        // TA_ISP_BASE & 0xF00000 at the last TA_LIST_INIT
static u32  g_ta_reset_seq = 0;        // bumped by every reset_vtx_state()
static bool s_ta_ctx_rendering = false; // StartRender() is rendering the older data only

// ── RTT_CARRY_OVERLAY() state ────────────────────────────────────────────────
// When a bit-24 render is dropped in carry mode, StartRender() snapshots that
// pass here and moves the frame origin past it. DoRender() then builds the
// display frame's segments from carry_frame_* instead of the buffer origin, and
// appends one extra segment for [lists .. carry_lst_end) drawn as an overlay.
// carry_lst_end == 0 means "nothing carried", the normal case.
VertexList *carry_lst_end   = 0; // one past the last carried strip
VertexList *carry_trans_lst = 0; // carried pass's own TR boundary (0 = none)
// The clip WINDOW the carried pass was rendering into, in DC screen pixels,
// from its FB_X_CLIP / FB_Y_CLIP. The pass submits ordinary full-screen-space
// geometry and relies on this window to confine it (Silent Scope's scope pass:
// window 0..255 x 0..255, geometry spanning x=-390..24188), so replaying it
// without the window splatters the zoomed view over the whole screen.
// carry_clip_w == 0 means the pass declared no usable window -> draw unclipped.
// RTT_KEEP_LIST(): where the RTT render stopped walking the shared list, plus a
// per-frame cache of the preset (glob_param_bdc needs it to decide whether to
// store listTileClip[], which is what splits the list — see the macro doc).
VertexList *rtt_lst_end = 0;
bool g_rtt_keep_cached = false;
bool g_scene_log_cached = false; // SCENE_LOG(), refreshed once per frame
// [SCN] MODVOL: modifier volumes the TA decoder received (and dropped) since the
// last render, [0] = opaque list, [1] = translucent list. Log only.
static u32 g_scn_mv_hdr[2] = { 0, 0 };
static u32 g_scn_mv_tri    = 0;
// [2D] counters kept by VBlank(), only while SCENE LOG is on: VRAM pictures
// presented, and pictures VBL_FB_FIX() refused although the game had overwritten
// the marker (i.e. it drew into the framebuffer itself after a 3D frame).
static u32 g_scn_vfb       = 0;
static u32 g_scn_vfb_gated = 0;

u32 carry_clip_x = 0, carry_clip_y = 0;
u32 carry_clip_w = 0, carry_clip_h = 0;
VertexList *carry_frame_lst = lists;      // display frame's first strip
Vertex     *carry_frame_vtx = vertices;   //  "        "     first vertex
PolyParam  *carry_frame_mod = listModes;  //  "        "     first param

// PVR User Tile Clip state, latched from the TA stream (VertexDecoder::
// SetTileClip / TileClipMode) and captured into listTileClip[] by
// glob_param_bdc. The rect persists until the game sends a new User Tile Clip
// control parameter; the mode is only updated by global params with
// Group_En=1, like real hardware. Splitscreen games (Daytona USA multiplayer)
// draw BOTH players' viewports in one render pass and rely on inside-clipping
// to confine each camera to its half of the screen.
// ta_tileclip holds the packed effective clip (mode<<30 | xmin<<24 | ymin<<16
// | xmax<<8 | ymax, rect in 32px tile units, max inclusive) — recombined only
// in the rare latch calls, so glob_param_bdc just copies one u32.
u32 ta_tileclip_rect = 0; // rect bits of ta_tileclip
u32 ta_tileclip = 0;      // packed mode<<30 | rect
float vtx_min_Z;
float vtx_max_Z;

// Scratch face color for the polygon currently being decoded, used by
// Intensity (Col_Type==2) Gouraud shading: AppendPolyParam1/2B/4B set this
// from the TA stream, and AppendPolyVertex2/7/8/10/13A/14A consume it
// immediately while building each vertex's color, before the next polygon
// header overwrites it. Transient decode-time state only — NOT persisted
// per-entry in listModes[], which is replayed later at draw time and is
// already near the Wii's memory budget (see "Wii memory limit" above).
float curFaceColorR = 1.0f, curFaceColorG = 1.0f, curFaceColorB = 1.0f, curFaceColorA = 1.0f;

// Scratch face OFFSET color (specular), same lifetime rules as curFaceColor*:
// set by AppendPolyParam2B (the only intensity header type carrying one) and
// consumed by OFFS_INTESITY() while decoding that polygon's vertices.
float curFaceOffsR = 0.0f, curFaceOffsG = 0.0f, curFaceOffsB = 0.0f;

// 0xFFFFFFFF while the polygon being decoded has PCW.Offset set AND
// OFFSET_COLOR_FIX() is on, else 0. Lets the vertex handlers keep/drop the
// offset color with a mask (the TA vertex structs always reserve the field,
// but its content is garbage when PCW.Offset is 0).
u32 curPolyOffsMask = 0;

// Per-polygon offset color for sprites (they carry it in the header, not per
// vertex). Already ABGR-converted and masked by curPolyOffsMask.
u32 curSpriteSpc = 0;
// SPRITE_COLOR(): the sprite header's Base Colour, shared by all 4 corners.
// 0xFFFFFFFF (white = no tint under MODULATE) when the preset is off, which
// is exactly what the code hardcoded before the preset existed.
u32 curSpriteCol = 0xFFFFFFFF;
bool g_sprite_color_cached = false;

// Cached once per frame in reset_vtx_state() instead of calling
// VERTEX_COLOR() (an uncached extern getter) on every Intensity vertex —
// the preset can't change mid-frame anyway.
bool g_vertex_color_cached = false;
bool g_offset_color_fix_cached = false; // same idea, for OFFSET_COLOR_FIX()
bool g_float_color_fix_cached  = false; // same idea, for FLOAT_COLOR_FIX()
static bool s_flcol_used_logged = false; // [flcol] one-shot lines, see FLCOL()
static bool s_flcol_neg_logged  = false;
bool g_fog_cached              = false; // same idea, for FOG(): makes the TA
                                        // decoder keep a polygon's offset-colour
                                        // ALPHA (the per-vertex fog coefficient)
                                        // even when the offset colour itself is
                                        // being dropped
bool g_split_screen_cached     = false; // same idea, for SPLIT_SCREEN(): gates
                                        // the listTileClip[] store per param
bool g_fixed_depth_cached      = false; // same idea, for FIXED_DEPTH_*(): skips
                                        // the per-vertex min/max W tracking
bool  g_legacy_depth_cached    = false; // same idea, for LEGACY_DEPTH()
int   g_strip_dedup_cached     = 0;     // same idea, for STRIP_DEDUP()

// ── STRIP_DEDUP state (see the macro block at the top of this file) ──────────
// The TSP+TCW pair currently programmed into TEXMAP0 / TLUT0 / TEV stage 0,
// plus a validity flag. The flag, rather than a reserved sentinel key, is what
// makes this safe: anything that reprograms those units out from under the
// cache clears it, and a cleared cache costs one predictable branch.
//
// The key is maintained in EVERY mode, including 0. Two stores per textured
// strip (~100k/s in the heaviest scene measured here) is not worth gating, and
// not gating it means the census in mode 1 reports mode 2's hit rate exactly
// instead of an estimate of it -- the whole point of having a census mode.
static u32  s_texbind_tsp   = 0;
static u32  s_texbind_tcw   = 0;
static bool s_texbind_valid = false;

// Called by everything that touches TEXMAP0, TLUT0 or TEV stage 0 outside
// SetTextureParams(). Deliberately placed next to the existing
// `last_textured = -1` / `last_shad_instr = -1` resets in DoRender(): those
// mark the same event -- the stage-0 pipeline is no longer what the last strip
// left behind -- so keeping the two together is what stops this list silently
// going out of date when a new pass is added.
static INLINE void texbind_cache_invalidate() { s_texbind_valid = false; }

// ── STRIP_DEDUP census (mode 1) ─────────────────────────────────────────────
// Accumulated over one second and dumped by strip_dedup_dump(), NOT reset per
// frame: a per-frame view would be dominated by whichever frame the second
// happened to end on, and in this game the load is player-driven (how many mice
// are still loose), so single frames are not comparable to each other.
//
// `run` is the only redundancy mode 2 can exploit -- a param equal to the one
// immediately before it. The table counts how often each DISTINCT param comes
// back at all, which is the number that answers the actual question: is this
// scene one model drawn N times, or genuinely N different things?
struct StripDedupEntry { u32 tsp, tcw, strips, verts, verts_inh; };
#define STRIP_DEDUP_TABLE 24
static StripDedupEntry s_sd_tab[STRIP_DEDUP_TABLE];
static u32 s_sd_tab_n   = 0;
static u32 s_sd_frames  = 0;   // renders covered by the tallies below
static u32 s_sd_hdr     = 0;   // strips carrying a parameter header
static u32 s_sd_nohdr   = 0;   // strips continuing the previous param (already free)
static u32 s_sd_tex     = 0;   // headers that are textured (mode 2's population)
static u32 s_sd_run_tex = 0;   // of those, TSP+TCW equal to the last bind
static u32 s_sd_verts   = 0;   // vertices on header-carrying strips
static u32 s_sd_verts_d = 0;   // of those, on a run-duplicate strip
static u32 s_sd_ovf     = 0;   // distinct params that did not fit the table
static u32 s_sd_verts_all = 0;  // vertices on ALL strips, header-carrying or not
// Table index of the last header seen, so the 87% of strips that carry NO header
// can be attributed to the param they inherit. Without this the table only ever
// showed a texture's header-carrying geometry -- 6% of the frame for the mice --
// which says nothing about how much of the frame that model really is.
// 0xFFFFFFFF = no header yet this render, or the last one overflowed the table.
static u32 s_sd_last_entry = 0xFFFFFFFFu;


// ── StartRender() dispatch census ────────────────────────────────────────────
// StripCount is accumulated once per StartRender(), but the strip census above
// only counts strips DoRender() actually walks -- and in ChuChu's mouse mania
// the two disagree by ~3.9x, exactly VPS/RPS, with frameskip OFF. So render
// requests die somewhere between the two, and the TA has already decoded every
// vertex of the ones that die. One counter per exit path says which.
//
// NOT gated on any preset: this is one increment per StartRender (~35/s), which
// is far below the noise floor, and leaving it ungated means the numbers are
// always true rather than true-only-when-someone-remembered-to-turn-it-on.
enum {
  SR_RTT_RENDER = 0, // bit24 + render_to_texture: rendered into a texture
  SR_RTT_CARRY,      // bit24 + rtt_carry_overlay: geometry held for next frame
  SR_2D_AFTER_3D,    // bit24 + framebuffer_2d: present the 3D frame just drawn
  SR_2D_SKIPPED,     // bit24 + framebuffer_2d: ShouldSkipFrame ate the present
  SR_2D_BLIT,        // bit24 + framebuffer_2d: VRAM framebuffer blit
  SR_BIT24_DROPPED,  // bit24, framebuffer_2d OFF: nothing claimed it -> DROPPED
  SR_SPLIT_PARTIAL,  // split_compose: band accumulated, not presented
  SR_SPLIT_DRAW,     // split_compose: drawn into its band
  SR_SKIPPED,        // ShouldSkipFrame() on the ordinary 3D path
  SR_RENDER,         // the ordinary 3D path: DoRender + present
  SR_PATHS
};
static u32 s_sr_path[SR_PATHS];
static u32 s_sr_calls = 0;  // StartRender() entries
static u32 s_sr_vtx0  = 0;  // of those, with VtxCnt == 0 (nothing submitted)
static u32 s_sr_strips = 0; // strips submitted, to compare against the census
static const char *const s_sr_name[SR_PATHS] = {
  "rtt_render", "rtt_carry", "2d_after_3d", "2d_skipped", "2d_blit",
  "bit24_DROPPED", "split_partial", "split_draw", "skipped", "RENDER"
};

// Every path that leaves StartRender() without reaching DoRender() has thrown
// away geometry the TA already paid to decode. Printed by strip_dedup_dump().
static void render_path_dump(double f)
{
  printf("[RENDER_PATH] StartRender/f:%.2f  vtx0/f:%.2f  strips/f:%.0f  |",
         s_sr_calls / f, s_sr_vtx0 / f, s_sr_strips / f);
  for (u32 i = 0; i < SR_PATHS; i++)
    if (s_sr_path[i] || i == SR_RENDER)
      printf("  %s:%.2f", s_sr_name[i], s_sr_path[i] / f);
  printf("\n");
  for (u32 i = 0; i < SR_PATHS; i++) s_sr_path[i] = 0;
  s_sr_calls = 0; s_sr_vtx0 = 0; s_sr_strips = 0;
}
// Runs before the per-strip state block, which is why it can still see the
// PREVIOUS bind in s_texbind_* -- that is what makes its `run` figure identical
// to the hit rate mode 2 would get, rather than a separate re-derivation of it.
static void strip_dedup_census(const PolyParam *mod, s32 count)
{
  const u32 tsp = mod->tsp.full, tcw = mod->tcw.full;
  const u32 v   = count > 0 ? (u32)count : 0;
  s_sd_hdr++;
  s_sd_verts     += v;
  s_sd_verts_all += v;
  if (mod->pcw.Texture)
  {
    s_sd_tex++;
    if (s_texbind_valid && tsp == s_texbind_tsp && tcw == s_texbind_tcw)
    {
      s_sd_run_tex++;
      s_sd_verts_d += v;
    }
  }
  u32 i = 0;
  for (; i < s_sd_tab_n; i++)
    if (s_sd_tab[i].tsp == tsp && s_sd_tab[i].tcw == tcw) break;
  if (i == s_sd_tab_n)
  {
    if (s_sd_tab_n == STRIP_DEDUP_TABLE)
    {
      // No entry to hang the following header-less strips on, so drop them
      // rather than charging them to whatever was last in the table.
      s_sd_ovf++;
      s_sd_last_entry = 0xFFFFFFFFu;
      return;
    }
    s_sd_tab_n++;
    s_sd_tab[i].tsp = tsp; s_sd_tab[i].tcw = tcw;
    s_sd_tab[i].strips = 0; s_sd_tab[i].verts = 0; s_sd_tab[i].verts_inh = 0;
  }
  s_sd_tab[i].strips++;
  s_sd_tab[i].verts += v;
  s_sd_last_entry = i;
}

// A strip that carries no parameter header inherits the previous one, so its
// geometry belongs to that texture just as much as the header strip's does.
// 87% of ChuChu's strips are these, which is what turns the table from "share
// of the headers" into "share of the frame" -- the difference between the mice
// looking like 6% of mania and whatever they actually are.
static INLINE void strip_dedup_census_inherit(s32 count)
{
  const u32 v = count > 0 ? (u32)count : 0;
  s_sd_verts_all += v;
  if (s_sd_last_entry != 0xFFFFFFFFu)
    s_sd_tab[s_sd_last_entry].verts_inh += v;
}

// Called once a second from SPG.cpp's stats line, next to the other census
// dumps. No-op unless STRIP_DEDUP() is on, like all of them.
void strip_dedup_dump(double tdiff)
{
  if (!g_strip_dedup_cached || tdiff <= 0.0) { return; }
  // Dispatch census first, on its own guard: "DoRender never ran this second"
  // is precisely the case worth seeing, and the strip census below cannot
  // report it because it has no frames to divide by. Its figures are per
  // DoRender call, so StartRender/f reads 1.00 when nothing is being dropped
  // and 3.90 when three of every four render requests die before DoRender.
  if (s_sr_calls) render_path_dump(s_sd_frames ? (double)s_sd_frames : 1.0);
  if (!s_sd_frames) { return; }
  const double f = (double)s_sd_frames;
  const double run_pct = s_sd_tex ? 100.0 * s_sd_run_tex / s_sd_tex : 0.0;
  if (g_strip_dedup_cached == 2)
  {
    // Mode 2: only the skip itself is counted, so report only that.
    printf("[STRIP_DEDUP] mode:2 frames:%u  binds/f:%.0f  SKIPPED:%.0f/f (%.1f%%)\n",
           s_sd_frames, s_sd_tex / f, s_sd_run_tex / f, run_pct);
  }
  else
  {
    printf("[STRIP_DEDUP] mode:1 frames:%u  hdr/f:%.0f (nohdr/f:%.0f)  tex/f:%.0f"
           "  vt/f:%.0f  run-dup:%.1f%%  geom-dup:%.1f%%  distinct:%u%s\n",
           s_sd_frames, s_sd_hdr / f, s_sd_nohdr / f, s_sd_tex / f,
           s_sd_verts_all / f, run_pct,
           s_sd_verts ? 100.0 * s_sd_verts_d / s_sd_verts : 0.0,
           s_sd_tab_n, s_sd_ovf ? " (TABLE FULL)" : "");
    // Top params by TOTAL geometry -- the header strips plus the header-less
    // ones that inherit them, which is 87% of the frame and the only way the
    // share means anything. Selection-sorted in place: at most 24 entries, once
    // a second, and only while the census is on. If one model really does
    // dominate the frame it is the first line, and strips/f is how many copies
    // of it the game drew.
    for (u32 shown = 0; shown < 6 && shown < s_sd_tab_n; shown++)
    {
      u32 best = shown;
      for (u32 j = shown + 1; j < s_sd_tab_n; j++)
        if (s_sd_tab[j].verts + s_sd_tab[j].verts_inh >
            s_sd_tab[best].verts + s_sd_tab[best].verts_inh) best = j;
      if (best != shown)
      { StripDedupEntry t = s_sd_tab[shown]; s_sd_tab[shown] = s_sd_tab[best]; s_sd_tab[best] = t; }
      const StripDedupEntry &e = s_sd_tab[shown];
      const u32 tot = e.verts + e.verts_inh;
      TCW c; c.full = e.tcw;
      printf("[STRIP_DEDUP]   tex=%06X fmt=%u tcw=%08X tsp=%08X  hdr/f:%.0f"
             "  vt/f:%.0f (own:%.0f inh:%.0f)  %.1f%% of frame\n",
             (u32)((c.NO_PAL.TexAddr << 3) & VRAM_MASK), (u32)c.NO_PAL.PixelFmt,
             e.tcw, e.tsp, e.strips / f, tot / f, e.verts / f, e.verts_inh / f,
             s_sd_verts_all ? 100.0 * tot / s_sd_verts_all : 0.0);
    }
  }
  s_sd_tab_n = 0; s_sd_frames = 0; s_sd_hdr = 0; s_sd_nohdr = 0; s_sd_tex = 0;
  s_sd_run_tex = 0; s_sd_verts = 0; s_sd_verts_d = 0; s_sd_ovf = 0;
  s_sd_verts_all = 0; s_sd_last_entry = 0xFFFFFFFFu;
}

bool  g_tex_clamp_fix_cached   = false; // same idea, for TEX_CLAMP_FIX(): read per texture bind
bool  g_inf_vtx_cached         = false; // INF_VTX_FIX(), read once per frame
bool  g_inf_vtx_seen           = false; // vert_base() made a W = 0 (1/W = +inf) vertex this frame
u32   g_dbg_vtx_ovf            = 0;     // [OVF]/[DEPTH] debug: times glob_param_bdc hit the 38K vertex cap and wiped the frame
u32   g_dbg_z_lt4 = 0, g_dbg_z_lt5 = 0, g_dbg_z_zero = 0; // [DEPTH] debug: raw TA 1/W seen by vert_base (<1e-4, <1e-5, <=0/NaN) since the last [DEPTH] line
float g_vert_z_clamp          = 0.0001f; // vert_base 1/W floor: 0.0001 normally,
                                        // 0.001 under LEGACY_DEPTH (1bb8c27).
                                        // A per-frame global rather than a
                                        // literal so the hot macro stays one
                                        // compare, not a branch on a preset.

char fps_text[512];

struct VertexDecoder;
FifoSplitter<VertexDecoder> TileAccel;

// Native NAOMI vertex loops (wii/dc/sh4/rec_v2/wii_jit_nlloop.cpp): the JIT's
// native loop batches 32-byte vertex records and feeds them through libPvr_TaDMA
// only while the TA decoder is in the plain 32-byte polygon vertex state. That
// means TaCmd is ta_main and VerxexDataFP is one of the SZ32 ta_poly_data
// handlers; 64-byte vertex handlers, sprites and modifier volumes return 0 so
// the JIT's normal SQ path handles them one record at a time.
extern "C" int ta_native_vtx32_ready(void)
{
  typedef FifoSplitter<VertexDecoder> FS;
  if (TaCmd != FS::ta_main)
    return 0;
  TaListFP* fp = FS::VerxexDataFP;
  return fp == FS::ta_poly_data<0, SZ32>  || fp == FS::ta_poly_data<1, SZ32>  ||
         fp == FS::ta_poly_data<2, SZ32>  || fp == FS::ta_poly_data<3, SZ32>  ||
         fp == FS::ta_poly_data<4, SZ32>  || fp == FS::ta_poly_data<7, SZ32>  ||
         fp == FS::ta_poly_data<8, SZ32>  || fp == FS::ta_poly_data<9, SZ32>  ||
         fp == FS::ta_poly_data<10, SZ32> ? 1 : 0;
}

union _ISP_BACKGND_T_type
{
  struct
  {
    u32 tag_offset : 3;
    u32 tag_address : 21;
    u32 skip : 3;
    u32 shadow : 1;
    u32 cache_bypass : 1;
  };
  u32 full;
};

union _ISP_BACKGND_D_type
{
  u32 i;
  f32 f;
};

// Conversion logic to translate Dreamcast VRAM addressing (32-bit interleaved)
// into a linear 64-bit bank structure compatible with the emulator's memory map.
static INLINE u32 fast_ConvOffset32toOffset64(u32 offset32)
{
  offset32 &= VRAM_MASK;
  u32 bank = ((offset32 >> 22) & 0x1) << 2;
  u32 lower = offset32 & 0x3;
  u32 addr_shifted = (offset32 & 0x3FFFFC) << 1;
  return addr_shifted | bank | lower;
}

// Helpers to read float/int values directly from the virtualized PVR VRAM.
f32 vrf(u32 addr)
{
  return *(f32 *)&params.vram[fast_ConvOffset32toOffset64(addr)];
}

u32 vri(u32 addr)
{
  return *(u32 *)&params.vram[fast_ConvOffset32toOffset64(addr)];
}

// Converts 16-bit PVR UV coordinates to 32-bit floats.
static f32 CVT16UV(u32 uv)
{
  uv <<= 16;
  return *(f32 *)&uv;
}

// ============================================================================
// OPTIMIZED DEPTH & MAPPER HELPER FUNCTIONS
// ============================================================================

// Helper: Converts Dreamcast 1/W inverse depth to normalized GX Screen Z [0.0, 1.0]
static INLINE float TransformDCDepthToGX(float w, float near_plane, float far_plane)
{
    // Clamp W to valid bounds
    if (w < near_plane) w = near_plane;
    if (w > far_plane)  w = far_plane;

    // Linear translation from DC 1/W range into GX [0..1] range
    float z_normalized = (w - near_plane) / (far_plane - near_plane);
    return z_normalized;
}

// Global active plane definitions based on active preset
static float g_near_z = 0.1f;
static float g_far_z  = 25000.0f;

void UpdateDepthPlanes()
{
    if (FIXED_DEPTH_WIDE()) {
        g_near_z = 0.0001f;
        g_far_z  = 100000.0f;
    } else if (FIXED_DEPTH_TIGHT()) {
        g_near_z = 0.1f;
        g_far_z  = 25000.0f;
    }
}

// ============================================================================
// PVR2 FOG (see FOG() at the top of the file)
// ============================================================================

// Decoded once per render from the PVR fog registers.
static float s_fog_density  = 0.0f; // FOG_DENSITY as a plain float
static bool  s_fog_inv_w    = true; // FOG_INDEX: index the table with density/W (cached per render)
static u32   s_fog_col_ram  = 0;    // FOG_COL_RAM,  0x00RRGGBB (LUT modes)
static u32   s_fog_col_vert = 0;    // FOG_COL_VERT, 0x00RRGGBB (per-vertex mode)

// Refreshes the decoded fog registers. Called once per DoRender() when the
// preset is on; the registers are written by the game outside the render, so
// per-frame is exactly as often as they can change.
static void FogFrameSetup()
{
    // FOG_DENSITY is a tiny float: [15:8] = 8-bit mantissa, [7:0] = signed
    // 8-bit exponent, value = mantissa/128 * 2^exponent.
    const u32 den  = FOG_DENSITY;
    const u32 mant = (den >> 8) & 0xFFu;
    const s32 expo = (s32)(s8)(den & 0xFFu);

    // 2^expo without libm: build the float straight from its exponent field.
    // Denormal/overflow ends are clamped rather than encoded, so a garbage
    // register can never hand the table lookup an inf/NaN.
    const s32 be = expo + 127;
    float p2;
    if (be <= 0)        p2 = 0.0f;
    else if (be >= 255) p2 = 3.4028235e38f;
    else { union { u32 i; float f; } u2; u2.i = (u32)be << 23; p2 = u2.f; }

    s_fog_density  = (float)mant * (1.0f / 128.0f) * p2;
    s_fog_inv_w    = get_fog_index_preset() != 0;
    s_fog_col_ram  = FOG_COL_RAM  & 0x00FFFFFFu;
    s_fog_col_vert = FOG_COL_VERT & 0x00FFFFFFu;
}

// Evaluates the 128-entry PVR fog look-up table for one vertex, returning the
// fog coefficient as 0 (no fog) .. 255 (fully fogged).
//
// Hardware indexes the table by the FLOATING-POINT SHAPE of z = W*FOG_DENSITY
// clamped to [1, 256): the exponent (0..7) picks one of 8 octaves and the top
// 4 mantissa bits pick one of 16 steps inside it, so the ramp is fine near the
// fog start and coarse far away. That is why this needs no log2/pow — the
// exponent and mantissa fields ARE the index, so the whole lookup is integer
// bit work on the float's bit pattern.
//
// Each table entry packs two 8-bit values: bits [15:8] is the coefficient at
// the start of that step and bits [7:0] the coefficient at its end; the
// leftover mantissa bits interpolate between them.
//
// W here is this file's depth convention (see vtx_min_Z/vtx_max_Z): the real
// eye-space W, larger = farther.
//
// FOG_INDEX (flycastPS3 other_fix.md 4.1): the PVR -- whose per-pixel depth is
// 1/W -- indexes the table with FOG_DENSITY * (1/W), as Flycast's shader does
// (vtx_uv.z = vpos.z * FOG_DENSITY, vpos.z = 1/W). With W in hand that is
// density / W, so a FARTHER vertex gets a SMALLER index; the game's table is
// laid out for that. The legacy W * density ran the other way and, at a
// typical density, put nearly every vertex in the last entry. W = 0 (1/W =
// +inf, see INF_VTX) clamps to the last entry rather than dividing by zero.
//
// AUDIT NOTES (2026-11-12) -- fog_index is default OFF; revisit if digging here:
//  * The rule is UNPROVEN either way. ON (density/W == density * raw 1/W) rests
//    on Flycast's GLES shader + one PS3 result (Ecco). Against it: a hand-trace
//    of Flycast's DIV_POS_Z path gave density*W (never run), and Walt Disney
//    Magical Racing Tour on Dolphin needs fog=on + fog_index=OFF (ON gave a
//    hang with a looping "8-bit VRAM writes" message -- mechanism UNEXPLAINED:
//    no VRAM writes here and GX output doesn't feed the emulated CPU; re-run
//    ON twice to see if it is reproducible, could be timing / a boot race).
//  * Vertex::z (and the BG quad's z) is a true W: vert_base() does
//    W = 1 / max(TA z, g_vert_z_clamp). So density/W == density * raw 1/W.
//  * Far geometry and the BG are floored at W = 1/g_vert_z_clamp (1e4, 1e5 with
//    FAR_CLAMP): ON drives them to index 0, OFF saturates them to index 127,
//    so a sky quad gets OPPOSITE table ends under the two rules.
//  * W = 0 (1/W = +inf) -> 255.999 under ON (nearest, last entry).
//  * Cost: one fdivs per LUT-fogged vertex; re-inverting W loses a hair of
//    precision (storing raw 1/W would avoid it, not worth a Vertex change).
//
// If a Wii test shows the ramp running the wrong way WITHIN each step (banded
// or sawtooth fog rather than smooth), the two bytes of an entry are the pair
// to swap — a and b below. If the whole scene is uniformly fogged or uniformly
// clear instead, the suspect is FogFrameSetup()'s FOG_DENSITY decode, not this.
static INLINE u32 FogTableLookup(float W)
{
    float z = s_fog_inv_w ? ((W > 0.0f) ? s_fog_density / W : 255.999f)
                          : W * s_fog_density;
    // Written as !(z > 1.0f) so NaN lands in the clamp too — same reasoning as
    // vert_base()'s depth guard: every comparison against NaN is false, so a
    // "<"-shaped test would let NaN through and index the table with garbage.
    if (!(z > 1.0f))        z = 1.0f;
    else if (z > 255.999f)  z = 255.999f;

    union { float f; u32 i; } u;
    u.f = z;
    const u32 e    = ((u.i >> 23) & 0xFFu) - 127u; // 0..7 for z in [1,256)
    const u32 mant = u.i & 0x7FFFFFu;
    const u32 idx  = (e << 4) | (mant >> 19);      // octave | step -> 0..127
    const u32 frac = (mant >> 11) & 0xFFu;         // position inside the step

    const u32 ent = FOG_TABLE[idx];
    const s32 a   = (s32)((ent >> 8) & 0xFFu);     // coefficient at frac = 0
    const s32 b   = (s32)(ent & 0xFFu);            // coefficient at frac = 255
    const s32 v   = a + (((b - a) * (s32)frac) >> 8);
    return (u32)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

// Primary decoder that translates raw PVR vertex data into the 'Vertex' struct.
void decode_pvr_vertex(u32 base, u32 ptr, Vertex *cv)
{
  ISP_TSP isp;
  TSP tsp;
  TCW tcw;

  isp.full = vri(base);
  tsp.full = vri(base + 4);
  tcw.full = vri(base + 8);
  (void)tsp;
  (void)tcw; // Currently unused but may be needed later

  // Read coordinates: PVR positions are typically already transformed.
  // XYZ
  // UV
  // Base Col
  // Offset Col

  // XYZ are _allways_ there :)
  cv->x = vrf(ptr);  ptr += 4;
  cv->y = vrf(ptr);  ptr += 4;
  cv->z = vrf(ptr);  ptr += 4;

  // Handle Texture Coordinates (UVs)
  if (isp.Texture)
  { // Do texture , if any
    if (isp.UV_16b)
    {
      u32 uv = vri(ptr);
      cv->u = CVT16UV((u16)uv);
      cv->v = CVT16UV((u16)(uv >> 16));
      ptr += 4;
    }
    else
    {
      cv->u = vrf(ptr);  ptr += 4;
      cv->v = vrf(ptr);  ptr += 4;
    }
  }

  // Handle Vertex Color
  // Converted to the RGBA8 byte order (R/B swapped from the DC's native
  // ARGB8888) that the rest of the renderer uses for Vertex::col/spc — see
  // ABGR8888() and its other callers — so the background path can share the
  // same interpolation and GX_Color1u32 submission code as regular polys.
  u32 col = vri(ptr);  ptr += 4;
  cv->col = ABGR8888(col);
  cv->spc = 0;
  if (isp.Offset)
  {
    cv->spc = ABGR8888(vri(ptr));  ptr += 4;
  }
}

/*

What You Need to Verify (Potential Caveats)Coordinate Scaling Math: In the snippet, I included this math to snap HUD elements to the near plane:C++float scale = g_near_z / cv->z;
cv->x *= scale;
cv->y *= scale;
cv->z = g_near_z;
Check this: The Dreamcast Tile Accelerator (TA) usually receives pre-transformed screen-space coordinates. If your backend treats cv->x and cv->y as absolute 2D screen coordinates and bypasses the hardware perspective divide, you do not need to scale cv->x and cv->y. You would only scale them if your specific graphics backend (like the GX unit) is going to divide $X$ and $Y$ by your new $Z$ value later in the pipeline.

*/

// Updated PVR Vertex Decoder Depth Processing (seems to make a regression in MSR : Z-fighting)
/*
void decode_pvr_vertex(u32 base, u32 ptr, Vertex *cv)
{
    ISP_TSP isp;
    TSP tsp;
    TCW tcw;

    isp.full = vri(base);
    tsp.full = vri(base + 4);
    tcw.full = vri(base + 8);
    (void)tsp;
    (void)tcw;

    // Fetch coordinates
    cv->x = vrf(ptr); ptr += 4;
    cv->y = vrf(ptr); ptr += 4;
    cv->z = vrf(ptr); ptr += 4; // Raw DC 'W' coordinate

    // LEGACY_DEPTH: at 1bb8c27 this decoder did no depth work whatsoever -
    // neither the tracking below nor the margin/HUD re-park, both of which
    // came later. Skipping the whole thing is part of reproducing it.
    // (Only the background polygon reaches here, a few vertices per frame,
    // so the extra test costs nothing measurable.)
    // Track dynamic bounds if FIXED_DEPTH is OFF
    if (g_legacy_depth_cached) {
        // nothing: matches 1bb8c27
    } else if (!g_fixed_depth_cached) {
        if (cv->z < vtx_min_Z) vtx_min_Z = cv->z;
        if (cv->z > vtx_max_Z) vtx_max_Z = cv->z;
    } else {
        // Apply Margin Padding if enabled to prevent edge-case near plane clipping
        if (DEPTH_CLIP_MARGIN() && cv->z < g_near_z) {
            if (HUD_PASS() != 0) {
                // Prescale screen coords and push W directly onto the near plane
                float scale = g_near_z / cv->z;
                cv->x *= scale;
                cv->y *= scale;
                cv->z = g_near_z;
            }
        }
    }

    // Process Texture Coordinates (UVs)
    if (isp.Texture) {
        if (isp.UV_16b) {
            u32 uv = vri(ptr);
            cv->u = CVT16UV((u16)uv);
            cv->v = CVT16UV((u16)(uv >> 16));
            ptr += 4;
        } else {
            cv->u = vrf(ptr); ptr += 4;
            cv->v = vrf(ptr); ptr += 4;
        }
    }

    // Process Colors
    u32 col = vri(ptr); ptr += 4;
    cv->col = ABGR8888(col);
    cv->spc = 0;
    if (isp.Offset) {
        cv->spc = ABGR8888(vri(ptr)); ptr += 4;
    }
}
*/

// Interpolates a scalar attribute using barycentric weights that were derived
// from the 3 background vertices
static INLINE f32 bg_lerp_f32(f32 a0, f32 a1, f32 a2, f32 w0, f32 w1, f32 w2)
{
  return a0 * w0 + a1 * w1 + a2 * w2;
}

// Interpolates a packed 8/8/8/8 color component-wise (byte order doesn't
// matter as long as all 3 inputs share it — see bg_lerp_f32).
static u32 bg_lerp_color(u32 c0, u32 c1, u32 c2, f32 w0, f32 w1, f32 w2, bool force_opaque_alpha)
{
  u32 out = 0;
  for (int shift = 0; shift < 32; shift += 8)
  {
    f32 ch = ((c0 >> shift) & 0xFFu) * w0 + ((c1 >> shift) & 0xFFu) * w1 + ((c2 >> shift) & 0xFFu) * w2;
    colclamp(0.f, 255.f, ch);
    out |= ((u32)(ch + 0.5f)) << shift;
  }
  if (force_opaque_alpha)
    out = (out & 0x00FFFFFFu) | 0xFF000000u; // alpha occupies bits 24-31 in this byte order too
  return out;
}

#if LOGO_DEBUG_LOG
// Bumped on every buffer rewind so logo_dump_pass() can tell a genuinely
// empty pass from one that resubmitted exactly as much geometry as the
// last one. Comparing cursors cannot: both cases look identical.
u32 g_vtx_reset_seq = 0;
#endif

// ── TA_ARENA_FIX() helpers ───────────────────────────────────────────────────
// [ARENA] lines: one per guard event, first 20 then every 500th, so a game
// that trips a guard every frame cannot flood /ndclog.txt. A game the guards
// never fire for writes only the ARMED line.
static u32 s_arena_events = 0;
static u32 s_arena_carries = 0; // mid-strip carries only; shown in the [MAD] line
static void ta_arena_log(const char *what, s32 n)
{
  s_arena_events++;
  if (s_arena_events <= 20 || (s_arena_events % 500) == 0)
  {
    printf("[ARENA] #%u %s n=%d frame=%u vtx=%d/%d strips=%d/%d params=%d/%d\n",
           s_arena_events, what, (int)n, (u32)FrameCount,
           (int)(curVTX - vertices), (int)TA_VTX_N,
           (int)(curLST - lists), (int)TA_LST_N,
           (int)(curMod - listModes), (int)TA_MOD_N);
    fflush(stdout);
  }
}

// A vertex is about to start past g_ta_vtx_stop: send it, and every vertex
// after it, to the 4-slot sink at the end of the arena. The strip it belongs
// to is dropped at EndPolyStrip (g_ta_full).
static void __attribute__((noinline)) ta_vtx_full()
{
  if (!g_ta_full)
  {
    g_ta_full = true;
    ta_arena_log("VTX FULL, strips dropped until the arena resets",
                 (s32)(curVTX - vertices));
  }
  curVTX = vertices + TA_VTX_N - 4;
}

// EndPolyStrip()/sprite B could not record this strip (arena full, or a count
// outside 0..0x7FFF). The caller returns without advancing curLST/curMod; a
// pending polygon header stays pending for the next strip. n = curVTX - ptr.
static void __attribute__((noinline)) ta_strip_drop(s32 n)
{
  if (!g_ta_full)
  {
    if (curLST >= lists + TA_LST_N - 1)
    {
      g_ta_full = true;
      ta_arena_log("STRIPS FULL, strips dropped until the arena resets", n);
    }
    else if (global_regd && curMod >= listModes + TA_MOD_N - 1)
    {
      g_ta_full = true;
      ta_arena_log("PARAMS FULL, strips dropped until the arena resets", n);
    }
    else
      ta_arena_log(n < 0 ? "BAD COUNT, strip dropped" : "LONG STRIP, strip dropped", n);
  }
  // Give the dropped strip's vertices back (ptr is valid whenever n >= 0), so
  // a run of dropped strips cannot walk curVTX into the sink.
  if (n >= 0)
    curVTX = curLST->ptr;
}

// Resets internal pointers for the next frame's vertex list.
void reset_vtx_state()
{
#if LOGO_DEBUG_LOG
  g_vtx_reset_seq++;
#endif
  // TA_ARENA_FIX(): capture what the TA decoder has in flight BEFORE the
  // cursors are rewound -- the polygon header in effect and, when the render
  // landed mid-strip, the open strip (see the macro doc at the top of the file).
  const bool arena_fix = TA_ARENA_FIX();
  bool      carry_param = false;
  PolyParam carried_mod;
  u32       carried_clip = 0;
  Vertex   *carry_src = 0;  // first slot to move to vertices[0]
  s32       carry_n = 0;    // complete vertices moved (the open strip so far)
  // TA_CTX_FIX(): the buffer this mark points into is about to be rewound.
  g_ta_reset_seq++;
  g_ta_mark.valid = false;
  g_ta_mark.inits = 0;
  // While StartRender() renders only the data before a TA_LIST_INIT mark, the
  // open strip and header in effect belong to the NEW list, which StartRender()
  // moves itself once this returns -- nothing to carry here.
  if (arena_fix && !s_ta_ctx_rendering)
  {
    // The header the next strip would use: a pending one sits at *curMod,
    // otherwise the last one consumed is curMod[-1].
    PolyParam *src = global_regd ? curMod : (curMod > listModes ? curMod - 1 : 0);
    if (src && src < listModes + TA_MOD_N)
    {
      carried_mod  = *src;
      carried_clip = listTileClip[src - listModes];
      carry_param  = true;
    }
    if (g_ta_strip_open && curVTX >= vertices && curVTX <= vertices + TA_VTX_N)
    {
      const Vertex *ptr = curLST->ptr;
      const s32 k = (s32)(curVTX - ptr);
      if (!g_ta_full && ptr >= vertices && k >= 0 && k <= TA_CARRY_MAX)
      {
        carry_src = (Vertex *)ptr; // whole strip so far + the in-flight slots
        carry_n   = k;
      }
      else
      {
        carry_src = curVTX;        // in-flight slots only: the strip restarts
        carry_n   = 0;
      }
    }
  }
  curVTX = vertices;
  curLST = lists;
  curMod = listModes;
  // Clear the list boundaries so a frame without a TR (or PT) list doesn't
  // reuse a stale pointer from the previous frame.
  TransLST = 0;
  PTLST = 0;
  TransVTX = 0;
  TransMod = 0;
  PT_VTX = 0;
  PT_Mod = 0;
  OpaqueLST = 0;
  OpaqueVTX = 0;
  OpaqueMod = 0;
  // RTT_CARRY_OVERLAY(): a carried pass only ever survives into the ONE display
  // frame that follows it, so the frame origin goes back to the buffer origin
  // here like everything else.
  carry_lst_end   = 0;
  carry_trans_lst = 0;
  rtt_lst_end       = 0;
  g_rtt_keep_cached = RTT_KEEP_LIST();
  g_scene_log_cached = SCENE_LOG();
  carry_clip_x    = 0;
  carry_clip_y    = 0;
  carry_clip_w    = 0;
  carry_clip_h    = 0;
  carry_frame_lst = lists;
  carry_frame_vtx = vertices;
  carry_frame_mod = listModes;
  global_regd = false;
  vtx_min_Z = 131072;
  vtx_max_Z = 0;
  tex_frame_reset(); // reset per-frame texture bump arena
  g_vertex_color_cached = VERTEX_COLOR();
  g_sprite_color_cached     = SPRITE_COLOR();
  g_offset_color_fix_cached = OFFSET_COLOR_FIX();
  g_float_color_fix_cached  = FLOAT_COLOR_FIX();
  g_fog_cached              = FOG();
  g_split_screen_cached     = SPLIT_SCREEN();
  g_legacy_depth_cached     = LEGACY_DEPTH();
  g_tex_clamp_fix_cached    = TEX_CLAMP_FIX();
  g_inf_vtx_cached          = INF_VTX_FIX() != 0;
  g_inf_vtx_seen            = false;
  g_strip_dedup_cached      = STRIP_DEDUP();
  // tex_frame_reset() above just dropped every slot this key described, and the
  // frame's opening GX state is not what the last frame's final strip left
  // behind either. Start each render with the bind cache cold.
  s_texbind_valid = false;
  // 1bb8c27 tracked nothing per vertex, so legacy takes the "skip tracking" path
  // that FIXED_DEPTH_*() uses; DoRender() supplies the planes for both.
  g_fixed_depth_cached      = !FIXED_DEPTH_OFF() || g_legacy_depth_cached;
  g_vert_z_clamp            = g_legacy_depth_cached ? 0.001f
                            : (FAR_CLAMP() ? 0.00001f : 0.0001f);

  // TA_ARENA_FIX(): arm the hard stops, then put back what was in flight.
  g_ta_arena_cached = arena_fix;
  g_ta_vtx_stop     = arena_fix ? (u32)(vertices + TA_VTX_N - 4) : 0xFFFFFFFFu;
  g_ta_full         = false;
  if (arena_fix)
  {
    static bool s_arena_armed = false;
    if (!s_arena_armed)
    {
      s_arena_armed = true;
      printf("[ARENA] ARMED: ta_arena_fix on, vtx=%d strips=%d params=%d "
             "(a line below only when a guard fires)\n",
             (int)TA_VTX_N, (int)TA_LST_N, (int)TA_MOD_N);
      fflush(stdout);
    }
    // The header in effect becomes slot 0's pending header: a strip that
    // continues (or starts) before the next header is drawn with it instead
    // of with whatever state the previous strip left. A new header simply
    // overwrites it, which is the normal case.
    if (carry_param)
    {
      listModes[0]    = carried_mod;
      listTileClip[0] = carried_clip;
      global_regd     = true;
    }
    if (carry_src)
    {
      // Move the open strip to the arena start, plus the 4 slots past it: a
      // 64-byte vertex (or a sprite) whose first half was written before the
      // render has its position there, and its second half will land at
      // curVTX[0]. memmove: the source is at or above the destination.
      s32 slots = carry_n + 4;
      const s32 room = (s32)((vertices + TA_VTX_N) - carry_src);
      if (slots > room)
        slots = room;
      if (carry_src != vertices && slots > 0)
        memmove(vertices, carry_src, (size_t)slots * sizeof(Vertex));
      curVTX = vertices + carry_n;
      // The carried vertices belong to this frame's depth range and inf scan.
      for (s32 i = 0; i < carry_n; i++)
      {
        const float W = vertices[i].z;
        if (!(W > 0.0f))
          g_inf_vtx_seen = true;
        if (!g_fixed_depth_cached && W > 0.0f)
        {
          if (W < vtx_min_Z) vtx_min_Z = W;
          if (W > vtx_max_Z) vtx_max_Z = W;
        }
      }
      s_arena_carries++;
      ta_arena_log("RESET MID-STRIP, open strip carried", carry_n);
    }
    // The open strip (carried or restarting) ends against a real pointer, not
    // against the count the previous frame left in lists[0].
    lists[0].ptr = vertices;
  }
}

#define VTX_TFX(x) (x)
#define VTX_TFY(y) (y)

// The Dreamcast uses "Twiddled" (Morton Order) textures to improve cache
// input : yyyyyxxxxx // output : xyxyxyxy
// UV = x*y resolution
u32 fastcall twop(u32 x, u32 y, u32 x_sz, u32 y_sz)
{
  u32 rv = 0;
  u32 sh = 0;
  x_sz >>= 1;
  y_sz >>= 1;
  while (x_sz != 0 || y_sz != 0)
  {
    if (y_sz)
    {
      u32 temp = y & 1;
      rv |= temp << sh;
      y_sz >>= 1;
      y >>= 1;
      sh++;
    }
    if (x_sz)
    {
      u32 temp = x & 1;
      rv |= temp << sh;
      x_sz >>= 1;
      x >>= 1;
      sh++;
    }
  }
  return rv;
}

// Handler functions
// Calculates the offset for a Wii texture in TPL/GX block format.
u32 GX_TexOffs(u32 x, u32 y, u32 w)
{
  w /= 4;
  u32 xs = x & 3;
  x >>= 2;
  u32 ys = y & 3;
  y >>= 2;

  return (y * w + x) * 16 + (ys * 4 + xs);
}

// Converts YUV422 data to RGB565 for Wii compatibility.
// static + always_inline: __forceinline is a no-op on this devkitPPC build
// (see ta.h: "#define __forceinline"), so without this attribute the compiler
// is free to leave it as a real call/ret — costly since this runs per pixel
// during FMV decode (the hottest texture-conversion path in the renderer).
//
// Split into chroma/luma halves because every YUV422 source pixel pair (and
// every 2x2 twiddled block) shares one U/V pair across 2-4 luma samples.
// Computing the chroma terms (Bc/Gc/Rc) once per shared U/V and reusing them
// drops the per-pixel cost from 7 multiplies (original, computed by every
// caller that re-derived B/G/R from scratch) to 1 (just the luma term) —
// callers that still want a single all-in-one conversion can use YUV422().
static inline void __attribute__((always_inline)) YUV422_chroma(s32 Yu, s32 Yv, s32 &Bc, s32 &Gc, s32 &Rc)
{
  s32 Uc = Yu - 128;
  s32 Vc = Yv - 128;
  Bc = 132252 * Uc;
  Gc = -53281 * Vc - 25624 * Uc;
  Rc = 104595 * Vc;
}

static inline u32 __attribute__((always_inline)) YUV422_luma(s32 Y, s32 Bc, s32 Gc, s32 Rc)
{
  s32 Yc = 76283 * (Y - 16);
  s32 B = (Yc + Bc) >> (16 + 3);
  s32 G = (Yc + Gc) >> (16 + 2);
  s32 R = (Yc + Rc) >> (16 + 3);

  colclamp(0, 0x1F, B);
  colclamp(0, 0x3F, G);
  colclamp(0, 0x1F, R);

  return (R << 11) | (G << 5) | (B);  // RGB565 format
}

static inline u32 __attribute__((always_inline)) YUV422(s32 Y, s32 Yu, s32 Yv)
{
  s32 Bc, Gc, Rc;
  YUV422_chroma(Yu, Yv, Bc, Gc, Rc);
  return YUV422_luma(Y, Bc, Gc, Rc);
}

// Infrastructure for fast pixel conversion routines using static polymorphism/templates.
#define pixelcvt_start(name, xa, yb)                                                     \
  struct name                                                                            \
  {                                                                                      \
    static const u32 xpp = xa;                                                           \
    static const u32 ypp = yb;                                                           \
    __forceinline static void fastcall Convert(u16 *pb, u32 x, u32 y, u32 pbw, u8 *data) \
    {

#define pixelcvt_end \
  }                  \
  }
#define pixelcvt_next(name, x, y) \
  pixelcvt_end;                   \
  pixelcvt_start(name, x, y)

#define pixelcvt_startVQ(name, x, y)                     \
  struct name                                            \
  {                                                      \
    static const u32 xpp = x;                            \
    static const u32 ypp = y;                            \
    __forceinline static u32 fastcall Convert(u16 *data) \
    {

#define pixelcvt_endVQ \
  }                    \
  }
#define pixelcvt_nextVQ(name, x, y) \
  pixelcvt_endVQ;                   \
  pixelcvt_startVQ(name, x, y)

inline void pb_prel(u16 *dst, u32 pbw, u32 x, u32 y, u32 col)
{
  dst[GX_TexOffs(x, y, pbw)] = col;
}


// FOR TEXTURE_4BPP_CI4()

// Write one 4-bit index into a GX CI4 block-layout buffer.
// GX CI4 tile: 8x8 = 32 bytes / tile
// High nibble = even x within tile, low nibble = odd x.
inline void ci4_prel(u8 *dst, u32 x, u32 y, u32 w, u8 idx)
{
  u32 tile     = (y / 8) * (w / 8) + (x / 8);
  u32 nibble   = tile * 64 + (y % 8) * 8 + (x % 8);
  u32 byte_off = nibble >> 1;
  if (nibble & 1)
    dst[byte_off] = (dst[byte_off] & 0xF0) | (idx & 0x0F); // low nibble
  else
    dst[byte_off] = (dst[byte_off] & 0x0F) | ((idx & 0x0F) << 4); // high nibble
}

// FOR TEXTURE_4BPP_CI8

// Write one 8-bit index into a GX CI8 block-layout buffer.
// GX CI8 tile: 8 pixels wide x 4 pixels tall = 32 bytes per tile.
inline void ci8_prel(u8 *dst, u32 x, u32 y, u32 w, u8 idx)
{
  u32 tile     = (y / 4) * (w / 8) + (x / 8);
  u32 byte_off = tile * 32 + (y % 4) * 8 + (x % 8);
  dst[byte_off] = idx;
}


// ===============
// Pixel Converters for Non-Twiddled (Planar) textures.
// ===============
pixelcvt_start(conv565_PL, 4, 1)
{
  // convert 4x1 565 to 4x1 8888
  u16 *p_in = (u16 *)data;
  pb_prel(pb, pbw, x + 0, y, ABGR0565(p_in[0])); // 0,0
  pb_prel(pb, pbw, x + 1, y, ABGR0565(p_in[1])); // 1,0
  pb_prel(pb, pbw, x + 2, y, ABGR0565(p_in[2])); // 2,0
  pb_prel(pb, pbw, x + 3, y, ABGR0565(p_in[3])); // 3,0
}
pixelcvt_next(conv1555_PL, 4, 1)
{
  // convert 4x1 1555 to 4x1 8888
  u16 *p_in = (u16 *)data;
  pb_prel(pb, pbw, x + 0, y, ABGR1555(p_in[0])); // 0,0
  pb_prel(pb, pbw, x + 1, y, ABGR1555(p_in[1])); // 1,0
  pb_prel(pb, pbw, x + 2, y, ABGR1555(p_in[2])); // 2,0
  pb_prel(pb, pbw, x + 3, y, ABGR1555(p_in[3])); // 3,0
}
pixelcvt_next(conv4444_PL, 4, 1)
{
  // convert 4x1 4444 to 4x1 8888
  u16 *p_in = (u16 *)data;
  pb_prel(pb, pbw, x + 0, y, ABGR4444(p_in[0])); // 0,0
  pb_prel(pb, pbw, x + 1, y, ABGR4444(p_in[1])); // 1,0
  pb_prel(pb, pbw, x + 2, y, ABGR4444(p_in[2])); // 2,0
  pb_prel(pb, pbw, x + 3, y, ABGR4444(p_in[3])); // 3,0
}
pixelcvt_next(convYUV_PL, 4, 1)
{
  // convert 4x1 4444 to 4x1 8888
  u32 *p_in = (u32 *)data;

  s32 Y0 = (p_in[0] >> 8) & 255;  //
  s32 Yu = (p_in[0] >> 0) & 255;  // p_in[0]
  s32 Y1 = (p_in[0] >> 24) & 255; // p_in[3]
  s32 Yv = (p_in[0] >> 16) & 255; // p_in[2]
  pb_prel(pb, pbw, x + 0, y, YUV422(Y0, Yu, Yv)); // 0,0  
  pb_prel(pb, pbw, x + 1, y, YUV422(Y1, Yu, Yv)); // 1,0

  p_in += 1; // next 4 bytes

  Y0 = (p_in[0] >> 8) & 255;  //
  Yu = (p_in[0] >> 0) & 255;  // p_in[0]
  Y1 = (p_in[0] >> 24) & 255; // p_in[3]
  Yv = (p_in[0] >> 16) & 255; // p_in[2]

    pb_prel(pb, pbw, x + 2, y, YUV422(Y0, Yu, Yv)); // 0,0
  pb_prel(pb, pbw, x + 3, y, YUV422(Y1, Yu, Yv)); // 1,0
}
pixelcvt_end;

// Pixel Converters for Twiddled textures.
// x,y are even (stepped by xpp/ypp = 2), so each 2x2 block lies inside one
// 4x4 GX tile: compute the tile offset ONCE instead of 4 pb_prel/GX_TexOffs
// calls per block — same trick texture_VQ already uses. Layout recap
// (GX_TexOffs): dst[((y>>2)*(pbw>>2) + (x>>2))*16 + (y&3)*4 + (x&3)],
// so within the tile x+1 is +1 and y+1 is +4.
#define TW_BLOCK_BASE ((((y) >> 2) * ((pbw) >> 2) + ((x) >> 2)) * 16 + ((y) & 3) * 4 + ((x) & 3))
pixelcvt_start(conv565_TW, 2, 2)
{
  u16 *p_in = (u16 *)data;
  u32 base = TW_BLOCK_BASE;
  pb[base + 0] = ABGR0565(p_in[0]); // 0,0
  pb[base + 4] = ABGR0565(p_in[1]); // 0,1
  pb[base + 1] = ABGR0565(p_in[2]); // 1,0
  pb[base + 5] = ABGR0565(p_in[3]); // 1,1
}
pixelcvt_next(conv1555_TW, 2, 2)
{
  u16 *p_in = (u16 *)data;
  u32 base = TW_BLOCK_BASE;
  pb[base + 0] = ABGR1555(p_in[0]); // 0,0
  pb[base + 4] = ABGR1555(p_in[1]); // 0,1
  pb[base + 1] = ABGR1555(p_in[2]); // 1,0
  pb[base + 5] = ABGR1555(p_in[3]); // 1,1
}
pixelcvt_next(conv4444_TW, 2, 2)
{
  u16 *p_in = (u16 *)data;
  u32 base = TW_BLOCK_BASE;
  pb[base + 0] = ABGR4444(p_in[0]); // 0,0
  pb[base + 4] = ABGR4444(p_in[1]); // 0,1
  pb[base + 1] = ABGR4444(p_in[2]); // 1,0
  pb[base + 5] = ABGR4444(p_in[3]); // 1,1
}
pixelcvt_next(convYUV422_TW, 2, 2)
{
  u16 *p_in = (u16 *)data;
  u32 base = TW_BLOCK_BASE;

  // Each row's pixel pair shares one U/V: compute the chroma terms once per
  // pair and reuse them (see YUV422_chroma above) instead of the full 7-mul
  // YUV422() per pixel.
  s32 Bc, Gc, Rc;
  YUV422_chroma((p_in[0] >> 0) & 255, (p_in[2] >> 0) & 255, Bc, Gc, Rc);
  pb[base + 0] = YUV422_luma((p_in[0] >> 8) & 255, Bc, Gc, Rc); // 0,0
  pb[base + 1] = YUV422_luma((p_in[2] >> 8) & 255, Bc, Gc, Rc); // 1,0

  YUV422_chroma((p_in[1] >> 0) & 255, (p_in[3] >> 0) & 255, Bc, Gc, Rc);
  pb[base + 4] = YUV422_luma((p_in[1] >> 8) & 255, Bc, Gc, Rc); // 0,1
  pb[base + 5] = YUV422_luma((p_in[3] >> 8) & 255, Bc, Gc, Rc); // 1,1
}
pixelcvt_end;

// VQ Pixel Converters - Convert() averages 4 codebook pixels (legacy),
// ConvertPixel() converts one pixel DC->GX for the new VQ decompressor.
pixelcvt_startVQ(conv565_VQ, 2, 2)
{
  u32 R = ABGR0565_R(data[0]) + ABGR0565_R(data[1]) + ABGR0565_R(data[2]) + ABGR0565_R(data[3]);
  u32 G = ABGR0565_G(data[0]) + ABGR0565_G(data[1]) + ABGR0565_G(data[2]) + ABGR0565_G(data[3]);
  u32 B = ABGR0565_B(data[0]) + ABGR0565_B(data[1]) + ABGR0565_B(data[2]) + ABGR0565_B(data[3]);
  R >>= 2; G >>= 2; B >>= 2;
  return R | (G << 5) | (B << 11);
}  // closes inner block
}  // closes Convert
  __forceinline static u16 ConvertPixel(u16 p) { return ABGR0565(p); }
};  // closes struct

pixelcvt_startVQ(conv1555_VQ, 2, 2)
{
  u32 R = ABGR1555_R(data[0]) + ABGR1555_R(data[1]) + ABGR1555_R(data[2]) + ABGR1555_R(data[3]);
  u32 G = ABGR1555_G(data[0]) + ABGR1555_G(data[1]) + ABGR1555_G(data[2]) + ABGR1555_G(data[3]);
  u32 B = ABGR1555_B(data[0]) + ABGR1555_B(data[1]) + ABGR1555_B(data[2]) + ABGR1555_B(data[3]);
  u32 A = ABGR1555_A(data[0]) + ABGR1555_A(data[1]) + ABGR1555_A(data[2]) + ABGR1555_A(data[3]);
  R >>= 2; G >>= 2; B >>= 2; A >>= 2;
  return R | (G << 5) | (B << 10) | (A << 15);
}  // closes inner block
}  // closes Convert
  __forceinline static u16 ConvertPixel(u16 p) { return ABGR1555(p); }
};  // closes struct

pixelcvt_startVQ(conv4444_VQ, 2, 2)
{
  u32 R = ABGR4444_R(data[0]) + ABGR4444_R(data[1]) + ABGR4444_R(data[2]) + ABGR4444_R(data[3]);
  u32 G = ABGR4444_G(data[0]) + ABGR4444_G(data[1]) + ABGR4444_G(data[2]) + ABGR4444_G(data[3]);
  u32 B = ABGR4444_B(data[0]) + ABGR4444_B(data[1]) + ABGR4444_B(data[2]) + ABGR4444_B(data[3]);
  u32 A = ABGR4444_A(data[0]) + ABGR4444_A(data[1]) + ABGR4444_A(data[2]) + ABGR4444_A(data[3]);
  R >>= 2; G >>= 2; B >>= 2; A >>= 2;
  return R | (G << 4) | (B << 8) | (A << 12);
}  // closes inner block
}  // closes Convert
  __forceinline static u16 ConvertPixel(u16 p) { return ABGR4444(p); }
};  // closes struct

pixelcvt_startVQ(convYUV422_VQ, 2, 2)
{
  u16 *p_in = (u16 *)data;
  s32 Y0 = (p_in[0] >> 8) & 255;
  s32 Yu = (p_in[0] >> 0) & 255;
  s32 Y1 = (p_in[2] >> 8) & 255;
  s32 Yv = (p_in[2] >> 0) & 255;
  return YUV422(16 + ((Y0 - 16) + (Y1 - 16)) / 2.0f, Yu, Yv);
}  // closes inner block
}  // closes Convert
  __forceinline static u16 ConvertPixel(u16 p) {
    s32 Y = (p >> 8) & 255; s32 U = (p >> 0) & 255;
    return YUV422(Y, U, 128);
  }
};  // closes struct

// Redefinition of twiddle for local use. (64b words)
u32 fastcall twiddle_razi(u32 x, u32 y, u32 x_sz, u32 y_sz)
{
  // u32 rv2=twiddle_optimiz3d(raw_addr,U);
  u32 rv = 0; // raw_addr & 3;//low 2 bits are directly passed  -> needs some misc stuff to work.However
  // Pvr internaly maps the 64b banks "as if" they were twidled :p

  // verify(x_sz==y_sz);
  u32 sh = 0;
  x_sz >>= 1;
  y_sz >>= 1;
  while (x_sz != 0 || y_sz != 0)
  {
    if (y_sz)
    {
      u32 temp = y & 1;
      rv |= temp << sh;
      y_sz >>= 1; y >>= 1; sh++;
    }
    if (x_sz)
    {
      u32 temp = x & 1;
      rv |= temp << sh;
      x_sz >>= 1; x >>= 1; sh++;
    }
  }
  return rv;
}

#define twop twiddle_razi
u8 *VramWork;

// ----------------------------------------------------------------------------
// Twiddle axis-table cache.
//
// Every twiddled texture path below needs table_x[x]=twop(x,0,w,h) and
// table_y[y]=twop(0,y,w,h) so the per-pixel loop only does a cheap
// "table_x[x] | table_y[y]" instead of calling twop() per pixel. A game
// reuses the same handful of texture sizes every frame, so the raw tables
// are cached globally, keyed by (w,h) — twop's interleave order depends on
// both dimensions, not just one, so a non-square texture needs its own
// entry. Decoders use the cached tables in place: block formats divide the
// OR'd value by their power-of-two divider at the use site, which is exact
// because the two tables occupy disjoint bit positions.
// ----------------------------------------------------------------------------
#define TWIDDLE_CACHE_SLOTS 24

struct TwiddleAxisEntry
{
  u32 w, h;           // 0,0 = unused slot
  u32 table_x[1024];  // raw twop(x,0,w,h) for x in [0,w)
  u32 table_y[1024];  // raw twop(0,y,w,h) for y in [0,h)
};

static TwiddleAxisEntry g_twiddle_cache[TWIDDLE_CACHE_SLOTS];
static u32 g_twiddle_cache_count = 0;

// Returns raw (undivided) per-axis twiddle tables for (w,h), building and
// caching them on first use. table_x[x] | table_y[y] == twop(x,y,w,h); both
// can be shifted (e.g. >>2 for 2x2-block formats) before or after the OR,
// since the two tables occupy disjoint bit positions.
static void get_twiddle_axis_tables(u32 w, u32 h, const u32 **out_x, const u32 **out_y)
{
  for (u32 i = 0; i < g_twiddle_cache_count; i++)
  {
    if (g_twiddle_cache[i].w == w && g_twiddle_cache[i].h == h)
    {
      *out_x = g_twiddle_cache[i].table_x;
      *out_y = g_twiddle_cache[i].table_y;
      return;
    }
  }

  // Not cached yet: claim a slot (evict slot 0 once full — in practice a
  // game's set of distinct texture sizes is small and stable, so eviction
  // essentially never triggers).
  u32 idx = (g_twiddle_cache_count < TWIDDLE_CACHE_SLOTS) ? g_twiddle_cache_count++ : 0;
  TwiddleAxisEntry &e = g_twiddle_cache[idx];
  e.w = w;
  e.h = h;
  for (u32 x = 0; x < w; x++) e.table_x[x] = twop(x, 0, w, h);
  for (u32 y = 0; y < h; y++) e.table_y[y] = twop(0, y, w, h);

  *out_x = e.table_x;
  *out_y = e.table_y;
}

// Texture untwiddling and conversion template. (Handler)
template <class PixelConvertor>
void fastcall texture_TW(u8 *p_in, u32 Width, u32 Height)
{
  u8 *pb = VramWork;
  const u32 divider = PixelConvertor::xpp * PixelConvertor::ypp;

  // Use the cached raw per-axis tables directly — divider is a power of two
  // and the two tables occupy disjoint bits, so dividing after the OR at the
  // use site is exact. No per-decode divided copies needed.
  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(Width, Height, &table_x, &table_y);

  for (u32 y = 0; y < Height; y += PixelConvertor::ypp)
  {
    u32 offset_y = table_y[y];
    for (u32 x = 0; x < Width; x += PixelConvertor::xpp)
    {
      u8 *p = &p_in[((offset_y | table_x[x]) / divider) << 3];

      u16 buf[4];
      buf[0] = *host_ptr_xor((u16*)&p[0]);
      buf[1] = *host_ptr_xor((u16*)&p[2]);
      buf[2] = *host_ptr_xor((u16*)&p[4]);
      buf[3] = *host_ptr_xor((u16*)&p[6]);

      PixelConvertor::Convert((u16*)pb, x, y, Width, (u8*)buf);
    }
  }
  // NOTE: do NOT memcpy back to p_in (params.vram). Decoded pixels live in
  // VramWork (vram_buffer slot). Writing back would overwrite the raw DC
  // texture data, corrupting it for future scenes and making DEADBEEF
  // sentinel detection unreliable.
}

// VQ texture decompressor: expands compressed data into full RGB pixels in GX
// 4x4-block layout. Identical output format to texture_TW — no CI8/TLUT needed.
template <class PixelConvertor>
void fastcall texture_VQ(u8 *p_in, u32 Width, u32 Height, u8 *vq_codebook)
{
  u8 *pb = VramWork;
  const u32 divider = PixelConvertor::xpp * PixelConvertor::ypp; // 4 for 2x2

  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(Width, Height, &table_x, &table_y);

  u16 *dst = (u16*)pb;

  for (u32 y = 0; y < Height; y += PixelConvertor::ypp)
  {
    u32 offset_y = table_y[y];
    for (u32 x = 0; x < Width; x += PixelConvertor::xpp)
    {

      u8 idx = *host_ptr_xor(&p_in[(offset_y | table_x[x]) / divider]);

      u8 *cb = &vq_codebook[idx * 8];
      u16 s0 = *host_ptr_xor((u16*)&cb[0]);
      u16 s1 = *host_ptr_xor((u16*)&cb[2]);
      u16 s2 = *host_ptr_xor((u16*)&cb[4]);
      u16 s3 = *host_ptr_xor((u16*)&cb[6]);

      // Calculate the tile base address ONCE for the 2x2 block!
      // This eliminates 4 calls to pb_prel (and GX_TexOffs) per iteration.
      u32 tile_offset = ((y >> 2) * (Width >> 2) + (x >> 2)) * 16;
      u32 base = tile_offset + (y & 3) * 4 + (x & 3);

      dst[base]     = PixelConvertor::ConvertPixel(s0); // (x+0, y+0)
      dst[base + 1] = PixelConvertor::ConvertPixel(s2); // (x+1, y+0)
      dst[base + 4] = PixelConvertor::ConvertPixel(s1); // (x+0, y+1)
      dst[base + 5] = PixelConvertor::ConvertPixel(s3); // (x+1, y+1)
    }
  }
}

// Planar (Linear) texture conversion.
// `w`/`h` are the DECLARED texture size - what the polygon samples and what the
// destination GX tiling below is laid out for. `src_stride` is how many texels
// one source row advances by, which is the same as w for an ordinary planar
// texture but not for a stride-select one (see stride_src_pitch). Keeping the
// two apart is the whole point: the old code had only `w` and so had to resize
// the texture to change the pitch, which rescaled every UV with it.
template <int type>
void Plannar(u8 *praw, u32 w, u32 h, u32 src_stride)
{
  // host_ptr_xor(u16* p) = (u16*)((unat)p ^ (4-sizeof(u16))) = (u16*)((unat)p ^ 2).
  // This correctly reads a DC little-endian u16 from Wii big-endian VRAM where each
  // u32 word is stored byte-swapped: the FIRST DC pixel in a u32 lives at byte+2,
  // the SECOND at byte+0.  ^2 handles that swap correctly for a FIXED address.
  //
  // BUT: the original sequential ptr++ loop reads even pixels via ^2 (correct)
  // then advances ptr by 2 bytes, so the odd pixel is read at byte+2 via ^2
  // which lands on byte+0 of the NEXT word — reading the wrong pixel.
  // Net result: every adjacent pair of pixels is swapped.
  //
  // FIX: read both pixels of each u32 word at once, extract in correct order.
  // The u32 read on Wii BE gives the correct DC u32 value directly (host_ptr_xor
  // for u32 is ^0 = identity, so *(u32*)ptr is already correct).
  // Within that u32: low 16 bits = first DC pixel, high 16 bits = second DC pixel.

  u32 *src_base = (u32 *)praw;  // u32 reads give correct DC values directly
  u16 *dst = (u16 *)VramWork;
  u32 x, y;

  for (y = 0; y < h; y++)
  {
    // Two pixels per u32, so a row of src_stride texels is src_stride/2 words.
    // src_stride is always even (the declared width is a power of two, and the
    // stride register counts in units of 32), so this never truncates.
    //
    // When src_stride < w the tail columns read on into the next source row
    // rather than being zero-filled. That is what the hardware does - VRAM is
    // linear and there is nothing else there - and it matches the YUV planar
    // decoders; a quad whose UVs stop at the real pitch never sees it.
    u32 *src = src_base + ((y * src_stride) >> 1);
    for (x = 0; x < w; x += 2)  // two pixels per u32 word
    {
      u32 word = *src++;          // correct DC u32 value: low=pix0, high=pix1
      u16 pix0 = (u16)(word & 0xFFFF);
      u16 pix1 = (u16)(word >> 16);

      // x is even, so both pixels of the pair land in the same 4x4 GX tile
      // at consecutive offsets: one tile-base computation replaces the two
      // GX_TexOffs calls per pair (same trick as the TW/VQ decoders above).
      u32 base = ((y >> 2) * (w >> 2) + (x >> 2)) * 16 + (y & 3) * 4 + (x & 3);

      switch (type)
      {
      case 1555:
        dst[base + 0] = ABGR1555(pix0);
        dst[base + 1] = ABGR1555(pix1);
        break;
      case 565:
        dst[base + 0] = ABGR0565(pix0);
        dst[base + 1] = ABGR0565(pix1);
        break;
      case 4444:
        dst[base + 0] = ABGR4444(pix0);
        dst[base + 1] = ABGR4444(pix1);
        break;
      case 422:
      {
        // DC YUV422 planar is UYVY: U,Y0,V,Y1 at DC LE bytes 0-3.
        // u32 read on Wii BE gives correct DC LE value; extract accordingly.
        // The pair shares one U/V, so the chroma terms are computed once.
        s32 Yu = (word >>  0) & 255;  // U (Cb)
        s32 Y0 = (word >>  8) & 255;  // Y0
        s32 Yv = (word >> 16) & 255;  // V (Cr)
        s32 Y1 = (word >> 24) & 255;  // Y1
        s32 Bc, Gc, Rc;
        YUV422_chroma(Yu, Yv, Bc, Gc, Rc);
        dst[base + 0] = YUV422_luma(Y0, Bc, Gc, Rc);
        dst[base + 1] = YUV422_luma(Y1, Bc, Gc, Rc);
      }
      break;
      }
    }
  }
}

// =========================
// Palette management for indexed textures.
// =========================

void SetupPaletteForTexture(u32 palette_index, u32 sz)
{
  palette_index &= ~(sz - 1);
  u32 fmtpal = PAL_RAM_CTRL & 3;

  if (fmtpal < 3)
    palette_index >>= 1;

  // The CLUT upload itself is not wired to GX yet (see the commented-out
  // sceGu* calls below), so the resolved index currently has no consumer.
  (void)palette_index;

    // sceGuClutMode(PalFMT[fmtpal],0,0xFF,0);//or whatever
    // sceGuClutLoad(sz/8,&palette_lut[palette_index]);
}

// PVR Mipmap offsets (Dreamcast specific) — §3.6.2.4
//
// DC stores mipmaps small→large: TCW Texture Address = start of the 1×1 level.
// To reach the full-size level we must SKIP all the smaller levels.
//
// OtherMipPoint[n]: byte offset to add to tex_addr to reach the full-size level
//   for a texture whose log2(width) = n  (n = TexU + 3, width = 8 << TexU).
//   Index 0..2 (1x1,2x2,4x4) included for completeness; real DC textures use idx 3..10.
//   Closed form: OtherMipPoint[n] = (3 + (4^n - 1)/3) * bpp/8
//   where the "+3" accounts for the 3-texel reserved header before the 1x1 level.
//   The table below gives the TEXEL count (multiply by bpp/8 to get bytes).
//   Values: 0x3, 0x4, 0x8, 0x18, 0x58, 0x158, 0x558, 0x1558, 0x5558, 0x15558, 0x55558
static const u32 OtherMipPoint[11] = {
    0x00003, // idx 0:  1×1   (never used for real textures)
    0x00004, // idx 1:  2×2
    0x00008, // idx 2:  4×4
    0x00018, // idx 3:  8×8
    0x00058, // idx 4:  16×16
    0x00158, // idx 5:  32×32
    0x00558, // idx 6:  64×64
    0x01558, // idx 7:  128×128
    0x05558, // idx 8:  256×256
    0x15558, // idx 9:  512×512
    0x55558  // idx 10: 1024×1024
};

// VQMipPoint[n]: byte offset FROM tex_addr (= codebook base) to reach the full-size
//   VQ index map. Codebook is always 2048 bytes; index maps then follow small→large.
//   VQMipPoint[n] = 2048 + index-map offset to the full-size level.
static const u32 VQMipPoint[11] = {
    2048 + 0x00000, // idx 0:  1×1
    2048 + 0x00001, // idx 1:  2×2
    2048 + 0x00002, // idx 2:  4×4
    2048 + 0x00006, // idx 3:  8×8
    2048 + 0x00016, // idx 4:  16×16
    2048 + 0x00056, // idx 5:  32×32
    2048 + 0x00156, // idx 6:  64×64
    2048 + 0x00556, // idx 7:  128×128
    2048 + 0x01556, // idx 8:  256×256
    2048 + 0x05556, // idx 9:  512×512
    2048 + 0x15556  // idx 10: 1024×1024
};

// Macro to encapsulate the logic for twiddled textures (VQ or standard).
//
// MIPMAP note (§3.6.2.4): TCW Texture Address = start of the 1×1 level (smallest).
// Levels are packed small→large. We must offset forward to the full-size level.
// For VQ the codebook base is NEVER offset; only the index map base moves.
// For non-VQ: add OtherMipPoint[idx] * bpp/8 bytes (16bpp → *2).
// MipMapped textures are always square → height = width (ignore TexV).
#define twidle_tex(format)                                                                \
  if (mod->tcw.NO_PAL.VQ_Comp)                                                            \
  {                                                                                       \
    /* Codebook always at tex_addr — do NOT move this for mipmaps */                      \
    vq_codebook = (u8 *)&params.vram[tex_addr];                                           \
    if (mod->tcw.NO_PAL.MipMapped)                                                        \
    {                                                                                     \
      /* Jump to full-size VQ index map (codebook + small-level indices) */               \
      u32 mip_idx = mod->tsp.TexU + 3; /* log2(width): TexU 0..7 → idx 3..10 */         \
      tex_addr += VQMipPoint[mip_idx];                                                    \
      /* MipMapped = square: ignore TexV, use TexU for both dimensions */                 \
      h = w;                                                                              \
    }                                                                                     \
    else                                                                                  \
    {                                                                                     \
      tex_addr += 2048; /* skip codebook to reach index map */                            \
    }                                                                                     \
    texture_VQ<conv##format##_VQ> /**/ ((u8 *)&params.vram[tex_addr], w, h, vq_codebook); \
    texVQ = 1;                                                                            \
  }                                                                                       \
  else                                                                                    \
  {                                                                                       \
    if (mod->tcw.NO_PAL.MipMapped)                                                        \
    {                                                                                     \
      /* Skip all smaller mip levels to reach the full-size level (16bpp → ×2 bytes) */  \
      u32 mip_idx = mod->tsp.TexU + 3; /* log2(width): TexU 0..7 → idx 3..10 */         \
      tex_addr += OtherMipPoint[mip_idx] * 2; /* 16bpp: texels × 2 bytes */              \
      /* MipMapped = square: ignore TexV, use TexU for both dimensions */                 \
      h = w;                                                                              \
    }                                                                                     \
    texture_TW<conv##format##_TW> /*TW*/ ((u8 *)&params.vram[tex_addr], w, h);            \
  }

// Planar (scan-order) decode for the non-YUV 16bpp formats.
//
// STRIDE_TEXCTL() applies the real hardware rule: TCW.StrideSel puts the source
// row pitch in TEXT_CONTROL[4:0] (x32 texels), and it is a PITCH - w stays the
// declared width, so the strip's UVs keep meaning what they meant. Every other
// yuv_stride mode keeps the legacy behaviour byte for byte: a blind pitch of
// 512 that also resized the texture, which is both the wrong number for most
// stride surfaces and the wrong variable to put it in.
//
// That guess was dormant while StrideSel read the wrong physical bit, so it
// never fired on real game data; 94639b7a put the field back on bit 25, which
// makes it live. 378adb4 removed the same guess from the YUV path but left
// this one, because Plannar() had no pitch of its own to move it to.
#define norm_text(format)                                    \
  {                                                          \
    u32 sr;                                                  \
    if (STRIDE_TEXCTL())                                     \
    {                                                        \
      sr = stride_src_pitch(mod, w, h, tex_addr);            \
    }                                                        \
    else                                                     \
    {                                                        \
      if (mod->tcw.NO_PAL.StrideSel)                         \
        w = 512;                                             \
      sr = w;                                                \
    }                                                        \
    Plannar<format>((u8 *)&params.vram[tex_addr], w, h, sr); \
  }

// Maps Dreamcast texture wrap/clamp modes to Wii GX constants.
int TexUV(u32 flip, u32 clamp)
{
  if (clamp)
    return GX_CLAMP;
  else if (flip)
    return GX_MIRROR;
  else
    return GX_REPEAT;
}



// -----------------------------------------------------------------
// CMPR (DXT1) block encoder
// -----------------------------------------------------------------
// GX CMPR layout: 8x8 super-tile of four 4x4 DXT1 sub-blocks: [TL][TR][BL][BR]
// Each 4x4 DXT1 block = 8 bytes:
//   [0-1] color0 RGB565 big-endian   (must be > color1 for 4-color opaque mode)
//   [2-3] color1 RGB565 big-endian
//   [4-7] 16x 2-bit selectors, row-major, MSB-first (pixel0=bits[31:30])
//         index 0=color0, 1=color1, 2=(2c0+c1)/3, 3=(c0+2c1)/3
// Strategy: min/max luma anchor selection + nearest-palette assignment per pixel.
//
// SUSPECTED BUG, not fixed here, believed independent of everything else: the
// endpoints are chosen by LUMA, but the mode bit GX reads is the UNSIGNED
// comparison of the two packed RGB565 words, and those two orders disagree.
// Pure green (0x07E0) is brighter than pure red (0xF800) but packs far lower,
// so a block spanning those comes out c0 < c1 - which is CMPR's 3-colour +
// TRANSPARENT mode, and a quarter of its texels silently vanish. The fix is one
// line, `if (c0 < c1) swap(c0, c1)` right after the two anchors are picked: the
// 4-colour palette is symmetric, so the interpolants merely trade places and
// every texel still picks its nearest entry. Parked on branch `vq_cmpr_1555`
// alongside the 1555 work, so it has NOT been tested apart from it - if that
// branch's Power Stone 2 regression turns out to be this rather than the alpha
// handling, this is where to look. Affects fmv_format=cmpr as well.
// Exact for x < 768 (171 == floor(512/3) + 1); our callers pass x <= 189.
static inline u32 __attribute__((always_inline)) div3_u8(u32 x) { return (x * 171) >> 9; }
static void encode_cmpr_block(const u16 *src, u8 *dst)
{
  u32 best_min = 0xFFFFFFFF, best_max = 0;
  int idx_min = 0, idx_max = 0;
  for (int i = 0; i < 16; i++)
  {
    u16 p  = src[i];
    u32 r  = (p >> 11) & 0x1F;
    u32 g  = (p >>  5) & 0x3F;
    u32 b  = (p      ) & 0x1F;
    u32 lm = r * 2 + g + b * 2;
    if (lm < best_min) { best_min = lm; idx_min = i; }
    if (lm > best_max) { best_max = lm; idx_max = i; }
  }

  u16 c0 = src[idx_max]; // brightest  -> color0 (must be >= color1)
  u16 c1 = src[idx_min]; // darkest    -> color1

  // Solid-color block: nudge c0 up so GX stays in 4-color mode (c0 > c1).
  if (c0 == c1)
  {
    u32 r = (c0 >> 11) & 0x1F;
    u32 g = (c0 >>  5) & 0x3F;
    u32 b = (c0      ) & 0x1F;
    if (r < 0x1F) r++; else if (g < 0x3F) g++; else if (b < 0x1F) b++;
    c0 = (u16)((r << 11) | (g << 5) | b);
  }

  u32 r0 = (c0 >> 11) & 0x1F, g0 = (c0 >> 5) & 0x3F, b0 = c0 & 0x1F;
  u32 r1 = (c1 >> 11) & 0x1F, g1 = (c1 >> 5) & 0x3F, b1 = c1 & 0x1F;
  // Fast unsigned /3 via multiply+shift (exact for inputs < 768, our inputs
  // top out at ~189): PowerPC's divwu is far slower than a multiply+shift,
  // and this runs 6x per 4x4 block for every CMPR-encoded FMV frame.
  u32 r2 = div3_u8(2*r0+r1), g2 = div3_u8(2*g0+g1), b2 = div3_u8(2*b0+b1);
  u32 r3 = div3_u8(r0+2*r1), g3 = div3_u8(g0+2*g1), b3 = div3_u8(b0+2*b1);

  u32 selectors = 0;
  for (int i = 0; i < 16; i++)
  {
    u16 p   = src[i];
    s32 pr6 = ((p >> 11) & 0x1F) << 1; // scale R/B to 6-bit for fair distance
    s32 pg  = (p >>  5) & 0x3F;
    s32 pb6 = ((p      ) & 0x1F) << 1;

    s32 dr0=pr6-(s32)(r0<<1), dg0=pg-(s32)g0, db0=pb6-(s32)(b0<<1);
    s32 dr1=pr6-(s32)(r1<<1), dg1=pg-(s32)g1, db1=pb6-(s32)(b1<<1);
    s32 dr2=pr6-(s32)(r2<<1), dg2=pg-(s32)g2, db2=pb6-(s32)(b2<<1);
    s32 dr3=pr6-(s32)(r3<<1), dg3=pg-(s32)g3, db3=pb6-(s32)(b3<<1);

    u32 d0=(u32)(dr0*dr0+dg0*dg0+db0*db0);
    u32 d1=(u32)(dr1*dr1+dg1*dg1+db1*db1);
    u32 d2=(u32)(dr2*dr2+dg2*dg2+db2*db2);
    u32 d3=(u32)(dr3*dr3+dg3*dg3+db3*db3);

    u32 best_d=d0, best_idx=0;
    if (d1<best_d){best_d=d1;best_idx=1;}
    if (d2<best_d){best_d=d2;best_idx=2;}
    if (d3<best_d){best_d=d3;best_idx=3;}

    selectors |= (best_idx << (30 - i * 2));
  }

  dst[0]=(u8)(c0>>8); dst[1]=(u8)(c0&0xFF);
  dst[2]=(u8)(c1>>8); dst[3]=(u8)(c1&0xFF);
  dst[4]=(u8)(selectors>>24); dst[5]=(u8)(selectors>>16);
  dst[6]=(u8)(selectors>> 8); dst[7]=(u8)(selectors    );
}

// Real per-row pixel stride for the planar YUV422 source, independent of the
// destination CMPR block width (which must stay == the declared GX texture
// width). Rewritten on every decode by the case-3 YUV branch in
// SetTextureParams; 0 = no override, decode at the declared width. Only a
// texture the YUV converter wrote (an FMV frame) gets a non-zero value - see
// that branch for why trusting TA_YUV_TEX_CTRL for every YUV422 texture is
// wrong.
int g_yuv_src_stride_override = 0;
// Real source row COUNT (height), same idea as the stride above but for the
// vertical axis. 0 = no override, use the declared h. Rows at/after this are
// NOT real source data: treat them the same way rows past the declared height
// already are (zero-fill), instead of reading past the legitimately-written
// buffer.
int g_yuv_src_real_h = 0;

// YUV422 planar -> GX_TF_CMPR
// DC planar YUV422: UYVY layout — DC LE bytes [U, Y0, V, Y1] at addresses [0,1,2,3].
// Each pixel pair is two u16s (Y<<8)|chroma; LE storage puts chroma at even addresses.
// Wii BE u32 read gives the DC LE u32 value; bit-shift extraction recovers channels.
// VQ -> CMPR (DXT1), for CACHE_VERY_FAST_PLUS.
//
// Why this exists: a VQ texture is 2 bits/texel in VRAM (plus a 2 KB codebook)
// and decodes to 16 bits/texel, a 7.6x expansion. Its address-derived cache
// slot only has room for 2x, so every VQ texture overruns its neighbour — the
// corruption VERY_FAST is known for — and routing them to a sized arena instead
// needs ~314 KB each, far more than the Wii can spare. At 4 bits/texel CMPR is
// a 2x expansion, and the codebook the source carries provides the margin, so
// every VQ size from 8x8 to 1024x1024 fits its slot with room over. No extra
// memory, no overrun, no arena.
//
// It streams: each 4x4 CMPR block is built from four 2x2 codebook lookups on
// the stack. A full-size 16bpp intermediate would need up to 512 KB of scratch,
// and MEM1 has nothing like that to spare.
//
// Quality: DXT1 on top of VQ is a second lossy pass. VQ is already 2x2-block
// based so the two mostly agree, but smooth gradients (skies, fades) will band.
// That is why this is opt-in.
template <class PixelConvertor>
void fastcall texture_VQ_CMPR(u8 *p_in, u32 Width, u32 Height, u8 *vq_codebook)
{
  u8 *dst = VramWork;
  const u32 divider = PixelConvertor::xpp * PixelConvertor::ypp; // 4 for 2x2

  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(Width, Height, &table_x, &table_y);

  // GX CMPR is an 8x8 super-tile of four 4x4 DXT1 blocks: [TL][TR][BL][BR].
  static const u32 sub_ox[4] = {0,4,0,4};
  static const u32 sub_oy[4] = {0,0,4,4};

  for (u32 ty = 0; ty < Height; ty += 8)
  for (u32 tx = 0; tx < Width;  tx += 8)
  {
    u8 *super_dst = dst + ((ty >> 3) * (Width >> 3) + (tx >> 3)) * 32;
    for (int sub = 0; sub < 4; sub++)
    {
      const u32 bx = tx + sub_ox[sub], by = ty + sub_oy[sub];
      u16 block[16]; // 4x4 pixels, row-major, as encode_cmpr_block wants
      for (u32 dy = 0; dy < 4; dy += 2)
      {
        const u32 offset_y = table_y[by + dy];
        for (u32 dx = 0; dx < 4; dx += 2)
        {
          // One index byte per 2x2 block, same addressing as texture_VQ.
          u8 idx = *host_ptr_xor(&p_in[(offset_y | table_x[bx + dx]) / divider]);
          u8 *cb = &vq_codebook[idx * 8];
          u16 s0 = *host_ptr_xor((u16*)&cb[0]);
          u16 s1 = *host_ptr_xor((u16*)&cb[2]);
          u16 s2 = *host_ptr_xor((u16*)&cb[4]);
          u16 s3 = *host_ptr_xor((u16*)&cb[6]);
          block[ dy      * 4 + dx    ] = PixelConvertor::ConvertPixel(s0);
          block[ dy      * 4 + dx + 1] = PixelConvertor::ConvertPixel(s2);
          block[(dy + 1) * 4 + dx    ] = PixelConvertor::ConvertPixel(s1);
          block[(dy + 1) * 4 + dx + 1] = PixelConvertor::ConvertPixel(s3);
        }
      }
      encode_cmpr_block(block, super_dst + sub * 8);
    }
  }
}

// VQ branch of twidle_tex(), routed through texture_VQ_CMPR instead. Kept as a
// macro for the same reason twidle_tex is one: it needs tex_addr/w/h/texVQ and
// the conv##format##_VQ token from the caller.
#define twidle_tex_vq_cmpr(format)                                                        \
  {                                                                                       \
    /* Codebook always at tex_addr - do NOT move this for mipmaps */                      \
    vq_codebook = (u8 *)&params.vram[tex_addr];                                           \
    if (mod->tcw.NO_PAL.MipMapped)                                                        \
    {                                                                                     \
      /* Jump to the full-size VQ index map, exactly as twidle_tex does */                \
      tex_addr += VQMipPoint[mod->tsp.TexU + 3];                                          \
      h = w; /* MipMapped = square: ignore TexV */                                        \
    }                                                                                     \
    else                                                                                  \
    {                                                                                     \
      tex_addr += 2048; /* skip codebook to reach index map */                            \
    }                                                                                     \
    texture_VQ_CMPR<conv##format##_VQ>((u8 *)&params.vram[tex_addr], w, h, vq_codebook);  \
    texVQ = 1;                                                                            \
  }

static void YUV422_to_CMPR_Planar(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  u32 src_stride = g_yuv_src_stride_override ? (u32)g_yuv_src_stride_override : w;
  u32 real_h = g_yuv_src_real_h ? (u32)g_yuv_src_real_h : h;
  static const u32 sub_ox[4] = {0,4,0,4};
  static const u32 sub_oy[4] = {0,0,4,4};

  for (u32 ty = 0; ty < h; ty += 8)
  for (u32 tx = 0; tx < w; tx += 8)
  {
    u8 *super_dst = dst + ((ty/8)*(w/8) + (tx/8)) * 32;
    for (int sub = 0; sub < 4; sub++)
    {
      u32 bx=tx+sub_ox[sub], by=ty+sub_oy[sub];
      u16 block_pixels[16];
      for (u32 row = 0; row < 4; row++)
      {
        u32 y = by + row;
        if (y >= h || y >= real_h) { for (int c=0;c<4;c++) block_pixels[row*4+c]=0; continue; }
        for (u32 col = 0; col < 4; col += 2)
        {
          // DC YUV422 planar is YUYV: Y0,U,Y1,V at DC LE bytes 0-3.
          // u32 read gives the correct DC LE value on Wii BE, so bit-shift
          // extraction recovers the right bytes. Byte-positional reads are
          // WRONG on Wii: the Wii stores bytes in reversed order within each
          // u32 (to satisfy the u32-read-equals-DC-LE invariant), so p[0]
          // would be V (DC byte 3), not U (DC byte 0).
          u32 word = *(u32*)&src_vram[(y*src_stride + bx+col) * 2];
          s32 Yu = (word >>  0) & 255;  // U (Cb) = DC UYVY byte 0
          s32 Y0 = (word >>  8) & 255;  // Y0
          s32 Yv = (word >> 16) & 255;  // V (Cr) = DC UYVY byte 2
          s32 Y1 = (word >> 24) & 255;  // Y1
          s32 Bc, Gc, Rc;
          YUV422_chroma(Yu, Yv, Bc, Gc, Rc);
          block_pixels[row*4+col  ] = (u16)YUV422_luma(Y0, Bc, Gc, Rc);
          block_pixels[row*4+col+1] = (u16)YUV422_luma(Y1, Bc, Gc, Rc);
        }
      }
      encode_cmpr_block(block_pixels, super_dst + sub*8);
    }
  }
}

// -----------------------------------------------------------------
// Twiddled YUV422 source fetch (shared by the CMPR/RGBA8/RGB565 decoders)
// -----------------------------------------------------------------
// A twiddled YUV422 texture stores each 2x2 pixel block as one 8-byte chunk of
// four DC u16s, every u16 being (Y << 8) | chroma:
//   dc16[0] : Y(col0,row0) | U(row0)
//   dc16[1] : Y(col0,row1) | U(row1)
//   dc16[2] : Y(col1,row0) | V(row0)
//   dc16[3] : Y(col1,row1) | V(row1)
// (column-major inside the block, which is just how DC twiddling interleaves
// the axes — this is exactly what the legacy convYUV422_TW converter reads
// through host_ptr_xor in texture_TW, and it is the reference for ON.)
//
// VRAM on this big-endian host is byte-swapped inside every u32 so that a u32
// read returns the DC little-endian u32 verbatim, and host_ptr_xor for u16 is
// ^2. So dc16[0] is the LOW half of the first u32 and dc16[1] the HIGH half:
//   w0 = *(u32*)&p[0]  ->  dc16[0] = w0 & 0xFFFF,  dc16[1] = w0 >> 16
//   w1 = *(u32*)&p[4]  ->  dc16[2] = w1 & 0xFFFF,  dc16[3] = w1 >> 16
//
// The legacy (fix OFF) extraction had BOTH of those backwards: it took the u32
// halves the other way round, and it read luma from the low byte and chroma
// from the high byte. Net effect: every luma slot received a chroma sample
// (~128, near constant over a normal picture) while both chroma slots received
// luma. The image keeps its geometry but collapses onto the green<->magenta
// axis, dark->green and bright->magenta, with 1-column striping because U and V
// then come from two different columns' luma. That is the Virtua Fighter 3tb
// "FIRST MATCH" loading screen, and any other game using static twiddled YUV422
// artwork. Real FMV is unaffected because the YUV converter writes planar
// (scan-order) data, which goes through the separate — and correct — planar
// decoders.
//
// OFF is kept byte-for-byte identical to that legacy behaviour (including its
// single chroma pair shared by both rows) so the preset is a true no-op.
struct yuv_tw_block { s32 Y00, Y01, Y10, Y11, Yu0, Yv0, Yu1, Yv1; };

static inline void __attribute__((always_inline))
yuv_tw_fetch(const u8 *p, int fix, yuv_tw_block &b)
{
  u32 w0 = *(const u32*)&p[0];
  u32 w1 = *(const u32*)&p[4];

  if (fix)
  {
    u16 d0 = (u16)(w0      ); // Y(col0,row0) | U(row0)
    u16 d1 = (u16)(w0 >> 16); // Y(col0,row1) | U(row1)
    u16 d2 = (u16)(w1      ); // Y(col1,row0) | V(row0)
    u16 d3 = (u16)(w1 >> 16); // Y(col1,row1) | V(row1)

    b.Y00 = (d0 >> 8) & 255; b.Yu0 = d0 & 255;
    b.Y10 = (d1 >> 8) & 255; b.Yu1 = d1 & 255;
    b.Y01 = (d2 >> 8) & 255; b.Yv0 = d2 & 255;
    b.Y11 = (d3 >> 8) & 255; b.Yv1 = d3 & 255;
  }
  else
  {
    u16 buf0 = (u16)(w0 >> 16);
    u16 buf1 = (u16)(w0      );
    u16 buf2 = (u16)(w1 >> 16);
    u16 buf3 = (u16)(w1      );

    b.Y00 = buf0 & 255; b.Yv0 = b.Yv1 = (buf0 >> 8) & 255;
    b.Y10 = buf1 & 255;
    b.Y01 = buf2 & 255; b.Yu0 = b.Yu1 = (buf2 >> 8) & 255;
    b.Y11 = buf3 & 255;
  }
}

// YUV422 twiddled -> GX_TF_CMPR
// Source layout, the u32-half mapping and what the legacy path got wrong are
// all documented on yuv_tw_fetch() above.
static void YUV422_to_CMPR_Twiddled(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  const int tw_fix = YUV_TW_FIX() ? 1 : 0; // read once per texture, not per block
  static const u32 sub_ox[4] = {0,4,0,4};
  static const u32 sub_oy[4] = {0,0,4,4};

  // Precompute twiddle block indices per axis instead of recomputing the
  // morton code in the innermost loop: twiddle_razi(x,y,..) ==
  // twiddle_razi(x,0,..) | twiddle_razi(0,y,..) because the two axes
  // interleave into disjoint bit positions. Same trick texture_TW already
  // uses below — turns w*h/4 twiddle_razi calls into just w+h of them.
  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(w, h, &table_x, &table_y);

  for (u32 ty = 0; ty < h; ty += 8)
  for (u32 tx = 0; tx < w; tx += 8)
  {
    u8 *super_dst = dst + ((ty/8)*(w/8) + (tx/8)) * 32;
    for (int sub = 0; sub < 4; sub++)
    {
      u32 bx=tx+sub_ox[sub], by=ty+sub_oy[sub];
      u16 block_pixels[16];
      for (u32 row = 0; row < 4; row += 2)
      for (u32 col = 0; col < 4; col += 2)
      {
        u32 x   = bx + col;
        u32 y   = by + row;
        u32 tw  = (table_y[y] | table_x[x]) / 4; // 2x2 block index (divider = xpp*ypp = 4)
        u8 *p   = &src_vram[tw * 8];
        yuv_tw_block b;
        yuv_tw_fetch(p, tw_fix, b);

        s32 Bc, Gc, Rc;
        YUV422_chroma(b.Yu0, b.Yv0, Bc, Gc, Rc); // row 0 shares one U/V pair
        block_pixels[row*4+col    ] = (u16)YUV422_luma(b.Y00, Bc, Gc, Rc);
        block_pixels[row*4+col+1  ] = (u16)YUV422_luma(b.Y01, Bc, Gc, Rc);
        YUV422_chroma(b.Yu1, b.Yv1, Bc, Gc, Rc); // row 1 has its own U/V pair
        block_pixels[(row+1)*4+col  ] = (u16)YUV422_luma(b.Y10, Bc, Gc, Rc);
        block_pixels[(row+1)*4+col+1] = (u16)YUV422_luma(b.Y11, Bc, Gc, Rc);
      }
      encode_cmpr_block(block_pixels, super_dst + sub*8);
    }
  }
}

// -----------------------------------------------------------------
// RGBA8 encoder
// -----------------------------------------------------------------
// GX RGBA8 tile layout: 4x4 tile = 64 bytes, split into two 32-byte sub-tiles:
//   Sub-tile 0 [0-31] : AR pairs  (A0,R0, A1,R1 ... A15,R15)
//   Sub-tile 1 [32-63]: GB pairs  (G0,B0, G1,B1 ... G15,B15)
// Pixels in row-major order within each sub-tile.

// Inline RGB565 -> RGB888 expansion (replicates MSBs into LSBs for full range).
#define RGB565_R8(p) ((u8)((((p)>>11)&0x1F)<<3|(((p)>>13)&0x7)))
#define RGB565_G8(p) ((u8)((((p)>> 5)&0x3F)<<2|(((p)>> 9)&0x3)))
#define RGB565_B8(p) ((u8)((((p)    )&0x1F)<<3|(((p)>> 2)&0x7)))

// YUV422 planar -> GX_TF_RGBA8
static void YUV422_to_RGBA8_Planar(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  u32 src_stride = g_yuv_src_stride_override ? (u32)g_yuv_src_stride_override : w;
  u32 real_h  = g_yuv_src_real_h ? (u32)g_yuv_src_real_h : h;
  u32 tiles_x = w / 4, tiles_y = h / 4;
  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u8 *tile = dst + (ty*tiles_x + tx) * 64;
    u8 *ar   = tile;
    u8 *gb   = tile + 32;
    for (u32 row = 0; row < 4; row++)
    {
      u32 y = ty*4 + row;
      for (u32 col = 0; col < 4; col += 2)
      {
        u32 p0 = row*4+col, p1 = row*4+col+1;
        if (y >= real_h)
        {
          ar[p0*2]=0xFF; ar[p0*2+1]=0; ar[p1*2]=0xFF; ar[p1*2+1]=0;
          gb[p0*2]=0;    gb[p0*2+1]=0; gb[p1*2]=0;    gb[p1*2+1]=0;
          continue;
        }
        u32 x    = tx*4 + col;
        u32 word = *(u32*)&src_vram[(y*src_stride + x) * 2];
        s32 Yu = (word >>  0) & 255;  // U
        s32 Y0 = (word >>  8) & 255;  // Y0
        s32 Yv = (word >> 16) & 255;  // V
        s32 Y1 = (word >> 24) & 255;  // Y1
        s32 Bc, Gc, Rc;
        YUV422_chroma(Yu, Yv, Bc, Gc, Rc);
        u16 c0 = (u16)YUV422_luma(Y0, Bc, Gc, Rc);
        u16 c1 = (u16)YUV422_luma(Y1, Bc, Gc, Rc);
        ar[p0*2  ]=0xFF; ar[p0*2+1]=RGB565_R8(c0);
        ar[p1*2  ]=0xFF; ar[p1*2+1]=RGB565_R8(c1);
        gb[p0*2  ]=RGB565_G8(c0); gb[p0*2+1]=RGB565_B8(c0);
        gb[p1*2  ]=RGB565_G8(c1); gb[p1*2+1]=RGB565_B8(c1);
      }
    }
  }
}

// YUV422 twiddled -> GX_TF_RGBA8
// See yuv_tw_fetch() for the 2x2 twiddled YUV layout and the host_ptr_xor (^2)
// byte-swap replication via raw u32 reads.
static void YUV422_to_RGBA8_Twiddled(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  const int tw_fix = YUV_TW_FIX() ? 1 : 0; // read once per texture, not per block
  u32 tiles_x = w / 4, tiles_y = h / 4;

  // Same per-axis twiddle precompute as YUV422_to_CMPR_Twiddled — see there.
  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(w, h, &table_x, &table_y);

  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u8 *tile = dst + (ty*tiles_x + tx) * 64;
    u8 *ar   = tile;
    u8 *gb   = tile + 32;
    for (u32 row = 0; row < 4; row += 2)
    for (u32 col = 0; col < 4; col += 2)
    {
      u32 x  = tx*4 + col;
      u32 y  = ty*4 + row;
      u32 tw = (table_y[y] | table_x[x]) / 4;
      u8 *p  = &src_vram[tw * 8];
      yuv_tw_block b;
      yuv_tw_fetch(p, tw_fix, b);

      s32 Bc, Gc, Rc;
      YUV422_chroma(b.Yu0, b.Yv0, Bc, Gc, Rc); // row 0 shares one U/V pair
      u16 c00 = (u16)YUV422_luma(b.Y00, Bc, Gc, Rc);
      u16 c01 = (u16)YUV422_luma(b.Y01, Bc, Gc, Rc);
      YUV422_chroma(b.Yu1, b.Yv1, Bc, Gc, Rc); // row 1 has its own U/V pair
      u16 c10 = (u16)YUV422_luma(b.Y10, Bc, Gc, Rc);
      u16 c11 = (u16)YUV422_luma(b.Y11, Bc, Gc, Rc);

      u32 idx00 = row*4+col,         idx01 = row*4+col+1;
      u32 idx10 = (row+1)*4+col,     idx11 = (row+1)*4+col+1;

      ar[idx00*2  ]=0xFF; ar[idx00*2+1]=RGB565_R8(c00);
      ar[idx01*2  ]=0xFF; ar[idx01*2+1]=RGB565_R8(c01);
      ar[idx10*2  ]=0xFF; ar[idx10*2+1]=RGB565_R8(c10);
      ar[idx11*2  ]=0xFF; ar[idx11*2+1]=RGB565_R8(c11);

      gb[idx00*2  ]=RGB565_G8(c00); gb[idx00*2+1]=RGB565_B8(c00);
      gb[idx01*2  ]=RGB565_G8(c01); gb[idx01*2+1]=RGB565_B8(c01);
      gb[idx10*2  ]=RGB565_G8(c10); gb[idx10*2+1]=RGB565_B8(c10);
      gb[idx11*2  ]=RGB565_G8(c11); gb[idx11*2+1]=RGB565_B8(c11);
    }
  }
}

#undef RGB565_R8
#undef RGB565_G8
#undef RGB565_B8

// -----------------------------------------------------------------
// RGB565 encoder (fmv_format == 2)
// -----------------------------------------------------------------
// GX RGB565 tile layout: 4x4 tile = 32 bytes, 16 pixels in row-major order,
// no AR/GB split like RGBA8 and no block compression like CMPR. YUV422()
// already returns a packed RGB565 value, so each pixel is a direct store —
// this is the cheapest of the three paths per pixel converted.

// YUV422 planar -> GX_TF_RGB565
static void YUV422_to_RGB565_Planar(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  u32 src_stride = g_yuv_src_stride_override ? (u32)g_yuv_src_stride_override : w;
  u32 real_h  = g_yuv_src_real_h ? (u32)g_yuv_src_real_h : h;
  u32 tiles_x = w / 4, tiles_y = h / 4;
  u16 *dst16  = (u16 *)dst;
  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u16 *tile = dst16 + (ty*tiles_x + tx) * 16;
    for (u32 row = 0; row < 4; row++)
    {
      u32 y = ty*4 + row;
      if (y >= real_h)
      {
        tile[row*4+0]=0; tile[row*4+1]=0; tile[row*4+2]=0; tile[row*4+3]=0;
        continue;
      }
      for (u32 col = 0; col < 4; col += 2)
      {
        u32 x    = tx*4 + col;
        u32 word = *(u32*)&src_vram[(y*src_stride + x) * 2];
        s32 Yu = (word >>  0) & 255;  // U
        s32 Y0 = (word >>  8) & 255;  // Y0
        s32 Yv = (word >> 16) & 255;  // V
        s32 Y1 = (word >> 24) & 255;  // Y1
        s32 Bc, Gc, Rc;
        YUV422_chroma(Yu, Yv, Bc, Gc, Rc);
        tile[row*4+col  ] = (u16)YUV422_luma(Y0, Bc, Gc, Rc);
        tile[row*4+col+1] = (u16)YUV422_luma(Y1, Bc, Gc, Rc);
      }
    }
  }
}

// YUV422 twiddled -> GX_TF_RGB565
// See yuv_tw_fetch() for the twiddled YUV layout, and YUV422_to_CMPR_Twiddled
// for the twiddle-table precompute.
static void YUV422_to_RGB565_Twiddled(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  const int tw_fix = YUV_TW_FIX() ? 1 : 0; // read once per texture, not per block
  u32 tiles_x = w / 4, tiles_y = h / 4;
  u16 *dst16  = (u16 *)dst;

  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(w, h, &table_x, &table_y);

  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u16 *tile = dst16 + (ty*tiles_x + tx) * 16;
    for (u32 row = 0; row < 4; row += 2)
    for (u32 col = 0; col < 4; col += 2)
    {
      u32 x  = tx*4 + col;
      u32 y  = ty*4 + row;
      u32 tw = (table_y[y] | table_x[x]) / 4;
      u8 *p  = &src_vram[tw * 8];
      yuv_tw_block b;
      yuv_tw_fetch(p, tw_fix, b);

      s32 Bc, Gc, Rc;
      YUV422_chroma(b.Yu0, b.Yv0, Bc, Gc, Rc); // row 0 shares one U/V pair
      tile[(row  )*4+col  ] = (u16)YUV422_luma(b.Y00, Bc, Gc, Rc);
      tile[(row  )*4+col+1] = (u16)YUV422_luma(b.Y01, Bc, Gc, Rc);
      YUV422_chroma(b.Yu1, b.Yv1, Bc, Gc, Rc); // row 1 has its own U/V pair
      tile[(row+1)*4+col  ] = (u16)YUV422_luma(b.Y10, Bc, Gc, Rc);
      tile[(row+1)*4+col+1] = (u16)YUV422_luma(b.Y11, Bc, Gc, Rc);
    }
  }
}

// -----------------------------------------------------------------
// TEV plane encoders (fmv_format == 3)
// -----------------------------------------------------------------
// No colour math here at all — see FMV_FORMAT_TEV() at the top of the file.
// The YUV422 source is split into two GX textures that are uploaded raw:
//
//   luma   -> GX_TF_I8   at w x h        (tile 8x4 texels, 1 byte/texel)
//   chroma -> GX_TF_IA8  at (w/2) x h    (tile 4x4 texels, 2 bytes/texel)
//
// One chroma texel per YUYV pixel PAIR, which is exactly the chroma the DC
// stores — nothing is thrown away and nothing is duplicated. U is written into
// the byte GX reads as INTENSITY (so the TEV sees it on GX_CC_TEXC) and V into
// the byte it reads as ALPHA (GX_CC_TEXA); the TEV program reads them from
// exactly there, always, whatever the packing below turns out to be.
//
// Both planes are written into ONE allocation, luma first at `dst` and chroma
// immediately after at `dst + w*h` — together 2*w*h bytes, which is the
// 16bpp worst case the slot was already sized for (see decode_bytes below),
// so the TEV path needs no extra memory over fmv_format=rgb565.
//
// The declared texture is a power of two but the real picture inside it can
// be narrower/shorter (g_yuv_src_stride_override / g_yuv_src_real_h — see the
// yuv_stride preset). Rows past the real height are filled with black luma
// (Y=0) and NEUTRAL chroma (U=V=128, i.e. 0x80), not zero: zero chroma is
// full green after the matrix, so the padding has to say "no colour" rather
// than "no bytes". This mirrors the zero-fill the RGB565 planar path does.
//
// Source word layout is the same one every other planar decoder here uses: a
// u32 load of one YUYV pair gives U = bits[7:0], Y0 = bits[15:8],
// V = bits[23:16], Y1 = bits[31:24].
// GX_TF_IA8 in-memory byte order was the ONE thing here the references disagree
// about: YAGCD documents IA8 as AAAAAAAA IIIIIIII (alpha in the first byte,
// consistent with its IA4 = AAAAIIII), while Dolphin's software decoder takes
// intensity from the first byte. They cannot both be right, so the choice was
// isolated to this one switch rather than spread across the two encoders and
// the TEV stages — and then settled on hardware.
//
// HARDWARE-CONFIRMED on a real Wii: 0 (YAGCD's order, alpha first) is correct.
// Do not "fix" this back to Dolphin's reading. Getting it wrong swaps U and V,
// which is not subtle — the picture stays sharp and correctly shaped but reds
// and blues trade places and flesh tones go green/violet. If FMV ever looks
// like that under fmv_format=tev, the cause is somewhere else.
#define YUV_TEV_IA8_I_FIRST 0

#if YUV_TEV_IA8_I_FIRST
#define YUV_TEV_IA8(u, v)   (u16)(((u) << 8) | (v))
#else
#define YUV_TEV_IA8(u, v)   (u16)(((v) << 8) | (u))
#endif

#define YUV_TEV_YPAIR(wrd)  (((wrd) & 0xFF00u) | ((wrd) >> 24))  // [Y0|Y1] BE u16
// U = bits[7:0], V = bits[23:16] of a YUYV source word.
#define YUV_TEV_UVPAIR(wrd) YUV_TEV_IA8(((wrd) & 0xFFu), (((wrd) >> 16) & 0xFFu))

// YUV422 planar -> GX_TF_I8 luma plane (w x h)
static void YUV422_to_Yplane_I8_Planar(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  u32 src_stride = g_yuv_src_stride_override ? (u32)g_yuv_src_stride_override : w;
  u32 real_h     = g_yuv_src_real_h ? (u32)g_yuv_src_real_h : h;
  u32 tiles_x = w / 8, tiles_y = h / 4; // I8 tile: 8x4 texels = 32 bytes
  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u8 *tile = dst + (ty*tiles_x + tx) * 32;
    for (u32 row = 0; row < 4; row++)
    {
      u32  y   = ty*4 + row;
      u32 *out = (u32*)(tile + row*8);
      if (y >= real_h) { out[0] = 0; out[1] = 0; continue; }
      // 8 luma bytes per tile row = 4 YUYV source words.
      const u32 *src = (const u32*)&src_vram[(y*src_stride + tx*8) * 2];
      u32 w0 = src[0], w1 = src[1], w2 = src[2], w3 = src[3];
      out[0] = (YUV_TEV_YPAIR(w0) << 16) | YUV_TEV_YPAIR(w1);
      out[1] = (YUV_TEV_YPAIR(w2) << 16) | YUV_TEV_YPAIR(w3);
    }
  }
}

// YUV422 planar -> GX_TF_IA8 chroma plane ((w/2) x h)
static void YUV422_to_UVplane_IA8_Planar(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  u32 src_stride = g_yuv_src_stride_override ? (u32)g_yuv_src_stride_override : w;
  u32 real_h     = g_yuv_src_real_h ? (u32)g_yuv_src_real_h : h;
  u32 wc = w / 2;                        // one chroma texel per YUYV pixel pair
  u32 tiles_x = wc / 4, tiles_y = h / 4; // IA8 tile: 4x4 texels = 32 bytes
  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u8 *tile = dst + (ty*tiles_x + tx) * 32;
    for (u32 row = 0; row < 4; row++)
    {
      u32  y   = ty*4 + row;
      u32 *out = (u32*)(tile + row*8);
      if (y >= real_h) { out[0] = 0x80808080u; out[1] = 0x80808080u; continue; }
      // 4 chroma texels per tile row = 4 source words = 8 source pixels, so
      // the source x for chroma tile column tx is tx*8 pixels.
      const u32 *src = (const u32*)&src_vram[(y*src_stride + tx*8) * 2];
      u32 w0 = src[0], w1 = src[1], w2 = src[2], w3 = src[3];
      out[0] = ((u32)YUV_TEV_UVPAIR(w0) << 16) | YUV_TEV_UVPAIR(w1);
      out[1] = ((u32)YUV_TEV_UVPAIR(w2) << 16) | YUV_TEV_UVPAIR(w3);
    }
  }
}

// YUV422 twiddled -> GX_TF_I8 luma plane (w x h)
// Real FMV is always planar (the TA's YUV converter writes scan-order), but
// static twiddled YUV422 artwork exists — VF3tb's "FIRST MATCH" screen is the
// known one — and a format selector that silently ignored those would be a
// trap. See yuv_tw_fetch() for the 2x2 block layout and the tw_fix preset.
static void YUV422_to_Yplane_I8_Twiddled(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  const int tw_fix = YUV_TW_FIX() ? 1 : 0; // read once per texture, not per block
  u32 tiles_x = w / 8, tiles_y = h / 4;    // I8 tile: 8x4 texels

  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(w, h, &table_x, &table_y);

  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u8 *tile = dst + (ty*tiles_x + tx) * 32;
    // The twiddled source is fetched 2x2 at a time; an I8 tile is 8 wide by 4
    // tall, so it takes 4 source blocks across and 2 down.
    for (u32 row = 0; row < 4; row += 2)
    for (u32 col = 0; col < 8; col += 2)
    {
      u32 x = tx*8 + col;
      u32 y = ty*4 + row;
      yuv_tw_block b;
      yuv_tw_fetch(&src_vram[(table_y[y] | table_x[x]) / 4 * 8], tw_fix, b);
      tile[(row  )*8 + col    ] = (u8)b.Y00;
      tile[(row  )*8 + col + 1] = (u8)b.Y01;
      tile[(row+1)*8 + col    ] = (u8)b.Y10;
      tile[(row+1)*8 + col + 1] = (u8)b.Y11;
    }
  }
}

// YUV422 twiddled -> GX_TF_IA8 chroma plane ((w/2) x h)
// One source 2x2 block carries one U/V pair PER ROW (Yu0/Yv0 for its top row,
// Yu1/Yv1 for its bottom row) and spans 2 columns, so it maps to exactly one
// chroma texel per row — the same half-width-full-height plane the planar
// encoder produces.
static void YUV422_to_UVplane_IA8_Twiddled(u8 *src_vram, u32 w, u32 h, u8 *dst)
{
  const int tw_fix = YUV_TW_FIX() ? 1 : 0;
  u32 wc = w / 2;
  u32 tiles_x = wc / 4, tiles_y = h / 4; // IA8 tile: 4x4 texels

  const u32 *table_x, *table_y;
  get_twiddle_axis_tables(w, h, &table_x, &table_y);

  for (u32 ty = 0; ty < tiles_y; ty++)
  for (u32 tx = 0; tx < tiles_x; tx++)
  {
    u16 *tile = (u16*)(dst + (ty*tiles_x + tx) * 32);
    for (u32 row = 0; row < 4; row += 2)
    for (u32 cc = 0; cc < 4; cc++)
    {
      u32 x = (tx*4 + cc) * 2; // chroma texel -> source pixel column
      u32 y = ty*4 + row;
      yuv_tw_block b;
      yuv_tw_fetch(&src_vram[(table_y[y] | table_x[x]) / 4 * 8], tw_fix, b);
      tile[(row  )*4 + cc] = YUV_TEV_IA8((u32)b.Yu0, (u32)b.Yv0);
      tile[(row+1)*4 + cc] = YUV_TEV_IA8((u32)b.Yu1, (u32)b.Yv1);
    }
  }
}

#undef YUV_TEV_YPAIR
#undef YUV_TEV_UVPAIR
#undef YUV_TEV_IA8
#undef YUV_TEV_IA8_I_FIRST

// =========================
// GX mip-chain generation
// =========================
//
// DC mipmapped textures ship their own mip levels (small→large), but every
// decode path above only converts the full-size level. Instead of teaching
// each of the ~15 format paths to decode the DC mip levels too, we box-filter
// the already-decoded base level (GX 4x4-block 16bpp — the output format of
// texture_TW/texture_VQ and the palette-baking paths alike) into a proper GX
// mip chain: levels packed contiguously after the base, smallest level 4x4
// (so every level is a whole 32-byte block — no sub-block padding games).
// This kills distant-poly shimmer and improves texture-cache locality.

// Extra bytes the generated chain needs beyond the base level for a square
// 16bpp texture: levels w/2 .. 4, each w*h*2 bytes.
static u32 MipChainExtraBytes16(u32 w)
{
  u32 bytes = 0;
  for (u32 lw = w >> 1; lw >= 4; lw >>= 1)
    bytes += lw * lw * 2;
  return bytes;
}

static INLINE void RGB5A3_Decode(u16 p, u32 *a, u32 *r, u32 *g, u32 *b)
{
  if (p & 0x8000) // opaque RGB555
  {
    *a = 255;
    *r = ((p >> 10) & 31) << 3;
    *g = ((p >>  5) & 31) << 3;
    *b = ( p        & 31) << 3;
  }
  else            // A3RGB444
  {
    *a = ((p >> 12) &  7) << 5;
    *r = ((p >>  8) & 15) << 4;
    *g = ((p >>  4) & 15) << 4;
    *b = ( p        & 15) << 4;
  }
}

static INLINE u16 RGB5A3_Encode(u32 a, u32 r, u32 g, u32 b)
{
  if (a >= 0xE0) // effectively opaque → use the 555 encoding
    return (u16)(0x8000 | ((r >> 3) << 10) | ((g >> 3) << 5) | (b >> 3));
  return (u16)(((a >> 5) << 12) | ((r >> 4) << 8) | ((g >> 4) << 4) | (b >> 4));
}

// Box-filters `base` (square, GX-tiled 16bpp, width w) into successive mip
// levels written directly after it. Returns the number of levels generated
// (0 for w <= 4). Caller must have allocated MipChainExtraBytes16(w) bytes
// of room past the base level.
static u32 GenerateMipChain16(u16 *base, u32 w, bool is565)
{
  u32 levels = 0;
  u16 *src = base;
  u16 *dst = base + w * w;

  for (u32 sw = w; sw > 4; sw >>= 1)
  {
    u32 dw = sw >> 1;
    for (u32 y = 0; y < dw; y++)
    {
      for (u32 x = 0; x < dw; x++)
      {
        u16 p0 = src[GX_TexOffs(x * 2,     y * 2,     sw)];
        u16 p1 = src[GX_TexOffs(x * 2 + 1, y * 2,     sw)];
        u16 p2 = src[GX_TexOffs(x * 2,     y * 2 + 1, sw)];
        u16 p3 = src[GX_TexOffs(x * 2 + 1, y * 2 + 1, sw)];

        u16 o;
        if (is565)
        {
          u32 r = ((p0 >> 11) & 31) + ((p1 >> 11) & 31) + ((p2 >> 11) & 31) + ((p3 >> 11) & 31);
          u32 g = ((p0 >>  5) & 63) + ((p1 >>  5) & 63) + ((p2 >>  5) & 63) + ((p3 >>  5) & 63);
          u32 b = ( p0        & 31) + ( p1        & 31) + ( p2        & 31) + ( p3        & 31);
          o = (u16)(((r >> 2) << 11) | ((g >> 2) << 5) | (b >> 2));
        }
        else // RGB5A3: mixed 555/A3444 encodings — average in 8-bit ARGB
        {
          u32 a0, r0, g0, b0, a1, r1, g1, b1, a2, r2, g2, b2, a3, r3, g3, b3;
          RGB5A3_Decode(p0, &a0, &r0, &g0, &b0);
          RGB5A3_Decode(p1, &a1, &r1, &g1, &b1);
          RGB5A3_Decode(p2, &a2, &r2, &g2, &b2);
          RGB5A3_Decode(p3, &a3, &r3, &g3, &b3);
          o = RGB5A3_Encode((a0 + a1 + a2 + a3) >> 2,
                            (r0 + r1 + r2 + r3) >> 2,
                            (g0 + g1 + g2 + g3) >> 2,
                            (b0 + b1 + b2 + b3) >> 2);
        }
        dst[GX_TexOffs(x, y, dw)] = o;
      }
    }
    src  = dst;
    dst += dw * dw;
    levels++;
  }
  return levels;
}

// =================================
// Dreamcast Texture => Wii textures
// =================================
// Processes the Dreamcast's TCW (Texture Control Word) to initialize Wii TexObjects.
// 4 steps

// SEAM_FIX(): half a texel of the texture currently bound to TEXMAP0, in UV units
// (0.5/w, 0.5/h). Stashed on every texture bind so the draw loop can inset each
// strip's UV rectangle by this much. Zero when the texture size is unknown.
static f32 g_seam_half_u = 0.0f;
static f32 g_seam_half_v = 0.0f;
static inline void SeamFixStashTexSize(const GXTexObj *tex)
{
  const u16 w = GX_GetTexObjWidth(tex);
  const u16 h = GX_GetTexObjHeight(tex);
  g_seam_half_u = w ? 0.5f / (f32)w : 0.0f;
  g_seam_half_v = h ? 0.5f / (f32)h : 0.0f;
}

// ── FMV TEV path: bind the chroma plane on TEXMAP1 ──────────────────────────
// Set by SetTextureParams on every textured draw: true when the texture just
// bound is an FMV TEV plane pair. DoRender's per-polygon loop reads it to swap
// the 8-stage YUV program in and out.
static bool s_tex_is_yuv_tev = false;
static GXTexObj s_yuv_uv_tex; // rebuilt per bind — see below

// The chroma plane always lives immediately after the luma plane in the SAME
// allocation, at luma + w*h, and is (w/2) x h IA8. Every field needed to
// describe it is therefore recoverable from the luma texobj the cache already
// holds, so it is rebuilt here on each FMV bind instead of being stored.
//
// That matters: TextureCacheDesc is exactly 64 bytes today, and skimp_slot()
// places it in the 64 bytes of vram_buffer that precede the pixel data (with a
// hard `cache_offset < 64` floor). Adding a second GXTexObj to the struct would
// have pushed it past that floor and eaten another 36 bytes out of every
// slot's headroom, in every cache preset, for a path most games never take.
// An FMV frame is one or two quads, so rebuilding a texobj per bind is free.
//
// GX_GetTexObjData returns a PHYSICAL address (val[3] << 5), hence the
// MEM_PHYSICAL_TO_K0 round-trip back to the cached pointer GX_InitTexObj wants.
static void yuv_tev_bind_uv(const GXTexObj *luma)
{
  const u16 lw = GX_GetTexObjWidth(luma);
  const u16 lh = GX_GetTexObjHeight(luma);
  u8 *base = (u8*)MEM_PHYSICAL_TO_K0(GX_GetTexObjData(luma));

  u8 minfilt, magfilt;
  GX_GetTexObjFilterMode(luma, &minfilt, &magfilt);

  GX_InitTexObj(&s_yuv_uv_tex, base + (u32)lw * lh, (u16)(lw / 2), lh,
                GX_TF_IA8, GX_GetTexObjWrapS(luma), GX_GetTexObjWrapT(luma),
                GX_FALSE);
  GX_InitTexObjFilterMode(&s_yuv_uv_tex, minfilt, magfilt);
  GX_LoadTexObj(&s_yuv_uv_tex, GX_TEXMAP1);
}

// IGNORE_TEX_ALPHA(): rewire TEVSTAGE0's alpha half so the texture alpha reads
// as 1.0 (see the macro at the top of the file).
//   mode 0 = restore the GX default for tev_op (what GX_SetTevOp leaves),
//        1 = rasA alone          (ShadInstr 2/3: alpha = baseA * 1.0),
//        2 = constant 1.0        (ShadInstr 0/1: alpha = texA  -> 1.0).
// The alpha OP (ADD / TB_ZERO / SCALE_1 / clamp / TEVPREV) is already what
// GX_SetTevOp set for this stage, so only the input selectors move.
static void tev_stage0_alpha_mode(int mode, int tev_op)
{
  switch (mode)
  {
  case 1:
    GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    break;
  case 2:
    GX_SetTevKAlphaSel(GX_TEVSTAGE0, GX_TEV_KASEL_1);
    GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST);
    break;
  default:
    // GX_SetTevOp(GX_DECAL) leaves (ZERO,ZERO,ZERO,RASA), GX_REPLACE (DECAL_FIX)
    // leaves (ZERO,ZERO,ZERO,TEXA); MODULATE leaves (ZERO,TEXA,RASA,ZERO).
    if (tev_op == GX_DECAL)
      GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
    else if (tev_op == GX_REPLACE)
      GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_TEXA);
    else
      GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_TEXA, GX_CA_RASA, GX_CA_ZERO);
    break;
  }
}

// ── CACHE_NORMAL_PLUS helpers (see the macro block at the top of the file) ───

// How many VRAM bytes, from the TCW address, the decoder can read for this
// texture: codebook and smaller mip levels included, since a game updating
// those changes what is drawn just as much. Errs large on purpose - a byte too
// many costs at worst a re-decode when a neighbour is written, a byte too few
// misses a real update. `w`/`h` are the DECLARED size (before the decode
// switch rewrites them).
static INLINE u32 tex_src_span(const PolyParam *mod, u32 w, u32 h, u32 base)
{
  const u32  n   = mod->tsp.TexU + 3;          // log2(w): mip table index
  const bool mip = mod->tcw.NO_PAL.MipMapped;
  const u32  pf  = mod->tcw.NO_PAL.PixelFmt;
  if (mip)
    h = w;                                     // every mip path squares the texture
  if (mod->tcw.NO_PAL.VQ_Comp)
    return (mip ? VQMipPoint[n] : 2048u) + (w * h) / 4u;   // codebook + 2bpp indices
  if (pf == 5)
    return (mip ? OtherMipPoint[n] / 2u : 0u) + (w * h) / 2u;
  if (pf == 6)
    return (mip ? OtherMipPoint[n] : 0u) + w * h;
  // Stride-selected scan order: rows sit at the source pitch, not at w (pf 5/6
  // excluded above - those bits are PalSelect on a palettised TCW).
  if (mod->tcw.NO_PAL.StrideSel && mod->tcw.NO_PAL.ScanOrder)
  {
    u32 pitch = stride_fp_pitch(mod, w, h, base);
    return (pitch > w ? pitch : w) * h * 2u;
  }
  // 16bpp twiddled/scan and YUV422 (an FMV's converter pitch is <= w).
  return (mip ? OtherMipPoint[n] * 2u : 0u) + w * h * 2u;
}

// True when any 2 KB page of [base, base+span) has been written at or after
// `epoch`, i.e. since the render that decoded the texture.
static INLINE bool tex_vram_dirty(u32 base, u32 span, u32 epoch)
{
  u32 last = base + span - 1;
  if (last >= VRAM_SIZE)
    last = VRAM_SIZE - 1;          // the decoders do not wrap either
  const u32 pfirst = base >> VRAM_WPAGE_SHIFT;
  const u32 plast  = last >> VRAM_WPAGE_SHIFT;
  for (u32 c = base >> VRAM_WCOARSE_SHIFT; c <= (last >> VRAM_WCOARSE_SHIFT); c++)
  {
    if (vram_wstamp_coarse[c] < epoch)
      continue;                    // nothing in these 64 KB since the decode
    u32 p0 = c << (VRAM_WCOARSE_SHIFT - VRAM_WPAGE_SHIFT);
    u32 p1 = p0 + (1u << (VRAM_WCOARSE_SHIFT - VRAM_WPAGE_SHIFT)) - 1;
    if (p0 < pfirst) p0 = pfirst;
    if (p1 > plast)  p1 = plast;
    for (u32 p = p0; p <= p1; p++)
      if (vram_wstamp[p] >= epoch)
        return true;
  }
  return false;
}

// 8 words spread across the source span: the backstop for SH4 stores into the
// direct-mapped 64-bit area, which no stamp sees. Probe 0 is the first word,
// so this sees everything NORMAL's sentinel saw, and seven more places.
static INLINE u32 tex_src_fingerprint(u32 base, u32 span)
{
  u32 step = span >> 3;
  u32 fp   = span;
  for (u32 i = 0; i < 8u; i++)
    fp = fp * 31u + *(u32*)&params.vram[(base + step * i) & (VRAM_MASK & ~3u)];
  return fp;
}

// DEBUG_MESSAGE() audit only: every word of the source. A HIT whose hash moved
// is a write that both the stamps and the fingerprint missed - the [TEXC]
// line's stale= count, and the number that says whether this mode is airtight
// for a given game. Never run with DEBUG MESSAGE off: it reads the whole span.
static u32 tex_src_hash(u32 base, u32 span)
{
  u32 end = base + span;
  if (end > VRAM_SIZE)
    end = VRAM_SIZE;
  u32 h = span | 1u;               // never 0: 0 means "not audited"
  for (u32 a = base & ~3u; a + 4u <= end; a += 4u)
    h = h * 31u + *(u32*)&params.vram[a];
  return h ? h : 1u;
}

// One PVR palette RAM entry -> GX TLUT entry, per PAL_RAM_CTRL format
// (0=ARGB1555 1=RGB565 2=ARGB4444 3=ARGB8888).
static INLINE u16 pal_to_tlut(u32 pe, u32 pal_fmt)
{
  switch (pal_fmt)
  {
    case 1:  return (u16)(pe & 0xFFFF);                      // RGB565  -> RGB565
    case 2:  return ABGR4444((u16)(pe & 0xFFFF));            // ARGB4444-> RGB5A3
    case 3:  {                                               // ARGB8888-> RGB5A3
      u8 a=(pe>>24)&0xFF, r=(pe>>16)&0xFF, g=(pe>>8)&0xFF, b=pe&0xFF;
      return (u16)(((a>>5)<<12)|((r>>4)<<8)|((g>>4)<<4)|(b>>4));
    }
    default: return ABGR1555((u16)(pe & 0xFFFF));            // ARGB1555-> RGB5A3
  }
}

// TLUT_FIX(): the whole PVR palette RAM (1024 entries) in GX TLUT format. Bank
// b = entries 16b..16b+15 = exactly one 32-byte cache line. A bank is
// converted the first time a render binds it and is then left alone for the
// rest of that render, so every GX_LoadTlut queued during a render reads bytes
// that cannot change before the GP gets to them. The next rewrite happens in
// the next DoRender(), which opens after gx_sync_pending() / the previous
// render's closing GX_DrawDone() let the GP finish. Unchanged banks are not
// rewritten at all.
static u16 ATTRIBUTE_ALIGN(32) s_tlut_mirror[1024];
static u32 s_tlut_mirror_epoch[64];   // vram_wepoch the bank was last converted in
static bool g_tlut_fix_cached = false; // TLUT_FIX(), read once per render in DoRender()
static bool g_pal_stride_fix_cached = true; // PAL_STRIDE_FIX(), read once per render in DoRender()

static u16 *tlut_mirror_get(u32 pal_base, u32 n_entries, u32 pal_fmt)
{
  const u32 b1 = (pal_base + n_entries) >> 4;
  for (u32 b = pal_base >> 4; b < b1; b++)
  {
    if (s_tlut_mirror_epoch[b] == vram_wepoch)
      continue;
    // First conversion ever: the zeros already there were never flushed.
    bool changed = (s_tlut_mirror_epoch[b] == 0);
    s_tlut_mirror_epoch[b] = vram_wepoch;
    const u32 *src = PALETTE_RAM + (b << 4);
    u16 *dst = &s_tlut_mirror[b << 4];
    for (u32 i = 0; i < 16; i++)
    {
      u16 px = pal_to_tlut(src[i], pal_fmt);
      if (dst[i] != px) { dst[i] = px; changed = true; }
    }
    if (changed)
      DCFlushRange(dst, 32);
  }
  return &s_tlut_mirror[pal_base];
}

// ── [P4] palette-texture (4BPP / 8BPP) decode census ────────────────────────
// TEMPORARY (2026-11-13), now OFF (if(0) in p4_render_tick(), p4_bind(),
// p4_decoded() and InitRenderer's ARMED line) -- safe to re-enable: flip all four
// to if(1). Super Puzzle Fighter: 4bpp=i4_stub is full speed, but
// 4bpp=4bpp_optimized / ci4_fast / ci4 collapse the FPS. i4_stub decodes
// NOTHING (it only sets FMT = GX_TF_I4), so any real decoder pays its full
// w*h loop on every cache MISS: the question was how often it misses, and why.
// ANSWERED (one capture each, i4_stub vs ci4_fast, tex_cache=very_fast): ONE
// texture, 5D4000 256x256 4bpp palette bank 61, mip=0, 104 binds per render, 0%
// cached, every miss why=stride, redec on all but the first per render. Bank 61
// = 111101b sets PalSelect bits 4/5 = TCW bits 25/26, which stride_dyn read as
// StrideSel+ScanOrder. i4_stub 10 us/decode, ci4_fast 1.3 ms/decode -> 6.9 FPS.
// The mipmap/sentinel suspect below was NOT it (mip=0 adv=0). -> PAL_STRIDE_FIX().
// Original suspect (from reading, still unproven for other games): a MIPMAPPED
// 4bpp texture advances tex_addr by OtherMipPoint inside the decoder, so under
// tex_cache=fast/normal the sentinel is stomped at the advanced address while
// the validity test reads the original one -> a re-decode on EVERY draw.
//
// Per window (every P4_WINDOW renders, only when a palette texture was bound):
//   [P4] 4bpp|8bpp p<tex_cache> 4bpp=N 8bpp=N Nr binds=N dec=N (hit%) per-render
//        mip=N      decodes of mipmapped textures
//        adv=N      decodes where tex_addr was advanced past the declared one
//                   (sentinel lands somewhere the validity test never looks)
//        redec=N    decodes of an address ALREADY decoded earlier in the SAME
//                   render (= the cache is not holding at all)
//        miss: new/sent/shape/dirty/stride   why each decode happened
//        ms=A max=B texels=K banks=N sz[8..1024]=...   decode time + sizes
//        all: binds/dec/ms of EVERY texture format, for scale
//   [P4D] one line per decode (first P4_DETAIL per kind, then every 100th)
#define P4_WINDOW 60
#define P4_DETAIL 40
struct P4Kind
{
  u32 binds, dec, mip, adv, redec;
  u32 m_new, m_sent, m_shape, m_dirty, m_stride;
  u32 wh[8];                 // decodes by width 8,16,...,1024
  u64 ticks, tmax, texels;
  u64 banks;                 // PalSelect (4bpp) or PalSelect>>4 (8bpp) bitmap
  u32 detail;                // [P4D] lines printed so far (never reset)
  u32 dec_total;             // decodes since boot (drives the every-100th rule)
};
static P4Kind s_p4[2];       // 0 = 4BPP (PixelFmt 5), 1 = 8BPP (PixelFmt 6)
static u32 s_p4_seen[128];   // orig addr | 1 | kind<<1 decoded THIS render (0 = empty)
static u32 s_p4_renders = 0;
static u64 s_p4_all_t0 = 0;  // s_tet_dec_t at window start
static u32 s_p4_all_d0 = 0, s_p4_all_b0 = 0;

static void p4_render_tick()
{
  if (0) // OFF (2026-11-13): answered, see the [P4] header above
  {
    memset(s_p4_seen, 0, sizeof(s_p4_seen));
    if (++s_p4_renders < P4_WINDOW) return;
    s_p4_renders = 0;
    for (int k = 0; k < 2; k++)
    {
      P4Kind &s = s_p4[k];
      if (s.binds)
      {
        u32 nb = 0;
        for (u32 i = 0; i < 64; i++) if ((s.banks >> i) & 1u) nb++;
        printf("[P4] %s p%d 4bpp=%d 8bpp=%d %ur binds=%u dec=%u (%u%% cached, %u/render) "
               "mip=%u adv=%u redec=%u miss: new=%u sent=%u shape=%u dirty=%u stride=%u | "
               "ms=%.2f max=%.2f texels=%u banks=%u sz[8..1024]=%u,%u,%u,%u,%u,%u,%u,%u | "
               "all: binds=%u dec=%u ms=%.2f\n",
               k ? "8bpp" : "4bpp", get_texture_cache_preset(), get_4bpp_preset(), get_8bpp_preset(),
               (unsigned)P4_WINDOW, (unsigned)s.binds, (unsigned)s.dec,
               (unsigned)(s.binds >= s.dec ? (100u * (s.binds - s.dec)) / s.binds : 0u),
               (unsigned)(s.dec / P4_WINDOW),
               (unsigned)s.mip, (unsigned)s.adv, (unsigned)s.redec,
               (unsigned)s.m_new, (unsigned)s.m_sent, (unsigned)s.m_shape,
               (unsigned)s.m_dirty, (unsigned)s.m_stride,
               (double)ticks_to_microsecs(s.ticks) / 1000.0,
               (double)ticks_to_microsecs(s.tmax) / 1000.0,
               (unsigned)s.texels, (unsigned)nb,
               (unsigned)s.wh[0], (unsigned)s.wh[1], (unsigned)s.wh[2], (unsigned)s.wh[3],
               (unsigned)s.wh[4], (unsigned)s.wh[5], (unsigned)s.wh[6], (unsigned)s.wh[7],
               (unsigned)(s_tet_binds - s_p4_all_b0), (unsigned)(s_tet_dec - s_p4_all_d0),
               (double)ticks_to_microsecs(s_tet_dec_t - s_p4_all_t0) / 1000.0);
        fflush(stdout); // log is freopen'd to SD; without this the tail is lost
      }
      const u32 keep_detail = s.detail, keep_total = s.dec_total;
      memset(&s, 0, sizeof(s));
      s.detail = keep_detail; s.dec_total = keep_total;
    }
    s_p4_all_t0 = s_tet_dec_t; s_p4_all_d0 = s_tet_dec; s_p4_all_b0 = s_tet_binds;
  }
}

// One bind of a palette texture (hit or miss). k: 0 = 4BPP, 1 = 8BPP.
static INLINE void p4_bind(int k)
{
  if (0) s_p4[k].binds++; // OFF with the rest of [P4]
}

// One decode (cache miss) of a palette texture, after it finished.
//   why: 0 new, 1 sentinel gone, 2 shape, 3 dirty, 4 stride
static void p4_decoded(int k, u32 orig_addr, u32 adv_addr, u32 w, u32 h, bool mip,
                       u32 bank, u32 pal_fmt, u32 why, u64 dt)
{
  if (0) // OFF with the rest of [P4]
  {
    P4Kind &s = s_p4[k];
    const bool adv = (adv_addr != orig_addr);

    // Already decoded earlier in THIS render? (open-addressed, linear probe.)
    bool redec = false;
    const u32 key = orig_addr | 1u | ((u32)k << 1);
    u32 slot = ((orig_addr >> 3) * 2654435761u) >> 25; // top 7 bits -> 0..127
    for (u32 n = 0; n < 128; n++, slot = (slot + 1) & 127u)
    {
      if (s_p4_seen[slot] == key) { redec = true; break; }
      if (s_p4_seen[slot] == 0)   { s_p4_seen[slot] = key; break; }
    }

    s.dec++; s.dec_total++;
    if (mip)   s.mip++;
    if (adv)   s.adv++;
    if (redec) s.redec++;
    switch (why) { case 0: s.m_new++; break; case 1: s.m_sent++; break;
                   case 2: s.m_shape++; break; case 3: s.m_dirty++; break;
                   default: s.m_stride++; break; }
    u32 wi = 0;
    for (u32 t = w >> 3; t > 1 && wi < 7; t >>= 1) wi++;
    s.wh[wi]++;
    s.ticks += dt; if (dt > s.tmax) s.tmax = dt;
    s.texels += (u64)w * h;
    s.banks |= 1ull << (bank & 63u);

    if (s.detail < P4_DETAIL || (s.dec_total % 100u) == 0)
    {
      s.detail++;
      printf("[P4D] %s addr=%06X%s %ux%u mip=%d bank=%u palfmt=%u why=%s redec=%d us=%u\n",
             k ? "8bpp" : "4bpp", (unsigned)orig_addr,
             adv ? "(adv)" : "", (unsigned)w, (unsigned)h, (int)mip, (unsigned)bank,
             (unsigned)pal_fmt,
             why == 0 ? "new" : why == 1 ? "sent" : why == 2 ? "shape" : why == 3 ? "dirty" : "stride",
             (int)redec, (unsigned)ticks_to_microsecs(dt));
    }
  }
}

static void SetTextureParams(PolyParam *mod, bool caller_sets_op)
{
  s_tet_binds++; // [TET] binds per pass vs decodes per pass = cache hit rate
  // STRIP_DEDUP() mode 2: this strip asks for exactly what is already loaded.
  // Everything below derives from tsp/tcw alone, so a match means there is
  // nothing left to compute -- TEXMAP0, TLUT0, stage 0's op and s_tex_is_yuv_tev
  // all still hold the values this same pair produced on the previous bind. Two
  // loads and two compares in place of a ~1600-line function.
  //
  // Mode 2 keeps its own tally rather than borrowing mode 1's, so the run-dup%
  // on the census line reports what the skip ACTUALLY achieved instead of what
  // mode 1 predicted it would. The rest of the census needs the strip's vertex
  // count, which this function never sees, so that stays in mode 1 only.
  if (g_strip_dedup_cached == 2)
  {
    s_sd_tex++;
    if (s_texbind_valid && mod->tsp.full == s_texbind_tsp
                        && mod->tcw.full == s_texbind_tcw)
    {
      s_sd_run_tex++;
      return;
    }
  }
  // Set before the work, not after: both exits below (the decoded-this-frame
  // shortcut and the full decode) finish by binding this pair, and there is no
  // path out of here that does not.
  s_texbind_tsp   = mod->tsp.full;
  s_texbind_tcw   = mod->tcw.full;
  s_texbind_valid = true;

  // caller_sets_op = decal_alpha_fix || decal_fix. Both off: keep the original
  // unconditional GX_MODULATE here so this path costs exactly what it did before
  // either fix existed. On: the caller sets TEVSTAGE0's op itself based on
  // TSP.ShadInstr right after this returns.
  if (!caller_sets_op)
    GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);

  u32 tex_addr = (mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK;
  const u32 orig_tex_addr = tex_addr;
  u32 *ptex_skmp = (u32 *)&params.vram[tex_addr];
  g_texc_binds++; // always on: feeds the INFO/STATUS cache hit percentage

  // Declare all variables needed by section 1 upfront.
  bool is_vq = mod->tcw.NO_PAL.VQ_Comp;
  // Stride-selected scan-order surface: decodes 512 px wide and is redrawn by
  // the game. Every cache preset refuses to (or, PLUS, only conditionally will)
  // cache one, so this one bool decides "re-decode on every bind".
  // PAL_STRIDE_FIX(): a palettised TCW (PixelFmt 5/6) has no such bits - 25/26
  // are PalSelect bits 4/5 - so palette banks 48-63 were never cached at all.
  // Off = the legacy test verbatim, PixelFmt ignored.
  bool stride_dyn = mod->tcw.NO_PAL.StrideSel && mod->tcw.NO_PAL.ScanOrder;
  if (g_pal_stride_fix_cached
      && (mod->tcw.NO_PAL.PixelFmt == 5 || mod->tcw.NO_PAL.PixelFmt == 6))
    stride_dyn = false;
  u32 FMT    = GX_TF_RGB565;
  u32 texVQ  = 0;
  u8 *vq_codebook;
  u32 w = 8 << mod->tsp.TexU;
  u32 h = 8 << mod->tsp.TexV;
  // FMV TEV pair (see FMV_FORMAT_TEV): derived from the preset and the TCW
  // alone, so it is just as valid on a cache HIT — where the decoder never
  // runs — as on a decode. Toggling fmv_format from the in-game menu drops the
  // texture cache (tex_frame_reset), so a slot decoded by another format can
  // never be bound as a plane pair.
  const bool yuv_tev = FMV_FORMAT_TEV() && mod->tcw.NO_PAL.PixelFmt == 3;

  //// 1. Memory Management ////

  // Worst-case allocation:
  //   RGBA8   (YUV fmv_format=1) : w*h*4 bytes (32bpp)
  //   RGB565  (YUV fmv_format=2) : w*h*2 bytes (16bpp)
  //   CMPR    (YUV fmv_format=0) : w*h/2 bytes (4bpp DXT1)
  //   TEV     (YUV fmv_format=3) : w*h*2 bytes — an I8 luma plane (w*h) plus
  //                                an IA8 chroma plane ((w/2)*h*2 = w*h) in
  //                                one block, so the 16bpp figure covers it
  //                                exactly and it needs no special case below
  //   All other formats           : w*h*2 bytes (16bpp)
  // We check the pixel format (tcw.PixelFmt==3 => YUV422) here so the bump
  // allocator always gets enough room before any conversion runs.
  u32 decode_bytes;
  {
    bool is_yuv422 = (mod->tcw.NO_PAL.PixelFmt == 3);
    // Mipmapped textures decode square: every mip path forces h = w, which
    // can exceed the h = 8<<TexV this sizing would otherwise use.
    u32 eff_h = mod->tcw.NO_PAL.MipMapped ? w : h;
    // CACHE_VERY_FAST_PLUS change 1 (see the macro block at the top of this
    // file): stride-selected scan-order textures decode at w = 512, not at
    // 8<<TexU, so size the slot for 512 or the decoder runs off the end of it.
    // PixelFmt 5/6 are excluded because a palettised TCW has no StrideSel or
    // ScanOrder field — those bits are PalSelect, and reading them here would
    // over-allocate a 16x-too-large slot for ordinary palette textures.
    //
    // Not needed under STRIDE_TEXCTL(): there norm_text() leaves w alone and
    // moves the stride to Plannar's source pitch, so the DESTINATION is the
    // declared w x h and 512 would only over-reserve. The slot must still be
    // 512-wide for every other mode, where norm_text() does rewrite w.
    // CACHE_NORMAL_PLUS takes the same fix: its arena is just as persistent.
    u32 eff_w = w;
    if ((CACHE_VERY_FAST_PLUS() || CACHE_NORMAL_PLUS()) && w < 512 && !STRIDE_TEXCTL()
        && mod->tcw.NO_PAL.StrideSel && mod->tcw.NO_PAL.ScanOrder
        && mod->tcw.NO_PAL.PixelFmt != 5 && mod->tcw.NO_PAL.PixelFmt != 6)
      eff_w = 512;
    if (is_vq && VQ_CMPR() && mod->tcw.NO_PAL.PixelFmt == 1)
    {
      // VQ decoded to CMPR is 4 bits/texel, a quarter of the 16bpp assumption
      // below, and this is an exact figure rather than a worst case. Saying so
      // matters for the presets that actually ALLOCATE (fast/normal/quality):
      // otherwise they reserve 4x what the decode writes and throw away the
      // memory saving that is the whole point of vq_cmpr. CMPR never gets a
      // generated mip chain either (GenerateMipChain16 only runs for
      // RGB565/RGB5A3), so there is no tail to add.
      decode_bytes = (u32)w * eff_h / 2u;
    }
    else
    {
      if (is_yuv422 && FMV_FORMAT_RGBA8())
        decode_bytes = (u32)eff_w * eff_h * 4; // RGBA8: 4 bytes/pixel
      else
        decode_bytes = (u32)eff_w * eff_h * 2; // 16bpp worst-case (covers CMPR and RGB565)
      // 16bpp mipmapped textures grow a generated GX mip chain after the base
      // level (~1/3 extra) — see GenerateMipChain16 above. MIPMAP_OFF skips the
      // chain entirely, so no extra room is needed.
      if (mod->tcw.NO_PAL.MipMapped && !is_yuv422 && !MIPMAP_OFF())
        decode_bytes += MipChainExtraBytes16(w);
    }
  }
  // CACHE_VERY_FAST_PLUS routing. VERY_FAST does not use a cache in the usual
  // sense: slot = vram_buffer[tex_addr * 2], so every DC address has a
  // permanent, private home (DC VRAM is 8 MB, vram_buffer is 16 MB, so the 2x
  // spread covers all of it). Nothing is ever evicted and nothing is ever
  // looked up — which is why it measures 100% cached / 0 decodes per frame on
  // scenes where the 14 MB FAST/NORMAL arena has to keep throwing textures out
  // and re-decoding them. Its one real flaw is that the slot has no size: the
  // room available is 2x the texture's VRAM footprint (the gap to the next
  // texture), and formats that expand by more than 2x on decode run into their
  // neighbour. VQ is the bad case (2 bits/texel source, 16 bits/texel decoded).
  //
  // So PLUS keeps the free, eviction-proof slot for every texture that provably
  // fits in it, and sends only the ones that would overrun to the sized bump
  // arena. Best of both: VERY_FAST's hit rate without VERY_FAST's corruption.
  bool plus_skimp = false;
  if (CACHE_VERY_FAST_PLUS())
  {
    u32 pf = mod->tcw.NO_PAL.PixelFmt;
    // Every mip path forces h = w (mipmapped DC textures are square), so use
    // that height here too or the sums below describe the wrong texture.
    u32 eh = mod->tcw.NO_PAL.MipMapped ? w : h;
    u32 src_bytes;                                     // VRAM footprint of this texture
    if      (is_vq)      src_bytes = 2048u + (w * eh) / 4u; // codebook + 2bpp indices
    else if (stride_dyn) src_bytes = 512u * eh * 2u;        // 512 px wide, 16bpp
    else if (pf == 5)    src_bytes = (w * eh) / 2u;         // CI4
    else if (pf == 6)    src_bytes = w * eh;                // CI8
    else                 src_bytes = w * eh * 2u;           // 16bpp / YUV422
    // Mipmapped textures actually occupy MORE than this (the chain below the
    // full-size level), so using the base level alone is the conservative
    // choice: it can only push a texture to the arena, never into an overrun.
    // decode_bytes is deliberately pessimistic: it assumes 16bpp for everything
    // that is not YUV/RGBA8, because the allocators must never under-reserve.
    // A skimp slot is not allocated though — it only has to be big enough — so
    // testing against that figure would route every CI4/CI8 texture to the arena
    // even under the CI presets, which decode to 4 and 8 bits per texel and fit
    // the slot comfortably. Use what the decoder will really write.
    // VQ-as-CMPR needs no correction here: decode_bytes is already exact for it.
    u32 dec_for_slot = decode_bytes;
    if (pf == 5 && !(TEXTURE_4BPP_OPTIMIZED() || TEXTURE_4BPP_RGB565()))
      dec_for_slot = (w * eh) / 2u;  // GX_TF_I4 / GX_TF_CI4
    else if (pf == 6 && !(TEXTURE_8BPP_OPTIMIZED() || TEXTURE_8BPP_RGB565()))
      dec_for_slot = w * eh;         // GX_TF_I8 / GX_TF_CI8
    // (both are indexed/intensity outputs, which never get a generated mip
    //  chain, so there is no extra tail to account for here.)
    u32 need = ((sizeof(TextureCacheDesc) + 31) & ~31u) + ((dec_for_slot + 31) & ~31u);
    // The slot is used whenever the decode fits the gap to the next texture.
    // It is also used when there is no arena to fall back on, or when the arena
    // has already proved too small for this scene: an overrun costs correctness
    // on some other texture, but arena thrash costs a full re-decode of
    // everything, every frame, which is the slower and more visible failure.
    plus_skimp = (need <= src_bytes * 2u)
              || !plus_tex_arena || !s_plus_arena_ok;
    if (!plus_skimp && DEBUG_MESSAGE())
    {
      g_texc_arena++;
      if      (is_vq)                  g_texc_a_vq++;
      else if (pf == 5 || pf == 6)     g_texc_a_pal++;
      else                             g_texc_a_oth++;
    }
  }

  u32 *pixel_buf   = nullptr;
  TextureCacheDesc *pbuff = nullptr;
  bool already_decoded_this_frame = false;

  // CACHE_NORMAL_PLUS: the VRAM range this texture is decoded from, taken
  // while w/h are still the declared size. 0 (and unused) under every other
  // preset. np_dirty / np_fpmiss only feed the miss attribution.
  const bool np      = CACHE_NORMAL_PLUS();
  const u32  np_span = np ? tex_src_span(mod, w, h, orig_tex_addr) : 0u;
  bool np_dirty  = false;
  bool np_fpmiss = false;

  if (CACHE_VERY_FAST() || plus_skimp)
  {
    // Direct-slot cache: slot derived from tex_addr. O(1), no scan, no map,
    // no arena, and therefore no eviction — see the routing note above.
    pbuff     = skimp_slot(tex_addr);
    pixel_buf = (u32*)&pbuff[1];
  }
  else if (CACHE_FAST())
  {
    // Persistent bump arena + hash map: O(1) lookup like skimp_slot, but the
    // allocation is sized to what this texture actually decodes to, so it
    // can never overrun into a neighboring texture's data.
    bool found;
    u32  fidx   = fast_map_locate(tex_addr, &found);
    u32  desc_sz = (sizeof(TextureCacheDesc) + 31) & ~31u;
    if (found)
    {
      u32 off   = s_fastmap[fidx].bump_offset;
      u8 *abase = tex_arena_base();
      pbuff     = (TextureCacheDesc*)&abase[off];
      pixel_buf = (u32*)&abase[off + desc_sz];
    }
    else
    {
      u32 alloc_off;
      pbuff = fast_bump_alloc(decode_bytes, &pixel_buf, &alloc_off, tex_addr);
      // FAST_ALLOC_SKIMP: the guard handed back an address-derived slot, not an
      // arena offset. Registering it would make the next lookup read the arena
      // at a bogus offset, so leave this address out of the map.
      if (fidx != FASTMAP_SIZE && alloc_off != FAST_ALLOC_SKIMP)
      {
        s_fastmap[fidx].key         = tex_addr;
        s_fastmap[fidx].bump_offset = alloc_off;
      }
      // pbuff->addr stays 0 from fast_bump_alloc's memset, so the validity
      // check below naturally treats this as a cache miss and decodes it.
    }
  }
  else if (CACHE_NORMAL_FAMILY())
  {
    // Persistent bump arena + hash map: O(1) lookup like skimp_slot, but the
    // allocation is sized to what this texture actually decodes to, so it
    // can never overrun into a neighboring texture's data.
    bool found;
    u32  fidx   = fast_map_locate(tex_addr, &found);
    u32  desc_sz = (sizeof(TextureCacheDesc) + 31) & ~31u;
    if (found)
    {
      u32 off   = s_fastmap[fidx].bump_offset;
      u8 *abase = tex_arena_base();
      pbuff     = (TextureCacheDesc*)&abase[off];
      pixel_buf = (u32*)&abase[off + desc_sz];
      // The slot was sized for whatever shape this address held when it was
      // allocated. If the texture at this address changed shape and now
      // decodes bigger (e.g. non-mip → mipmapped, which appends a generated
      // mip chain), decoding in place would overrun the next slot — grab a
      // fresh, correctly sized allocation instead.
      if (pbuff->slot_size < desc_sz + ((decode_bytes + 31) & ~31u))
      {
        u32 alloc_off;
        pbuff = fast_bump_alloc(decode_bytes, &pixel_buf, &alloc_off, tex_addr);
        // fast_bump_alloc may have wrapped and cleared the map — re-locate.
        bool refound;
        fidx = fast_map_locate(tex_addr, &refound);
        // FAST_ALLOC_SKIMP: see the note at the other call sites. The stale
        // entry for this address may survive; it is only ever re-tested against
        // slot_size, so the worst case is this same refusal again next frame.
        if (fidx != FASTMAP_SIZE && alloc_off != FAST_ALLOC_SKIMP)
        {
          s_fastmap[fidx].key         = tex_addr;
          s_fastmap[fidx].bump_offset = alloc_off;
        }
        // pbuff->addr is 0 from the alloc memset → validity check below
        // treats this as a miss and re-decodes into the new slot.
      }
    }
    else
    {
      u32 alloc_off;
      pbuff = fast_bump_alloc(decode_bytes, &pixel_buf, &alloc_off, tex_addr);
      // FAST_ALLOC_SKIMP: the guard handed back an address-derived slot, not an
      // arena offset. Registering it would make the next lookup read the arena
      // at a bogus offset, so leave this address out of the map.
      if (fidx != FASTMAP_SIZE && alloc_off != FAST_ALLOC_SKIMP)
      {
        s_fastmap[fidx].key         = tex_addr;
        s_fastmap[fidx].bump_offset = alloc_off;
      }
      // pbuff->addr stays 0 from fast_bump_alloc's memset, so the validity
      // check below naturally treats this as a cache miss and decodes it.
    }
  }
  else
  {
    // QUALITY: O(1) hash map dedup (replaces old O(n) bump_find linear scan).
    if (CACHE_QUALITY())
    {
      pbuff = hash_map_find(orig_tex_addr, &pixel_buf);
      if (pbuff) already_decoded_this_frame = true;
    }
    // EXTRA: still uses the old linear scan so it can be tuned separately.
    else if (CACHE_EXTRA())
    {
      // NOTE: bump_find removed. EXTRA reuses hash_map_find for now;
      // split into its own path later if needed.
      pbuff = hash_map_find(orig_tex_addr, &pixel_buf);
      if (pbuff) already_decoded_this_frame = true;
    }
    // EXTRA_DEBUG: pure bump allocation, always re-decode (no dedup).
    if (!pbuff)
    {
      u32 alloc_start = s_bump_offset; // capture offset BEFORE bump_alloc advances it
      pbuff = bump_alloc(decode_bytes, &pixel_buf);
      // Register the new slot in the hash map so the next draw call
      // referencing the same tex_addr hits the O(1) fast path.
      if (CACHE_QUALITY() || CACHE_EXTRA())
        hash_map_insert(orig_tex_addr, alloc_start);
    }
  }
  u32 *dst_base = pixel_buf;

  // ── Palette TLUT setup (fmt 5 = CI4, fmt 6 = CI8) ──────────────────────────

  // Ring of TLUT staging buffers. GX_LoadTlut only queues a TMEM-load command
  // in the GX FIFO — the GP reads the source buffer asynchronously, possibly
  // long after this function returns. With a single static buffer, the CPU
  // could rewrite it for the next CI4/CI8 palette before the GP consumed the
  // previous load, making two palettized textures drawn back-to-back
  // intermittently share the second palette. 16 slots (512B each, 8KB total)
  // keeps every buffer untouched long enough for the FIFO to drain.
  // ...as long as the CPU never gets more than 16 palette changes ahead of the
  // GP, which stops holding once a game is no longer CPU-bound (SF3 3rd Strike
  // under normal_plus: characters flicker through other draws' colours).
  // TLUT_FIX() replaces the ring with tlut_mirror_get(); the ring is the OFF path.
  #define TLUT_RING_SLOTS 16
  static u16 ATTRIBUTE_ALIGN(32) s_tlut_ring[TLUT_RING_SLOTS][256];
  static u32 s_tlut_ring_idx = 0;

  u32 pixel_fmt = mod->tcw.NO_PAL.PixelFmt;
  const int p4_k = (pixel_fmt == 5) ? 0 : (pixel_fmt == 6) ? 1 : -1; // [P4] census kind
  if (p4_k >= 0) p4_bind(p4_k);
  // Only the CI4/CI8 presets sample through a GX TLUT. Every other 4/8BPP
  // preset (I4/I8 stubs, OPTIMIZED, RGB565 full-decode) bakes the palette
  // into the pixel data, so converting + flushing + GX_LoadTlut'ing here on
  // every single draw was pure waste for them.
  bool tlut_needed = (pixel_fmt == 5) ? (TEXTURE_4BPP_CI4_FAST() || TEXTURE_4BPP_CI4())
                   : (pixel_fmt == 6) ? (TEXTURE_8BPP_CI8_FAST() || TEXTURE_8BPP_CI8())
                   : false;
  if (tlut_needed)
  {
    u32 pal_fmt = PAL_RAM_CTRL & 3; // 0=ARGB1555 1=RGB565 2=ARGB4444 3=ARGB8888
    u8  gx_tlut_fmt = (pal_fmt == 1) ? GX_TL_RGB565 : GX_TL_RGB5A3; // u8, not a named enum

    u32 n_entries, pal_base;
    if (pixel_fmt == 5) { // 4BPP: 16-entry palette
      // PalSelect[5:0] selects one of 64 possible 16-entry groups.
      // Absolute PALETTE_RAM entry index = PalSelect * 16 = PalSelect << 4.
      // (Old code `& ~15u` zeroed bits[3:0], discarding sub-bank selection.)
      n_entries = 16;
      pal_base  = mod->tcw.PAL.PalSelect << 4;
    } else {              // 8BPP: 256-entry palette
      n_entries = 256;
      pal_base  = (mod->tcw.PAL.PalSelect >> 4) << 8;
    }
    u32 *pal = PALETTE_RAM + pal_base;

    // JOJO_FIX(): GX_TLUT0 is the only TLUT slot in use, so re-uploading is
    // only ever needed when the bytes actually bound for it differ from
    // whatever is already sitting in that slot. Cheap source-side checksum
    // lets us skip the conversion loop + DCFlushRange + GX_LoadTlut entirely
    // on a repeat — this is what eliminates the bulk of GX_LoadTlut calls
    // when a scene hammers many draws that reuse the same palette bank
    // back-to-back (e.g. text/sprite glyphs sharing one font palette).
    // Off by default: every other game keeps the old behavior of reloading
    // the TLUT unconditionally on every textured-and-palettized draw.
    bool need_reupload = true;
    static u32 s_last_tlut_checksum = 0xFFFFFFFFu;
    static u32 s_tlut_last_key   = 0;
    static u32 s_tlut_last_epoch = 0;
    if (g_tlut_fix_cached)
    {
      // TLUT_FIX(): the mirror cannot change inside a render, so binding the
      // palette TLUT0 was last loaded with, in this same render, has nothing
      // to load. Stands in for the JOJO_FIX checksum below without walking
      // up to 256 entries on every bind.
      const u32 key = pal_base | (n_entries << 12) | (pal_fmt << 24);
      need_reupload = !(s_tlut_last_epoch == vram_wepoch && s_tlut_last_key == key);
      s_tlut_last_epoch = vram_wepoch;
      s_tlut_last_key   = key;
      s_last_tlut_checksum = 0xFFFFFFFFu; // JOJO's record no longer describes TLUT0
    }
    else if (JOJO_FIX())
    {
      u32 checksum = pal_fmt ^ (n_entries << 16) ^ pal_base;
      for (u32 i = 0; i < n_entries; i++)
        checksum = checksum * 31u + pal[i];
      need_reupload = (checksum != s_last_tlut_checksum);
      if (need_reupload) s_last_tlut_checksum = checksum;
    }

    if (need_reupload)
    {
      u16 *tlut;
      if (g_tlut_fix_cached)
        tlut = tlut_mirror_get(pal_base, n_entries, pal_fmt);
      else
      {
        // Each 256-entry row is 512 bytes, a multiple of 32, so every slot in
        // the 32-byte-aligned ring is itself 32-byte aligned (required by both
        // DCFlushRange and GX_InitTlutObj).
        tlut = s_tlut_ring[s_tlut_ring_idx];
        s_tlut_ring_idx = (s_tlut_ring_idx + 1) & (TLUT_RING_SLOTS - 1);

        for (u32 i = 0; i < n_entries; i++)
          tlut[i] = pal_to_tlut(pal[i], pal_fmt);

        DCFlushRange(tlut, n_entries * sizeof(u16));
      }
      GXTlutObj tlut_obj;
      GX_InitTlutObj(&tlut_obj, tlut, gx_tlut_fmt, (u16)n_entries);
      GX_LoadTlut(&tlut_obj, GX_TLUT0);
    }
  }

  // === End of Palette TLUT setup ===


  //// 2. Cache Check ////

  if (already_decoded_this_frame)
  {
    if (g_tex_clamp_fix_cached) // see the bind at the end of this function
      GX_InitTexObjWrapMode(&pbuff->tex, (u8)TexUV(mod->tsp.FlipU, mod->tsp.ClampU),
                                         (u8)TexUV(mod->tsp.FlipV, mod->tsp.ClampV));
    GX_LoadTexObj(&pbuff->tex, GX_TEXMAP0);
    LOGO_NOTE_TEXBIND(mod, &pbuff->tex, 1); // cache HIT
    s_tex_is_yuv_tev = yuv_tev;
    if (yuv_tev)
      yuv_tev_bind_uv(&pbuff->tex);
    if (SEAM_FIX())
      SeamFixStashTexSize(&pbuff->tex);
    return;
  }

  bool cache_valid = false;

  if (CACHE_VERY_FAST() || plus_skimp)
  {
    if (!CACHE_VERY_FAST_PLUS())
    {
      cache_valid = (*ptex_skmp == 0xDEADBEEF) && (pbuff->addr == tex_addr)
                  && !stride_dyn;
    }
    else if (is_vq)
    {
      // Non-destructive codebook+index fingerprint. The slot is fine for a
      // small VQ texture, but stomping a sentinel at tex_addr would corrupt
      // codebook entry 0 the way VERY_FAST does.
      u32 idx_addr = (orig_tex_addr + 2048) & VRAM_MASK;
      if (mod->tcw.NO_PAL.MipMapped)
        idx_addr = (orig_tex_addr + VQMipPoint[mod->tsp.TexU + 3]) & VRAM_MASK;
      u32 fp = *(u32*)&params.vram[orig_tex_addr] ^ *(u32*)&params.vram[idx_addr];
      cache_valid = (pbuff->addr == tex_addr) && (pbuff->vq_codebook_w0 == fp);
    }
    else if (stride_dyn)
    {
      cache_valid = (pbuff->addr == tex_addr)
                  && (pbuff->vq_codebook_w0 == stride_fingerprint(orig_tex_addr, h, stride_fp_pitch(mod, w, h, orig_tex_addr)));
    }
    else
    {
      // Exactly VERY_FAST's test. No shape_key: the slot is address-derived,
      // so the only texture that can alias it is one at the same address, and
      // writing it would have cleared the sentinel.
      cache_valid = (*ptex_skmp == 0xDEADBEEF) && (pbuff->addr == tex_addr);
    }
  }
  else if (CACHE_FAST())
  {
    // VQ: the codebook lives at tex_addr itself, so the VERY_FAST trick of
    // stomping tex_addr with the sentinel would corrupt codebook entry 0,
    // and watching only the codebook misses index-only updates (animated
    // VQ textures reusing the same palette). Use the same non-destructive
    // codebook+index fingerprint as CACHE_QUALITY instead — a couple of
    // extra word reads, still O(1), no VRAM writes for VQ.
    if (is_vq)
    {
      u32 idx_addr = (orig_tex_addr + 2048) & VRAM_MASK;
      if (mod->tcw.NO_PAL.MipMapped)
        idx_addr = (orig_tex_addr + VQMipPoint[mod->tsp.TexU + 3]) & VRAM_MASK;
      u32 cb_w0  = *(u32*)&params.vram[orig_tex_addr];
      u32 idx_w0 = *(u32*)&params.vram[idx_addr];
      u32 fp = cb_w0 ^ idx_w0;
      cache_valid = (pbuff->addr == tex_addr) && (pbuff->vq_codebook_w0 == fp);
    }
    else
    {
      // Same sentinel trick as VERY_FAST, plus a shape key (format, scan
      // order, stride, mip, size bits) so a different texture reusing the
      // same address/stride combo can't be served stale data — this is
      // the gap VERY_FAST plugs by disabling its cache entirely for
      // stride+scan-order textures. Validating the shape instead lets
      // CACHE_FAST keep caching those textures safely.
      u32 shape_key = tex_shape_key(mod, pixel_fmt);
      cache_valid = (*ptex_skmp == 0xDEADBEEF) && (pbuff->addr == tex_addr)
                  && (pbuff->shape_key == shape_key);
    }
  }
  else if (CACHE_NORMAL_FAMILY())
  {
    if (np)
    {
      // CACHE_NORMAL_PLUS: same slot and shape test as NORMAL (VQ included,
      // which NORMAL skips), then the content test - at most once per texture
      // per render, since nothing can write VRAM while a render decodes:
      // page stamps first (every hooked write path, one or two loads when
      // nothing moved), then the 8-probe fingerprint for SH4 stores straight
      // into the 64-bit area. No sentinel is read or written.
      cache_valid = (pbuff->addr == tex_addr)
                  && (pbuff->shape_key == tex_shape_key(mod, pixel_fmt));
      if (cache_valid && pbuff->wcheck != vram_wepoch)
      {
        np_dirty  = tex_vram_dirty(orig_tex_addr, np_span, pbuff->wepoch);
        np_fpmiss = !np_dirty
                  && pbuff->vq_codebook_w0 != tex_src_fingerprint(orig_tex_addr, np_span);
        cache_valid = !np_dirty && !np_fpmiss;
        if (cache_valid)
        {
          pbuff->wcheck = vram_wepoch;
          if (DEBUG_MESSAGE() && pbuff->waudit
              && pbuff->waudit != tex_src_hash(orig_tex_addr, np_span))
            g_texc_stale++; // measured, deliberately NOT acted on - see tex_src_hash()
        }
      }
    }
    // VQ: the codebook lives at tex_addr itself, so the VERY_FAST trick of
    // stomping tex_addr with the sentinel would corrupt codebook entry 0,
    // and watching only the codebook misses index-only updates (animated
    // VQ textures reusing the same palette). Use the same non-destructive
    // codebook+index fingerprint as below instead — a couple of extra word
    // reads, still O(1), no VRAM writes for VQ.
    else if (is_vq)
    {
      u32 idx_addr = (orig_tex_addr + 2048) & VRAM_MASK;
      if (mod->tcw.NO_PAL.MipMapped)
        idx_addr = (orig_tex_addr + VQMipPoint[mod->tsp.TexU + 3]) & VRAM_MASK;
      u32 cb_w0  = *(u32*)&params.vram[orig_tex_addr];
      u32 idx_w0 = *(u32*)&params.vram[idx_addr];
      u32 fp = cb_w0 ^ idx_w0;
      cache_valid = (pbuff->addr == tex_addr) && (pbuff->vq_codebook_w0 == fp);
    }
    else
    {
      // Same sentinel trick as VERY_FAST, plus a shape key (format, scan
      // order, stride, mip, size bits) so a different texture reusing the
      // same address/stride combo can't be served stale data — this is
      // the gap VERY_FAST plugs by disabling its cache entirely for
      // stride+scan-order textures. Validating the shape instead lets
      // CACHE_NORMAL keep caching those textures safely.
      u32 shape_key = tex_shape_key(mod, pixel_fmt);
      // CACHE_VERY_FAST_PLUS change 2 (v3): shape_key describes the FORMAT, so
      // it cannot tell that the game redrew a stride surface's contents.
      // VERY_FAST and QUALITY answer that by never caching them, which is
      // correct but re-converts 512*h texels on every draw. Hash the surface
      // instead and re-decode only when the hash moves. The sentinel is not
      // used (and not written) for these: it sits on the visible top-left
      // pixels of a scan-order surface, and it would poison probe 0 anyway.
      if (CACHE_VERY_FAST_PLUS() && stride_dyn)
      {
        cache_valid = (pbuff->addr == tex_addr)
                    && (pbuff->shape_key == shape_key)
                    && (pbuff->vq_codebook_w0 == stride_fingerprint(orig_tex_addr, h, stride_fp_pitch(mod, w, h, orig_tex_addr)));
      }
      else
      {
        cache_valid = (*ptex_skmp == 0xDEADBEEF) && (pbuff->addr == tex_addr)
                    && (pbuff->shape_key == shape_key);
      }
    }
  }
  else if (CACHE_QUALITY())
  {
    // QUALITY: corrected sentinel at orig_tex_addr.
    if (is_vq)
    {
      u32 idx_addr = (orig_tex_addr + 2048) & VRAM_MASK;
      if (mod->tcw.NO_PAL.MipMapped)
        idx_addr = (orig_tex_addr + VQMipPoint[mod->tsp.TexU + 3]) & VRAM_MASK;
      u32 cb_w0  = *(u32*)&params.vram[orig_tex_addr];
      u32 idx_w0 = *(u32*)&params.vram[idx_addr];
      u32 fp = cb_w0 ^ idx_w0;
      cache_valid = (pbuff->addr == orig_tex_addr) && (pbuff->vq_codebook_w0 == fp);
    }
    else
    {
      u32 *ptex = (u32*)&params.vram[orig_tex_addr];
      cache_valid = (*ptex == 0xDEADBEEF)
                   && (pbuff->addr == orig_tex_addr)
                   && !stride_dyn; // same test, PAL_STRIDE_FIX() applied
    }
  }
  else if (CACHE_EXTRA())
  {
    // EXTRA: duplicate of QUALITY for now.
    if (is_vq)
    {
      u32 idx_addr = (orig_tex_addr + 2048) & VRAM_MASK;
      if (mod->tcw.NO_PAL.MipMapped)
        idx_addr = (orig_tex_addr + VQMipPoint[mod->tsp.TexU + 3]) & VRAM_MASK;
      u32 cb_w0  = *(u32*)&params.vram[orig_tex_addr];
      u32 idx_w0 = *(u32*)&params.vram[idx_addr];
      u32 fp = cb_w0 ^ idx_w0;
      cache_valid = (pbuff->addr == orig_tex_addr) && (pbuff->vq_codebook_w0 == fp);
    }
    else
    {
      u32 *ptex = (u32*)&params.vram[orig_tex_addr];
      cache_valid = (*ptex == 0xDEADBEEF)
                   && (pbuff->addr == orig_tex_addr)
                   && !stride_dyn; // same test, PAL_STRIDE_FIX() applied
    }
  }
  // CACHE_EXTRA_DEBUG: cache_valid stays false, always re-decode.

  // HACK: Dino Crisis inventory item preview icon.
  if (DINO_CRISIS_INVENTORY_HACK() && orig_tex_addr == 0x242000u)
    cache_valid = false;

  if (!cache_valid)
  {
    // FRAME_PROF: this whole block is the texture cache MISS path -- twiddle,
    // VQ/palette expand, format convert, DCFlushRange. It is the prime suspect
    // for a one-frame hitch because its cost is bursty by nature: a camera cut
    // or a new opponent faults in a whole working set at once, while the frames
    // either side of it decode nothing at all and look perfectly healthy.
    FP_T0(_fp_tex0);
    const u64 _tet_dec0 = TET_TICKS(); // [TET] decode time + count, see s_tet_dec
    // [P4] why this is a miss (same attribution as the [TEXC] block below, but
    // always on and taken BEFORE pbuff->addr is overwritten further down).
    u32 p4_why = 0;
    if (p4_k >= 0)
      p4_why = stride_dyn ? 4u
             : (pbuff->addr != tex_addr && pbuff->addr != orig_tex_addr) ? 0u
             : np_dirty ? 3u
             : (np_fpmiss || (!np && !is_vq && *ptex_skmp != 0xDEADBEEF)) ? 1u
             : 2u;
    g_texc_decodes++; // always on: feeds the INFO/STATUS cache hit percentage
    if (DEBUG_MESSAGE())
    {
      // Attribute the miss. Only runs on misses, so the cost is irrelevant.
      if (stride_dyn)                                  g_texc_m_stride++;
      else if (pbuff->addr != tex_addr && pbuff->addr != orig_tex_addr)
                                                       g_texc_m_new++;
      else if (np_dirty)                               g_texc_m_dirty++;
      else if (np_fpmiss)                              g_texc_m_sent++; // NORMAL_PLUS: changed, seen by content
      else if (!np && !is_vq && *ptex_skmp != 0xDEADBEEF) g_texc_m_sent++;
      else                                             g_texc_m_shape++;
    }
    u32 *dst = dst_base;
    VramWork  = (u8*)dst;
    pbuff->has_pal = false;
    pbuff->addr    = (CACHE_VERY_FAST() || CACHE_FAST() || CACHE_NORMAL_FAMILY()) ? tex_addr : orig_tex_addr;

    if (is_vq && !CACHE_VERY_FAST())
    {
      u32 idx_addr = (orig_tex_addr + 2048) & VRAM_MASK;
      if (mod->tcw.NO_PAL.MipMapped)
        idx_addr = (orig_tex_addr + VQMipPoint[mod->tsp.TexU + 3]) & VRAM_MASK;
      u32 cb_w0  = *(u32*)&params.vram[orig_tex_addr];
      u32 idx_w0 = *(u32*)&params.vram[idx_addr];
      pbuff->vq_codebook_w0 = cb_w0 ^ idx_w0;
    }
    else if (CACHE_FAST() || CACHE_NORMAL_FAMILY())
    {
      // Non-VQ: remember the format/scan/stride/mip/size bits alongside the
      // sentinel so a future draw at the same address with a different
      // shape (e.g. a stride-selected texture) can't be served this slot's
      // stale data — see the CACHE_FAST/CACHE_NORMAL validity check above.
      pbuff->shape_key = tex_shape_key(mod, pixel_fmt);
      // PLUS: remember what the stride surface looked like, so the next draw
      // can tell whether the game repainted it. h is still the declared
      // height here — the decode switch below is what rewrites w/h.
      if (CACHE_VERY_FAST_PLUS() && stride_dyn)
        pbuff->vq_codebook_w0 = stride_fingerprint(orig_tex_addr, h, stride_fp_pitch(mod, w, h, orig_tex_addr));
    }
    // CACHE_NORMAL_PLUS: the shape for every format (VQ too), the content
    // fingerprint in place of the VQ one, and the render epoch the page stamps
    // will be compared against. Taken before the decode runs, which is safe:
    // nothing writes VRAM until this render is over.
    if (np)
    {
      pbuff->shape_key      = tex_shape_key(mod, pixel_fmt);
      pbuff->vq_codebook_w0 = tex_src_fingerprint(orig_tex_addr, np_span);
      pbuff->wepoch = pbuff->wcheck = vram_wepoch;
      pbuff->waudit = DEBUG_MESSAGE() ? tex_src_hash(orig_tex_addr, np_span) : 0u;
    }

    if(DEBUG_MESSAGE()) {
      printf("[TEX] addr=%06X fmt=%d vq=%d scan=%d mip=%d w=%d h=%d\n",
        orig_tex_addr, (int)mod->tcw.NO_PAL.PixelFmt, (int)mod->tcw.NO_PAL.VQ_Comp,
        (int)mod->tcw.NO_PAL.ScanOrder, (int)mod->tcw.NO_PAL.MipMapped, w, h);
    }

    //// 3. Format Conversion ////

    switch (mod->tcw.NO_PAL.PixelFmt)
    {
    case 0:
    case 7:
      // 0	1555 value: 1 bit; RGB values: 5 bits each
      // 7	Reserved	Regarded as 1555
      // No VQ_CMPR() branch here, unlike case 1. 1555 could use CMPR's
      // transparent mode, but it regressed on hardware - see the UNPROVEN IDEA
      // note by the VQ_CMPR() macro, and branch `vq_cmpr_1555`.
     if (mod->tcw.NO_PAL.ScanOrder)
      {
        // verify(tcw.NO_PAL.VQ_Comp==0);
        norm_text(1555);
      }
      else
      {
        // verify(tsp.TexU==tsp.TexV);
        twidle_tex(1555);
      }
      FMT = GX_TF_RGB5A3;
      break;

      // redo_argb:

    case 1:
      // 565 Format  R value: 5 bits; G value: 6 bits; B value: 5 bits
      if (mod->tcw.NO_PAL.ScanOrder)
      {
        // verify(tcw.NO_PAL.VQ_Comp==0);
        norm_text(565);
        //(&pbt,(u16*)&params.vram[sa],w,h);
        FMT = GX_TF_RGB565;
      }
      else if (VQ_CMPR() && mod->tcw.NO_PAL.VQ_Comp)
      {
        // 4 bits/texel instead of 16, so the decode fits the address-derived
        // cache slot. 565 is the only format this is offered for: CMPR has no
        // usable alpha, and 1555/4444 decode to RGB5A3, which encode_cmpr_block
        // would misread as RGB565. See texture_VQ_CMPR.
        twidle_tex_vq_cmpr(565);
        FMT = GX_TF_CMPR;
      }
      else
      {
        // verify(tsp.TexU==tsp.TexV);
        twidle_tex(565);
        FMT = GX_TF_RGB565;
      }
      break;

    case 2:
      // 4444 Format: 4 bits; RGB values: 4 bits each
      if (mod->tcw.NO_PAL.ScanOrder)
      {
        // verify(tcw.NO_PAL.VQ_Comp==0);
        // argb4444to8888(&pbt,(u16*)&params.vram[sa],w,h);
        norm_text(4444);
      }
      else
      {
        twidle_tex(4444);
      }
      FMT = GX_TF_RGB5A3;
      break;
      
    case 3:
    {
      // YUV422: 32 bits per 2 pixels (UYVY - U, Y0, V, Y1, 8 bits each).
      // The address of the texture as the game declared it, i.e. before the
      // mipmap fixup below moves it. That is the address the YUV converter
      // would have written, so it is the one to look up.
      const u32 yuv_decl_addr = tex_addr;

      if (mod->tcw.NO_PAL.MipMapped)
      {
        tex_addr += OtherMipPoint[mod->tsp.TexU + 3] * 2; // YUV422: 2 bytes/pixel
        h = w; // mipmapped textures are always square (ignore TexV), as elsewhere
      }

      // The declared texture width (w) is a power of two, and the source's real
      // per-row pixel pitch can be smaller than it - but ONLY for a texture the
      // YUV converter produced. An FMV frame is written row by row at the
      // video's native width (e.g. 320) with no padding, so decoding it at the
      // declared width shears the picture into repeated slices. A YUV422
      // texture the game uploaded to VRAM itself is stored at its declared
      // width and must be decoded at that width.
      //
      // This used to read the pitch straight out of TA_YUV_TEX_CTRL for EVERY
      // YUV422 texture (bits[5:0] = real_width/16 - 1, bits[13:8] the same for
      // the height). That register belongs to the converter unit and describes
      // whatever it was last programmed for; it says nothing about a texture
      // the game uploaded directly. A game that never programs it leaves it at
      // 0, which reads back as a real size of (0+1)*16 = 16x16: the pitch
      // collapses to 16 pixels and every row from 16 down is zero-filled by the
      // decoders below - Soul Calibur's character select went mostly black.
      // Ask the converter which regions it actually wrote instead.
      //
      // NOTE: this used to unconditionally force w=512 whenever TCW.StrideSel
      // was set, guessing that a stride-select texture's real pitch always
      // comes from a separate register rather than the declared size. That was
      // a harmless no-op while StrideSel read the wrong physical bit (see
      // acb3942 / 94639b7a) - it never fired on real game data. Now that
      // 94639b7a put StrideSel back on its real hardware bit (25, confirmed
      // against flycast's ta_structs.h), it correctly reads 1 for real
      // stride-select FMV textures, and for any one of those yuv_conv_lookup()
      // below fails to track, a blind 512 is very often NOT the real pitch -
      // tearing the frame into repeating slices, the exact alpha-0.32
      // "messy/split" FMV bug ec67c40 fixed. The declared width is the far
      // safer fallback, so StrideSel no longer assigns a width by itself here.
      //
      // What StrideSel DOES legitimately say is that the source rows are packed
      // at the pitch in TEXT_CONTROL[4:0] (x32 texels) - the actual hardware
      // rule the 512 was standing in for. yuv_stride=texctl uses that as the
      // fallback for exactly the case this comment describes (converter
      // tracking missed), applying it to the source pitch and never to w. See
      // stride_src_pitch(). yuv_stride=always still reproduces the old guess
      // verbatim for A/B.
      u32 yuv_real_w = w, yuv_real_h = h;
      g_yuv_src_stride_override = 0; // 0 = no override, decode at declared size
      g_yuv_src_real_h          = 0;

      if (YUV_STRIDE_ALWAYS())
      {
        // Legacy path: reproduces the pre-fix StrideSel->512 guess AND the
        // unconditional TA_YUV_TEX_CTRL read, kept only so that result can
        // still be reproduced for A/B on a game where auto's address gate
        // turns out to miss.
        if (mod->tcw.NO_PAL.StrideSel)
          w = yuv_real_w = 512;
        u32 cw = ((TA_YUV_TEX_CTRL & 0x3F) + 1) * 16;
        u32 ch = (((TA_YUV_TEX_CTRL >> 8) & 0x3F) + 1) * 16;
        if (cw <= w) { yuv_real_w = cw; g_yuv_src_stride_override = (int)cw; }
        if (ch <= h) { yuv_real_h = ch; g_yuv_src_real_h          = (int)ch; }
      }
      else if (YUV_STRIDE_AUTO())
      {
        u32 cw = 0, ch = 0;
        if (yuv_conv_lookup(yuv_decl_addr, &cw, &ch))
        {
          if (cw && cw <= w) { yuv_real_w = cw; g_yuv_src_stride_override = (int)cw; }
          if (ch && ch <= h) { yuv_real_h = ch; g_yuv_src_real_h          = (int)ch; }
        }
        else if (STRIDE_TEXCTL())
        {
          // Converter tracking missed this surface. The ring only holds 4 base
          // addresses, so a game that cycles more FMV buffers than that - or
          // draws a quad pointing just outside a tracked region - falls through
          // to here and would otherwise decode at the declared power-of-two
          // width, shearing the frame into repeating slices.
          //
          // TCW.StrideSel is exactly the "my rows are not the declared width"
          // flag, and the real pitch is TEXT_CONTROL[4:0] x 32 texels. This is
          // the hardware rule the old blind 512 was standing in for. It goes to
          // the SOURCE PITCH and not to w: the polygon still samples a declared
          // w x h texture and rewriting w rescales every UV in the strip, which
          // is the "messy/split FMV" bug itself rather than a fix for it.
          //
          // Nothing here can supply the real HEIGHT - TEXT_CONTROL has no such
          // field - so g_yuv_src_real_h stays 0 and the rows below the picture
          // decode as whatever VRAM holds instead of being blanked. Only the
          // converter ring knows the height; this is the fallback, not a
          // replacement for it.
          u32 sw = stride_src_pitch(mod, w, h, tex_addr);
          if (sw && sw < w) { yuv_real_w = sw; g_yuv_src_stride_override = (int)sw; }
        }
      }

      u8 *yuv_src = &params.vram[tex_addr];

      // FMV Debug
      if (fmv_debug)
      {
        printf("[YUV] ---- new YUV422 texture ----\n");
        printf("[YUV] tex_addr=%06X w=%u h=%u scan=%u mip=%u stride=%u fmv_format=%d "
               "TA_YUV_TEX_CTRL=%08X TEXT_CONTROL=%08X texctl_pitch=%u yuv_stride=%d conv=%d real_w=%u real_h=%u\n",
               tex_addr, w, h, (unsigned)mod->tcw.NO_PAL.ScanOrder,
               (unsigned)mod->tcw.NO_PAL.MipMapped,
               (unsigned)mod->tcw.NO_PAL.StrideSel, get_fmv_format_preset(),
               (u32)TA_YUV_TEX_CTRL, (u32)TEXT_CONTROL,
               (unsigned)((TEXT_CONTROL & 31) * 32), get_yuv_stride_preset(),
               g_yuv_src_stride_override != 0, yuv_real_w, yuv_real_h);

        // Dump raw bytes at the start of the source (first 16 bytes = 4 u32 words).
        u32 *raw32 = (u32*)yuv_src;
        printf("[YUV] raw words: %08X %08X %08X %08X\n",
               raw32[0], raw32[1], raw32[2], raw32[3]);

        // Decode the first 2 pixels exactly the way the planar path does,
        // so we can see if U/V/Y extraction and the YUV422() formula look sane.
        {
          u32 w0 = raw32[0];
          s32 Yu = (w0 >>  0) & 255;  // U
          s32 Y0 = (w0 >>  8) & 255;  // Y0
          s32 Yv = (w0 >> 16) & 255;  // V
          s32 Y1 = (w0 >> 24) & 255;  // Y1
          u16 c0 = (u16)YUV422(Y0, Yu, Yv);
          u16 c1 = (u16)YUV422(Y1, Yu, Yv);
          printf("[YUV] planar-style decode word0: Y0=%d Y1=%d U=%d V=%d\n", Y0, Y1, Yu, Yv);
          printf("[YUV]   -> RGB565 c0=%04X (R=%d G=%d B=%d)  c1=%04X (R=%d G=%d B=%d)\n",
                 c0, (c0>>11)&0x1F, (c0>>5)&0x3F, c0&0x1F,
                 c1, (c1>>11)&0x1F, (c1>>5)&0x3F, c1&0x1F);
        }

        // Decode the first 2x2 block exactly the way the twiddled path does,
        // so we can compare against the planar interpretation above.
        {
          u32 tw = twop(0, 0, w, h) / 4;
          u8 *p  = &yuv_src[tw * 8];
          u32 tw0 = *(u32*)&p[0];
          u32 tw1 = *(u32*)&p[4];
          // Decode through the same helper the real twiddled decoders use, so
          // the log shows what the ACTIVE yuv_twiddle_fix setting produces.
          yuv_tw_block b;
          yuv_tw_fetch(p, YUV_TW_FIX() ? 1 : 0, b);
          printf("[YUV] twiddled-style decode block0: tw_idx=%u raw=%08X %08X tw_fix=%d\n",
                 tw, tw0, tw1, YUV_TW_FIX() ? 1 : 0);
          printf("[YUV]   Y00=%d Y10=%d Y01=%d Y11=%d  U0=%d V0=%d U1=%d V1=%d\n",
                 b.Y00, b.Y10, b.Y01, b.Y11, b.Yu0, b.Yv0, b.Yu1, b.Yv1);
        }

        // ASCII brightness thumbnail of the FULL raw source (every cell is a
        // real sampled pixel, not averaged) — dense enough to actually show
        // structure like dashed lines, instead of the previous 64px-step scan
        // which could easily land entirely between thin dashes every time.
        // This directly answers whether tiling/repetition is already present
        // in the raw VRAM bytes BEFORE any CMPR/RGBA8 encode or GX upload.
        {
          u32 *raw32t = (u32*)yuv_src;
          const int COLS = 100, ROWS = 32;
          printf("[YUV] thumbnail %dx%d (luma 0-9, low..high):\n", COLS, ROWS);
          for (int r = 0; r < ROWS; r++)
          {
            char line[COLS + 1];
            u32 sy = (u32)((u64)r * h / ROWS);
            for (int c = 0; c < COLS; c++)
            {
              u32 sx = (u32)((u64)c * w / COLS) & ~1u; // even: UYVY pixel pairs
              u8 *p = &((u8*)raw32t)[(sy * w + sx) * 2];
              s32 yy = p[1]; // luma of the first pixel in the pair (byte1 = Y0)
              int level = (yy * 10) / 256; if (level > 9) level = 9; if (level < 0) level = 0;
              line[c] = (char)('0' + level);
            }
            line[COLS] = 0;
            printf("[YUV]  %s\n", line);
          }
        }
      }

      if (FMV_FORMAT_TEV())
      {
        // ---- TEV path: raw Y + UV planes, the YUV->RGB matrix runs on the
        // GPU (see FMV_FORMAT_TEV() and tev_yuv_setup_full()) ----
        // Buffer layout: I8 luma plane (w*h bytes) immediately followed by the
        // IA8 chroma plane ((w/2)*h texels * 2 bytes = w*h bytes). pbuff->tex
        // describes the luma plane; the chroma texobj is rebuilt from it at
        // bind time (yuv_tev_bind_uv) so the cache entry stays 64 bytes.
        if (mod->tcw.NO_PAL.ScanOrder)
        {
          YUV422_to_Yplane_I8_Planar (yuv_src, w, h, VramWork);
          YUV422_to_UVplane_IA8_Planar(yuv_src, w, h, VramWork + (u32)w*h);
        }
        else
        {
          YUV422_to_Yplane_I8_Twiddled (yuv_src, w, h, VramWork);
          YUV422_to_UVplane_IA8_Twiddled(yuv_src, w, h, VramWork + (u32)w*h);
        }
        FMT = GX_TF_I8;
      }
      else if (FMV_FORMAT_RGBA8())
      {
        // ---- RGBA8 path ----
        if (mod->tcw.NO_PAL.ScanOrder)
        {
          // Planar (linear scan-order) source.
          YUV422_to_RGBA8_Planar(yuv_src, w, h, VramWork);
        }
        else
        {
          // Twiddled source.
          YUV422_to_RGBA8_Twiddled(yuv_src, w, h, VramWork);
        }
        FMT = GX_TF_RGBA8;
      }
      else if (FMV_FORMAT_RGB565())
      {
        // ---- RGB565 path — cheapest per-pixel cost (direct store, no
        // block encoding, no 8-bit channel expansion) ----
        if (mod->tcw.NO_PAL.ScanOrder)
        {
          // Planar (linear scan-order) source.
          YUV422_to_RGB565_Planar(yuv_src, w, h, VramWork);
        }
        else
        {
          // Twiddled source.
          YUV422_to_RGB565_Twiddled(yuv_src, w, h, VramWork);
        }
        FMT = GX_TF_RGB565;
      }
      else
      {
        // ---- CMPR (DXT1) path — default (fmv_format == 0) ----
        if (mod->tcw.NO_PAL.ScanOrder)
        {
          // Planar (linear scan-order) source.
          YUV422_to_CMPR_Planar(yuv_src, w, h, VramWork);
        }
        else
        {
          // Twiddled source.
          YUV422_to_CMPR_Twiddled(yuv_src, w, h, VramWork);
        }
        FMT = GX_TF_CMPR;
      }

      if (DEBUG_MESSAGE())
      {
        // Dump the first few bytes of the ENCODED output too, so we can see
        // if the CMPR/RGBA8/RGB565 packing itself produced something sane.
        u8 *out = (u8*)VramWork;
        if (FMT == GX_TF_CMPR)
        {
          printf("[YUV] CMPR block0 bytes: %02X%02X %02X%02X  sel=%02X%02X%02X%02X\n",
                 out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
        }
        else if (FMT == GX_TF_RGBA8)
        {
          printf("[YUV] RGBA8 tile0 AR bytes: %02X%02X %02X%02X %02X%02X %02X%02X\n",
                 out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
          printf("[YUV] RGBA8 tile0 GB bytes: %02X%02X %02X%02X %02X%02X %02X%02X\n",
                 out[32], out[33], out[34], out[35], out[36], out[37], out[38], out[39]);
        }
        else if (FMT == GX_TF_I8) // TEV path: two raw planes, no colour math
        {
          u8 *uv = out + (u32)w*h;
          printf("[YUV] TEV Y tile0: %02X%02X%02X%02X %02X%02X%02X%02X  "
                 "UV tile0 [V|U]: %02X%02X %02X%02X %02X%02X %02X%02X\n",
                 out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7],
                 uv[0], uv[1], uv[2], uv[3], uv[4], uv[5], uv[6], uv[7]);
        }
        else // GX_TF_RGB565
        {
          printf("[YUV] RGB565 tile0 bytes: %02X%02X %02X%02X %02X%02X %02X%02X\n",
                 out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7]);
        }
      }
      break;
    }
      // 4	Bump Map	16 bits/pixel; S value: 8 bits; R value: 8 bits
    case 5: 
    {
      if(TEXTURE_4BPP_I4_STUB()){ // I4 Stub (initial code)
        // 5	4 BPP Palette	Palette texture with 4 bits/pixel
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3] / 2; // 4bpp: texels/2 bytes

        SetupPaletteForTexture(mod->tcw.PAL.PalSelect << 4, 16);

        FMT = GX_TF_I4; // Intensity 4 bit (Grayscale)
        }
      else if(TEXTURE_4BPP_OPTIMIZED()){ // BEST: LUT-baked palette decode -> GX RGB565/RGB5A3
        // Same accuracy as a full palette decode (correct ARGB8888/4444/1555
        // palettes, correct PalSelect bank — fixes counters/HUDs that CI4+TLUT
        // can't render right), but the palette is converted to GX format ONCE
        // per texture into a 16-entry u16 LUT. The inner loop is then a pure
        // table fetch: no per-pixel format switch, no conversion macros.
        //
        // Always twiddled: palette textures have NO ScanOrder bit. TCW bits
        // 21-26 are PAL.PalSelect for paletted formats (see ta_structs.h),
        // NOT Reserved/StrideSel/ScanOrder — those only exist in the NO_PAL
        // union member. Reading NO_PAL.ScanOrder here was actually reading
        // PalSelect bit 5, so any game using a 4BPP palette bank >= 32 wrongly
        // took the old linear branch and got scrambled output. Real DC
        // hardware stores palette textures twiddled, always — so this path
        // now decodes twiddled unconditionally, no branch needed.
        //
        // Other speedups vs the previous OPTIMIZED code:
        //   - Twiddle tables used via direct cached pointers (the old code
        //     memcpy'd 2x 4 KB of tables on EVERY texture decode).
        //   - Morton bit0 is Y's LSB (twop() interleaves y first), so rows
        //     y and y+1 share each source byte:
        //       nib(x, y even) = ty | tx    -> LOW  nibble
        //       nib(x, y+1)    = nib + 1    -> HIGH nibble, SAME byte
        //     Decoding two rows per pass halves the reads + table lookups.
        //   - GX tile addressing: the per-row tile/sub-tile math (y>>2, y&3,
        //     w/4) is hoisted out of the x loop.
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3] / 2; // 4bpp: texels/2 bytes

        u32  pal_fmt  = PAL_RAM_CTRL & 3;
        u32  pal_base = mod->tcw.PAL.PalSelect << 4; // PalSelect selects a 16-entry bank
        u32 *pal      = PALETTE_RAM + pal_base;

        FMT = (pal_fmt == 1) ? GX_TF_RGB565 : GX_TF_RGB5A3;

        // Bake the palette: 16 conversions total instead of w*h.
        u16 gx_pal[16];
        switch (pal_fmt)
        {
          case 1: // RGB565 -> RGB565 (direct)
            for (u32 i = 0; i < 16; i++) gx_pal[i] = (u16)(pal[i] & 0xFFFF);
            break;
          case 2: // ARGB4444 -> RGB5A3
            for (u32 i = 0; i < 16; i++) gx_pal[i] = ABGR4444((u16)(pal[i] & 0xFFFF));
            break;
          case 3: // ARGB8888 -> RGB5A3
            for (u32 i = 0; i < 16; i++)
            {
              u32 pe = pal[i];
              u8 a=(pe>>24)&0xFF, r=(pe>>16)&0xFF, g=(pe>>8)&0xFF, b=pe&0xFF;
              gx_pal[i] = (u16)(((a>>5)<<12)|((r>>4)<<8)|((g>>4)<<4)|(b>>4));
            }
            break;
          default: // ARGB1555 -> RGB5A3
            for (u32 i = 0; i < 16; i++) gx_pal[i] = ABGR1555((u16)(pal[i] & 0xFFFF));
            break;
        }

        u8  *src     = (u8 *)&params.vram[tex_addr];
        u16 *dst16   = (u16 *)VramWork;
        u32  tiles_x = w / 4; // GX 16bpp tile = 4x4 pixels

        // Twiddled decode (unconditional — see note above).
        const u32 *table_x, *table_y;
        get_twiddle_axis_tables(w, h, &table_x, &table_y);

        for (u32 y = 0; y < h; y += 2) // h is pow2 >= 8, always even
        {
          u32 row_base0 = ((y    ) >> 2) * tiles_x * 16 + ((y    ) & 3) * 4;
          u32 row_base1 = ((y + 1) >> 2) * tiles_x * 16 + ((y + 1) & 3) * 4;
          u32 ty        = table_y[y]; // even y -> Morton bit0 clear
          for (u32 x = 0; x < w; x++)
          {
            u32 nib = ty | table_x[x];     // nibble index for (x, y)
            u8  raw = src[(nib >> 1) ^ 3]; // ^3: 32-bit BE VRAM correction
            u32 col = (x >> 2) * 16 + (x & 3);
            dst16[row_base0 + col] = gx_pal[raw & 0xF]; // row y   (low nibble)
            dst16[row_base1 + col] = gx_pal[raw >> 4];  // row y+1 (high nibble)
          }
        }

        pbuff->has_pal = false; // palette baked in, GPU doesn't need a TLUT
      }
      else if (TEXTURE_4BPP_CI4_FAST()) { // 4BPP palette -> GX_TF_CI4 (Fast)
        // TLUT already loaded above — only the index nibbles are reordered here.
        //
        // Always twiddled: palette textures have NO ScanOrder bit. TCW bits
        // 21-26 are PAL.PalSelect for paletted formats (see ta_structs.h),
        // NOT Reserved/StrideSel/ScanOrder — those only exist in the NO_PAL
        // union member. Reading NO_PAL.ScanOrder here was actually reading
        // PalSelect bit 5, so any game using a 4BPP palette bank >= 32 wrongly
        // took the old linear branch and got scrambled output. Real DC
        // hardware stores palette textures twiddled, always — so this path
        // now decodes twiddled unconditionally.
        //
        // Paired-nibble loop: 2 pixels per iteration, both nibbles of each
        // GX CI4 output byte filled in a single store (no ci4_prel calls).
        // Per-axis Morton tables come from the shared cache (O(w+h) once per
        // size, zero per-decode rebuild/copy).
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3] / 2; // 4bpp: texels/2 bytes

        {
          u8 *src  = (u8 *)&params.vram[tex_addr];
          u8 *idst = (u8 *)VramWork;

          const u32 *table_x, *table_y;
          get_twiddle_axis_tables(w, h, &table_x, &table_y);

          for (u32 y = 0; y < h; y++)
          {
            u32 ty = table_y[y];
            for (u32 x = 0; x < w; x += 2)
            {
              u32 tw0  = ty | table_x[x];                         // nibble index for x
              u32 tw1  = ty | table_x[x + 1];                     // nibble index for x+1
              u8  raw0 = src[(tw0 >> 1) ^ 3];                     // ^3: 32-bit BE correction
              u8  raw1 = src[(tw1 >> 1) ^ 3];
              u8  idx0 = (tw0 & 1) ? (raw0 >> 4) : (raw0 & 0xF); // palette index for x
              u8  idx1 = (tw1 & 1) ? (raw1 >> 4) : (raw1 & 0xF); // palette index for x+1

              // Pack both indices into one GX CI4 tile byte
              // (even -> high nibble, odd -> low nibble).
              u32 tile     = (y / 8) * (w / 8) + (x / 8);
              u32 nibble   = tile * 64 + (y % 8) * 8 + (x % 8); // points at even pixel
              idst[nibble >> 1] = (u8)((idx0 << 4) | (idx1 & 0x0F));
            }
          }
        }

        FMT = GX_TF_CI4;
        pbuff->has_pal = true;
      }

      else if (TEXTURE_4BPP_CI4()) { // 4BPP palette -> GX_TF_CI4 (Accurate)
        // Untwiddle index nibbles into GX CI4 block layout via ci4_prel.
        // TLUT already loaded above — only index data written here.
        //
        // Always twiddled: palette textures have NO ScanOrder bit. TCW bits
        // 21-26 are PAL.PalSelect for paletted formats (see ta_structs.h),
        // NOT Reserved/StrideSel/ScanOrder — those only exist in the NO_PAL
        // union member. Reading NO_PAL.ScanOrder here was actually reading
        // PalSelect bit 5, so any game using a 4BPP palette bank >= 32 wrongly
        // took the old linear branch and got scrambled output. Real DC
        // hardware stores palette textures twiddled, always — so this path
        // now decodes twiddled unconditionally.
        //
        // DC nibble convention: even pixel -> LOW nibble, odd pixel -> HIGH nibble.
        // VRAM byte addressing: DC stores data in 32-bit little-endian words,
        // but the Wii's big-endian SH4 emulator stores them with full 32-bit
        // reversal (DC byte B lives at vram[B ^ 3]).
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3] / 2; // 4bpp: texels/2 bytes

        {
          u8 *src  = (u8 *)&params.vram[tex_addr];
          u8 *idst = (u8 *)VramWork;
          memset(idst, 0, w * h / 2); // clear required: nibbles are OR'd in

          const u32 *table_x, *table_y;
          get_twiddle_axis_tables(w, h, &table_x, &table_y);

          for (u32 y = 0; y < h; y++)
          {
            u32 ty = table_y[y];
            for (u32 x = 0; x < w; x++)
            {
              u32 tw_nibble = ty | table_x[x];                          // nibble index
              u8  raw       = src[(tw_nibble >> 1) ^ 3];                // ^3: BE correction
              u8  idx       = (tw_nibble & 1) ? (raw >> 4) : (raw & 0xF);
              ci4_prel(idst, x, y, w, idx);
            }
          }
        }

        FMT = GX_TF_CI4;
        pbuff->has_pal = true;
      }
      else if (TEXTURE_4BPP_RGB565()) {
          verify(mod->tcw.PAL.VQ_Comp == 0);
          if (mod->tcw.NO_PAL.MipMapped)
              tex_addr += OtherMipPoint[mod->tsp.TexU + 3] / 2; // 4bpp: texels/2 bytes

          u32  pal_fmt  = PAL_RAM_CTRL & 3;
          u32  pal_base = mod->tcw.PAL.PalSelect & ~15u;
          u32 *pal      = PALETTE_RAM + pal_base;

          FMT = (pal_fmt == 1) ? GX_TF_RGB565 : GX_TF_RGB5A3;

          u8  *src = (u8 *)&params.vram[tex_addr];
          u16 *dst = (u16 *)VramWork;

          // Precompute per-axis Morton contributions once (O(w+h)) instead of
          // calling twop(x,y,w,h) per pixel (O(w*h) — same fix applied to the
          // other 4BPP paths above; this loop was still doing it per pixel).
          const u32 *table_x, *table_y;
          get_twiddle_axis_tables(w, h, &table_x, &table_y);

          // We pull the switch OUTSIDE the loops.
          // The compiler can now optimize each loop specifically for the format.
          switch (pal_fmt) {
              case 1: // RGB565
                  for (u32 y = 0; y < h; y++) {
                      u32 ty = table_y[y];
                      for (u32 x = 0; x < w; x++) {
                          u32 tw_nibble = ty | table_x[x];
                          u8  raw = src[(tw_nibble >> 1) ^ 1];
                          u8  idx = (tw_nibble & 1) ? (raw & 0xF) : (raw >> 4);
                          dst[GX_TexOffs(x, y, w)] = (u16)(pal[idx] & 0xFFFF);
                      }
                  }
                  break;

              case 2: // ARGB4444
                  for (u32 y = 0; y < h; y++) {
                      u32 ty = table_y[y];
                      for (u32 x = 0; x < w; x++) {
                          u32 tw_nibble = ty | table_x[x];
                          u8  raw = src[(tw_nibble >> 1) ^ 1];
                          u8  idx = (tw_nibble & 1) ? (raw & 0xF) : (raw >> 4);
                          dst[GX_TexOffs(x, y, w)] = ABGR4444((u16)(pal[idx] & 0xFFFF));
                      }
                  }
                  break;

              case 3: // ARGB8888 -> RGB5A3
                  for (u32 y = 0; y < h; y++) {
                      u32 ty = table_y[y];
                      for (u32 x = 0; x < w; x++) {
                          u32 tw_nibble = ty | table_x[x];
                          u8  raw = src[(tw_nibble >> 1) ^ 1];
                          u8  idx = (tw_nibble & 1) ? (raw & 0xF) : (raw >> 4);
                          u32 pe  = pal[idx];
                          u8 a=(pe>>24)&0xFF, r=(pe>>16)&0xFF, g=(pe>>8)&0xFF, b=pe&0xFF;
                          dst[GX_TexOffs(x, y, w)] = (u16)(((a>>5)<<12)|((r>>4)<<8)|((g>>4)<<4)|(b>>4));
                      }
                  }
                  break;

              default: // ARGB1555
                  for (u32 y = 0; y < h; y++) {
                      u32 ty = table_y[y];
                      for (u32 x = 0; x < w; x++) {
                          u32 tw_nibble = ty | table_x[x];
                          u8  raw = src[(tw_nibble >> 1) ^ 1];
                          u8  idx = (tw_nibble & 1) ? (raw & 0xF) : (raw >> 4);
                          dst[GX_TexOffs(x, y, w)] = ABGR1555((u16)(pal[idx] & 0xFFFF));
                      }
                  }
                  break;
          }

          pbuff->has_pal = false; // We baked the palette in, so the GPU doesn't need it.
      }
      break;
    }
    case 6: // 8BPP Palette: 8 bits per pixel, 256-entry palette.
    {
      if(TEXTURE_8BPP_I8_STUB()) {// I8 Stub (initial code)
        // 8 BPP Palette	Palette texture with 8 bits/pixel
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3]; // 8bpp: texels == bytes

        SetupPaletteForTexture(mod->tcw.PAL.PalSelect << 4, 256);

        FMT = GX_TF_I8; // Intensity 8 bit (Grayscale)

      }
      else if(TEXTURE_8BPP_OPTIMIZED()) {
        // BEST: LUT-baked palette decode -> GX RGB565/RGB5A3.
        // Same output as TEXTURE_8BPP_RGB565 (the path that renders the
        // Crazy Taxi / Bomberman counters correctly) but faster:
        //   - Palette converted ONCE into a 256-entry u16 LUT: the inner loop
        //     is gx_pal[idx], no per-pixel format switch / ARGB8888 unpack.
        //   - Twiddle tables via direct cached pointers (old code memcpy'd
        //     8 KB of tables per decode), GX tile row addressing hoisted.
        //
        // Always twiddled: palette textures have NO ScanOrder bit. TCW bits
        // 21-26 are PAL.PalSelect for paletted formats (see ta_structs.h),
        // NOT Reserved/StrideSel/ScanOrder — those only exist in the NO_PAL
        // union member. Reading NO_PAL.ScanOrder here was actually reading
        // PalSelect bits 4-5, so any game using an 8BPP palette bank 2 or 3
        // wrongly took the old linear branch and got scrambled output. Real
        // DC hardware stores palette textures twiddled, always — so this
        // path now decodes twiddled unconditionally.
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3]; // 8bpp: texels == bytes

        u32  pal_fmt  = PAL_RAM_CTRL & 3;
        u32  pal_base = (mod->tcw.PAL.PalSelect >> 4) << 8; // bits[5:4] pick a 256-entry bank
        u32 *pal      = PALETTE_RAM + pal_base;

        FMT = (pal_fmt == 1) ? GX_TF_RGB565 : GX_TF_RGB5A3;

        // Bake the palette: 256 conversions total instead of w*h.
        static u16 gx_pal[256]; // static: keep it off the stack
        switch (pal_fmt)
        {
          case 1: // RGB565 -> RGB565 (direct)
            for (u32 i = 0; i < 256; i++) gx_pal[i] = (u16)(pal[i] & 0xFFFF);
            break;
          case 2: // ARGB4444 -> RGB5A3
            for (u32 i = 0; i < 256; i++) gx_pal[i] = ABGR4444((u16)(pal[i] & 0xFFFF));
            break;
          case 3: // ARGB8888 -> RGB5A3
            for (u32 i = 0; i < 256; i++)
            {
              u32 pe = pal[i];
              u8 a=(pe>>24)&0xFF, r=(pe>>16)&0xFF, g=(pe>>8)&0xFF, b=pe&0xFF;
              gx_pal[i] = (u16)(((a>>5)<<12)|((r>>4)<<8)|((g>>4)<<4)|(b>>4));
            }
            break;
          default: // ARGB1555 -> RGB5A3
            for (u32 i = 0; i < 256; i++) gx_pal[i] = ABGR1555((u16)(pal[i] & 0xFFFF));
            break;
        }

        u8  *src     = (u8 *)&params.vram[tex_addr];
        u16 *dst16   = (u16 *)VramWork;
        u32  tiles_x = w / 4; // GX 16bpp tile = 4x4 pixels

        // Twiddled decode (unconditional — see note above).
        // 1 byte = 1 pixel in Morton order.
        const u32 *table_x, *table_y;
        get_twiddle_axis_tables(w, h, &table_x, &table_y);

        for (u32 y = 0; y < h; y++)
        {
          u32 row_base = (y >> 2) * tiles_x * 16 + (y & 3) * 4;
          u32 ty       = table_y[y];
          for (u32 x = 0; x < w; x++)
          {
            u8 idx = src[(ty | table_x[x]) ^ 3]; // ^3: 32-bit BE VRAM correction
            dst16[row_base + (x >> 2) * 16 + (x & 3)] = gx_pal[idx];
          }
        }

        pbuff->has_pal = false; // palette baked in, GPU doesn't need a TLUT
      }
      else if(TEXTURE_8BPP_CI8_FAST()) {
        // 8BPP palette -> GX_TF_CI8  [FAST path]
        // TLUT already loaded above — only index data written here.
        //
        // Always twiddled: palette textures have NO ScanOrder bit. TCW bits
        // 21-26 are PAL.PalSelect for paletted formats (see ta_structs.h),
        // NOT Reserved/StrideSel/ScanOrder — those only exist in the NO_PAL
        // union member. Reading NO_PAL.ScanOrder here was actually reading
        // PalSelect bits 4-5, so any game using an 8BPP palette bank 2 or 3
        // wrongly took the old linear branch and got scrambled output. Real
        // DC hardware stores palette textures twiddled, always — so this
        // path now decodes twiddled unconditionally.
        //
        // Inlined tile write (no ci8_prel call); y_tile_base hoisted out of
        // the x loop; per-axis Morton tables from the shared cache.
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3]; // 8bpp: texels == bytes

        {
          u8 *src  = (u8 *)&params.vram[tex_addr];
          u8 *idst = (u8 *)VramWork;

          const u32 *table_x, *table_y;
          get_twiddle_axis_tables(w, h, &table_x, &table_y);

          u32 tiles_x = w / 8;
          for (u32 y = 0; y < h; y++)
          {
            u32 y_tile_base = (y / 4) * tiles_x * 32 + (y % 4) * 8;
            u32 ty          = table_y[y];
            for (u32 x = 0; x < w; x++)
            {
              u8  idx      = src[(ty | table_x[x]) ^ 3]; // ^3: 32-bit BE correction
              u32 byte_off = y_tile_base + (x / 8) * 32 + (x % 8);
              idst[byte_off] = idx;
            }
          }
        }

        FMT = GX_TF_CI8;
        pbuff->has_pal = true;
      }
      else if(TEXTURE_8BPP_CI8()) {
        // 8BPP palette -> GX_TF_CI8  [ACCURATE path]
        // Untwiddle index bytes into GX CI8 block layout via ci8_prel.
        // TLUT already loaded above — only index data written here.
        //
        // Always twiddled: palette textures have NO ScanOrder bit. TCW bits
        // 21-26 are PAL.PalSelect for paletted formats (see ta_structs.h),
        // NOT Reserved/StrideSel/ScanOrder — those only exist in the NO_PAL
        // union member. Reading NO_PAL.ScanOrder here was actually reading
        // PalSelect bits 4-5, so any game using an 8BPP palette bank 2 or 3
        // wrongly took the old linear branch and got scrambled output. Real
        // DC hardware stores palette textures twiddled, always — so this
        // path now decodes twiddled unconditionally.
        //
        // ^3 = full 32-bit BE word reversal (DC byte B lives at vram[B ^ 3]).
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3]; // 8bpp: texels == bytes

        {
          u8 *src  = (u8 *)&params.vram[tex_addr];
          u8 *idst = (u8 *)VramWork;

          const u32 *table_x, *table_y;
          get_twiddle_axis_tables(w, h, &table_x, &table_y);

          for (u32 y = 0; y < h; y++)
          {
            u32 ty = table_y[y];
            for (u32 x = 0; x < w; x++)
            {
              u8 idx = src[(ty | table_x[x]) ^ 3]; // ^3: 32-bit BE correction
              ci8_prel(idst, x, y, w, idx);
            }
          }
        }

        FMT = GX_TF_CI8;
        pbuff->has_pal = true;
      }
      else if (TEXTURE_8BPP_RGB565()){
        // Fully decode each indexed pixel into a GX 16bpp pixel.
        verify(mod->tcw.PAL.VQ_Comp == 0);
        if (mod->tcw.NO_PAL.MipMapped)
          tex_addr += OtherMipPoint[mod->tsp.TexU + 3]; // 8bpp: texels == bytes

        {
          u32  pal_fmt  = PAL_RAM_CTRL & 3;
          // PalSelect[5:4] selects the 256-entry bank (each bank = 256 u32 entries)
          u32  pal_base = (mod->tcw.PAL.PalSelect >> 4) << 8;
          u32 *pal      = PALETTE_RAM + pal_base;

          FMT = (pal_fmt == 1) ? GX_TF_RGB565 : GX_TF_RGB5A3;

          u8  *src = (u8 *)&params.vram[tex_addr];
          u16 *dst = (u16 *)VramWork;

          // 8BPP twiddled: 1 byte = 1 pixel in Morton order. Precompute
          // per-axis Morton contributions once (O(w+h)) instead of calling
          // twop(x,y,w,h) per pixel (O(w*h) — same fix as the 4BPP paths above).
          const u32 *table_x, *table_y;
          get_twiddle_axis_tables(w, h, &table_x, &table_y);

          for (u32 y = 0; y < h; y++)
          {
            u32 ty = table_y[y];
            for (u32 x = 0; x < w; x++)
            {
              u32 tw  = ty | table_x[x];
              u8  idx = src[tw ^ 3];  // ^3: full 32-bit BE word correction (matches CI8/I8 paths)

              u32 pe = pal[idx];
              u16 px;
              switch (pal_fmt)
              {
                case 1:  px = (u16)(pe & 0xFFFF); break;                    // RGB565  → RGB565
                case 2:  px = ABGR4444((u16)(pe & 0xFFFF)); break;          // ARGB4444→ RGB5A3
                case 3:                                                      // ARGB8888→ RGB5A3
                {
                  u8 a=(pe>>24)&0xFF, r=(pe>>16)&0xFF, g=(pe>>8)&0xFF, b=pe&0xFF;
                  px = (u16)(((a>>5)<<12)|((r>>4)<<8)|((g>>4)<<4)|(b>>4));
                  break;
                }
                default: px = ABGR1555((u16)(pe & 0xFFFF)); break;          // ARGB1555→ RGB5A3
              }
              dst[GX_TexOffs(x, y, w)] = px;
            }
          }
        }
      }
      break;
    }
    default:
      printf("Unhandled texture\n");
      // memset(temp_tex_buffer,0xFFEFCFAF,w*h*4);
    }

    if (texVQ)
    {
      // texture_VQ now fully decompresses into standard 16bpp RGB pixels —
      // same format as texture_TW. No CI8/TLUT. w,h stay full size.
      pbuff->has_pal = false;
    }

    // Generate a GX mip chain from the decoded base level (see the helpers
    // above). Only for mipmapped textures whose decoded form is plain tiled
    // 16bpp — that covers 1555/565/4444, twiddled + VQ, and the palette-baked
    // CI presets. Skipped for:
    //   * CACHE_VERY_FAST — skimp slots have no size accounting, and the
    //     chain's extra ~1/3 would raise the preset's known overlap risk;
    //   * index-only CI4/CI8 and I4/I8 outputs — palette indices can't be
    //     averaged (and intensity mips aren't worth a third code path);
    //   * YUV422 (PixelFmt 3) — FMV surfaces, allocated without chain room;
    //   * MIPMAP_OFF (default) — legacy base-level-only path, zero overhead.
    u32 mip_levels = 0;
    u32 mip_bytes  = 0;
    if (!MIPMAP_OFF()
        && mod->tcw.NO_PAL.MipMapped && !CACHE_VERY_FAST() && !pbuff->has_pal
        && (FMT == GX_TF_RGB565 || FMT == GX_TF_RGB5A3)
        && mod->tcw.NO_PAL.PixelFmt != 3
        && w == h && w >= 8)
    {
      mip_levels = GenerateMipChain16((u16*)dst, w, FMT == GX_TF_RGB565);
      mip_bytes  = MipChainExtraBytes16(w);
    }

    //// 4. Hardware Handover ////

    void *gx_pixels = (void*)dst;

    // Flush pixel data from CPU cache to RAM for GX.
    {
      u32 flush_sz;
      if      (FMT == GX_TF_CI4 || FMT == GX_TF_I4) flush_sz = w * h / 2;
      else if (FMT == GX_TF_CI8 || FMT == GX_TF_I8) flush_sz = w * h;
      else if (FMT == GX_TF_RGBA8)                   flush_sz = w * h * 4; // 32bpp
      else if (FMT == GX_TF_CMPR)                    flush_sz = w * h / 2; // DXT1 4bpp
      else                                            flush_sz = w * h * 2; // 16bpp default
      flush_sz += mip_bytes; // generated GX mip chain lives right after the base level
      // FMV TEV pair: the IA8 chroma plane sits immediately after the I8 luma
      // plane in the same allocation and is exactly as big, so one flush of
      // 2*w*h covers both. Keyed on PixelFmt (not just FMT == GX_TF_I8) so the
      // 4/8BPP I8 stub paths keep their single-plane flush.
      if (FMT == GX_TF_I8 && mod->tcw.NO_PAL.PixelFmt == 3)
        flush_sz += w * h;
      DCFlushRange(gx_pixels, (flush_sz + 31) & ~31u);
    }

    if (pbuff->has_pal)
    {
      GX_InitTexObjCI(&pbuff->tex, gx_pixels, (u16)w, (u16)h, (u8)FMT,
                      (u8)TexUV(mod->tsp.FlipU, mod->tsp.ClampU),
                      (u8)TexUV(mod->tsp.FlipV, mod->tsp.ClampV),
                      GX_FALSE, GX_TLUT0);
    }
    else
    {
      // GX_TRUE requires the mip levels packed sequentially in GX block
      // format right after the base level — exactly what GenerateMipChain16
      // produced when mip_levels > 0. Without a generated chain (indexed
      // formats, VERY_FAST, non-mipmapped), keep GX_FALSE: the DC mip offset
      // already selected the largest level and GX samples it directly.
      GX_InitTexObj(&pbuff->tex, gx_pixels, w, h, FMT,
                    TexUV(mod->tsp.FlipU, mod->tsp.ClampU),
                    TexUV(mod->tsp.FlipV, mod->tsp.ClampV),
                    mip_levels ? GX_TRUE : GX_FALSE);
    }

    if (mip_levels)
    {
      // MIPMAP_FAST uses GX_LIN_MIP_NEAR: bilinear from the nearest mip level,
      // a single texture cycle on Hollywood — near-free. MIPMAP_TRILINEAR uses
      // GX_LIN_MIP_LIN, which takes two cycles per texel and halves texture
      // fill rate. maxlod clamps to the smallest level we produced (4x4).
      // Anisotropy (opt-in, GX_ANISO_1 by default) is only iterated by the TX
      // unit when minfilt is GX_LIN_MIP_LIN, so asking for 2X/4X promotes the
      // min filter to trilinear here rather than silently doing nothing.
      u8 mip_min_filt;
      if (min_filt == GX_NEAR)
        mip_min_filt = GX_NEAR_MIP_NEAR;
      else
        mip_min_filt = (MIPMAP_TRILINEAR() || aniso != GX_ANISO_1) ? GX_LIN_MIP_LIN
                                                                  : GX_LIN_MIP_NEAR;
      GX_InitTexObjLOD(&pbuff->tex, mip_min_filt, mag_filt,
                    0.0f, (f32)mip_levels, lod_bias,
                    bias_clamp, edge_lod, aniso);
    }
    else
    {
      GX_InitTexObjLOD(&pbuff->tex, min_filt, mag_filt,
                    0.0f, 10.0f, lod_bias,
                    bias_clamp, edge_lod, aniso);
    }

    // Write sentinel.
    if (CACHE_VERY_FAST())
    {
      *ptex_skmp = 0xDEADBEEF;
    }
    else if (CACHE_VERY_FAST_PLUS())
    {
      // Same rule as FAST/NORMAL below for VQ (fingerprint only, no VRAM
      // write), but non-VQ goes through ptex_skmp — the pointer captured from
      // the ORIGINAL tex_addr before the mip-level decoders advanced it. That
      // is the exact word the validity check reads, so a mipmapped texture
      // finally registers a cache hit instead of re-decoding on every draw.
      // It also lands on the SMALLEST mip level (DC mip chains run small ->
      // large) rather than on the full-size level the decoder actually
      // samples, so the stomp is invisible as well as effective.
      if (!is_vq && !stride_dyn)
        *ptex_skmp = 0xDEADBEEF;
    }
    else if (CACHE_FAST() || CACHE_NORMAL())
    {
      // VQ validity is tracked purely via the codebook+index fingerprint
      // (stored above) — no VRAM write, so the codebook/index data the
      // decoder just read stays intact. Only stomp the sentinel for
      // non-VQ formats. NOTE: for a MIPMAPPED non-VQ texture tex_addr has
      // already been advanced past the small mip levels by the decoder, so
      // this lands somewhere the validity check never looks and the texture
      // re-decodes on every draw — CACHE_VERY_FAST_PLUS above is the gated
      // fix for that; this path is left as-is so `fast`/`normal` keep the
      // exact behaviour every tuned game preset was tested against.
      if (!is_vq)
      {
        u32 *ptex_fast = (u32*)&params.vram[tex_addr];
        *ptex_fast = 0xDEADBEEF;
      }
    }
    else if (np)
    {
      // CACHE_NORMAL_PLUS writes no sentinel: page stamps + fingerprint do its
      // job, and a re-decode triggered by a neighbouring tile would otherwise
      // decode the sentinel itself as two garbage texels.
    }
    else if (!is_vq)
    {
      u32 *ptex = (u32*)&params.vram[orig_tex_addr];
      *ptex = 0xDEADBEEF;
    }

    if(DEBUG_MESSAGE()){
      printf("Texture:%d %d %dx%d %08X --> %08X\n",
        mod->tcw.NO_PAL.PixelFmt, mod->tcw.NO_PAL.ScanOrder,
        8 << mod->tsp.TexU, 8 << mod->tsp.TexV,
        orig_tex_addr, (u32)gx_pixels);
    }

    // TMEM_CACHE(): DoRender no longer wipes the texture cache each frame, so
    // TMEM may hold stale lines for the buffer just re-decoded (same address,
    // old pixels). Invalidate here — the command lands in the FIFO before the
    // draw that samples this texture, and frames with no decodes pay nothing.
    if (TMEM_CACHE())
      GX_InvalidateTexAll();

    FP_ACC(tex, _fp_tex0);
    FP_BUMP(n_tex);
    s_tet_dec_t += TET_TICKS() - _tet_dec0;
    s_tet_dec++;
    if (p4_k >= 0) // [P4] tex_addr here is the ADVANCED one for a mipmapped texture
      p4_decoded(p4_k, orig_tex_addr, tex_addr, w, h, mod->tcw.NO_PAL.MipMapped != 0,
                 p4_k ? (u32)(mod->tcw.PAL.PalSelect >> 4) : (u32)mod->tcw.PAL.PalSelect,
                 PAL_RAM_CTRL & 3, p4_why, TET_TICKS() - _tet_dec0);
  }

  // TEX_CLAMP_FIX(): Clamp/Flip are per-POLYGON TSP bits, but the GXTexObj keeps
  // the wrap of whichever polygon decoded it and no validity check looks at them
  // (shape_key only keeps TSP bits 0-5). A tiled floor that inherits a clamp
  // smears its edge texels to infinity. Rewriting the CPU-side object is safe:
  // GX_LoadTexObj copies it into the FIFO, so queued draws keep their mode.
  if (g_tex_clamp_fix_cached)
    GX_InitTexObjWrapMode(&pbuff->tex, (u8)TexUV(mod->tsp.FlipU, mod->tsp.ClampU),
                                       (u8)TexUV(mod->tsp.FlipV, mod->tsp.ClampV));
  GX_LoadTexObj(&pbuff->tex, GX_TEXMAP0);
  LOGO_NOTE_TEXBIND(mod, &pbuff->tex, 0); // freshly decoded
  s_tex_is_yuv_tev = yuv_tev;
  if (yuv_tev)
    yuv_tev_bind_uv(&pbuff->tex);
  if (SEAM_FIX())
    SeamFixStashTexSize(&pbuff->tex);
}

static bool s_did_3d_render = false;

// Set by SPG.cpp's CalculateSync() from SPG_CONTROL/SCALER_CTL whenever the
// video timing changes. 240p (non-interlaced NTSC/PAL) modes halve the active
// vertical resolution (scale 0.5), and with the x_scaler preset on,
// SCALER_CTL's hscale bit means the TA renders at DOUBLE width — 1280 — that
// the video scaler halves 2:1 on framebuffer write (scale_x 2.0; Omicron,
// Wacky Races). DoRender() sizes the projected canvas from these.
static float g_fb_scale_x = 1.0f;
static float g_fb_scale_y = 1.0f;

void SetFbScale(float x, float y)
{
  g_fb_scale_x = x;
  g_fb_scale_y = y;
}

// ============================
// Framebuffer-present tracking (devcast-style, magic-word variant)
// ============================
//
// Some titles (notably MIL-CD / CDI selfboot 2D content) write their image
// directly into VRAM and present it via the SPG scanout, without ever issuing
// a PVR RENDER_START.  In that case StartRender() never runs and the screen
// would stay stale.  devcast handles this by presenting the VRAM framebuffer
// at vblank whenever no 3D render happened that frame (render_called / fb_dirty
// gate in Renderer_if.cpp / RenderFramebuffer()).
//
// Here we use an in-VRAM magic word instead of a host-side flag so the signal
// is tied to the actual framebuffer contents:
//
//   * When the PVR produces a frame (DoRender), we stamp FB_MAGIC into VRAM at
//     the framebuffer *write* start address (FB_W_SOF1).  This marks "the image
//     currently in VRAM was produced by the PVR and is already on screen".
//   * At vblank (VBlank) we read the magic from the framebuffer *read* start
//     address (FB_R_SOF1).  If it is still there, the on-screen image is the
//     PVR's render and there is nothing new to show.  If it is gone, the CPU
//     (or any non-PVR writer) has overwritten the framebuffer, so we present
//     the VRAM framebuffer contents.
//
// The magic is written at the very first pixel of the framebuffer; a real frame
// will normally overwrite pixel 0, which is exactly the "needs present" signal.
#define FB_PRESENT_MAGIC 0xDC4F0FB0u   // "DC4 0FB" – framebuffer-presented marker

// Linear 32-bit VRAM accessor (DC byte address -> interleaved 64-bit bank).
// Mirrors vri()/vrf() but lets us write as well as read the magic word.
static INLINE u32 fb_vram_read32(u32 addr)
{
  return *(u32 *)&params.vram[fast_ConvOffset32toOffset64(addr)];
}

static INLINE void fb_vram_write32(u32 addr, u32 val)
{
  *(u32 *)&params.vram[fast_ConvOffset32toOffset64(addr)] = val;
}

// Stamp the "already presented" marker into the framebuffer.  Called:
//   * after a PVR 3D render, at the write origin (FB_W_SOF1) — the address the
//     PVR just produced into and that the game will scan out from;
//   * after a VRAM framebuffer present, at the read origin (FB_R_SOF1) — the
//     address that was just shown.
// In both cases the marker means "the current framebuffer contents are on
// screen".  Any subsequent CPU/2D write to the framebuffer overwrites pixel 0
// (and thus the marker), which is exactly the "needs present" signal.
static INLINE void fb_stamp_present_magic_at(u32 addr)
{
  fb_vram_write32(addr & 0x00FFFFFF, FB_PRESENT_MAGIC);
}

static INLINE void fb_stamp_present_magic()
{
  fb_stamp_present_magic_at(FB_W_SOF1);
}

// True when the framebuffer read origin no longer holds our marker, i.e. the
// framebuffer was written by something other than the present path and the new
// contents still need to be shown.
static INLINE bool fb_needs_present()
{
  return fb_vram_read32(FB_R_SOF1 & 0x00FFFFFF) != FB_PRESENT_MAGIC;
}

void PresentFramebuffer();

// ============================
// Frame-skip state
// ============================

// FRAMESKIP_AUTO() / FRAMESKIP_AUTO_MAX(): drop renders while the emulator is
// behind real time, so EMULATED time keeps advancing at 100% speed even when
// the display rate collapses. The game's clocks, music and physics stay on
// schedule; only the number of frames you see goes down.
//
// Two earlier attempts and why they failed, so neither gets reinvented:
//
//   1. Timing DoRender() alone against a fixed 1/60 s budget. Never fired:
//      with ASYNC_RENDER() (default ON) DoRender() returns right after queuing
//      the display copy — both blocking GX_DrawDone() calls are skipped, and
//      the gx_sync_pending() wait at its top is a no-op because the previous
//      frame's GPU work drained while the SH4 was emulating — so the measured
//      span was CPU submit time only. It also cannot see a game that is slow
//      because of SH4/AICA emulation rather than rendering.
//
//   2. Comparing the wall-clock time between two skip decisions against the
//      emulated time between them (vblanks x frame period) and skipping when
//      the RATIO exceeded ~1.1. This fired, but it under-skipped by
//      construction, which is the "auto mode lowers the framerate but doesn't
//      restore speed" symptom. A skipped frame is cheap, so the very next
//      interval measures near 1.0 and the controller immediately stops
//      skipping. Take a 25 ms frame with a 16.7 ms target and 9 ms of render
//      in it: it settles into render/skip/render/skip, average 20.5 ms — a
//      stable 81% speed that it is perfectly happy with, because no single
//      interval ever looks bad for two frames running.
//
// The fix is to stop measuring one interval at a time. spg_PaceFrame() (SPG.cpp)
// keeps an ABSOLUTE real-time schedule — one deadline per emulated vblank,
// advanced by exactly one frame period, never re-anchored to the wake time —
// and publishes the CUMULATIVE deviation in spg_PaceErrorSec. Debt built up by
// heavy frames survives the cheap skipped frames that follow, so the skipper
// keeps dropping frames until the debt is actually repaid rather than until
// one frame happens to look cheap. In the example above it converges on the
// 2-in-3 skip rate that genuinely holds 100%, instead of stalling at 81%.
//
// The decision itself is Yabause-style bang-bang: skip while the debt exceeds
// a deadband, with a hard cap on consecutive skips so the screen can never
// freeze. The deadband is what stops it alternating skip/draw every frame on
// timer jitter; the cap sets the worst-case display rate.
//
// Sampling lives at the vblank, not here: spg_PaceFrame() runs once per
// EMULATED frame whether or not anything was drawn, so dropping renders cannot
// starve the controller of samples. This function only consumes the verdict.
//
// If a game still can't hold 100% with AUTO MAX, rendering is not the
// bottleneck — the SH4/AICA emulation alone is over budget, and frame skipping
// has nothing left to give. The lever for that case is the sh4_clock preset
// (guest underclock), not this one.

#define AUTO_DEADBAND_FRAC     0.50 // AUTO: tolerate half a frame of lateness
#define AUTO_MAX_DEADBAND_FRAC 0.25 // AUTO MAX: tighter, reacts a frame sooner
#define AUTO_CONSEC_CAP        3    // AUTO: >= 1 render in 4  -> 15 FPS floor @60Hz
#define AUTO_MAX_CONSEC_CAP    9    // AUTO MAX: >= 1 render in 10 -> 6 FPS floor

static int s_auto_consec_skips = 0;  // renders dropped since the last one that ran

static bool ShouldSkipFrame() // Returns true when the current frame should be dropped
{
    if (NO_FRAMESKIP())
        return false;

    if (FRAMESKIP_1())
    {
        frame_counter = (frame_counter + 1) & 1;
        return frame_counter != 0;
    }
    if (FRAMESKIP_2())
    {
        frame_counter = (frame_counter + 1) % 3;
        return frame_counter != 0;
    }
    if (FRAMESKIP_AUTO() || FRAMESKIP_AUTO_MAX())
    {
        // No schedule yet: SPG not programmed, or spg_PaceFrame() just
        // re-anchored on a video-mode change / reset. Render, and let the
        // pacer build a fresh baseline.
        if (spg_PaceFrameSec <= 0.0)
        {
            s_auto_consec_skips = 0;
            return false;
        }

        const bool   maxmode  = FRAMESKIP_AUTO_MAX();
        const double deadband = spg_PaceFrameSec *
            (maxmode ? AUTO_MAX_DEADBAND_FRAC : AUTO_DEADBAND_FRAC);
        const int    cap      = maxmode ? AUTO_MAX_CONSEC_CAP : AUTO_CONSEC_CAP;

        if (spg_PaceErrorSec > deadband && s_auto_consec_skips < cap)
        {
            s_auto_consec_skips++;
            return true;
        }

        // Either we're on schedule, or the cap forces a render. Note that
        // hitting the cap while still behind is the intended floor behaviour:
        // the counter resets here, the rendered frame pushes the debt back up,
        // and the next cap-length run of skips starts — a bounded worst case
        // rather than a frozen screen.
        s_auto_consec_skips = 0;
        return false;
    }

    return false;
}

// ── TRANS_SORT(): per-strip back-to-front sort of the translucent list ──────
// One record per TR strip, built by walking the lists/vertices/listModes
// parallel streams once (the same walk the draw loop does), then qsort'ed.
// Vertex::z holds W (view depth, larger = farther — see vert_base()), so
// back-to-front means descending far_w. Ties keep TA submission order via the
// vtx pointer (monotonically increasing in submission order) so 2D UI layers
// stacked at the same depth are not reshuffled. Sized like lists[] (worst
// case: every strip is translucent) — 8K * 16B = 128KB of BSS.
struct TransStripRec
{
  float far_w;     // max Vertex::z of the strip (its farthest point)
  Vertex *vtx;     // first vertex of the strip
  PolyParam *mod;  // render state in effect for this strip
  u16 count;       // vertex count (sign bit already consumed)
  s16 tr_class;    // layer tier at equal depth (0 otherwise):
                   // 4 = LAYER_BACK_TEX() named backdrop (behind everything),
                   // then LAYER_SORT()'s tiers: 3 = full-screen plate,
                   // 2 = VQ stage art, 1 = 8bpp bank 32-47, 0 = rest.
                   // -1 = LAYER_FRONT_TEX() named overlay: signed for this one
                   // value, and not a tier like the others -- it is pulled out
                   // of the depth comparison entirely (see trans_strip_cmp).
};

static TransStripRec trans_sort_recs[8 * 1024];

// hokuto_hack: Hokuto no Ken specific VRAM texture addresses (see the preset
// note at the top of the file). These refine the LAYER_SORT() tier-2 order and
// are meaningless -- actively harmful -- in any other game, which is why they
// live behind their own preset.

// Stage 1
#define HOKUTO_DEBRIS_TEX_ADDR_0 0x000E6000u // top-left corner ~x=242 y=107
#define HOKUTO_DEBRIS_TEX_ADDR_1 0x000E7800u // top-left corner ~x=370 y=107
#define HOKUTO_DEBRIS_TEX_ADDR_2 0x000E9000u // top-left corner ~x=498 y=107
#define HOKUTO_DEBRIS_TEX_ADDR_3 0x000EA800u // top-left corner ~x=242 y=235
#define HOKUTO_DEBRIS_TEX_ADDR_4 0x000EC000u // top-left corner ~x=370 y=235
#define HOKUTO_DEBRIS_TEX_ADDR_5 0x000ED800u // top-left corner ~x=498 y=235

// Stage 2
#define HOKUTO_DEBRIS_TEX_ADDR_7 0x000EF000u // top-left corner ~x=192 y=213
#define HOKUTO_DEBRIS_TEX_ADDR_8 0x000F0800u // top-left corner ~x=320 y=213
#define HOKUTO_DEBRIS_TEX_ADDR_9 0x000F2000u // top-left corner ~x=448 y=213
#define HOKUTO_DEBRIS_TEX_ADDR_10 0x000F3800u // top-left corner ~x=576 y=213
#define HOKUTO_DEBRIS_TEX_ADDR_11 0x000F5000u // top-left corner ~x=704 y=213

static inline bool hokuto_is_debris_tex(u32 addr)
{
  return addr == HOKUTO_DEBRIS_TEX_ADDR_0
      || addr == HOKUTO_DEBRIS_TEX_ADDR_1
      || addr == HOKUTO_DEBRIS_TEX_ADDR_2
      || addr == HOKUTO_DEBRIS_TEX_ADDR_3
      || addr == HOKUTO_DEBRIS_TEX_ADDR_4
      || addr == HOKUTO_DEBRIS_TEX_ADDR_5 // also stage 2's first debris tile (0xED800)
      || addr == HOKUTO_DEBRIS_TEX_ADDR_7
      || addr == HOKUTO_DEBRIS_TEX_ADDR_8
      || addr == HOKUTO_DEBRIS_TEX_ADDR_9
      || addr == HOKUTO_DEBRIS_TEX_ADDR_10
      || addr == HOKUTO_DEBRIS_TEX_ADDR_11;
}

// HOKUTO_HACK() latched once per frame, just before the qsort below: the
// comparator runs O(n log n) times and must not call through the preset getter
// on every compare. False = the address hack contributes nothing to the order.
static bool s_hokuto_addr_hack = false;

static int trans_strip_cmp(const void *a, const void *b)
{
  const TransStripRec *ra = (const TransStripRec *)a;
  const TransStripRec *rb = (const TransStripRec *)b;
  // LAYER_FRONT_TEX(): named overlays are a global LAST group, compared before
  // anything else so depth cannot keep them buried (see the macro doc at the
  // top of the file). Two front strips fall through to the normal depth /
  // submission comparison below, so the overlay's own internal order is
  // untouched -- the group is pinned after the rest, not flattened.
  {
    const bool fa = ra->tr_class < 0, fb = rb->tr_class < 0;
    if (fa != fb) return fa ? 1 : -1;
  }
  if (ra->far_w > rb->far_w) return -1; // farther strips draw first
  if (ra->far_w < rb->far_w) return 1;
  // layer_sort layer tier: at equal depth, background plates (3) draw before
  // stage art (2) before stage sprites (1) before everything else (0).
  // Always 0 with the preset off.
  if (ra->tr_class > rb->tr_class) return -1;
  if (ra->tr_class < rb->tr_class) return 1;
  // Within tier 2 (VQ stage art) only: some of the grid is opaque
  if (ra->tr_class == 2 && rb->tr_class == 2)
  {
    // hokuto_hack: HOKUTO_DEBRIS_TEX_ADDR_0 should not be seen — park it
    // behind everything else in the tier. Address-keyed, HnK only.
    if (s_hokuto_addr_hack)
    {
      bool ra_hidden_tile = ((ra->mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK) == HOKUTO_DEBRIS_TEX_ADDR_0;
      bool rb_hidden_tile = ((rb->mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK) == HOKUTO_DEBRIS_TEX_ADDR_0;
      if (ra_hidden_tile && !rb_hidden_tile) return -1;
      if (!ra_hidden_tile && rb_hidden_tile) return 1;
    }

    // Opaque REPLACE art draws before blended art. Keyed on render state, so
    // this stays part of layer_sort itself.
    bool ra_replace = ra->mod->tsp.SrcInstr == 1 && ra->mod->tsp.DstInstr == 0;
    bool rb_replace = rb->mod->tsp.SrcInstr == 1 && rb->mod->tsp.DstInstr == 0;
    if (ra_replace && !rb_replace) return -1;
    if (!ra_replace && rb_replace) return 1;

    // hokuto_hack: within the non-REPLACE (blend) bucket, HnK's debris pile
    // (see hokuto_is_debris_tex() above) draws before — behind — other
    // translucent VQ scenery sharing this tier.
    if (s_hokuto_addr_hack && !ra_replace && !rb_replace)
    {
      bool ra_debris = hokuto_is_debris_tex((ra->mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
      bool rb_debris = hokuto_is_debris_tex((rb->mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
      if (ra_debris && !rb_debris) return -1;
      if (!ra_debris && rb_debris) return 1;
    }
  }
  // stable tie-break: original submission order
  if (ra->vtx < rb->vtx) return -1;
  if (ra->vtx > rb->vtx) return 1;
  return 0;
}

// puyo_hack: Puyo Puyo 4's own two backdrop VRAM addresses (see PUYO_HACK()'s
// doc near LAYER_BACK_TEX() above). Two UNRELATED backdrops on two different
// screens, both submitted AFTER the content standing in them, so both need
// layer_back_tex's tier-4 treatment. Meaningless -- and could mis-fire -- in
// any other game, which is why they live behind their own preset instead of
// the general layer_back_tex cfg key, exactly like HOKUTO_DEBRIS_TEX_ADDR_*
// above lives behind HOKUTO_HACK().
#define PUYO_BACKDROP_TEX_PLAYFIELDS 0x118000u // gameplay: the two playfields, puyos go dim behind the grid
#define PUYO_BACKDROP_TEX_INTRO      0x054000u // intro/main screen: fading UI/logo pieces get buried under it

// Fixed GX scratch texture, always 640x480 RGB565 (4x4 tiled), 32-byte aligned
// as EFB-copy destinations must be. Shared (file scope) between
// PresentFramebuffer() below — which decodes the DC framebuffer into it — and
// the RENDER_TO_TEXTURE() write-back — which uses it as the GX_CopyTex
// destination. Both users finish with the buffer within their own call and
// both run on the SH4 thread, so sharing is safe and saves 600 KB of BSS.
#define FB2D_W 640
#define FB2D_H 480
static u16 fb2d_tex[FB2D_W * FB2D_H] ATTRIBUTE_ALIGN(32);

// ── RENDER_TO_TEXTURE() state ────────────────────────────────────────────────
// Set by StartRender() around the DoRender() call for an RTT frame; DoRender()
// swaps its canvas/viewport to the RTT target size and hands its tail to
// rtt_copy_efb_to_vram() instead of copying to the display.
static bool s_rtt_pass = false;
static u32  s_rtt_w = 0;   // RTT target size, from FB_X_CLIP / FB_Y_CLIP
static u32  s_rtt_h = 0;
#if RTT_DEBUG_LOG
static u32 s_rtt_drawn = 0, s_rtt_skipped = 0, s_rtt_probe_n = 0;
static float s_rtt_bx0, s_rtt_bx1, s_rtt_by0, s_rtt_by1;
#endif
static u32  s_rtt_x = 0;   // ... and its ORIGIN: the clip is a window into the
static u32  s_rtt_y = 0;   // normal screen space, not a canvas of its own

// ── Per-strip user tile clip (listTileClip[]) ────────────────────────────────
// DC-pixel → EFB-pixel mapping of the current DoRender() pass, stored by the
// viewport block below and used by apply_tile_clip() to turn a strip's user
// tile clip into a GX scissor.
static float s_clip_sx = 1.f, s_clip_sy = 1.f; // DC px → EFB px scale
static float s_clip_ox = 0.f, s_clip_oy = 0.f; // EFB px offset (viewport origin)
static u32 s_tileclip_applied = 0; // packed tileclip currently in the GX scissor

// SPLIT_COMPOSE(): the EFB band the pass currently in flight owns, in EFB
// pixels. Everything the pass draws — background included — is scissored to it
// so it cannot touch the other viewport's half of the frame. Off for an
// ordinary full-screen pass, in which case none of it applies.
static bool s_cmp_scissor_on = false;
static s32  s_cmp_sx0 = 0, s_cmp_sy0 = 0, s_cmp_sx1 = 0, s_cmp_sy1 = 0;

// Open the GX scissor to whatever the pass in flight is allowed to touch: the
// compose band, or the whole EFB. Also drops apply_tile_clip's cache, which no
// longer describes the applied rect.
static void split_open_scissor()
{
  if (s_cmp_scissor_on)
    GX_SetScissor((u32)s_cmp_sx0, (u32)s_cmp_sy0,
                  (u32)(s_cmp_sx1 - s_cmp_sx0), (u32)(s_cmp_sy1 - s_cmp_sy0));
  else
    GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
  s_tileclip_applied = 0;
}

// Apply a strip's user tile clip as a GX scissor. Mode 2 (inside): scissor =
// rect, clamped to the EFB. Mode 0/1 (disabled/reserved): full EFB. Mode 3
// (outside — draw only OUTSIDE the rect) cannot be expressed as one GX
// scissor rect and is drawn unclipped; splitscreen games only use inside mode.
// Under SPLIT_COMPOSE() every result is further clipped to the pass's band —
// preset 3 (both mechanisms) is exactly a per-poly clip inside a partial pass.
static void apply_tile_clip(u32 tc)
{
  if ((tc >> 30) != 2)
    tc = 0;
  if (tc == s_tileclip_applied)
    return;
  s_tileclip_applied = tc;
  if (tc == 0)
  {
    if (s_cmp_scissor_on)
      GX_SetScissor((u32)s_cmp_sx0, (u32)s_cmp_sy0,
                    (u32)(s_cmp_sx1 - s_cmp_sx0), (u32)(s_cmp_sy1 - s_cmp_sy0));
    else
      GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
    return;
  }
  // Tile units are 32 DC pixels; max is inclusive.
  float x0 = (float)((tc >> 24) & 63) * 32.f;
  float y0 = (float)((tc >> 16) & 31) * 32.f;
  float x1 = (float)(((tc >> 8) & 63) + 1) * 32.f;
  float y1 = (float)((tc & 31) + 1) * 32.f;
  s32 ex0 = (s32)(s_clip_ox + x0 * s_clip_sx);
  s32 ey0 = (s32)(s_clip_oy + y0 * s_clip_sy);
  s32 ex1 = (s32)(s_clip_ox + x1 * s_clip_sx + 0.5f);
  s32 ey1 = (s32)(s_clip_oy + y1 * s_clip_sy + 0.5f);
  if (ex0 < 0) ex0 = 0;
  if (ey0 < 0) ey0 = 0;
  if (ex1 > (s32)rmode->fbWidth)   ex1 = (s32)rmode->fbWidth;
  if (ey1 > (s32)rmode->efbHeight) ey1 = (s32)rmode->efbHeight;
  if (s_cmp_scissor_on)
  {
    // Never wider than the band this pass owns (see split_open_scissor).
    if (ex0 < s_cmp_sx0) ex0 = s_cmp_sx0;
    if (ey0 < s_cmp_sy0) ey0 = s_cmp_sy0;
    if (ex1 > s_cmp_sx1) ex1 = s_cmp_sx1;
    if (ey1 > s_cmp_sy1) ey1 = s_cmp_sy1;
  }
  if (ex1 <= ex0 || ey1 <= ey0)
  {
    // Fully clipped away: park the scissor on a 1px corner so nothing shows.
    ex0 = 0; ey0 = 0; ex1 = 1; ey1 = 1;
  }
  GX_SetScissor((u32)ex0, (u32)ey0, (u32)(ex1 - ex0), (u32)(ey1 - ey0));
}

// ── SPLIT_COMPOSE(): multi-pass split-screen composition ─────────────────────
//
// See the preset doc at the top of the file for what this is for. The problem
// it solves: a game that renders one RENDER_START per player viewport gets each
// of those presented as a whole frame by the legacy path, so the screen shows
// player 1, then player 2, then player 1 — the flicker. What must happen
// instead is what the real PVR does: every pass writes only its own band of the
// framebuffer, the rest of the framebuffer keeps what the previous pass put
// there, and the assembled image is scanned out once.
//
// On Hollywood the assembled image lives in the EFB between passes. The EFB is
// only cleared by the clear-on-copy of GX_CopyDisp, so simply NOT copying after
// a partial pass leaves the earlier passes intact for free — the whole trick is
// deciding which passes are partial, where each one belongs, and when the frame
// is finished.
//
// A pass's band is derived from three sources, in the order the hardware
// applies them:
//   * FB_X_CLIP / FB_Y_CLIP — the PVR's pixel write clip. The usual mechanism
//     and the one trusted first.
//   * the region array — the tile list the ISP/TSP walk. Consulted only when
//     the pixel clip says "whole screen", because it is the less certain parse
//     of the two (see split_region_bounds).
//   * FB_W_SOF1 — a game may render every viewport at screen y 0 and place it
//     by writing to a bumped framebuffer address instead. The delta against the
//     frame's first pass, divided by FB_W_LINESTRIDE, is that placement in
//     scanlines, and the pass's GX viewport is shifted down by it.
//
// The frame is presented when its passes cover the canvas, when a new pass
// lands on ground an earlier one already covered (i.e. the next frame has
// started), or at the vblank — whichever comes first.

// Canvas DoRender() last projected onto, in DC pixels. Published by DoRender
// rather than recomputed here: deriving it takes half a dozen presets and two
// video registers, and it only ever changes on a video-mode switch, so the
// one-pass lag of reading last pass's value is not observable.
static float s_cmp_canvas_w = 640.f;
static float s_cmp_canvas_h = 480.f;

static bool s_cmp_pass   = false; // a partial pass is in DoRender() right now
static bool s_cmp_active = false; // a composed frame is started and unpresented
static u32  s_cmp_base   = 0;     // FB_W_SOF1 of that frame's first pass
static u32  s_cmp_passes = 0;     // partial passes accumulated into it
static bool s_cmp_skip   = false; // frameskip verdict, taken once for the FRAME
// Destination rects accumulated into the frame so far (DC framebuffer pixels),
// kept INDIVIDUALLY rather than as one bounding box: with a box, a 4-way
// split's fourth quadrant "overlaps" the box of the first three (already the
// whole screen) and the frame was flipped three-quarters drawn — the 3P/4P
// flicker (Magforce Racing, South Park Rally; same finding as the unmerged
// quake3-splitscreen branch, aaaf03c). A frame with more passes than
// CMP_MAX_RECTS stops recording and relies on the coverage test and the
// vblank backstop. Plus the summed pass areas the "frame is covered" test uses.
#define CMP_MAX_RECTS 8
static s32  s_cmp_rc[CMP_MAX_RECTS][4]; // x0, y0, x1, y1 (inclusive)
static u32  s_cmp_rc_n = 0;
static u32  s_cmp_cov_area = 0;
// Pass count as of the previous vblank, so the vblank backstop can tell a frame
// the game has finished adding to from one it is still building. 0xFFFFFFFF =
// nothing in progress. Without this, a vblank landing between two viewport
// passes — which is exactly what a scene heavy enough to miss 60 FPS does —
// would flip half a frame to screen and put the flicker straight back.
static u32  s_cmp_vb_passes = 0xFFFFFFFFu;
// Destination rect of the pass in flight, in DC framebuffer pixels, and the
// scanline shift its geometry needs to land there. DoRender() turns these into
// the GX viewport origin and s_cmp_s* EFB scissor.
static u32   s_cmp_dx0 = 0, s_cmp_dy0 = 0, s_cmp_dx1 = 0, s_cmp_dy1 = 0;
static float s_cmp_shift_y = 0.f;

// The first passes after the preset is switched on are logged, then it goes
// quiet by itself (see the "quiet diagnostics" rule). A game whose scheme this
// does not recognise can then be diagnosed straight from /ndclog.txt — the
// [2P] lines carry every register the decision was made from — without needing
// a debug build.
#define SPLIT_LOG_PASSES 80
static u32 s_cmp_log_seen = 0;
static int s_cmp_log_preset = -1;

// Walk the PVR region array and return the tile rectangle this render writes,
// in DC screen pixels.
//
// One entry per 32x32 tile: a control word (bits 2..7 tile X, 8..13 tile Y,
// bit 31 = last entry) followed by the per-list pointers — 5 words for a
// type-1 region header, 6 for type-2 (the extra punch-through pointer). Which
// one a game uses is selected by FPU_PARAM_CFG, but rather than bet on a bit
// position in a register this port has never verified against hardware, BOTH
// strides are walked and the one that VALIDATES is taken: the walk has to find
// the terminator, and the entries have to tile a solid rectangle exactly
// (count == width * height in tiles). A wrong stride reads its control word out
// of the middle of a list pointer and essentially never satisfies both, so a
// failure to agree returns false and the caller falls back on the pixel clip.
static bool split_region_bounds(u32 *ox0, u32 *oy0, u32 *ox1, u32 *oy1)
{
  const u32 base = REGION_BASE & VRAM_MASK & ~3u;
  if (base == 0)
    return false;

  for (int variant = 0; variant < 2; variant++)
  {
    const u32 step = (variant == 0 ? 5u : 6u) * 4u;
    u32 tx0 = 63, ty0 = 63, tx1 = 0, ty1 = 0, n = 0;
    u32 addr = base;
    bool terminated = false;

    for (u32 i = 0; i < 2048u; i++)
    {
      if (addr + step > (u32)VRAM_SIZE)
        break;
      const u32 ctrl = vri(addr);
      const u32 tx = (ctrl >> 2) & 63;
      const u32 ty = (ctrl >> 8) & 63;
      if (tx < tx0) tx0 = tx;
      if (tx > tx1) tx1 = tx;
      if (ty < ty0) ty0 = ty;
      if (ty > ty1) ty1 = ty;
      n++;
      if (ctrl & 0x80000000u) { terminated = true; break; }
      addr += step;
    }

    if (!terminated || n == 0 || tx1 < tx0 || ty1 < ty0)
      continue;
    if (n != (tx1 - tx0 + 1) * (ty1 - ty0 + 1))
      continue; // entries don't tile a solid rectangle: wrong stride

    *ox0 = tx0 * 32;
    *oy0 = ty0 * 32;
    *ox1 = tx1 * 32 + 31;
    *oy1 = ty1 * 32 + 31;
    return true;
  }
  return false;
}

// Band this render pass writes, in DC framebuffer pixels, plus the scanline
// offset its geometry has to be shifted by to land there. Returns false when
// the pass covers the whole canvas — i.e. it is an ordinary frame and none of
// the composition machinery applies to it.
// rgn_dbg[4] receives the region array's own x0,y0,x1,y1 for the [2P] log
// (left untouched when the array could not be parsed), whether or not the
// result was applied.
static bool split_pass_window(u32 *ox0, u32 *oy0, u32 *ox1, u32 *oy1, u32 *oshift,
                              u32 *rgn_dbg)
{
  const s32 cw = (s32)s_cmp_canvas_w;
  const s32 ch = (s32)s_cmp_canvas_h;
  if (cw < 64 || ch < 64)
    return false;

  s32 x0 = 0, y0 = 0, x1 = cw - 1, y1 = ch - 1;
  bool clipped = false;

  // 1. FB_X_CLIP / FB_Y_CLIP (extracted by hand rather than through the
  //    bitfields — see the ISP_BACKGND_T note in DoRender about big-endian
  //    unions on the Wii).
  {
    const u32 xc = FB_X_CLIP.full, yc = FB_Y_CLIP.full;
    const s32 cx0 = (s32)(xc & 0x7FF),  cx1 = (s32)((xc >> 16) & 0x7FF);
    const s32 cy0 = (s32)(yc & 0x3FF),  cy1 = (s32)((yc >> 16) & 0x3FF);
    // Only a clip that intersects the canvas says anything: a game that leaves
    // a 480-line clip in place while we project a 240-line 240p canvas is not
    // asking for a sub-rect, it just never reprogrammed the register.
    if (cx1 >= cx0 && cy1 >= cy0 && cx0 < cw && cy0 < ch)
    {
      if (cx0 > x0) { x0 = cx0; clipped = true; }
      if (cx1 < x1) { x1 = cx1; clipped = true; }
      if (cy0 > y0) { y0 = cy0; clipped = true; }
      if (cy1 < y1) { y1 = cy1; clipped = true; }
    }
  }

  // 2. Region array — only when the pixel clip declared nothing, so a misparse
  //    can never shrink a window the clip already got right. (Also walked while
  //    the diagnostic is still logging, so the log can say what it would have
  //    found; a few hundred VRAM reads on 80 passes total.)
  if (!clipped || s_cmp_log_seen < SPLIT_LOG_PASSES)
  {
    u32 rx0, ry0, rx1, ry1;
    if (split_region_bounds(&rx0, &ry0, &rx1, &ry1))
    {
      rgn_dbg[0] = rx0; rgn_dbg[1] = ry0; rgn_dbg[2] = rx1; rgn_dbg[3] = ry1;
      const s32 rw = (s32)rx1 - (s32)rx0 + 1;
      const s32 rh = (s32)ry1 - (s32)ry0 + 1;
      // A real viewport is a decent fraction of the screen (a 4-player split is
      // still a quarter); anything tinier is a misparse or a render this has no
      // business touching.
      if (!clipped && rw >= cw / 8 && rh >= ch / 8 && (s32)rx0 < cw && (s32)ry0 < ch)
      {
        if ((s32)rx0 > x0) { x0 = (s32)rx0; clipped = true; }
        if ((s32)rx1 < x1) { x1 = (s32)rx1; clipped = true; }
        if ((s32)ry0 > y0) { y0 = (s32)ry0; clipped = true; }
        if ((s32)ry1 < y1) { y1 = (s32)ry1; clipped = true; }
      }
    }
  }

  if (x1 >= cw) x1 = cw - 1;
  if (y1 >= ch) y1 = ch - 1;
  if (x1 < x0 || y1 < y0)
    return false; // degenerate: treat as an ordinary pass rather than draw nothing

  // 3. FB_W_SOF1 placement. Measured against the frame already in progress, so
  //    the first pass of a frame is always shift 0 by construction.
  u32 shift = 0;
  if (s_cmp_active)
  {
    const u32 stride = (FB_W_LINESTRIDE & 0x1FF) * 8; // register unit = 8 bytes
    const u32 sof    = FB_W_SOF1 & VRAM_MASK;
    if (stride != 0 && sof > s_cmp_base)
    {
      const u32 d = sof - s_cmp_base;
      if ((d % stride) == 0)
      {
        const u32 lines = d / stride;
        if (lines > 0 && (s32)lines < ch)
          shift = lines;
      }
    }
  }

  *ox0 = (u32)x0; *oy0 = (u32)y0;
  *ox1 = (u32)x1; *oy1 = (u32)y1;
  *oshift = shift;
  return clipped || shift != 0;
}

// Does this partial pass land on ground the frame in progress already covered
// — i.e. is it the NEXT frame's first viewport, so the current one is finished?
// Only a real overlap counts: more than a quarter of the pass's own area.
// Neighbouring viewports whose inclusive clips share their boundary line
// overlap by a sliver, and that sliver is not a new frame. Magforce Racing 2P
// (2026-11-11 [VPS] log): top pass YCLIP 0..255, bottom pass YCLIP 255..543,
// same FB_W_SOF1 — the old any-overlap test saw row 255 twice and presented
// every pass on its own (cmp=1/1 on every pass), i.e. exactly the alternating
// top-only / bottom-only flicker this mode exists to remove. The next frame's
// first viewport repeats an earlier pass's band, so it still overlaps ~100%.
// Measured against each recorded rect (s_cmp_rc), summed — never against their
// bounding box, which swallows a 4-way split's last quadrant.
static bool split_pass_overlaps_frame(s32 x0, s32 y0, s32 x1, s32 y1)
{
  if (!s_cmp_active)
    return false;
  u32 inter = 0;
  for (u32 i = 0; i < s_cmp_rc_n; i++)
  {
    const s32 *r = s_cmp_rc[i];
    const s32 ix0 = x0 > r[0] ? x0 : r[0];
    const s32 iy0 = y0 > r[1] ? y0 : r[1];
    const s32 ix1 = x1 < r[2] ? x1 : r[2];
    const s32 iy1 = y1 < r[3] ? y1 : r[3];
    if (ix1 >= ix0 && iy1 >= iy0)
      inter += (u32)(ix1 - ix0 + 1) * (u32)(iy1 - iy0 + 1);
  }
  const u32 area = (u32)(x1 - x0 + 1) * (u32)(y1 - y0 + 1);
  return inter * 4 > area;
}

// Put the assembled frame on screen. This is DoRender()'s display tail with the
// drawing removed: every pass of the frame already went through DoRender, and
// what they left in the EFB is the finished picture.
static void split_compose_present()
{
  if (!s_cmp_active)
    return;
  const u32 base = s_cmp_base;
  const bool drawn = (s_cmp_passes != 0) && !s_cmp_skip;
  s_cmp_active = false;
  s_cmp_passes = 0;
  s_cmp_rc_n = 0;
  s_cmp_cov_area = 0;
  s_cmp_vb_passes = 0xFFFFFFFFu;
  if (!drawn)
    return; // frame was skipped: nothing was rendered into the EFB to show

  // The last pass left its band in the GX scissor. The EFB copy is driven by
  // GX_SetDispCopySrc rather than the scissor, but the next path to draw
  // anything would inherit the sub-rect, so put it back before leaving.
  s_cmp_scissor_on = false;
  split_open_scissor();

  const bool async_render = ASYNC_RENDER();
  const bool vflip = VBL_FLIP_FIX(); // flip at the vblank, not now (see the macro)
  if (vflip && ((s_gx_pending && s_gx_pending_vf) || s_vf_pending))
    s_toyr_vrep++; // [TOYR]: a frame of this vblank is replaced before it was shown
  if (!async_render)
    fp_GX_DrawDone();

  GX_CopyDisp(frameBuffer[fb], GX_TRUE);
  if (async_render)
  {
    s_gx_done_irq = false; // must clear BEFORE queuing the token (irq race)
    GX_SetDrawDone();
    s_gx_pending = true;
    s_gx_pending_fb = fb;
    s_gx_pending_vf = vflip;
    if (!vflip)
      fb ^= 1;
  }
  else
  {
    fp_GX_DrawDone(); // wait for the copy before the CPU draws the FPS text
    DrawXfbStatusOverlays(frameBuffer[fb]);
    if (vflip)
      s_vf_pending = true;   // VBlank() flips it
    else
    {
      s_vf_pending = false;
      VIDEO_SetNextFramebuffer(frameBuffer[fb]);
      VIDEO_Flush();
    }
  }

  s_did_3d_render = true;
  s_vbl_3d_present = true; // VBL_FB_FIX(): this vblank must not blit VRAM over it
  s_toyr_cmp++;
  // Stamp the frame's ORIGIN, not FB_W_SOF1: the last pass may have been
  // writing partway down the framebuffer, and VBlank() looks for the marker at
  // the scanout origin.
  fb_stamp_present_magic_at(base);
  wii_audio_frame();
  FrameCount++;
}

// ── AUTOSORT(): per-pixel translucent depth peeling ─────────────────────────
// See the preset doc at the top of the file for the algorithm. Everything
// here is the fixed-function plumbing: the Z snapshot buffers the select
// pass compares against, the two fragment-depth ramp textures, and the TEV
// compare chain.

#define AS_MAX_PEELS 4

// ── [AS] probe: is the peeling running, and does the Z snapshot hold Z? ─────
// The peeling has never been observed WORKING on hardware. The only Wii test
// was Hokuto no Ken, where AUTOSORT() self-gates OFF (LAYER_SORT), so "autosort
// does nothing" still has four indistinguishable explanations. This probe
// separates them in ONE run: it prints the frame gate, then reads each peel's
// Z snapshot back on the CPU right after the EFB copy and says what is in it.
//
//   [AS] f=... line      peels=0 means the preset never reached the walk at
//                        all -- the reason is on the same line (ready=0 = the
//                        MEM2/Z24 init failed, TR=0 = no translucent list,
//                        rtt=1 / layer_sort=1 = a gate took it).
//   peel0 snapshot       is the OPAQUE depth. z16=0..0 (far0 = every sample)
//                        means no depth survived the opaque pass, OR the
//                        Z8/Z8M copies do not do what the code assumes
//                        (hardware assumption 2) -- in which case peel 0's
//                        compare is meaningless and every TR fragment passes.
//   peelN snapshot       is peel N-1's SELECTION. Read it against the park
//                        value printed on the same line:
//                          atPark ~= n   the select pass killed EVERYTHING;
//                                        the TEV GR16 compare (hardware
//                                        assumption 1) is the suspect.
//                          same as peel0 the near-park quad never landed.
//                          a real spread selection WORKS.
//
// VERDICT (2026-09-04, autosort=4): THE PEELING WORKS. Puyo's menu frame
// (W=99.9..466.5) walked the layers exactly as designed --
//   peel0 ref avg=0     atPark=0    opaque depth, far everywhere
//   peel1 ref avg=12541 atPark=147  621/768 samples got a 1st layer
//   peel2 ref avg=40307 atPark=455  313/768 got a 2nd, all strictly NEARER
//   peel3 ref avg=64082 atPark=750   18/768 got a 3rd
// -- monotonically nearer each peel with a shrinking pixel count, which is the
// signature of real depth peeling and confirms the TEV GR16 compare (hardware
// assumption 1) reads the stage's COLOUR a/b inputs as the code assumes. All
// three original hardware assumptions are now settled; none was wrong.
//
// The same capture also explains why this preset looks like it does nothing on
// the two games it has ever been tried on: Hokuto no Ken reports
// "peel1 ref: z16=6..6 atPark=0" -- the ENTIRE screen at one depth value, so
// peel 1 finds nothing and peeling degenerates to a single layer. Puyo's
// gameplay frames sit in the degenerate W=0.0001..100100 guard range for the
// same reason. Neither game can be ordered by depth by any means; that is what
// layer_sort/list_order/layer_back_tex are for. Judge this preset on a game
// with genuine translucent overlaps at DIFFERENT depths.
//
// Flip to 1 and rebuild to arm it; nothing else needs changing, and it
// self-quiets to one burst every AS_DBG_QUIET frames (see
// feedback-quiet-diagnostics in project memory). The readback forces a
// GX_DrawDone() per peel, so expect it to be slow while armed.
#define AUTOSORT_DEBUG_LOG 0
#define AS_DBG_BURST     2    // frames per burst
#define AS_DBG_QUIET   240    // frames of silence between bursts
#define AS_DBG_GRID_X   32    // census sample grid across the EFB
#define AS_DBG_GRID_Y   24
// Round 2. The first capture came back with the reference all zero on BOTH
// peels, which has exactly two explanations and they need opposite fixes:
//   * the EFB->MEM2 Z copy never lands, so every compare is against 0 (the
//     buffers still hold as_init()'s memset) -- the peeling is dead, and this
//     is the bug;
//   * the copy is fine and the scene genuinely sits at screen depth 0 (a
//     full-screen TR quad at the far plane, which by definition is where
//     vtx_max_Z is) -- the peeling is working and the problem is elsewhere.
// This re-copies the Z buffer immediately after the near-park quad, which just
// wrote a KNOWN depth to every pixel. Reads back park => the copy path works.
// Reads back 0 => the copy is the bug.
//
// ANSWERED (2026-09-04). "PARKED Z: z16=65503..65503 atPark=768 poison=0" —
// the near-park quad writes Z correctly and the EFB->MEM2 copy lands exactly.
// The zeros that started this hunt were DOLPHIN, not this code: "Defer EFB
// Copies to RAM" (Hacks tab, on by default) keeps EFB copies in the texture
// cache and never writes the RAM the CPU then reads. See the [RTT] note above.
// Also settled in the same capture:
//   * GX_TF_Z8 / GX_CTF_Z8M do work; Z24X8 was never needed. The probe read
//     ARGB ff ff df 40 against park=65503=0xFFDF, so Z24 = 0xFFDF40 and the
//     channel order is R=Z[23:16], G=Z[15:8], B=Z[7:0], A=ff — worth keeping
//     for the exact-16-bit ramp rework, which wants one lookup instead of two.
//   * peel0's reference reads 0 (far) across the whole screen in these scenes:
//     nothing opaque stamps depth, so every TR fragment correctly passes the
//     "in front of opaque" test.
//
// Now OFF, and it must stay off to measure the peeling: the copy it does lands
// in the very buffers the select pass compares against, replacing the real
// reference with the park value (~65503) — against which almost no fragment can
// compare GREATER, so the kill wipes out every fragment and nothing is ever
// selected. Any "peel1 ref" line captured with this at 1 says nothing about
// whether the peeling works.
#define AS_DBG_PARK_CHECK 0

// Z snapshot of the compare reference: opaque depth for peel 0, previous
// peel's selection for peels 1+. Two 8-bit planes (EFB Z bits 23:16 and
// 15:8) instead of one Z16 copy: 8-bit copies sample as I8 (R=G=B=byte),
// which has no high/low byte-order ambiguity to get wrong on hardware.
static u8 *s_as_zref_hi;   // GX_TF_Z8    copy: Z bits 23:16
static u8 *s_as_zref_mid;  // GX_CTF_Z8M  copy: Z bits 15:8
// Fragment-depth ramps, 1024x1 RGBA8, value = 16-bit screen depth in (G,R)
// as GX_TEV_COMP_GR16_GT reads it. Texel i covers screen depth [i,i+1)/1024
// = Z16 [64i, 64i+64):
//   ramp_gt = 64i-1 : guaranteed <= any true Z16 in the span minus 1, so a
//             strict GT against the previous peel can never re-select the
//             very layer it just drew (re-selection would double-blend it
//             every remaining peel; dropping sub-texel neighbours is the
//             safe failure mode).
//   ramp_ge = 64i+64: guaranteed >= any true Z16 in the span plus 1, so
//             peel 0's compare against the opaque snapshot behaves like >=
//             and coplanar decals on opaque surfaces still pass.
static u8 *s_as_ramp_gt;
static u8 *s_as_ramp_ge;
static GXTexObj s_as_tex_zhi, s_as_tex_zmid, s_as_tex_rgt, s_as_tex_rge;
static bool s_as_ready = false;

#if AUTOSORT_DEBUG_LOG
static u32  s_as_dbg_frame = 0;
static u32  s_as_dbg_burst = 0;
static u32  s_as_dbg_quiet_until = 0; // 0 => armed on the very first frame
static bool s_as_dbg_armed = false;   // decided once per frame in DoRender()

// I8/Z8 textures are 8x4 tiles of 32 bytes, row-major inside the tile and
// tile-row-major across the surface. Same layout the GX copy writes.
static inline u8 as_dbg_texel(const u8 *tex, u32 w, u32 x, u32 y)
{
  const u32 tiles_per_row = (w + 7) >> 3;
  return tex[(((y >> 2) * tiles_per_row + (x >> 3)) << 5) + ((y & 3) << 3) + (x & 7)];
}

// Grid census of the snapshot the select pass is about to compare against.
// park16 is the 16-bit depth the near-park quad writes, so "atPark" counts the
// samples where NOTHING was selected.
static void as_dbg_census(int peel, u32 park16)
{
  fp_GX_DrawDone(); // the copies are FIFO commands; make them land in RAM first
  const u32 w = rmode->fbWidth, h = rmode->efbHeight;
  const u32 bytes = ((w + 7) & ~7u) * ((h + 3) & ~3u);
  DCInvalidateRange(s_as_zref_hi, bytes);
  DCInvalidateRange(s_as_zref_mid, bytes);
  u32 n = 0, at_park = 0, at_far = 0, poisoned = 0, zmin = 0xFFFFFFFF, zmax = 0;
  double sum = 0.0;
  for (u32 gy = 0; gy < AS_DBG_GRID_Y; gy++)
    for (u32 gx = 0; gx < AS_DBG_GRID_X; gx++)
    {
      const u32 x = (gx * w) / AS_DBG_GRID_X, y = (gy * h) / AS_DBG_GRID_Y;
      const u32 z16 = ((u32)as_dbg_texel(s_as_zref_hi,  w, x, y) << 8)
                    |  (u32)as_dbg_texel(s_as_zref_mid, w, x, y);
      if (z16 < zmin) zmin = z16;
      if (z16 > zmax) zmax = z16;
      if (z16 == 0) at_far++;
      if (z16 == 0xA5A5) poisoned++; // as_dbg_poison_refs() ran before the copy
      if ((z16 > park16 ? z16 - park16 : park16 - z16) <= 64) at_park++;
      sum += (double)z16;
      n++;
    }
  // poison==n is the decisive one: the buffers are filled with A5A5 immediately
  // before every copy, so it means the copy did not write these bytes AT ALL --
  // as opposed to far0==n, which means it wrote a legitimate zero depth. Round 4
  // cleared to zero instead and could not tell those two apart.
  if (peel < 0)
    printf("[AS]  PARKED Z:  n=%u z16=%u..%u avg=%u park=%u atPark=%u far0=%u poison=%u\n",
           n, zmin, zmax, (u32)(sum / (double)n), park16, at_park, at_far, poisoned);
  else
    printf("[AS]  peel%d ref: n=%u z16=%u..%u avg=%u park=%u atPark=%u far0=%u poison=%u\n",
           peel, n, zmin, zmax, (u32)(sum / (double)n), park16, at_park, at_far, poisoned);
  fflush(stdout);
}

// Fill both snapshot buffers with A5 so the census afterwards can tell "the
// copy never wrote" (poison survives) from "the copy wrote zeros" (poison
// gone, value 0). The RTT probe above has always poisoned for this reason.
static void as_dbg_poison_refs(void)
{
  const u32 bytes = ((rmode->fbWidth + 7) & ~7u) * ((rmode->efbHeight + 3) & ~3u);
  memset(s_as_zref_hi, 0xA5, bytes);
  memset(s_as_zref_mid, 0xA5, bytes);
  DCFlushRange(s_as_zref_hi, bytes);
  DCFlushRange(s_as_zref_mid, bytes);
}

#if AS_DBG_PARK_CHECK // everything below is only reachable from the park check
// One-shot copy probe. Round 3 showed the COLOUR control copy coming back zero
// as well, so the Z format was a red herring: no EFB copy of any kind reaches
// these buffers. Round 4 then established that the memory itself is fine (the
// cpu wr/rd line) and that MEM1 destinations fail identically, which retires
// as_arena2_alloc() and the data cache as suspects. What it could NOT tell --
// because it cleared the destinations to zero -- is whether the copy never ran
// or ran and wrote black. Round 5 poisons with A5 instead, and copies from the
// CENTRE of the EFB rather than the top-left corner, which a pillarboxed
// viewport (GX_SetViewport's vp_x/vp_y) may not cover at all.
//
//   cpu wr/rd MEM2   a byte written and read straight back by the CPU. Not
//                    "a5 5a" would mean the pointer is not usable memory.
//   poison=<all>     the copy did not write these bytes AT ALL.
//   zero=<all>       the copy ran and wrote black/far -- a real result, and a
//                    completely different hunt (start at the viewport rect).
//   data=<some>      the copy works; whichever row shows it says where.
//   MEM2 vs MEM1     both destinations, each read through the normal pointer
//                    and the uncached mirror, so an arena problem and a cache
//                    problem land on different rows.
//   Z8 / Z24X8       on MEM1, so a working copy engine also tells us which Z
//                    format to use without spending another run on it.
//
// Runs once per session and clobbers the snapshot buffers, so exactly one frame
// renders wrong. Prints raw counts: interpretation belongs in the log, not here.
static u8 s_as_dbg_mem1[64 * 64 * 4] ATTRIBUTE_ALIGN(32); // MEM1 control dst (RGBA8-sized)

static const u8 s_as_dbg_sx[8] = { 0, 1, 7, 8, 16, 31, 32, 63 };
static const u8 s_as_dbg_sy[8] = { 0, 1, 3, 4,  8, 15, 32, 63 };

// Sample texels from an RGBA8 destination (4x4 tiles: 32B AR plane then 32B GB
// plane), so the Z24X8 byte->channel order can be read off the log directly
// rather than assumed.
static void as_dbg_hexrow_rgba(const char *label, const u8 *p, u32 w)
{
  char buf[128];
  int o = 0;
  for (int i = 0; i < 8; i++)
  {
    const u32 x = s_as_dbg_sx[i], y = s_as_dbg_sy[i];
    const u8 *tile = p + (((y >> 2) * (w >> 2)) + (x >> 2)) * 64;
    const u32 t = (((y & 3) << 2) + (x & 3)) << 1;
    o += sprintf(buf + o, " %02x%02x%02x%02x",
                 tile[t], tile[t + 1], tile[32 + t], tile[32 + t + 1]);
  }
  printf("[AS]   %-16s:%s\n", label, buf);
}

// Counts over the WHOLE copied block, not 8 samples: a5 survivors mean the copy
// never touched that byte, zeros mean it wrote a real zero, "other" means real
// data. This is the line that actually answers the question.
static void as_dbg_tally(const char *label, const u8 *p, u32 bytes)
{
  u32 poison = 0, zero = 0, other = 0, first = 0;
  u32 firsti = 0;
  for (u32 i = 0; i < bytes; i++)
  {
    const u8 v = p[i];
    if (v == 0xA5) poison++;
    else if (v == 0) zero++;
    else { if (!other) { first = v; firsti = i; } other++; }
  }
  printf("[AS]   %-16s: poison=%u zero=%u data=%u of %u  first=%02x@%u\n",
         label, poison, zero, other, bytes, first, firsti);
}

static void as_dbg_copy_probe(float parkW)
{
  static bool done = false;
  if (done) return;
  done = true;

  // Round 5. Round 4 cleared the destinations to ZERO, so "all 00" could not
  // distinguish a copy that never ran from a copy that wrote black -- and it
  // sampled the top-left EFB corner, which the viewport may not even cover
  // (GX_SetViewport uses vp_x/vp_y, so pillarboxed output leaves the corner
  // cleared). Both are fixed here: poison with A5, and copy from the CENTRE.
  const u32 CW = 64, CH = 64;
  const u32 i8sz = CW * CH, rgbasz = CW * CH * 4;
  const u16 cx = (u16)(((rmode->fbWidth  / 2) - (CW / 2)) & ~1u);
  const u16 cy = (u16)(((rmode->efbHeight / 2) - (CH / 2)) & ~1u);

  printf("[AS] COPY PROBE (round 5): src=(%u,%u) %ux%u  zhi=%p phys=%08x "
         "mem1=%p arena2=%p..%p parkW=%.6f\n",
         cx, cy, CW, CH, s_as_zref_hi, (u32)MEM_VIRTUAL_TO_PHYSICAL(s_as_zref_hi),
         s_as_dbg_mem1, SYS_GetArena2Lo(), SYS_GetArena2Hi(), parkW);

  s_as_zref_hi[0] = 0xA5;
  s_as_zref_hi[1] = 0x5A;
  DCFlushRange(s_as_zref_hi, 32);
  printf("[AS]   cpu wr/rd MEM2 : %02x %02x   (expect a5 5a)\n",
         s_as_zref_hi[0], s_as_zref_hi[1]);

  // COLOUR -> I8, MEM2 then MEM1. The centre of the EFB is inside the viewport
  // and the scene is visibly rendering, so a copy that lands cannot be all zero.
  memset(s_as_zref_hi, 0xA5, i8sz);
  DCFlushRange(s_as_zref_hi, i8sz);
  memset(s_as_dbg_mem1, 0xA5, rgbasz);
  DCFlushRange(s_as_dbg_mem1, rgbasz);

  GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);
  GX_PixModeSync();
  GX_SetTexCopySrc(cx, cy, CW, CH);
  GX_SetTexCopyDst(CW, CH, GX_TF_I8, GX_FALSE);
  GX_CopyTex(s_as_zref_hi, GX_FALSE);
  GX_PixModeSync();
  fp_GX_DrawDone();
  DCInvalidateRange(s_as_zref_hi, i8sz);
  as_dbg_tally("MEM2 colour", s_as_zref_hi, i8sz);
  as_dbg_tally("MEM2 col uncach", (const u8 *)MEM_K0_TO_K1(s_as_zref_hi), i8sz);

  GX_PixModeSync();
  GX_SetTexCopySrc(cx, cy, CW, CH);
  GX_SetTexCopyDst(CW, CH, GX_TF_I8, GX_FALSE);
  GX_CopyTex(s_as_dbg_mem1, GX_FALSE);
  GX_PixModeSync();
  fp_GX_DrawDone();
  DCInvalidateRange(s_as_dbg_mem1, i8sz);
  as_dbg_tally("MEM1 colour", s_as_dbg_mem1, i8sz);
  as_dbg_tally("MEM1 col uncach", (const u8 *)MEM_K0_TO_K1(s_as_dbg_mem1), i8sz);

  // Z formats into MEM1: if the copy engine works, this says which one to use.
  memset(s_as_dbg_mem1, 0xA5, rgbasz);
  DCFlushRange(s_as_dbg_mem1, rgbasz);
  GX_PixModeSync();
  GX_SetTexCopySrc(cx, cy, CW, CH);
  GX_SetTexCopyDst(CW, CH, GX_TF_Z8, GX_FALSE);
  GX_CopyTex(s_as_dbg_mem1, GX_FALSE);
  GX_PixModeSync();
  fp_GX_DrawDone();
  DCInvalidateRange(s_as_dbg_mem1, i8sz);
  as_dbg_tally("MEM1 Z8", (const u8 *)MEM_K0_TO_K1(s_as_dbg_mem1), i8sz);

  memset(s_as_dbg_mem1, 0xA5, rgbasz);
  DCFlushRange(s_as_dbg_mem1, rgbasz);
  GX_PixModeSync();
  GX_SetTexCopySrc(cx, cy, CW, CH);
  GX_SetTexCopyDst(CW, CH, GX_TF_Z24X8, GX_FALSE);
  GX_CopyTex(s_as_dbg_mem1, GX_FALSE);
  GX_PixModeSync();
  fp_GX_DrawDone();
  DCInvalidateRange(s_as_dbg_mem1, rgbasz);
  as_dbg_tally("MEM1 Z24X8", (const u8 *)MEM_K0_TO_K1(s_as_dbg_mem1), rgbasz);
  as_dbg_hexrow_rgba("MEM1 Z24X8 ARGB", (const u8 *)MEM_K0_TO_K1(s_as_dbg_mem1), CW);

  GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
  GX_InvalidateTexAll();
  fflush(stdout);
}
#endif // AS_DBG_PARK_CHECK
#endif

// RGBA8 tile write, row 0 only (ramps are 1024x1). 4x4 RGBA8 tiles hold a
// 32-byte AR plane then a 32-byte GB plane.
static void as_ramp_store(u8 *tex, u32 x, u32 v16)
{
  u8 *tile = tex + (x >> 2) * 64;
  u32 c = (x & 3) * 2;
  tile[c + 0]      = 0xFF;             // A (unused)
  tile[c + 1]      = (u8)(v16 & 0xFF); // R = low byte
  tile[32 + c + 0] = (u8)(v16 >> 8);   // G = high byte
  tile[32 + c + 1] = 0;                // B (unused)
}

// MEM2 arena bump allocation. This libogc doesn't export
// SYS_AllocArena2MemLo, so do exactly what it would: advance Arena2Lo by the
// aligned size. Runs once at InitRenderer time, before anything else in this
// process claims Arena2.
static void *as_arena2_alloc(u32 size, u32 align)
{
  u32 lo = (u32)SYS_GetArena2Lo();
  u32 hi = (u32)SYS_GetArena2Hi();
  lo = (lo + align - 1) & ~(align - 1);
  if (lo + size > hi)
    return NULL;
  SYS_SetArena2Lo((void *)(lo + size));
  return (void *)lo;
}

// One-time setup, called from InitRenderer (after rmode/pixel format exist).
// Buffers live in MEM2 (~700 KB): MEM1 is the scarce pool (see the budget
// audit), and GX samples/copies to MEM2 fine on Wii.
static void as_init()
{
  // Only when the game actually asked for it. These buffers used to be taken on
  // every boot "so the preset can be toggled from the menu at any time", but
  // g_autosort_preset is settled in the options menu BEFORE the game launches --
  // the same lifetime as the texture-cache preset that _vmem_reserve() already
  // gates its arena on -- so a game with autosort off was paying 632 KB of MEM2
  // for buffers nothing would ever read.
  //
  // That 632 KB is not spare change: it is exactly what lets the
  // CACHE_VERY_FAST_PLUS texture arena take its full 4 MB alongside the fastmem
  // page table. See the budget comment in dc/mem/_vmem.cpp -- with these
  // buffers unconditional the three together are ~250 KB short, and something
  // has to lose. s_as_ready stays false here, which is the same state the AA and
  // alloc-failure paths below leave, and the only consumer (DoRender) checks it.
  if (!AUTOSORT())
  {
    printf("[AUTOSORT] off: 632 KB MEM2 left unreserved\n");
    return;
  }
  if (rmode->aa)
  {
    printf("[AUTOSORT] disabled: AA pixel format has no Z24 buffer\n");
    return;
  }
  u32 zw = rmode->fbWidth, zh = rmode->efbHeight;
  u32 zbytes = ((zw + 7) & ~7u) * ((zh + 3) & ~3u); // Z8/I8 tiles are 8x4
  s_as_zref_hi  = (u8 *)as_arena2_alloc(zbytes, 32);
  s_as_zref_mid = (u8 *)as_arena2_alloc(zbytes, 32);
  s_as_ramp_gt  = (u8 *)as_arena2_alloc(256 * 64, 32); // 1024x1 RGBA8
  s_as_ramp_ge  = (u8 *)as_arena2_alloc(256 * 64, 32);
  if (!s_as_zref_hi || !s_as_zref_mid || !s_as_ramp_gt || !s_as_ramp_ge)
  {
    printf("[AUTOSORT] disabled: MEM2 alloc failed\n");
    return;
  }
  memset(s_as_zref_hi, 0, zbytes);
  memset(s_as_zref_mid, 0, zbytes);
  for (u32 i = 0; i < 1024; i++)
  {
    u32 zlo = i * 64;
    u32 zhi = i * 64 + 64;
    as_ramp_store(s_as_ramp_gt, i, zlo ? zlo - 1 : 0);
    as_ramp_store(s_as_ramp_ge, i, zhi > 65535 ? 65535 : zhi);
  }
  DCFlushRange(s_as_zref_hi, zbytes);
  DCFlushRange(s_as_zref_mid, zbytes);
  DCFlushRange(s_as_ramp_gt, 256 * 64);
  DCFlushRange(s_as_ramp_ge, 256 * 64);
  GX_InitTexObj(&s_as_tex_zhi, s_as_zref_hi, zw, zh, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GX_InitTexObjLOD(&s_as_tex_zhi, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
  GX_InitTexObj(&s_as_tex_zmid, s_as_zref_mid, zw, zh, GX_TF_I8, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GX_InitTexObjLOD(&s_as_tex_zmid, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
  GX_InitTexObj(&s_as_tex_rgt, s_as_ramp_gt, 1024, 1, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GX_InitTexObjLOD(&s_as_tex_rgt, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
  GX_InitTexObj(&s_as_tex_rge, s_as_ramp_ge, 1024, 1, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GX_InitTexObjLOD(&s_as_tex_rge, GX_NEAR, GX_NEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
  s_as_ready = true;
  printf("[AUTOSORT] ready: %ux%u Z snapshots, %.0f KB MEM2\n",
         zw, zh, (2.0f * zbytes + 2 * 256 * 64) / 1024.0f);
}

// Per-frame setup when peeling is active this frame: the two projective
// texgens the select pass samples with, plus the GR16 channel-mask konsts.
// Vertices are in DC screen space pre-multiplied by W (x = sx*W, z = -W),
// so both texgens ride q = W (row 2) for the perspective divide:
//   TEXCOORD1  s = (s_clip_ox + sx*s_clip_sx)/fbW, t likewise with y: the
//              fragment's own EFB pixel, exactly texel-aligned with the Z
//              snapshot copies (both cover the full EFB rect).
//   TEXCOORD2  s = 1 - p5 + p6/W: the very screen depth the rasterizer
//              writes (viewport z, 0=far 1=near), indexing the ramps.
// The select pass's GR16 channel masks. Set once per frame by as_setup_frame,
// but KCOLOR0/1 are a global GX resource: the FMV TEV YUV program borrows them
// for its matrix coefficients and calls this to hand them back (see
// tev_yuv_restore), so the two callers must not be allowed to drift apart.
static void as_load_mask_konsts(void)
{
  GXColor k0 = {0, 255, 0, 255};   // keep G (high byte)
  GXColor k1 = {255, 0, 0, 255};   // keep R (low byte)
  GX_SetTevKColor(GX_KCOLOR0, k0);
  GX_SetTevKColor(GX_KCOLOR1, k1);
}

static void as_setup_frame(float p5, float p6)
{
  Mtx m;
  m[0][0] = s_clip_sx / (float)rmode->fbWidth;
  m[0][1] = 0.0f;
  m[0][2] = -s_clip_ox / (float)rmode->fbWidth;
  m[0][3] = 0.0f;
  m[1][0] = 0.0f;
  m[1][1] = s_clip_sy / (float)rmode->efbHeight;
  m[1][2] = -s_clip_oy / (float)rmode->efbHeight;
  m[1][3] = 0.0f;
  m[2][0] = 0.0f; m[2][1] = 0.0f; m[2][2] = -1.0f; m[2][3] = 0.0f;
  GX_LoadTexMtxImm(m, GX_TEXMTX0, GX_MTX3x4);

  m[0][0] = 0.0f; m[0][1] = 0.0f; m[0][2] = p5 - 1.0f; m[0][3] = p6;
  m[1][0] = 0.0f; m[1][1] = 0.0f; m[1][2] = 0.0f;      m[1][3] = 0.5f;
  m[2][0] = 0.0f; m[2][1] = 0.0f; m[2][2] = -1.0f;     m[2][3] = 0.0f;
  GX_LoadTexMtxImm(m, GX_TEXMTX1, GX_MTX3x4);

  GX_SetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX0);
  GX_SetTexCoordGen(GX_TEXCOORD2, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX1);

  as_load_mask_konsts();
}

// Select-pass TEV chain. Stage 0 is left to the per-strip code (the
// polygon's own texture, MODULATE, so APREV carries texA*vtxA for the
// transparent-texel kill). Stages 1-3:
//   s1  REG0.G  = Z snapshot high byte   (TEXC * K0)
//   s2  REG0.R += Z snapshot mid  byte   (TEXC * K1 + C0)
//   s3  GR16 compare: ramp(TEXC) > REG0 ? keep : kill. The alpha combiner
//       in R8/GR16/BGR24 compare modes compares the COLOR a/b inputs of
//       the same stage and selects between its own c/d alphas (hardware
//       behavior, mirrored by Dolphin), so the color and alpha ops here
//       run one and the same comparison: alpha out = pass ? c : 0, with
//       c = KONST(1.0) normally or APREV when the strip's transparent
//       texels may be killed too. GX_GREATER 0 alpha test does the kill.
static void as_setup_select_tev(bool first_peel)
{
  GX_LoadTexObj(&s_as_tex_zhi, GX_TEXMAP4);
  GX_LoadTexObj(&s_as_tex_zmid, GX_TEXMAP5);
  GX_LoadTexObj(first_peel ? &s_as_tex_rge : &s_as_tex_rgt, GX_TEXMAP6);

  GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP4, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE1, GX_TEV_KCSEL_K0);
  GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_TEXC, GX_CC_KONST, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
  GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
  GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD1, GX_TEXMAP5, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE2, GX_TEV_KCSEL_K1);
  GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_ZERO, GX_CC_TEXC, GX_CC_KONST, GX_CC_C0);
  GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVREG0);
  GX_SetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
  GX_SetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  GX_SetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD2, GX_TEXMAP6, GX_COLORNULL);
  GX_SetTevKAlphaSel(GX_TEVSTAGE3, GX_TEV_KASEL_1);
  GX_SetTevColorIn(GX_TEVSTAGE3, GX_CC_TEXC, GX_CC_C0, GX_CC_ONE, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE3, GX_TEV_COMP_GR16_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE3, GX_CA_ZERO, GX_CA_ZERO, GX_CA_KONST, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE3, GX_TEV_COMP_GR16_GT, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

// Z-only full-canvas quad (color/alpha updates are expected OFF, Z func
// ALWAYS): parks the whole Z buffer at depth W. Same position convention as
// every other vertex this renderer submits (x = sx*W, z = -W), and the full
// VCD is fed so the vertex stream never changes shape mid-frame.
// wide_vtx: the frame's VCD carries the CLR1 attribute (OFFSET_COLOR_FIX() or
// FOG() is on), so every vertex submitted this frame — this quad included —
// must supply it or the CP packet stream goes out of alignment.
static void as_submit_zquad(float dcw, float dch, float W, bool wide_vtx)
{
  const float xs[4] = {0.0f, dcw, 0.0f, dcw};
  const float ys[4] = {0.0f, 0.0f, dch, dch};
  GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
  for (int i = 0; i < 4; i++)
  {
    GX_Position3f32(xs[i] * W, ys[i] * W, -W);
    GX_Color1u32(0);
    if (wide_vtx)
      GX_Color1u32(0);
    GX_TexCoord2f32(0.0f, 0.0f);
  }
  GX_End();
}

// ── SUBPASS_ZCLEAR(): depth-only re-clear between geometry groups ──────────
// GX has no partial/depth-only EFB clear short of a real copy-out (which
// would also cost the color buffer), so re-parking the Z buffer at a chosen
// depth is done the same way AUTOSORT() already does it above: rasterize a
// full-canvas quad with color/alpha writes off and Z func ALWAYS, Z write
// on. Caller is responsible for restoring whatever GX_SetZMode /
// GX_SetColorUpdate / GX_SetAlphaUpdate state it needs afterward — this is a
// low-level primitive, not a state save/restore wrapper (same contract as
// as_submit_zquad, which this reuses).
//   atW      : the W (Dreamcast depth convention, see vtx_min_Z/vtx_max_Z)
//              every pixel is re-initialised to. Pass vtx_min_Z to mark the
//              buffer "everything is as close as the near plane" (nothing
//              already-drawn survives GEQUAL against later geometry), or
//              vtx_max_Z for the opposite ("everything is at the far
//              plane" — the same state a fresh frame's clear leaves it in).
static void ClearDepthOnlyPass(float dcw, float dch, float atW, bool wide_vtx)
{
  GX_SetColorUpdate(GX_FALSE);
  GX_SetAlphaUpdate(GX_FALSE);
  GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
  GX_SetZCompLoc(GX_TRUE);
  GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
  GX_SetNumTevStages(1);
  GX_SetNumTexGens(1);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
  GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
  as_submit_zquad(dcw, dch, atW, wide_vtx);
  GX_SetColorUpdate(GX_TRUE);
  GX_SetAlphaUpdate(GX_TRUE);
}

// ── FOG(): the TEV stage that applies one polygon's fog mode ───────────────
// stage is the (fixed for the whole frame) TEV stage index the fog blend runs
// in — 1 normally, 2 when OFFSET_COLOR_FIX() owns stage 1. The coefficient
// arrives as the CLR1 alpha of each vertex (GX_CC_RASA / GX_CA_RASA); the fog
// colour is a konst, K2 = FOG_COL_RAM and K3 = FOG_COL_VERT, both loaded once
// per frame in DoRender(). K0/K1 are left alone: AUTOSORT()'s select pass owns
// those.
//
// Not called for mode 2 (No Fog) — that polygon simply drops the stage from
// the stage count instead, so it keeps the legacy pipeline exactly.
static void FogSetStage(u8 stage, int mode)
{
  // Fog colour: per-vertex mode blends toward FOG_COL_VERT, both LUT modes
  // toward FOG_COL_RAM.
  GX_SetTevKColorSel(stage, (mode == 1) ? GX_TEV_KCSEL_K3 : GX_TEV_KCSEL_K2);
  GX_SetTevOrder(stage, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR1A1);

  if (mode == 3)
  {
    // LUT Mode 2: the polygon's own colour is discarded — the pixel becomes
    // the fog colour with the fog coefficient as its alpha, and the game's
    // own blend equation composites it.
    GX_SetTevColorIn(stage, GX_CC_ZERO, GX_CC_ZERO, GX_CC_ZERO, GX_CC_KONST);
    GX_SetTevAlphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
  }
  else
  {
    // Modes 0 and 1: colour = lerp(previous stage, fog colour, coefficient).
    // TEV computes D + (1-C)*A + C*B, so A=CPREV, B=KONST, C=RASA, D=ZERO is
    // the lerp verbatim. Alpha passes straight through — PVR fog never
    // touches the pixel's alpha in these modes.
    GX_SetTevColorIn(stage, GX_CC_CPREV, GX_CC_KONST, GX_CC_RASA, GX_CC_ZERO);
    GX_SetTevAlphaIn(stage, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
  }
  GX_SetTevColorOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GX_SetTevAlphaOp(stage, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

// ══ FMV TEV YUV program (fmv_format=tev) ═══════════════════════════════════
// An 8-stage TEV implementation of the exact BT.601 matrix the CPU decoders
// run in YUV422_chroma()/YUV422_luma():
//   R = 1.164*(Y-16) + 1.596*(V-128)
//   G = 1.164*(Y-16) - 0.391*(U-128) - 0.813*(V-128)
//   B = 1.164*(Y-16) + 2.018*(U-128)
// Y is TEXMAP0's intensity (I8 luma plane, GX_CC_TEXC), U is TEXMAP1's colour
// and V is TEXMAP1's alpha (IA8 chroma plane written [V|U], GX_CC_TEXA).
//
// How the TEV's constraints shaped the math. A combiner stage computes
// d + (1-c)*a + c*b, where a/b/c are UNSIGNED 8-bit and only d is signed S10,
// and the output scale multiplies the whole term. So:
//   * every coefficient is carried at HALF value (coeff/2, encoded as a konst
//     byte round(coeff*255/2)) and the accumulator runs at half scale with
//     clamping OFF, which keeps the negative G terms and the >1.0 B term
//     representable in S10;
//   * the last matrix stage doubles and clamps back to the real value;
//   * the two constant offsets are split by SIGN into two vectors, because an
//     unsigned input cannot carry a negative one. TEVREG1 holds the part that
//     is subtracted (R and B), TEVREG2 the part that is added (G).
// Worst case that costs ~1-2 LSB against the CPU matrix; on video it is
// invisible, and the CPU paths quantise to 5/6/5 anyway.
//
// Resource notes — everything here is borrowed from a global GX pool, so what
// it touches and what it hands back matters:
//   TEXMAP1     free (the normal path uses only TEXMAP0, AUTOSORT uses 4/5/6)
//   TEXCOORD3   deliberately NOT texcoord 1 or 2: as_setup_frame() owns those
//               two projective texgens for the whole frame and only reinstalls
//               them once per frame, so borrowing one would break peeling.
//   KCOLOR0-3   BORROWED. 0/1 belong to AUTOSORT's GR16 masks, 2/3 to the fog
//               colours; tev_yuv_restore() puts all four back.
//   TEVREG1/2   free — nothing else in this renderer uses a TEV colour
//               register except AUTOSORT's TEVREG0, which is left alone.
//   stages 0-7  stage 0 belongs to the per-poly texture path and stage 1 to
//               offset colour / fog, so both are rebuilt on the way out.

// Stage 0 has to be reprogrammed on EVERY FMV strip, not just on entry:
// SetTextureParams()/GX_SetTevOp stomp it for each textured param.
static void tev_yuv_stage0(void)
{
  // S0: PREV = 2*(U * K0.rgb) -> B = 1.012*U. d is ZERO, so the x2 output
  // scale only touches the product — this is the one coefficient still above
  // 1.0 after halving, and the only reason a scaled stage is needed here.
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD3, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE0, GX_TEV_KCSEL_K0);
  GX_SetTevColorIn(GX_TEVSTAGE0, GX_CC_ZERO, GX_CC_TEXC, GX_CC_KONST, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_FALSE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE0, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE0, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
}

// Konsts, texgen and stages 1..7 — configured once per entry into the YUV
// program. Nothing in the per-poly path touches stages 1+ while it is live.
static void tev_yuv_setup_full(void)
{
  //                          R    G    B    A
  GXColor kc0 = {  0,   0, 129, 148}; // rgb: B += 2.018/2 (via the x2 scale)
                                      // a  : luma 1.164/2
  GXColor kc1 = {204,   0,   0, 255}; // rgb: R += 1.596/2
  GXColor kc2 = {  0,  50,   0, 255}; // rgb: G -= 0.391/2
  GXColor kc3 = {  0, 104,   0, 255}; // rgb: G -= 0.813/2
  // Subtracted: -(1.596*128 + 1.164*16)/2 on R, -(2.018*128 + 1.164*16)/2 on B
  GXColor rc1 = {111,   0, 138, 255};
  // Added: +((0.391 + 0.813)*128 - 1.164*16)/2 on G
  GXColor rc2 = {  0,  68,   0, 255};
  GX_SetTevKColor(GX_KCOLOR0, kc0);
  GX_SetTevKColor(GX_KCOLOR1, kc1);
  GX_SetTevKColor(GX_KCOLOR2, kc2);
  GX_SetTevKColor(GX_KCOLOR3, kc3);
  GX_SetTevColor(GX_TEVREG1, rc1);
  GX_SetTevColor(GX_TEVREG2, rc2);

  // Chroma texcoord, generated from the SAME GX_VA_TEX0 vertex attribute as
  // texcoord 0 — the vertex format and the VCD stay untouched, which they must
  // (see the FIFO warnings around the frame setup). The chroma plane is half
  // as wide, and GX texcoords are normalised, so the identical 0..1 coordinate
  // lands on the matching chroma texel with no rescaling.
  GX_SetTexCoordGen(GX_TEXCOORD3, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
  GX_SetNumTexGens(4); // texcoords 1 and 2 stay as AUTOSORT left them, unread

  // S1: PREV += V * K1.rgb  ->  R += 0.798*V
  GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD3, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE1, GX_TEV_KCSEL_K1);
  GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_ZERO, GX_CC_TEXA, GX_CC_KONST, GX_CC_CPREV);
  GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  // S2: PREV += Y * K0.a    ->  RGB += 0.580*Y (the luma term, all channels)
  GX_SetTevOrder(GX_TEVSTAGE2, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE2, GX_TEV_KCSEL_K0_A);
  GX_SetTevColorIn(GX_TEVSTAGE2, GX_CC_ZERO, GX_CC_TEXC, GX_CC_KONST, GX_CC_CPREV);
  GX_SetTevColorOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE2, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE2, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  // S3: PREV -= U * K2.rgb  ->  G -= 0.196*U
  GX_SetTevOrder(GX_TEVSTAGE3, GX_TEXCOORD3, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE3, GX_TEV_KCSEL_K2);
  GX_SetTevColorIn(GX_TEVSTAGE3, GX_CC_ZERO, GX_CC_TEXC, GX_CC_KONST, GX_CC_CPREV);
  GX_SetTevColorOp(GX_TEVSTAGE3, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE3, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE3, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  // S4: PREV -= V * K3.rgb  ->  G -= 0.408*V
  GX_SetTevOrder(GX_TEVSTAGE4, GX_TEXCOORD3, GX_TEXMAP1, GX_COLORNULL);
  GX_SetTevKColorSel(GX_TEVSTAGE4, GX_TEV_KCSEL_K3);
  GX_SetTevColorIn(GX_TEVSTAGE4, GX_CC_ZERO, GX_CC_TEXA, GX_CC_KONST, GX_CC_CPREV);
  GX_SetTevColorOp(GX_TEVSTAGE4, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE4, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE4, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  // S5: PREV -= REG1 (the negative half of the constant offset: R and B)
  GX_SetTevOrder(GX_TEVSTAGE5, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE5, GX_CC_C1, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
  GX_SetTevColorOp(GX_TEVSTAGE5, GX_TEV_SUB, GX_TB_ZERO, GX_CS_SCALE_1, GX_FALSE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE5, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE5, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  // S6: PREV = 2*(PREV + REG2), clamped — adds the positive half (G) and
  // brings the whole accumulator back from half scale to full, in one stage.
  GX_SetTevOrder(GX_TEVSTAGE6, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLORNULL);
  GX_SetTevColorIn(GX_TEVSTAGE6, GX_CC_C2, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
  GX_SetTevColorOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_2, GX_TRUE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE6, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO);
  GX_SetTevAlphaOp(GX_TEVSTAGE6, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  // S7: modulate by the vertex colour and take the vertex alpha — the same
  // result the CPU FMV formats get from the GX_MODULATE on their stage 0
  // (their decoded texture has no alpha, so texA is 1 and alpha = rasA).
  GX_SetTevOrder(GX_TEVSTAGE7, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
  GX_SetTevColorIn(GX_TEVSTAGE7, GX_CC_ZERO, GX_CC_CPREV, GX_CC_RASC, GX_CC_ZERO);
  GX_SetTevColorOp(GX_TEVSTAGE7, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  GX_SetTevAlphaIn(GX_TEVSTAGE7, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_RASA);
  GX_SetTevAlphaOp(GX_TEVSTAGE7, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);

  tev_yuv_stage0();
}

// Hand back every global the YUV program borrowed. Called on the first strip
// after an FMV run — the caller then re-syncs its own last_* caches, since
// this invalidates several of them.
//   textured/stage0_op : how stage 0 should look for the strip being drawn now
//   offset_fix         : rebuild TEV stage 1 as the offset-colour add
//   fog_on/fog_stage/fog_mode : rebuild the fog stage for the strip being drawn
static void tev_yuv_restore(bool textured, int stage0_op, bool offset_fix,
                            bool fog_on, u8 fog_stage, int fog_mode)
{
  GX_SetNumTexGens(textured ? 1 : 0);
  if (textured)
  {
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, (u8)stage0_op);
  }
  else
  {
    GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
    GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
  }

  if (offset_fix)
  {
    // Mirror of the one-shot OFFSET_COLOR_FIX() stage-1 setup in DoRender.
    GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR1A1);
    GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_RASC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
    GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
    GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  }

  // KCOLOR0/1: AUTOSORT's GR16 masks, installed once per frame.
  as_load_mask_konsts();
  // KCOLOR2/3: the fog colours, likewise once per frame (see FogFrameSetup).
  // Rebuilt from the same statics rather than stashed, so there is one source
  // of truth for them. Then the fog stage itself, which lived at an index the
  // YUV program overwrote.
  if (fog_on)
  {
    GXColor kfog_ram  = { (u8)(s_fog_col_ram  >> 16), (u8)(s_fog_col_ram  >> 8),
                          (u8)s_fog_col_ram,  0xFF };
    GXColor kfog_vert = { (u8)(s_fog_col_vert >> 16), (u8)(s_fog_col_vert >> 8),
                          (u8)s_fog_col_vert, 0xFF };
    GX_SetTevKColor(GX_KCOLOR2, kfog_ram);
    GX_SetTevKColor(GX_KCOLOR3, kfog_vert);
    if (fog_mode >= 0 && fog_mode != 2)
      FogSetStage(fog_stage, fog_mode);
  }
}

// ── POLY_OFFSET(): depth bias for co-planar PT-list decals ─────────────────
// GX has no glPolygonOffset-style register to reach from the fixed-function
// pixel pipeline. GX_SetZTexture(GX_ZT_ADD,...) can inject a constant into
// the Z test, but it samples whatever texture the LAST ACTIVE TEV stage has
// bound (there is no independent "bias map" slot) — coupling the bias to
// each strip's own decal texture is fragile and unverifiable without real
// hardware to test against, so this renderer instead biases depth the same
// way it already does everywhere else that needs a Z nudge (see the HUD_PASS
// rescue and the AUTOSORT near-plane park above): scale W (and, to keep the
// screen-space x/y bit-identical, x/y by the same ratio — x/y here are
// already W-premultiplied). Software, not a hardware register, but it is
// the technique this codebase already relies on and it is exactly correct
// per-vertex, unlike the texture-coupled hardware trick.
//
// Smaller W = nearer camera (this file's convention, see vtx_min_Z/vtx_max_Z
// and as_setup_frame()'s "0=far 1=near" note), so shrinking W nudges the
// PT-list decal strictly closer than the opaque geometry it sits on,
// guaranteeing it wins the co-planar GX_GEQUAL tie instead of flickering.
// Tiers are fractions of W, not fixed Z units, so the bias scales correctly
// whether FIXED_DEPTH_TIGHT() or the legacy dynamic range is in effect.
static const float s_poly_offset_frac[4] = { 0.0f, 0.0005f, 0.0015f, 0.004f };

static inline void ApplyPolyOffset(Vertex *v, int count, int tier)
{
  if (tier <= 0) return;
  if (tier > 3) tier = 3;
  const float frac = s_poly_offset_frac[tier];
  for (int i = 0; i < count; i++)
  {
    const float w = v[i].z;
    if (w <= 0.0f) continue; // already clamped upstream, but stay defensive
    const float r = (1.0f - frac); // biasedW / w
    v[i].x *= r;
    v[i].y *= r;
    v[i].z  = w * r;
  }
}

// Copy the finished EFB scene back into emulated VRAM at FB_W_SOF1, the way
// the real PVR writes an RTT frame, then leave the EFB cleared for the next
// frame (the display path gets that clear from GX_CopyDisp's clear flag).
//
// Addressing: bit 24 of FB_W_SOF1 marks the 64-bit texture area, which is
// exactly the linear params.vram[] layout the texture decoders read — so the
// pixels are written linearly (no 32->64 offset conversion), and the first
// u32 written at the target address stomps the tex-cache 0xDEADBEEF sentinel,
// which is precisely the "re-decode this texture" signal.
//
// Pixel layout: Plannar() reads each native u32 word as low16 = left pixel,
// high16 = right pixel, so pairs are written as (p1 << 16) | p0.
static void rtt_copy_efb_to_vram()
{
  // Pad the copy rect to the 4x4 tile grid of GX_TF_RGB565 so the tile pitch
  // used below is exact (EFB copies also require even sizes).
  u32 copy_w = (s_rtt_w + 3) & ~3u;
  u32 copy_h = (s_rtt_h + 3) & ~3u;

  // Source rect: the clip WINDOW inside the EFB, mapped through the same
  // DC-px -> EFB-px transform the viewport was set up with. The pass rendered
  // in full screen space, so the texture's pixels live at the clip origin, not
  // at the EFB corner (they coincide only when the game clips from 0,0).
  u32 src_x = (u32)(s_rtt_x * s_clip_sx + s_clip_ox) & ~1u;
  u32 src_y = (u32)(s_rtt_y * s_clip_sy + s_clip_oy) & ~1u;
  if (src_x + copy_w > (u32)rmode->fbWidth)   src_x = 0; // rect must stay inside
  if (src_y + copy_h > (u32)rmode->efbHeight) src_y = 0; // the EFB or GX faults

  // Grab the RTT pixels without clearing yet — the EFB is cleared as a whole
  // below so color AND depth start fresh everywhere, not just in this rect.
#if RTT_DEBUG_LOG
  // Poison the destination first. After the copy: still 0xA5A5 => GX_CopyTex
  // never wrote anything; all zeros => the copy ran and the EFB really is black.
  const bool rtt_probe = ((s_rtt_probe_n++ % 120) == 0);
  if (rtt_probe)
  {
    for (u32 i = 0; i < copy_w * copy_h; i++) fb2d_tex[i] = 0xA5A5;
    DCFlushRange(fb2d_tex, copy_w * copy_h * 2);
  }
#endif
  // EFB-copy hygiene, the same discipline the AUTOSORT() depth snapshot uses:
  //   * the deflicker/AA copy filter blends neighbouring EFB rows, which is
  //     right for a picture and wrong for a texture the game will sample —
  //     turn it off for this copy and restore it for the display copy;
  //   * GX_PixModeSync() before reading the EFB back, so the pixel engine has
  //     retired the writes this pass just made instead of copying stale tiles.
  GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);
  GX_PixModeSync();
  GX_SetTexCopySrc((u16)src_x, (u16)src_y, (u16)copy_w, (u16)copy_h);
  GX_SetTexCopyDst((u16)copy_w, (u16)copy_h, GX_TF_RGB565, GX_FALSE);
  GX_CopyTex(fb2d_tex, GX_FALSE);
  GX_PixModeSync();
  GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
  fp_GX_DrawDone(); // wait for the copy to land in main memory
  DCInvalidateRange(fb2d_tex, copy_w * copy_h * 2);

#if RTT_DEBUG_LOG
  if (rtt_probe)
  {
    u32 nz = 0, firsti = 0, poison = 0; u16 firstv = 0;
    for (u32 i = 0; i < copy_w * copy_h; i++)
    {
      const u16 v = fb2d_tex[i];
      if (v == 0xA5A5) poison++;
      else if (v) { if (!nz) { firstv = v; firsti = i; } nz++; }
    }
    printf("[RTT] drawn=%u skipped=%u drawn_bbox=(%.0f,%.0f)-(%.0f,%.0f) | "
           "src=(%u,%u) %ux%u scale=(%.3f,%.3f) efb=%dx%d | "
           "nonzero=%u poison=%u of %u first=%04X@%u\n",
           s_rtt_drawn, s_rtt_skipped, s_rtt_bx0, s_rtt_by0, s_rtt_bx1, s_rtt_by1,
           src_x, src_y, copy_w, copy_h,
           s_clip_sx, s_clip_sy, (int)rmode->fbWidth, (int)rmode->efbHeight,
           nz, poison, copy_w * copy_h, firstv, firsti);
    fflush(stdout);
  }
#endif

  u32 packmode = FB_W_CTRL & 7;
  if (packmode <= 3)
  {
    // fb_kval bit 7 (FB_W_CTRL bit 15) becomes pixel bit 15 for 0555/1555.
    u16 kbit    = (u16)(FB_W_CTRL & 0x8000);
    u32 stride  = (FB_W_LINESTRIDE & 0x1FF) * 8; // register unit = 8 bytes/line
    if (stride == 0)
      stride = s_rtt_w * 2;
    u32 base = FB_W_SOF1 & VRAM_MASK & ~3u;
    u32 tiles_per_row = copy_w >> 2;

    for (u32 y = 0; y < s_rtt_h; y++)
    {
      const u16 *trow = &fb2d_tex[((y >> 2) * tiles_per_row) * 16 + (y & 3) * 4];
      u32 line = base + y * stride;
      for (u32 x = 0; x < s_rtt_w; x += 2)
      {
        // x is even, so x and x+1 share a 4x4 tile row (x&3 is 0 or 2).
        const u16 *tile = &trow[(x >> 2) * 16];
        u16 t0 = tile[(x & 3) + 0];
        u16 t1 = tile[(x & 3) + 1];
        u16 p0, p1;
        switch (packmode)
        {
        case 1: // RGB565: EFB copy format, pass through
          p0 = t0;
          p1 = t1;
          break;
        case 2: // ARGB4444 (alpha forced opaque: RGB565 copies carry no alpha)
          p0 = (u16)(0xF000 | ((t0 >> 4) & 0x0F00) | ((t0 >> 3) & 0x00F0) | ((t0 >> 1) & 0x000F));
          p1 = (u16)(0xF000 | ((t1 >> 4) & 0x0F00) | ((t1 >> 3) & 0x00F0) | ((t1 >> 1) & 0x000F));
          break;
        default: // 0 = KRGB0555, 3 = ARGB1555: drop G LSB, K/A from fb_kval
          p0 = (u16)(kbit | ((t0 >> 1) & 0x7FE0) | (t0 & 0x001F));
          p1 = (u16)(kbit | ((t1 >> 1) & 0x7FE0) | (t1 & 0x001F));
          break;
        }
        *(u32 *)&params.vram[(line + x * 2) & VRAM_MASK] = ((u32)p1 << 16) | p0;
      }
    }
    // CACHE_NORMAL_PLUS: a texture sampling this target must re-decode next
    // render. Stamped with this render's epoch, i.e. newer than anything the
    // render decoded.
    vram_wmark_range(base, (s_rtt_h - 1) * stride + s_rtt_w * 2);
#if RTT_DEBUG_LOG
    if (rtt_probe)
    {
      printf("[RTT] wrote VRAM base=%06X stride=%u pack=%u W_SOF1=%08X first=%08X\n",
             base, stride, packmode, (u32)FB_W_SOF1, *(u32 *)&params.vram[base]);
      fflush(stdout);
    }
#endif
  }
  else if (DEBUG_MESSAGE())
  {
    // 24/32-bit packmodes (4/5/6) are not written back: no DC texture format
    // reads them, so a game doing this is using the buffer some other way.
    printf("[RTT] unsupported FB_W_CTRL packmode %d, write-back skipped\n", (int)packmode);
  }

  // Clear the whole EFB (color + Z) for the next frame, chunked so each
  // discard-copy destination fits the scratch buffer. With fbWidth=640 the
  // chunk is 480 lines, i.e. a single copy on every common video mode.
  u32 chunk = ((u32)(FB2D_W * FB2D_H) / rmode->fbWidth) & ~3u;
  for (u32 y = 0; y < rmode->efbHeight; y += chunk)
  {
    u32 ch = rmode->efbHeight - y;
    if (ch > chunk)
      ch = chunk;
    GX_SetTexCopySrc(0, (u16)y, rmode->fbWidth, (u16)ch);
    GX_SetTexCopyDst(rmode->fbWidth, (u16)ch, GX_TF_RGB565, GX_FALSE);
    GX_CopyTex(fb2d_tex, GX_TRUE); // data discarded, only the clear matters
  }
  // Wait for the discard-copies: fb2d_tex must not be pending as a GP copy
  // destination when PresentFramebuffer() next fills it from the CPU side.
  fp_GX_DrawDone();
}

// ============================
// The main rendering loop. Executes GX commands to draw the stored vertex lists.
// ============================

void DoRender()
{
  // STRIP_DEDUP: count RENDERS, not TA rewinds. reset_vtx_state() (which drops
  // the texture arena, and with it the bind cache) is the other frame boundary,
  // but it does not run 1:1 with DoRender -- a dropped frame skips the render
  // and RTT_KEEP_LIST renders one list twice -- so the "/f" figures in the
  // census have to be divided by the number of times this loop actually ran.
  if (g_strip_dedup_cached) { s_sd_frames++; s_sd_last_entry = 0xFFFFFFFFu; }
  // ASYNC_RENDER(): wait for the previous queued frame and apply its deferred
  // VIDEO flip before anything else — texture decode below re-writes bump
  // slots the GPU may still be sampling. No-op when nothing is pending.
  // VBL_FLIP_FIX(): wait only -- a frame queued for the vblank stays queued.
  gx_sync_for_render();

  // CACHE_NORMAL_PLUS: one epoch per render - the guest cannot write VRAM while
  // this render decodes, so every write between two renders shares a stamp.
  // Tracking only runs under this preset; when it switches on, writes made
  // before it were never stamped, so nothing cached across that gap is trusted.
  {
    const bool track = CACHE_NORMAL_PLUS();
    if (track && !vram_wtrack)
      fast_cache_reset();
    vram_wtrack = track;
    vram_wepoch++;
  }
  // TLUT_FIX(): read once per render, never mid-render - the palette mirror's
  // "unchanged inside a render" promise is tied to the epoch just advanced.
  g_tlut_fix_cached = TLUT_FIX();
  g_pal_stride_fix_cached = PAL_STRIDE_FIX(); // stride_dyn in SetTextureParams()

  /* commented to help prevent FIFO */
  /*
  if(1) {
    printf("MEM1 free: %.2f MB\n", ((unat)SYS_GetArena1Hi() - (unat)SYS_GetArena1Lo()) / 1024.f / 1024);
    printf("MEM2 free: %.2f MB\n", ((unat)SYS_GetArena2Hi() - (unat)SYS_GetArena2Lo()) / 1024.f / 1024.f);
  }
    */
  
    

  // 240p (non-interlaced NTSC/PAL) modes only use a fraction of the nominal
  // 640x480 canvas (shrink it so the scene still fills the output), while
  // SCALER_CTL.hscale games render 1280 wide for 2:1 horizontal SSAA (grow it
  // so the whole scene shows instead of just the left half) — see SetFbScale.
  float dc_width = 640.f * g_fb_scale_x;
  float dc_height = 480.f * g_fb_scale_y;
  // Forced canvas width (see CANVAS_WIDTH() above), only for 240p modes —
  // g_fb_scale_y == 0.5 identifies non-interlaced NTSC/PAL (set by
  // CalculateSync in SPG.cpp). Interlaced/VGA screens keep their canvas.
  bool forced_canvas_w = false;
  {
    int forced_w = CANVAS_WIDTH();
    if (forced_w >= 320 && forced_w <= 1280 && g_fb_scale_y == 0.5f)
    {
      dc_width = (float)forced_w;
      forced_canvas_w = true;
    }
  }
  // Y SCALER (see Y_SCALER() above): the vertical twin of the hscale handling
  // that CalculateSync() folds into g_fb_scale_x. Read straight from the
  // register here instead of routing it through SetFbScale, so the 240p
  // sentinel just above (g_fb_scale_y == 0.5) keeps meaning "video mode" and
  // not "video mode times whatever the game scaled by". The factor is masked
  // out of .full rather than read through the bitfield, so the big-endian
  // layout can never bite again (see the SCALER_CTL_type note in regs.h).
  if (Y_SCALER())
  {
    const float vsf = (float)(SCALER_CTL.full & 0xFFFF) / 1024.f;
    // 0x400 (= 1.0) is the idle value every game programs, and anything
    // outside a sane 1/4x..4x window is uninitialised garbage rather than a
    // scale request - in both cases leave the canvas alone.
    if (vsf >= 0.25f && vsf <= 4.0f && (vsf < 0.999f || vsf > 1.001f))
      dc_height *= vsf;
  }
  // H SCALER (see H_SCALER() above): with VO_CONTROL.pixel_double set the
  // framebuffer is half width and the DAC doubles every pixel on the way out,
  // so the scene lives in a 320-wide screen space. An explicit CANVAS_WIDTH()
  // wins - that preset is the manual override for the games that render narrow
  // without ever setting this bit.
  if (H_SCALER() && !forced_canvas_w && ((VO_CONTROL >> 8) & 1))
    dc_width *= 0.5f;
  // NOTE (RTT canvas): this used to force dc_width/dc_height to the RTT target
  // size, on the assumption that an RTT pass submits geometry in its target's
  // own coordinate space. It does not. The PVR renders every pass in the SAME
  // screen space and FB_X_CLIP / FB_Y_CLIP merely restrict which pixels get
  // written out — the clip is a WINDOW, not a canvas. Silent Scope settles it:
  // its 256x256 scope pass (XCLIP=0..255 YCLIP=0..255) submits geometry
  // spanning x=-390..24188 in ordinary 640-wide screen space. Squeezing that
  // into a 256-wide canvas magnified the scene 2.5x and wrote the wrong pixels
  // into the texture, which is why render_to_texture=on produced nothing
  // usable. The canvas below is now the display canvas for RTT passes too.

  // SPLIT_COMPOSE(): published for split_pass_window(), which needs the canvas
  // the clip registers are to be read against but must not recompute the block
  // above (half a dozen presets and two video registers) from StartRender.
  s_cmp_canvas_w = dc_width;
  s_cmp_canvas_h = dc_height;

  VIDEO_SetBlack(FALSE);
  // Set viewport to a centred 4:3 sub-region of the 16:9 framebuffer.
  // NDC [-1..+1] maps to this viewport, so all DC geometry (which is
  // already in 4:3 screen-space) displays with correct proportions.
  // In fullscreen mode use the whole width (stretched 16:9).
  float vp_x, vp_w;
  if (s_rtt_pass || RATIO_FULL_WIDTH())
  {
    // RTT: render the pass across the WHOLE EFB in ordinary DC screen space
    // (see the canvas note above), full width regardless of the display aspect
    // preset — the result is a texture, not a picture, so it must not inherit
    // the 4:3 pillarbox. rtt_copy_efb_to_vram() then lifts the clip window out
    // of the EFB, using exactly the s_clip_* mapping set here.
    vp_x = 0.f;
    vp_w = (float)rmode->fbWidth;
  }
  else
  {
    const float ratio = (4.f / 3.f) / (16.f / 9.f); // 0.75
    vp_w = rmode->fbWidth * ratio;
    vp_x = (rmode->fbWidth - vp_w) * 0.5f;
  }
  s_clip_sx = vp_w / dc_width;
  s_clip_sy = (float)rmode->efbHeight / dc_height;
  s_clip_ox = vp_x;
  s_clip_oy = 0.f;

  // SPLIT_COMPOSE(): a partial pass renders into its band of the assembled
  // frame. Shifting the viewport origin down by the pass's scanline placement
  // is what puts a viewport the game submits at screen y 0 onto the bottom half
  // of the picture; s_cmp_s* then scissors everything — background included —
  // to the destination rect so this pass cannot touch the other player's half.
  float vp_y = 0.f;
  if (s_cmp_pass)
  {
    vp_y = s_cmp_shift_y * s_clip_sy;
    s_clip_oy = vp_y; // tile clips are in the pass's own screen space

    s32 ex0 = (s32)(vp_x + (float)s_cmp_dx0 * s_clip_sx);
    s32 ey0 = (s32)((float)s_cmp_dy0 * s_clip_sy);
    s32 ex1 = (s32)(vp_x + (float)(s_cmp_dx1 + 1) * s_clip_sx + 0.5f);
    s32 ey1 = (s32)((float)(s_cmp_dy1 + 1) * s_clip_sy + 0.5f);
    if (ex0 < 0) ex0 = 0;
    if (ey0 < 0) ey0 = 0;
    if (ex1 > (s32)rmode->fbWidth)   ex1 = (s32)rmode->fbWidth;
    if (ey1 > (s32)rmode->efbHeight) ey1 = (s32)rmode->efbHeight;
    if (ex1 > ex0 && ey1 > ey0)
    {
      s_cmp_sx0 = ex0; s_cmp_sy0 = ey0;
      s_cmp_sx1 = ex1; s_cmp_sy1 = ey1;
      s_cmp_scissor_on = true;
    }
    else
    {
      s_cmp_scissor_on = false; // degenerate band: draw it unclipped, not blank
    }
  }
  else
  {
    s_cmp_scissor_on = false;
  }

  GX_SetViewport(vp_x, vp_y, vp_w, rmode->efbHeight, 0, 1);

  // Per-strip user tile clip (splitscreen games draw both players' viewports
  // in one pass, confining each with an inside clip). Read once per frame.
  // GX scissor state persists across frames and across passes — re-open it
  // whenever anything here cares what it holds: the RTT path never set it at
  // all, and a sub-rect left by the last strip of the previous pass (a tile
  // clip, a compose band, the carry overlay) would silently reject this pass's
  // pixels. With none of them on, the scissor is never touched and the GX call
  // is skipped entirely. (SPLIT_COMPOSE() re-opens on EVERY pass, not just the
  // partial ones: a full-screen pass following a partial one would otherwise
  // render inside the band the partial one left behind.)
  const bool tileclip_on = SPLIT_SCREEN();
  if (tileclip_on || s_rtt_pass || SPLIT_COMPOSE())
    split_open_scissor();
  GX_InvVtxCache();
  // TMEM_CACHE(): keep the GPU texture cache warm across frames; stale entries
  // are invalidated at decode time instead (see SetTextureParams).
  if (!TMEM_CACHE())
    GX_InvalidateTexAll();

  // GX ACCURATE
  // Single vertex format, always 24 bytes/vertex (POS+CLR0+TEX0).
  // VCD never changes mid-stream to avoid CP packet FIFO misalignment.
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS,  GX_POS_XYZ,  GX_F32,   0);
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST,   GX_F32,   0);

  // OLD GX ACCURATE (better in some cases ?)
  // Define the vertex format for the GX pipeline.
  // GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
  // GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
  // GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);

  // Note : making an if/else statement here also cause FIFO (CPU desynchronisation)

  

  // Offset (specular) color support. Read once per frame like the other
  // presets; the setting cannot change while a game is running, so the VCD
  // stays identical from frame to frame (see the FIFO warnings above).
  const bool offset_fix = OFFSET_COLOR_FIX();
  // 2D sprite seam fix — read once per frame, same rationale as offset_fix.
  const bool seam_fix = SEAM_FIX();
  // FOG(): per-polygon PVR fog (see the macro doc at the top of the file).
  // Read once per frame like the presets above — the CLR1 vertex attribute it
  // needs is a VCD decision, and the VCD must not change mid-stream.
  const bool fog_on = FOG();
  if (fog_on)
    FogFrameSetup();
  // CLR1 in the vertex format: the offset colour needs its RGB, fog needs its
  // alpha. Either preset alone is enough to widen the vertex.
  const bool emit_clr1 = offset_fix || fog_on;
  // TEV stages that are live for EVERY polygon this frame, before the
  // per-polygon fog stage is appended on top. With fog on, the offset stage is
  // pinned on rather than toggled per polygon, so the fog stage keeps one
  // fixed index all frame instead of sliding between 1 and 2 (polygons without
  // an offset colour carry spc.rgb == 0, so the pinned stage adds nothing).
  const int tev_base  = (offset_fix && fog_on) ? 2 : 1;
  const u8  fog_stage = (u8)tev_base; // GX_TEVSTAGE0..15 are 0..15

  GX_SetNumChans(emit_clr1 ? 2 : 1);
  GX_SetNumTexGens(1);

  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);

  GX_ClearVtxDesc();
  GX_SetVtxDesc(GX_VA_POS, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_CLR0, GX_DIRECT);
  GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);

  if (emit_clr1)
  {
    // 28 bytes/vertex: POS+CLR0+CLR1+TEX0. Every vertex this frame submits
    // CLR1 (spc, 0 when unused) so the VCD never changes mid-stream.
    GX_SetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR1, GX_CLR_RGBA, GX_RGBA8, 0);
    GX_SetVtxDesc(GX_VA_CLR1, GX_DIRECT);
    // Channel 1: plain vertex color, no lighting.
    GX_SetChanCtrl(GX_COLOR1A1, GX_DISABLE, GX_SRC_REG, GX_SRC_VTX, 0, GX_DF_NONE, GX_AF_NONE);
  }

  if (fog_on)
  {
    // Fog colours as TEV konsts, picked per polygon by FogSetStage(): K2 for
    // the LUT modes, K3 for per-vertex fog. Alpha is unused (the fog stage
    // only ever selects KONST as a colour input).
    GXColor kfog_ram  = { (u8)(s_fog_col_ram  >> 16), (u8)(s_fog_col_ram  >> 8),
                          (u8)s_fog_col_ram,  0xFF };
    GXColor kfog_vert = { (u8)(s_fog_col_vert >> 16), (u8)(s_fog_col_vert >> 8),
                          (u8)s_fog_col_vert, 0xFF };
    GX_SetTevKColor(GX_KCOLOR2, kfog_ram);
    GX_SetTevKColor(GX_KCOLOR3, kfog_vert);
  }

  if (offset_fix)
  {
    // TEV stage 1 implements the PVR offset term: PIX = stage0 + OffsetCol.
    //   color = CPREV + RASC(COLOR1A1)   (a=RASC, b=0, c=0, d=CPREV)
    //   alpha = APREV                    (offset alpha is unused on real PVR)
    // Configured once here; the per-polygon loop below only toggles the
    // stage count between 1 and 2, so polys without offset color keep the
    // exact single-stage output (and fill rate) they had before.
    GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR1A1);
    GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_RASC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
    GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
    GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
    GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
  }
  GX_SetNumTevStages(tev_base);

  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);

  // Background polygon handling
  u32 param_base = PARAM_BASE & 0xF00000;
  _ISP_BACKGND_D_type bg_d;

  bg_d.i = ISP_BACKGND_D & ~(0xF);
  (void)bg_d; // Currently unused but may be needed later

  bool PSVM = FPU_SHAD_SCALE & 0x100; // double parameters for volumes

  // ISP_BACKGND_T bitfield layout (from DC hardware spec, LSB first):
  //   bits [2:0]   tag_offset  (3 bits)
  //   bits [23:3]  tag_address (21 bits)
  //   bits [26:24] skip        (3 bits)
  //   bit  [27]    shadow      (1 bit)
  //   bit  [28]    cache_bypass(1 bit)
  // The Wii is big-endian so we must extract manually instead of
  // relying on the C bitfield struct (which packs in the wrong order).
  u32 raw_bgt        = ISP_BACKGND_T;
  u32 real_tag_offset  = (raw_bgt >> 0)  & 0x7;
  u32 real_tag_address = (raw_bgt >> 3)  & 0x1FFFFF;
  u32 real_skip        = (raw_bgt >> 24) & 0x7;
  u32 real_shadow      = (raw_bgt >> 27) & 0x1;

  // Get the strip base
  u32 strip_base = param_base + real_tag_address * 4;
  // Calculate the vertex size
  u32 strip_vs = (3 + real_skip) * 4;
  u32 strip_vert_num = real_tag_offset;

  if (PSVM && real_shadow)
  {
    strip_vs += real_skip * 4; // 2x the size needed for shadow volumes
  }
  // Get vertex ptr: the background polygon is always a 3-vertex triangle
  // (v0, v1, v2) stored back-to-back starting at index tag_offset within the
  // strip. The header word at strip_base is the ISP/TSP instruction for all
  // 3 (background has no PCW; Texture/Offset/UV_16b come straight from it).
  u32 vertex_ptr = strip_vert_num * strip_vs + strip_base + 3 * 4;

  ISP_TSP bg_isp;
  bg_isp.full = vri(strip_base);
  TSP bg_tsp;
  bg_tsp.full = vri(strip_base + 4);
  TCW bg_tcw;
  bg_tcw.full = vri(strip_base + 8);

  // decode_pvr_vertex gives the raw hardware fields: x,y in screen space and
  // z = the PVR's raw "1/W" register. Keep them raw here — the barycentric
  // weights below must be computed in this same screen-space (x,y), matching
  // bgCorner (also raw screen space). The W pre-scale vert_base() applies to
  // regular geometry (x*W, y*W, z=W) is applied per corner further down,
  // after interpolating raw 1/W — not here, or the weights and the final
  // screen space end up in mismatched scales.
  // v0 alone is always decoded: it feeds the fast EFB-clear color below
  // regardless of BG_POLY_FIX().
  Vertex bgV[3] = {};
  Vertex bgQuad[4] = {};
  decode_pvr_vertex(strip_base, vertex_ptr, &bgV[0]);

  const bool bg_poly_fix = BG_POLY_FIX();
  if (bg_poly_fix)
  {
    for (int bgi = 1; bgi < 3; bgi++)
      decode_pvr_vertex(strip_base, vertex_ptr + bgi * strip_vs, &bgV[bgi]);

    if (DEBUG_MESSAGE())
    {
      printf("[BG] tag_addr=%06X isp=%08X(Tex=%d Off=%d Gour=%d) tsp=%08X(UseAlpha=%d) tcw=%08X(addr=%06X fmt=%d)\n",
             real_tag_address, bg_isp.full, bg_isp.Texture, bg_isp.Offset, bg_isp.Gouraud,
             bg_tsp.full, bg_tsp.UseAlpha, bg_tcw.full,
             (bg_tcw.NO_PAL.TexAddr << 3) & VRAM_MASK, bg_tcw.NO_PAL.PixelFmt);
      for (int vi = 0; vi < 3; vi++)
        printf("[BG] v%d x=%.2f y=%.2f raw_z(1/W)=%.6f uv=(%.3f,%.3f) col=%08X\n",
               vi, bgV[vi].x, bgV[vi].y, bgV[vi].z, bgV[vi].u, bgV[vi].v, bgV[vi].col);
    }

    // Extrapolate every dynamic attribute (Z, base color, offset color, UV)
    // across the whole screen using the plane defined by the 3 background
    // vertices — this is what the PVR2 rasterizer itself does: it treats the
    // "triangle" as an infinite plane rather than clipping to its edges.
    // (Real background polys carry no Area1/two-volume UV or color: that pair
    // only exists on regular ISP/TSP polygons with PCW.Volume set, and
    // ISP_BACKGND_T's fixed vertex layout never includes it.)
    struct { float x, y; } bgCorner[4] =
    {
      { 0.f,               0.f                }, // Top-Left
      { 0.f,               dc_height          }, // Bottom-Left
      { dc_width,          0.f                }, // Top-Right
      { dc_width,          dc_height          }, // Bottom-Right
    };

    float bg_denom = (bgV[1].y - bgV[2].y) * (bgV[0].x - bgV[2].x)
                   + (bgV[2].x - bgV[1].x) * (bgV[0].y - bgV[2].y);
    if (bg_denom == 0.f)
      bg_denom = 1e-6f; // degenerate background triangle guard

    const bool bg_force_opaque = !bg_tsp.UseAlpha; // TSP.UseAlpha==0 → force alpha=255

    for (int i = 0; i < 4; i++)
    {
      float px = bgCorner[i].x, py = bgCorner[i].y;
      float w0 = ((bgV[1].y - bgV[2].y) * (px - bgV[2].x) + (bgV[2].x - bgV[1].x) * (py - bgV[2].y)) / bg_denom;
      float w1 = ((bgV[2].y - bgV[0].y) * (px - bgV[2].x) + (bgV[0].x - bgV[2].x) * (py - bgV[2].y)) / bg_denom;
      float w2 = 1.f - w0 - w1;

      // Interpolate the raw 1/W register affinely (matches the hardware's
      // plane-equation approach), then apply vert_base()'s W pre-scale.
      float raw_z  = bg_lerp_f32(bgV[0].z, bgV[1].z, bgV[2].z, w0, w1, w2);
      // Same floor as vert_base() (FAR_CLAMP), but never above the old 0.0001:
      // LEGACY_DEPTH's 0.001 never applied to the background quad. If the
      // quad stayed at W = 10000 while the scene runs to 100000 it would sit in
      // FRONT of the far scenery and hide it.
      const float bg_floor = (g_vert_z_clamp < 0.0001f) ? g_vert_z_clamp : 0.0001f;
      float safe_z = (raw_z >= bg_floor) ? raw_z : bg_floor;
      float W      = 1.0f / safe_z;

      if (!g_fixed_depth_cached)
      {
        if (W > 0.0f && W < vtx_min_Z) vtx_min_Z = W;
        if (W > 0.0f && W > vtx_max_Z) vtx_max_Z = W;
      }

      Vertex &qv = bgQuad[i];
      qv.x   = px * W;
      qv.y   = py * W;
      qv.z   = W;
      qv.u   = bg_lerp_f32(bgV[0].u, bgV[1].u, bgV[2].u, w0, w1, w2);
      qv.v   = bg_lerp_f32(bgV[0].v, bgV[1].v, bgV[2].v, w0, w1, w2);
      qv.col = bg_lerp_color(bgV[0].col, bgV[1].col, bgV[2].col, w0, w1, w2, bg_force_opaque);
      qv.spc = bg_lerp_color(bgV[0].spc, bgV[1].spc, bgV[2].spc, w0, w1, w2, false);
    }
  }

  // Fast EFB clear using v0's color: cheap fallback that covers the whole
  // screen instantly, before the precisely-interpolated quad below is drawn
  // (with correct depth) on top of it.
  GXColor bgColor = {
    (u8)(bgV[0].col & 0xFFu),         // R
    (u8)((bgV[0].col >> 8) & 0xFFu),  // G
    (u8)((bgV[0].col >> 16) & 0xFFu), // B
    (u8)((bgV[0].col >> 24) & 0xFFu)  // A
  };
  GX_SetCopyClear(bgColor, 0x00000000);

#if LOGO_DEBUG_LOG
  {
    static u32 s_logo_last_bg = 0x12345678u; // never a plausible first value
    if ((u32)bgV[0].col != s_logo_last_bg)
    {
      printf("[LOGO] BGCOL change frame=%u %08X -> %08X (BACKGND_T=%08X D=%08X)\n",
             (u32)FrameCount, s_logo_last_bg, (u32)bgV[0].col,
             (u32)ISP_BACKGND_T, (u32)ISP_BACKGND_D);
      fflush(stdout);
      s_logo_last_bg = (u32)bgV[0].col;
    }
  }
#endif

#if LOGO_DEBUG_LOG
  // The single most important line for a "whole screen is one flat colour"
  // bug: bgColor is what GX_SetCopyClear paints everywhere the scene does not
  // cover, and it comes straight from the background polygon's first vertex.
  // If this reads FFFFFFFF the screen is white before a single triangle is
  // drawn, and nothing downstream can be blamed for it.
  if (LOGO_ARMED())
  {
    printf("[LOGO] bg CLEAR rgba=%02X%02X%02X%02X (from v0.col=%08X) bg_poly_fix=%d "
           "tag=%06X skip=%u isp=%08X tsp=%08X tcw=%08X tex=%d useA=%d shad=%u "
           "src=%u dst=%u ignA=%u\n",
           (unsigned)bgColor.r, (unsigned)bgColor.g, (unsigned)bgColor.b,
           (unsigned)bgColor.a, (u32)bgV[0].col, (int)bg_poly_fix,
           real_tag_address, real_skip,
           (u32)bg_isp.full, (u32)bg_tsp.full, (u32)bg_tcw.full,
           (int)bg_isp.Texture, (int)bg_tsp.UseAlpha, (unsigned)bg_tsp.ShadInstr,
           (unsigned)bg_tsp.SrcInstr, (unsigned)bg_tsp.DstInstr,
           (unsigned)bg_tsp.IgnoreTexA);
    // With bg_poly_fix off the renderer decodes v0 alone and floods the
    // screen with its colour. That is only correct for a FLAT background: if
    // ISP.Gouraud is set the three corners carry different colours and the
    // real background is a gradient, of which v0 is just one corner. Decode
    // all three here whatever the preset says, so the log can tell the two
    // apart -- decode_pvr_vertex() only reads VRAM, no side effects, so this
    // does not change a single pixel of what is drawn.
    Vertex logo_bg[3] = {};
    logo_bg[0] = bgV[0];
    for (int lvi = 1; lvi < 3; lvi++)
    {
      if (bg_poly_fix)
        logo_bg[lvi] = bgV[lvi];
      else
        decode_pvr_vertex(strip_base, vertex_ptr + lvi * strip_vs, &logo_bg[lvi]);
    }
    for (int lvi = 0; lvi < 3; lvi++)
      printf("[LOGO] bg v%d x=%.2f y=%.2f 1/W=%.6f uv=(%.3f,%.3f) col=%08X spc=%08X%s\n",
             lvi, logo_bg[lvi].x, logo_bg[lvi].y, logo_bg[lvi].z,
             logo_bg[lvi].u, logo_bg[lvi].v,
             (u32)logo_bg[lvi].col, (u32)logo_bg[lvi].spc,
             (lvi && !bg_poly_fix) ? "  (read for this log only - not drawn)" : "");
    if (!bg_poly_fix)
      printf("[LOGO] bg gouraud=%d: only v0 feeds the flat clear. If v1/v2 "
             "differ from v0 the background is a GRADIENT and the flat clear "
             "is wrong - bg_poly=on is the test.\n", (int)bg_isp.Gouraud);
    // Provenance: PARAM_BASE + tag_address*4 is where the background's
    // ISP/TSP/TCW triple was read from, and vertex_ptr where v0 came from.
    // If those words do not look like a plausible parameter block, the white
    // is a misread rather than the game's intent.
    printf("[LOGO] bg src PARAM_BASE=%08X param_base=%06X strip_base=%06X "
           "vs=%u vertex_ptr=%06X words:",
           (u32)PARAM_BASE, param_base, strip_base, strip_vs, vertex_ptr);
    for (u32 lwi = 0; lwi < 8; lwi++)
      printf(" %08X", vri(strip_base + lwi * 4));
    printf("\n");
    printf("[LOGO] bg vtx words:");
    for (u32 lwi = 0; lwi < 8; lwi++)
      printf(" %08X", vri(vertex_ptr + lwi * 4));
    printf("\n");
    fflush(stdout);
  }
#endif

  GX_SetZMode(GX_TRUE, GX_GEQUAL, GX_TRUE);
  GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
  GX_SetAlphaUpdate(GX_TRUE);
  GX_SetColorUpdate(GX_TRUE);


  /*
  // This algorithm performs 4x4 matrix vertex transformation followed by W-buffer depth normalization.
  // keep in mind that the Wii's Paired Singles (floating point unit) is very fast at these $4 \times 4$ multiplications!
  // Still needed ? we have "Mtx44 mtx" code, it that the same stuff ?
  
  x'=x*xx + y*xy + z* xz + xw
  y'=x*yx + y*yy + z* yz + yw
  z'=x*zx + y*zy + z* zz + zw
  w'=x*wx + y*wy + z* wz + ww

  cx=x'/w'
  cy=y'/w'
  cz=z'/w'

  invW  = [+inf,0]
  w     = [0,+inf]

  post transform : -1 1
  w'=w
  z = w
  z' = A*w+B

  z'/w = A + B/w

  A + B*invW

  mapped to [0 1]
  min(invW)=1/max(W)
  max(invW)=1/min(W)

  A + B * max(invW) = vnear
  A + B * min(invW) = vfar

  A=-B*max(invW) + vnear

  -B*max(invW) + B*min(invW) = vfar
  B*(min(invW)-max(invW))=vfar
  B=vfar/(min(invW)-max(invW))

*/

  // sanitise values
  // Coordinate Projection Logic: Converts Dreamcast 1/W into Wii depth.

  // FIXED_DEPTH: vert_base skipped the per-vertex tracking this frame
  // (vtx_min_Z / vtx_max_Z still hold reset_vtx_state()'s sentinels), so
  // load the fixed planes here. WIDE reuses the proven sanitize-fallback
  // range (what a degenerate frame already renders with, e.g. the Bomberman
  // intro FMV); TIGHT trades total range for far better Z-buffer precision
  // on typical scenes — geometry closer than W=0.1 or farther than W=25000
  // gets clipped, so it is strictly a per-game setting.
  // LEGACY_DEPTH:
  float p5, p6;
  if (LEGACY_DEPTH())
  {
    vtx_min_Z = 0.001f;             // NEAR
    vtx_max_Z = 10000.0f * 1.001f;  // FAR, extended to not clip vtx_max verts

    p6 = -1.0f / (1.0f / vtx_max_Z - 1.0f / vtx_min_Z);
    p5 = p6 / vtx_min_Z;
  }
  else
  {
    if (FIXED_DEPTH_WIDE())
    {
      vtx_min_Z = 0.0001f;
      vtx_max_Z = 100000.0f;
    }
    else if (FIXED_DEPTH_TIGHT())
    {
      vtx_min_Z = 0.1f;
      vtx_max_Z = 25000.0f;
    }

    // Allow W to be much smaller to push the far plane out for massive environments (like racing games)
    // Important : Keep 0.0001f ! 0.001f is not enough
    if (vtx_min_Z <= 0.0001f)
      vtx_min_Z = 0.0001f;

    if (vtx_max_Z < 0 || vtx_max_Z > 128 * 1024)
      vtx_max_Z = 100000.0f;

    // Extra guard: if EFB garbage or NaN slipped through...
    // Z range so that min >= max, the projection math below produces NaN/inf
    // which desyncs the GX FIFO ("GFX Fifo Opcode unknown 0x64").
    // Reset to a safe default range so the frame renders without a crash.
    // Don't remove this part or Bomberman intro FMV will not display on real hardware
    if (vtx_min_Z >= vtx_max_Z || vtx_max_Z != vtx_max_Z || vtx_min_Z != vtx_min_Z)
    {
      vtx_min_Z = 0.0001f;
      vtx_max_Z = 100000.0f;  
    }

    // extend range
    vtx_max_Z *= 1.001; // to not clip vtx_max verts
    // Near-side mirror of the 1.001 above. In dynamic mode the nearest layer
    // (typically the 2D UI/menu, which DEFINES vtx_min_Z) maps exactly onto the
    // near clip plane; XF float rounding on real hardware then pushes the whole
    // quad just outside and it is clipped away — Dolphin doesn't Z-clip, so it
    // still shows there. The margin keeps that layer strictly inside the range.
    if (DEPTH_CLIP_MARGIN())
      vtx_min_Z *= 0.999f;

    // convert to [-1 .. 0]
    p6 = -1 / (1 / vtx_max_Z - 1 / vtx_min_Z);
    p5 = p6 / vtx_min_Z;
  }

#if LOGO_DEBUG_LOG
  // Frame-level state the per-strip lines are interpreted against: the canvas
  // the projection maps onto, the depth range every W gets squeezed into, and
  // the handful of presets that can turn a correct submission into a wrong
  // picture (depth mode, punch-through/sort routing, alpha, texture cache).
  if (LOGO_ARMED())
    printf("[LOGO] frame canvas=%.0fx%.0f nearW=%.5f farW=%.2f p5=%.6f p6=%.6f "
           "| presets: tex_cache=%d fixed_depth=%d legacy_depth=%d depth_clip=%d "
           "hud_pass=%d punch_through=%d trans_sort=%d autosort=%d bg_poly_fix=%d "
           "adv_alpha=%d blend_mode=%d decal_alpha=%d offset_col=%d "
           "graphics=%d accuracy_int=%d frameskip=%d trans_zwrite=%d(no_zw=%d) "
           "ppz_write=%d isp_depth_func=%d isp_cull=%d sprite_color=%d "
           "vtx_alpha=%d tex_alpha=%d"
           " | game_presets section matched: '%s'\n",
           dc_width, dc_height, vtx_min_Z, vtx_max_Z, p5, p6,
           get_texture_cache_preset(), get_fixed_depth_preset(),
           (int)LEGACY_DEPTH(), get_depth_clip_preset(),
           HUD_PASS(), (int)PUNCH_THROUGH_FIX(), (int)TRANS_SORT(), AUTOSORT(),
           (int)BG_POLY_FIX(), (int)ADVANCED_ALPHA(), (int)BLEND_MODE(),
           (int)DECAL_ALPHA_FIX(), (int)OFFSET_COLOR_FIX(),
           get_graphism_preset(), get_accuracy_int_preset(), get_frameskip_preset(),
           get_trans_zwrite_preset(), (int)TRANS_NO_ZWRITE(),
           (int)PER_POLYGON_Z_WRITE(),
           ISP_DEPTH_FUNC(), ISP_CULL(), (int)SPRITE_COLOR(),
           (int)VTX_ALPHA_HONOR(), (int)IGNORE_TEX_ALPHA(),
           get_matched_preset_name());
#endif

  // [MAD] DEBUG census (2026-11-09, issue #16: vertices "going mad" and coming
  // back, with no FIFO error once ta_arena_fix is on). TEMPORARY, on for the
  // test round; flip if(1) -> if(0) here and in InitRenderer's ARMED line once
  // it has answered. Scans what the TA decoder STORED, before any GX call, so it
  // separates "the data is already wrong" from "GX drew it wrong":
  //   1. structure: sum of strip counts must equal the vertex cursor, flagged
  //      strips must equal the headers consumed, no count above the draw loop's
  //      0x7FFF mask, no strip running past the cursor. A mismatch means the
  //      draw loop's drawVTX / drawMod cursors desync = every later strip mad.
  //   2. values: non-finite or W <= 0 vertices, screen position (x/W, y/W) beyond
  //      +-4096, non-finite / huge UV. The first 3 offending strips are dumped
  //      with their header (pcw/tsp/tcw) and list class.
  // Line = every render with an anomaly (first 200, then every 10th), plus a
  // heartbeat every 120 renders so a clean run still shows it is alive.
  // arena=/carries= are ta_arena_fix's running counters: an anomaly line that
  // follows a carries bump points at the carried strip.
  // OFF (2026-11-09, Magforce Racing with ta_ctx_fix): structure always clean
  // (sum/flagged ok, no over_cnt/overrun, nonfin=0). "wild" = the game's own
  // near-plane clip (W=4, x/W ~ -27000, whole triangles off screen, GX clips
  // them); "baduv" = an untextured off-screen dummy sprite (pcw=A0820000) with
  // no UVs to read. Nothing to fix. Cost rnd ~3.5% -> ~10% while on.
  // Re-read 2026-11-10 for Toy Racer, OFF again: same picture -- sum/flagged ok,
  // over_cnt=overrun=nonfin=0, the only "bad" strips are the same off-screen
  // dummy sprite (pcw=A0820000, W=10, no UVs) plus the game's near-plane clip
  // (wild=210). Not the flicker. Safe to re-enable: flip if(0) back to if(1)
  // here and in InitRenderer's ARMED line.
  if (0)
  {
    static u32 s_mad_n = 0, s_mad_lines = 0, s_mad_bad = 0;
    s_mad_n++;
    const s32 mad_nv = (s32)(curVTX - vertices);
    const s32 mad_np = (s32)(curMod - listModes);
    s32 sum = 0, flagged = 0, over_cnt = 0, short_s = 0, long_s = 0, overrun = 0;
    u32 nonfin = 0, wild = 0, baduv = 0, bad_strips = 0;
    float maxabs = 0.0f, wmin = 1e30f, wmax = 0.0f;
    const Vertex *sv = vertices;
    const PolyParam *pm = listModes;
    const PolyParam *cur_hdr = 0;
    int detail = 0, si = 0;
    for (const VertexList *l = lists; l != curLST; l++, si++)
    {
      const s32 c = l->count;
      if (c < 0)
      {
        flagged++;
        if (pm < curMod) cur_hdr = pm++;
      }
      const u32 raw = (u32)c & 0x7FFFFFFFu;
      if (raw > 0x7FFFu) over_cnt++;
      const s32 n = (s32)(raw & 0x7FFFu);
      sum += n;
      if (n < 3) short_s++;
      if (n >= 1000) long_s++;
      if (sv + n > curVTX) { overrun++; break; }
      bool strip_bad = false;
      int first_bad = -1;
      for (s32 i = 0; i < n; i++)
      {
        const Vertex &v = sv[i];
        bool bad = false;
        if (!(v.z > 0.0f) || !(v.z < 1e29f) || !(v.x > -1e30f && v.x < 1e30f) ||
            !(v.y > -1e30f && v.y < 1e30f))
        {
          nonfin++; bad = true;
        }
        else
        {
          if (v.z < wmin) wmin = v.z;
          if (v.z > wmax) wmax = v.z;
          const float sx = v.x / v.z, sy = v.y / v.z;
          const float ax = sx < 0.0f ? -sx : sx, ay = sy < 0.0f ? -sy : sy;
          if (ax > maxabs) maxabs = ax;
          if (ay > maxabs) maxabs = ay;
          if (!(sx > -4096.0f && sx < 4096.0f && sy > -4096.0f && sy < 4096.0f))
          {
            wild++; bad = true;
          }
        }
        if (!(v.u > -1e4f && v.u < 1e4f && v.v > -1e4f && v.v < 1e4f))
        {
          baduv++; bad = true;
        }
        if (bad && first_bad < 0) first_bad = i;
        strip_bad |= bad;
      }
      if (strip_bad)
      {
        bad_strips++;
        if (detail < 3 && (s_mad_lines < 200 || (s_mad_n % 10) == 0))
        {
          detail++;
          const char *cls = "OP";
          const VertexList *t = TransLST, *p = PTLST;
          if (t && l >= t && (!p || p < t || l < p)) cls = "TR";
          else if (p && l >= p && (!t || t < p || l < t)) cls = "PT";
          printf("[MAD]   strip#%d %s n=%d flagged=%d first_bad=%d hdr: pcw=%08X tsp=%08X tcw=%08X\n",
                 si, cls, n, (int)(c < 0), first_bad,
                 cur_hdr ? (u32)cur_hdr->pcw.full : 0u,
                 cur_hdr ? (u32)cur_hdr->tsp.full : 0u,
                 cur_hdr ? (u32)cur_hdr->tcw.full : 0u);
          for (s32 i = 0; i < n && i < 6; i++)
          {
            const Vertex &v = sv[i];
            printf("[MAD]     v%d x=%g y=%g W=%g scr=(%g,%g) uv=(%g,%g) col=%08X\n",
                   i, (double)v.x, (double)v.y, (double)v.z,
                   (double)(v.x / v.z), (double)(v.y / v.z),
                   (double)v.u, (double)v.v, (u32)v.col);
          }
        }
      }
      sv += n;
    }
    const bool mismatch = (sum != mad_nv) || (flagged != mad_np) || over_cnt || overrun;
    const bool anomaly = mismatch || nonfin || wild || baduv;
    if (anomaly) s_mad_bad++;
    if ((anomaly && (s_mad_lines < 200 || (s_mad_n % 10) == 0)) || (s_mad_n % 120) == 0)
    {
      s_mad_lines++;
      printf("[MAD] n=%u frame=%u rtt=%d bit24=%d %s | nv=%d strips=%d params=%d | "
             "sum=%d(%s) flagged=%d(%s) over_cnt=%d overrun=%d short=%d long=%d | "
             "nonfin=%u wild=%u baduv=%u bad_strips=%u max|scr|=%g | W=%g..%g near=%g far=%g | "
             "arena=%u carries=%u bad_renders=%u\n",
             s_mad_n, (u32)FrameCount, (int)s_rtt_pass, ((FB_W_SOF1 & 0x1000000) != 0) ? 1 : 0,
             anomaly ? "ANOMALY" : "ok",
             mad_nv, (int)(curLST - lists), mad_np,
             sum, sum == mad_nv ? "ok" : "MISMATCH",
             flagged, flagged == mad_np ? "ok" : "MISMATCH",
             over_cnt, overrun, short_s, long_s,
             nonfin, wild, baduv, bad_strips, (double)maxabs,
             (double)(wmax > 0.0f ? wmin : 0.0f), (double)wmax,
             (double)vtx_min_Z, (double)vtx_max_Z,
             s_arena_events, s_arena_carries, s_mad_bad);
      fflush(stdout);
    }
  }

  // [DEPTH] DEBUG census (2026-11-06, Maximum Speed: far scenery missing).
  // Answers, per render: (1) how much of the frame sits at which W, (2) how many
  // vertices are pinned at the 1/W clamp (their depth saturates; x/y stay right),
  // (3) how many fall outside the
  // projection's near/far planes (clipped on real Wii; Dolphin clamps), (4) how
  // close the frame is to the vertex/strip buffers (the 38K cap wipes the frame,
  // see [OVF]). Prints the first 6 renders, every 120th, and every 10th while
  // the frame is over 30K vertices.
  // OFF: found it. 56-70% of Maximum Speed's vertices sat on the 1/W floor
  // (W = 10000), so the far scenery had no depth order -> FAR_CLAMP. The 38K
  // cap never fired (ovf_total=0, frames hold 6-8K vertices). Safe to re-enable:
  // flip if(0) back to if(1) here, in dbg_vtx_overflow(), in vert_base and in
  // InitRenderer's ARMED line.
  if (0)
  {
    static u32 s_dd_n = 0;
    s_dd_n++;
    const int dd_nv = (int)(curVTX - vertices);
    if (s_dd_n <= 6 || (s_dd_n % 120) == 0 || (dd_nv > 30 * 1024 && (s_dd_n % 10) == 0))
    {
      static const float dd_edge[8] = { 1.f, 10.f, 100.f, 1000.f, 5000.f, 9990.f, 50000.f, 99990.f };
      u32 hist[10] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0 }; // 0..8 = W buckets, 9 = non-finite / <= 0
      u32 beyond_far = 0, before_near = 0, at_clamp = 0;
      float wmin = 1e30f, wmax = 0.f;
      const float clampW = 1.0f / g_vert_z_clamp;
      for (const Vertex *v = vertices; v != curVTX; v++)
      {
        const float w = v->z;
        if (!(w > 0.0f) || w > 1e29f) { hist[9]++; continue; }
        int b = 0;
        while (b < 8 && w >= dd_edge[b]) b++;
        hist[b]++;
        if (w >= clampW * 0.999f) at_clamp++;
        if (w > vtx_max_Z) beyond_far++;
        if (w < vtx_min_Z) before_near++;
        if (w < wmin) wmin = w;
        if (w > wmax) wmax = w;
      }
      u32 far_strips = 0, clamped_strips = 0;
      {
        const Vertex *sv = vertices;
        for (const VertexList *l = lists; l != curLST; l++)
        {
          s32 c = l->count;
          c &= 0x7FFF;
          float mn = 1e30f;
          for (s32 i = 0; i < c; i++)
            if (sv[i].z < mn) mn = sv[i].z;
          sv += c;
          if (mn >= 1000.f) far_strips++;
          if (mn >= clampW * 0.999f) clamped_strips++;
        }
      }
      printf("[DEPTH] n=%u frame=%u bit24=%d nv=%d/%d strips=%d/%d params=%d | "
             "near=%.5f far=%.2f p5=%.6f p6=%.6f clampW=%.0f | aa=%d(z16=%d) fixed_depth=%d legacy=%d depth_clip=%d | "
             "W hist <1:%u <10:%u <100:%u <1k:%u <5k:%u <9990:%u <50k:%u <99990:%u >=99990:%u bad:%u | "
             "Wmin=%.4f Wmax=%.2f beyond_far=%u before_near=%u at_clamp=%u | "
             "strips minW>=1k:%u at_clamp:%u | raw 1/W since last line: <1e-4:%u <1e-5:%u zero/NaN:%u | far_clamp=%d | ovf_total=%u\n",
             s_dd_n, (u32)FrameCount, ((FB_W_SOF1 & 0x1000000) != 0) ? 1 : 0,
             dd_nv, (int)(sizeof(vertices) / sizeof(vertices[0])),
             (int)(curLST - lists), (int)(sizeof(lists) / sizeof(lists[0])),
             (int)(curMod - listModes),
             vtx_min_Z, vtx_max_Z, p5, p6, clampW,
             (int)rmode->aa, (int)(rmode->aa != 0), get_fixed_depth_preset(),
             (int)LEGACY_DEPTH(), get_depth_clip_preset(),
             hist[0], hist[1], hist[2], hist[3], hist[4], hist[5], hist[6], hist[7], hist[8], hist[9],
             wmin, wmax, beyond_far, before_near, at_clamp,
             far_strips, clamped_strips,
             g_dbg_z_lt4, g_dbg_z_lt5, g_dbg_z_zero, (int)FAR_CLAMP(), g_dbg_vtx_ovf);
      g_dbg_z_lt4 = g_dbg_z_lt5 = g_dbg_z_zero = 0;
      fflush(stdout);
    }
  }

  // The projection matrix maps DC screen-space coords to GX clip space.
  // X aspect ratio is NOT corrected here — DC vertices are already in screen
  // space (x=[0..640]) and z is 1/W (depth), so a perspective matrix would
  // incorrectly couple x and z. X is remapped at vertex submission instead.
  Mtx44 mtx =
      {
          {(2.f / dc_width), 0, +1, 0},
          {0, -(2.f / dc_height), -1, 0},
          {0, 0, p5, p6},
          {0, 0, -1, 0}
        };

  // NOCLIP: disable XF clipping so real hardware matches Dolphin — polys with
  // depth outside the near/far range get their Z clamped instead of vanishing.
  // Safe here because W is always > 0 (vert_base clamps 1/W to >= 0.0001) so
  // no poly ever crosses w=0 -- EXCEPT 1/W = +inf, which gives W = 0 and NaN
  // x/y (Soul Calibur); INF_VTX cuts those vertices out before GX sees them --
  // and X/Y stay in DC screen space so the
  // rasterizer guard band + scissor still handle off-screen geometry.
  //
  // GX_SetClipMode() is NOT a cheap register poke: it makes the XF unit flush
  // and resync its vertex pipeline, so issuing it unconditionally every frame
  // (even to reapply the same mode) stalled the GPU and cost ~40% FPS across
  // the board, regardless of the preset value. Only call it on the frame the
  // mode actually changes (menu toggle), same caching approach as the other
  // *_cached preset flags in this file.
  {
    static u8 s_last_clip_mode = 0xFF; // sentinel: forces the very first frame to set it
    u8 want_clip_mode = DEPTH_CLIP_NOCLIP() ? GX_CLIP_DISABLE : GX_CLIP_ENABLE;
    if (want_clip_mode != s_last_clip_mode)
    {
      GX_SetClipMode(want_clip_mode);
      s_last_clip_mode = want_clip_mode;
    }
  }

  // load the matrix to GX
  GX_LoadProjectionMtx(mtx, GX_PERSPECTIVE);

  // clear out other matrixes
  Mtx modelview;
  guMtxIdentity(modelview);
  GX_LoadPosMtxImm(modelview, GX_PNMTX0);

  Vertex *drawVTX = vertices;
  VertexList *drawLST = lists;
  PolyParam *drawMod = listModes;

  const VertexList *const crLST = curLST; // hint to the compiler that sceGUM cant edit this value !

  // FMV Strip Debug
  // commented to prevent unecessary if/else in main render loop
  /*
  if (fmv_debug)
  {
    // Full, unfiltered dump of every strip this frame: catches anything a
    // narrower instrumentation point (e.g. only logging inside EndPolyStrip)
    // could miss, and ties each strip to its actual texture/format state.
    Vertex *dvtx = vertices;
    PolyParam *dmod = listModes;
    u32 strip_idx = 0;
    for (const VertexList *dlst = lists; dlst != crLST; dlst++, strip_idx++)
    {
      s32 raw_cnt   = dlst->count;
      bool new_param = raw_cnt < 0;
      s32 vcnt      = raw_cnt & 0x7FFF;
      bool textured = dmod->pcw.Texture != 0;
      u32 fmt       = textured ? (u32)dmod->tcw.NO_PAL.PixelFmt : 0xFF;
      u32 addr      = textured ? ((dmod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK) : 0;

      float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
      for (s32 i = 0; i < vcnt; i++)
      {
        if (dvtx[i].x < minx) minx = dvtx[i].x;
        if (dvtx[i].x > maxx) maxx = dvtx[i].x;
        if (dvtx[i].y < miny) miny = dvtx[i].y;
        if (dvtx[i].y > maxy) maxy = dvtx[i].y;
      }

      printf("[STRIP] #%u %s vtx=%d new_param=%d textured=%d fmt=%u addr=%06X x=[%.1f..%.1f] y=[%.1f..%.1f]\n",
             strip_idx, (dlst == TransLST) ? "TRANS" : "OPAQUE", vcnt, (int)new_param,
             (int)textured, fmt, addr, minx, maxx, miny, maxy);

      if (new_param) dmod++;
      dvtx += vcnt;
    }
    printf("[FRAME] total strips=%u total verts=%u\n", strip_idx, (u32)(curVTX - vertices));
  }
  */

  GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);

  GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);

  int last_textured = -1;  // track texture state to skip redundant GX calls
  int last_tev_stages = tev_base; // offset_fix only: 2 while drawing offset-color
                                  // polys. With fog on, tev_base is already the
                                  // pinned base and the fog stage adds one more.
  // FOG(): mode currently programmed into the fog TEV stage (-1 = unknown, so
  // the next fogged strip reprograms it) and the mode the strip being submitted
  // is drawn with. Both are only read when fog_on; mode 2 = No Fog, which is
  // also the right neutral value for a frame that never sets one.
  int last_fog_mode  = -1;
  int strip_fog_mode = 2;
  int last_alpha_fmt = -1; // -1 = unset
  int last_shad_instr = -1; // -1 = unset; tracks the GX op currently set on TEVSTAGE0 for textured polys
  // IGNORE_TEX_ALPHA(): stage-0 alpha override currently programmed (0 = none,
  // i.e. whatever GX_SetTevOp last left there). Only ever set to non-zero by
  // the per-strip block below, so a stale 0 can never hide a live override.
  int last_tev_amode = 0;
  const bool decal_alpha_fix = DECAL_ALPHA_FIX(); // read once per frame, not per polygon
  const bool decal_fix       = DECAL_FIX();       // ShadInstr 0 -> GX_REPLACE, same rule
  // Either fix makes the per-strip code below own TEVSTAGE0's op (picked from
  // TSP.ShadInstr); SetTextureParams() then leaves the op alone. With both off,
  // SetTextureParams() keeps setting GX_MODULATE itself, exactly as before.
  const bool stage0_op_owned = decal_alpha_fix || decal_fix;
  // fmv_format=tev: true while the 8-stage YUV program owns the TEV.
  const bool fmv_tev  = FMV_FORMAT_TEV(); // read once per frame like the rest
  bool last_yuv_tev   = false;
  bool force_vtx_alpha_opaque = false; // true for 1555/4444: vertex alpha must not kill tex alpha
  bool last_z_write = true; // Per Polygon Z Write algorythm (Beta, untested)
  int  last_z_func  = GX_GEQUAL; // matches the GEQUAL established at frame start (GX_SetZMode above)
  int  last_as_kill = 0; // AUTOSORT() select pass: stage-3 kill input currently set (0=konst, 1=texture alpha)

  // hud_pass: rescue near-clipped 2D HUD strips (see HUD_PASS() note above).
  // Read the toggle and the projection's near plane (final vtx_min_Z, built by
  // the GX_LoadProjectionMtx block above) once per frame — both loop-invariant.
  // scene_near_W is the smallest W the projection includes, so any strip with a
  // vertex nearer than it is exactly what the near plane would clip. hud_pass:
  // 0=off, 1=overlay (no Z-write), 2=protect (Z-write at the near plane).
  const int   hud_pass     = HUD_PASS();
  const float scene_near_W = vtx_min_Z;

  // RTT_CARRY_OVERLAY(): the depth every carried vertex is re-parked to.
  const float clamp_carry_W = scene_near_W * 1.002f;

  // RTT_KEEP_LIST(): read once per frame; last_clip_mod tracks the param in
  // effect for the current strip (strips without a header reuse the previous).
  const bool rtt_keep = RTT_KEEP_LIST();
#if RTT_DEBUG_LOG
  if (s_rtt_pass) { s_rtt_drawn = 0; s_rtt_skipped = 0;
                    s_rtt_bx0 = s_rtt_by0 =  1e30f;
                    s_rtt_bx1 = s_rtt_by1 = -1e30f; }
#endif
  const PolyParam *last_clip_mod = 0;

  // POLY_OFFSET() / SUBPASS_ZCLEAR(): read once per frame, same rationale as
  // every other preset above.
  const int  poly_offset_tier = POLY_OFFSET();
  const bool subpass_zclear   = SUBPASS_ZCLEAR();
  bool hud_zcleared_this_frame = false;

  // Per-polygon ISP state presets, read once per frame (macros at top of file).
  const bool ppz_write      = PER_POLYGON_Z_WRITE();
  const bool trans_no_zwrite = TRANS_NO_ZWRITE();
  const bool vtx_alpha_honor = VTX_ALPHA_HONOR();
  const bool ignore_tex_alpha = IGNORE_TEX_ALPHA(); // TSP.IgnoreTexAlpha, read once per frame
  const int  pcw_list = PCW_LIST(); // 0=off 1=blend 2=blend+no Z write
  const int  isp_depth_func = ISP_DEPTH_FUNC(); // 0=off 1=OP/PT lists 2=all lists
  const int  isp_cull       = ISP_CULL();       // 0=off 1=on 2=on, swapped winding

  // DC ISP CullMode -> GX cull mode. Mode 0 = no culling; mode 1 "cull if
  // small" (|det| < FPU_CULL_VAL) has no GX equivalent, treated as no culling;
  // modes 2/3 ("cull if negative/positive" determinant) each cull one screen
  // winding. GX's FRONT/BACK naming doesn't follow GL's convention and the
  // effective winding also depends on this renderer's projection, so the 2/3
  // pairing is selectable (ISP_CULL()==2 swaps it) instead of hardcoded.
  u8 dc_cull_to_gx[4] = { GX_CULL_NONE, GX_CULL_NONE, GX_CULL_FRONT, GX_CULL_BACK };
  if (isp_cull == 2) { dc_cull_to_gx[2] = GX_CULL_BACK; dc_cull_to_gx[3] = GX_CULL_FRONT; }
  int last_cull = GX_CULL_NONE; // GX_SetCullMode(GX_CULL_NONE) is the frame default

  // DC TSP blend factor → GX blend factor lookup.
  // SrcInstr: "OtherColor" for a source factor means the framebuffer (dst) color.
  // DstInstr: "OtherColor" for a dest factor means the incoming (src) color.
  static const u8 dc_src_to_gx[8] = {
    GX_BL_ZERO,        // 0 = Zero
    GX_BL_ONE,         // 1 = One
    GX_BL_DSTCLR,      // 2 = OtherColor  (dst color used as src factor)
    GX_BL_INVDSTCLR,   // 3 = InvOtherColor
    GX_BL_SRCALPHA,    // 4 = SrcAlpha
    GX_BL_INVSRCALPHA, // 5 = InvSrcAlpha
    GX_BL_DSTALPHA,    // 6 = DstAlpha
    GX_BL_INVDSTALPHA, // 7 = InvDstAlpha
  };
  static const u8 dc_dst_to_gx[8] = {
    GX_BL_ZERO,        // 0 = Zero
    GX_BL_ONE,         // 1 = One
    GX_BL_SRCCLR,      // 2 = OtherColor  (src color used as dst factor)
    GX_BL_INVSRCCLR,   // 3 = InvOtherColor
    GX_BL_SRCALPHA,    // 4 = SrcAlpha
    GX_BL_INVSRCALPHA, // 5 = InvSrcAlpha
    GX_BL_DSTALPHA,    // 6 = DstAlpha
    GX_BL_INVDSTALPHA, // 7 = InvDstAlpha
  };
  bool in_trans_list = false;
  int last_src_blend = -1;
  int last_dst_blend = -1;

  // DEBUG_SKIP_TEX(): read once per frame (preset reads are per-frame, never
  // per-strip), plus the param tracker the per-strip test needs.
  const u32  dbg_skip_tex = DEBUG_SKIP_TEX();
  PolyParam *dbg_skip_mod = 0;

  // TRANS_SORT() state. While ts_active, strips are fetched from
  // trans_sort_recs[] (sorted back-to-front) instead of the sequential
  // lists/vertices/listModes walk; ts_end_* are the walk cursors at the end
  // of the TR range, restored when the sorted range is done so any strips
  // after it (legacy path: a PT list submitted after TR) still line up.
  // AUTOSORT() frame gate: per-pixel depth peeling for the TR range (see the
  // preset doc at the top). RTT passes keep the legacy path (the game reads
  // the copy back immediately; peeling would multiply that cost), and
  // layer_sort keeps its curated layer-tier sort (those scenes sit at ONE
  // depth, peeling cannot separate them). Peeling replaces TRANS_SORT() when
  // both are on -- it is the strictly stronger ordering.
  int as_frame_peels = 0;
  if (!s_rtt_pass && TransLST && s_as_ready && !LAYER_SORT())
  {
    as_frame_peels = AUTOSORT();
    if (as_frame_peels < 0) as_frame_peels = 0;
    if (as_frame_peels > AS_MAX_PEELS) as_frame_peels = AS_MAX_PEELS;
  }
  if (as_frame_peels)
    as_setup_frame(p5, p6); // texgen matrices + GR16 mask konsts

#if AUTOSORT_DEBUG_LOG
  // Frame gate, printed whether peeling ran or not: "peels=0" with the reason
  // beside it is the answer to "the preset does nothing" half the time.
  s_as_dbg_armed = false;
  if (++s_as_dbg_frame >= s_as_dbg_quiet_until)
  {
    s_as_dbg_armed = true;
    if (++s_as_dbg_burst >= AS_DBG_BURST)
    {
      s_as_dbg_burst = 0;
      s_as_dbg_quiet_until = s_as_dbg_frame + AS_DBG_QUIET;
    }
    printf("[AS] f=%u preset=%d peels=%d ready=%d rtt=%d TR=%d layer_sort=%d "
           "aa=%d W=%.5f..%.5f p5=%.6f p6=%.6f\n",
           (u32)FrameCount, AUTOSORT(), as_frame_peels, (int)s_as_ready,
           (int)s_rtt_pass, TransLST ? 1 : 0, (int)LAYER_SORT(),
           (int)rmode->aa, vtx_min_Z, vtx_max_Z, p5, p6);
    fflush(stdout);
  }
#endif

  // layer_back_tex implies the sort too: it IS a tier rule, and without the
  // sort running there is nothing to reorder. Read once per frame (preset reads
  // are per-frame, never per-strip) and compacted so the strip walk only ever
  // scans the slots that are actually set.
  u32 layer_back_tex[LAYER_BACK_TEX_MAX];
  int layer_back_tex_n = 0;
  for (int i = 0; i < LAYER_BACK_TEX_MAX; i++)
  {
    const u32 a = (u32)get_layer_back_tex_n(i);
    if (a)
      layer_back_tex[layer_back_tex_n++] = a;
  }
  // puyo_hack: fold this game's two hardcoded addresses into the same list,
  // deduped against whatever the cfg already put there (harmless overlap,
  // just don't waste a slot on it) and capped at LAYER_BACK_TEX_MAX like
  // every other source of an address here.
  if (PUYO_HACK())
  {
    const u32 hack[2] = { PUYO_BACKDROP_TEX_PLAYFIELDS, PUYO_BACKDROP_TEX_INTRO };
    for (int h = 0; h < 2 && layer_back_tex_n < LAYER_BACK_TEX_MAX; h++)
    {
      bool dup = false;
      for (int i = 0; i < layer_back_tex_n; i++)
        if (layer_back_tex[i] == hack[h]) { dup = true; break; }
      if (!dup)
        layer_back_tex[layer_back_tex_n++] = hack[h];
    }
  }
  // layer_front_tex: same deal on the other side -- it is a sort rule, so it
  // implies the sort. Read once per frame and compacted like the back list.
  u32 layer_front_tex[LAYER_FRONT_TEX_MAX];
  int layer_front_tex_n = 0;
  for (int i = 0; i < LAYER_FRONT_TEX_MAX; i++)
  {
    const u32 a = (u32)get_layer_front_tex_n(i);
    if (a)
      layer_front_tex[layer_front_tex_n++] = a;
  }
  const bool trans_sort = (TRANS_SORT() || LAYER_SORT() || layer_back_tex_n
                           || layer_front_tex_n) && !as_frame_peels; // read once per frame
  bool ts_active = false;
  int ts_idx = 0;
  int ts_count = 0;
  Vertex *ts_end_vtx = 0;
  PolyParam *ts_end_mod = 0;
  const PolyParam *ts_last_mod = 0; // last state applied while sorted-drawing

  // ── Draw the extrapolated background quad ──────────────────────────────────
  // Must run after the projection/modelview matrices were loaded above: GX is
  // a command stream, so vertex positions submitted here are transformed by
  // whatever matrix load is earliest ahead of them in the FIFO, not whatever
  // is "current" when this C code executes.
  // Gated on BG_POLY_FIX(): off by default, since the extra texture bind +
  // TEV state pinning + polygon draw costs FPS in games that don't need it.
  if (bg_poly_fix)
  {
    // The background draws before any of this frame's real polygons, so it
    // would otherwise inherit whatever GX_SetAlphaCompare/GX_SetZCompLoc
    // state the PREVIOUS frame's last textured polygon left behind
    // (ADVANCED_ALPHA() below sets GX_GREATER,0 + ZCompLoc(FALSE) for many
    // textured polys, and that GX hardware state persists across frame
    // boundaries). Pin down a deterministic state instead.
    GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GX_SetZCompLoc(GX_TRUE);

    if (bg_isp.Texture)
    {
      GX_SetNumTexGens(1);
      GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
      // DECAL_FIX(): the background is an ordinary polygon to the PVR, so a
      // Decal background ignores its vertex colour too.
      GX_SetTevOp(GX_TEVSTAGE0, (decal_fix && bg_tsp.ShadInstr == 0) ? GX_REPLACE : GX_MODULATE);

      PolyParam bgParam = {};
      bgParam.isp = bg_isp;
      bgParam.tsp = bg_tsp;
      bgParam.tcw = bg_tcw;
      SetTextureParams(&bgParam, stage0_op_owned);
    }
    else
    {
      GX_SetNumTexGens(0);
      GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
      GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    }

    // Match the main loop's rule: TEV stage 1 (offset color add) is only
    // wired up for textured polys that carry an offset color. Keep
    // last_tev_stages in sync so the main loop below (which only reissues
    // GX_SetNumTevStages on a change) doesn't skip re-applying it for the
    // first real polygon.
    // FOG(): the background polygon carries its own TSP, so it picks its own
    // fog mode like any other strip — and it is the one that matters most,
    // being the sky/horizon the scene fades into. Owns the stage count here
    // for the same reason the main loop's fog branch does.
    if (fog_on)
    {
      last_fog_mode = (int)bg_tsp.FogCtrl;
      if (last_fog_mode != 2)
        FogSetStage(fog_stage, last_fog_mode);
      last_tev_stages = tev_base + ((last_fog_mode == 2) ? 0 : 1);
      GX_SetNumTevStages(last_tev_stages);
    }
    else if (offset_fix)
    {
      last_tev_stages = (bg_isp.Texture && bg_isp.Offset) ? 2 : 1;
      GX_SetNumTevStages(last_tev_stages);
    }

    const bool bg_fog_lut = fog_on && (bg_tsp.FogCtrl == 0 || bg_tsp.FogCtrl == 3);

    GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++)
    {
      GX_Position3f32(bgQuad[i].x, bgQuad[i].y, -bgQuad[i].z);
      GX_Color1u32(HOST_TO_LE32(bgQuad[i].col));
      if (emit_clr1)
      {
        u32 spc = bgQuad[i].spc;
        if (bg_fog_lut)
          spc = (spc & 0x00FFFFFFu) | (FogTableLookup(bgQuad[i].z) << 24);
        GX_Color1u32(HOST_TO_LE32(spc));
      }
      GX_TexCoord2f32(bgQuad[i].u, bgQuad[i].v);
    }
    GX_End();
  }

  // ── Draw segments ──────────────────────────────────────────────────────────
  // Legacy: one pass over every list in TA submission order (OP, TR, PT), so
  // punch-through polys get drawn last, in the translucent blend state.
  // PUNCH_THROUGH_FIX() with a PT list present splits the walk into three
  // ranges drawn OP → PT → TR, like real PVR: PT polys render as opaque ones
  // gated by a GX alpha test against PT_ALPHA_REF, and translucent polys can
  // then blend over them. lists/vertices/listModes are parallel streams, so
  // each range restarts from the cursors captured in StartList().
  struct DrawSeg
  {
    VertexList *begin;
    const VertexList *end;
    Vertex *vtx;
    PolyParam *mod;
    bool punch_through;
    u8 as_pass; // AUTOSORT(): 0 = normal walk, 1 = select pass, 2 = draw pass
    u8 as_peel; // peel index for as_pass != 0
    u8 as_last; // set on the final draw pass: restore the painter baseline after it
    u8 as_tail; // strips submitted after an autosorted TR range (legacy PT tail)
    u8 overlay; // RTT_CARRY_OVERLAY(): carried pass, drawn flat on top of the frame
    // Strip that switches this segment into the translucent blend state. Normally
    // the frame's TransLST; the carried overlay segment replays its own boundary
    // instead, so its TR strips blend like they did in the pass they came from.
    const VertexList *trans_begin;
  };
  DrawSeg segs[5 + 2 * AS_MAX_PEELS];
  int seg_count = 0;
  memset(segs, 0, sizeof(segs));

  // AUTOSORT(): the TR range is walked 2x per peel (select + draw), so it
  // becomes 2N segments over the same cursors instead of one.
  const VertexList *as_tr_end = 0;
  if (as_frame_peels)
    as_tr_end = (PTLST && PTLST > TransLST) ? PTLST : crLST;

  if (PUNCH_THROUGH_FIX() && PTLST)
  {
    // Opaque: everything before the first of the TR/PT boundaries.
    const VertexList *op_end = crLST;
    if (TransLST && TransLST < op_end) op_end = TransLST;
    if (PTLST < op_end) op_end = PTLST;
    segs[seg_count].begin = carry_frame_lst; segs[seg_count].end = op_end;
    segs[seg_count].vtx = carry_frame_vtx;   segs[seg_count].mod = carry_frame_mod;
    segs[seg_count].punch_through = false; seg_count++;

    segs[seg_count].begin = PTLST;
    segs[seg_count].end = (TransLST && TransLST > PTLST) ? TransLST : crLST;
    segs[seg_count].vtx = PT_VTX;     segs[seg_count].mod = PT_Mod;
    segs[seg_count].punch_through = true; seg_count++;

    if (TransLST && as_frame_peels)
    {
      for (int k = 0; k < as_frame_peels; k++)
      {
        segs[seg_count].begin = TransLST; segs[seg_count].end = as_tr_end;
        segs[seg_count].vtx = TransVTX;   segs[seg_count].mod = TransMod;
        segs[seg_count].as_pass = 1; segs[seg_count].as_peel = (u8)k; seg_count++;
        segs[seg_count].begin = TransLST; segs[seg_count].end = as_tr_end;
        segs[seg_count].vtx = TransVTX;   segs[seg_count].mod = TransMod;
        segs[seg_count].as_pass = 2; segs[seg_count].as_peel = (u8)k;
        segs[seg_count].as_last = (k == as_frame_peels - 1); seg_count++;
      }
    }
    else if (TransLST)
    {
      segs[seg_count].begin = TransLST;
      segs[seg_count].end = (PTLST > TransLST) ? PTLST : crLST;
      segs[seg_count].vtx = TransVTX; segs[seg_count].mod = TransMod;
      segs[seg_count].punch_through = false; seg_count++;
    }
  }
  else if (as_frame_peels)
  {
    // Legacy list order with peeling: everything before TR, the 2N peel
    // walks, then (rare: PT list submitted after TR without the PT fix)
    // whatever follows the TR range, with cursors pre-walked past it.
    segs[seg_count].begin = carry_frame_lst; segs[seg_count].end = TransLST;
    segs[seg_count].vtx = carry_frame_vtx;   segs[seg_count].mod = carry_frame_mod;
    seg_count++;
    for (int k = 0; k < as_frame_peels; k++)
    {
      segs[seg_count].begin = TransLST; segs[seg_count].end = as_tr_end;
      segs[seg_count].vtx = TransVTX;   segs[seg_count].mod = TransMod;
      segs[seg_count].as_pass = 1; segs[seg_count].as_peel = (u8)k; seg_count++;
      segs[seg_count].begin = TransLST; segs[seg_count].end = as_tr_end;
      segs[seg_count].vtx = TransVTX;   segs[seg_count].mod = TransMod;
      segs[seg_count].as_pass = 2; segs[seg_count].as_peel = (u8)k;
      segs[seg_count].as_last = (k == as_frame_peels - 1); seg_count++;
    }
    if (as_tr_end != crLST)
    {
      Vertex *tvtx = TransVTX;
      PolyParam *tmod = TransMod;
      for (const VertexList *l = TransLST; l != as_tr_end; l++)
      {
        s32 c = l->count;
        if (c < 0) tmod++;
        tvtx += (c & 0x7FFF);
      }
      segs[seg_count].begin = (VertexList *)as_tr_end; segs[seg_count].end = crLST;
      segs[seg_count].vtx = tvtx; segs[seg_count].mod = tmod;
      segs[seg_count].as_tail = 1; seg_count++;
    }
  }
  else if (LIST_ORDER() && OpaqueLST && TransLST &&
           OpaqueLST > TransLST && OpaqueLST > carry_frame_lst &&
           OpaqueLST < crLST)
  {
    // ── list_order: the game opened its OPAQUE list after its TRANSLUCENT one
    // (see the macro doc at the top of the file). Draw the opaque range first,
    // as real PVR would, then the rest of the frame in submission order.
    //
    // Segment 0 starts past TransLST, so the "flip into the translucent blend
    // state" test (drawLST == seg_trans_begin, further down) never fires for
    // it and the range draws opaque, which is exactly what its list type asks
    // for. Segment 1 still begins at the frame origin, so any opaque strips
    // submitted BEFORE the TR list keep their normal place ahead of the
    // boundary, and trans_sort's range math clamps itself to seg_end.
    segs[seg_count].begin = OpaqueLST;  segs[seg_count].end = crLST;
    segs[seg_count].vtx = OpaqueVTX;    segs[seg_count].mod = OpaqueMod;
    segs[seg_count].punch_through = false; seg_count++;

    segs[seg_count].begin = carry_frame_lst; segs[seg_count].end = OpaqueLST;
    segs[seg_count].vtx = carry_frame_vtx;   segs[seg_count].mod = carry_frame_mod;
    segs[seg_count].punch_through = false; seg_count++;
  }
  else
  {
    segs[seg_count].begin = carry_frame_lst; segs[seg_count].end = crLST;
    segs[seg_count].vtx = carry_frame_vtx;   segs[seg_count].mod = carry_frame_mod;
    segs[seg_count].punch_through = false; seg_count++;
  }

  // Every segment built above walks the display frame's own lists, so they all
  // flip into the translucent blend state at the frame's TR boundary.
  for (int i = 0; i < seg_count; i++)
    segs[i].trans_begin = TransLST;

  // RTT_CARRY_OVERLAY(): the pass dropped by StartRender goes last, so it
  // composites over the finished frame instead of being overdrawn by it. It
  // replays its own TR boundary (carry_trans_lst) and is marked `overlay`, which
  // re-parks its vertices onto the near plane and draws them GX_ALWAYS with
  // Z-write off — see the per-strip block further down.
  if (carry_lst_end && !s_rtt_pass)
  {
    segs[seg_count].begin = lists;    segs[seg_count].end = carry_lst_end;
    segs[seg_count].vtx = vertices;   segs[seg_count].mod = listModes;
    segs[seg_count].punch_through = false;
    segs[seg_count].overlay = 1;
    segs[seg_count].trans_begin = carry_trans_lst;
    seg_count++;
  }

  for (int seg = 0; seg < seg_count; seg++)
  {
    const bool seg_is_pt = segs[seg].punch_through;
    const bool seg_overlay = segs[seg].overlay != 0;      // RTT_CARRY_OVERLAY()
    const VertexList *const seg_trans_begin = segs[seg].trans_begin;
    const VertexList *const seg_end = segs[seg].end;
    drawLST = segs[seg].begin;
    drawVTX = segs[seg].vtx;
    drawMod = segs[seg].mod;
    ts_active = false; // each segment restarts from its own captured cursors

    if (seg_is_pt)
    {
      // Punch-through: opaque-style draw (no blending, Z write on) with the
      // hardware alpha test real PVR applies to the PT list — a pixel passes
      // only if its final alpha >= PT_ALPHA_REF. ZCompLoc must be FALSE so
      // discarded pixels don't stamp the Z buffer.
      GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
      GX_SetAlphaCompare(GX_GEQUAL, (u8)(PT_ALPHA_REF & 0xFF), GX_AOP_AND, GX_ALWAYS, 0);
      GX_SetZCompLoc(GX_FALSE);
    }

    if (seg_overlay)
    {
      // RTT_CARRY_OVERLAY() runs after the display frame's own segments, so it
      // inherits whatever blend state the last of them left behind (TR blending,
      // or a PT alpha test). Restart from the opaque baseline the frame itself
      // starts from — the carried pass gets to switch into blending on its own
      // TR boundary, exactly like it would have in its own render.
      in_trans_list = false;
      last_src_blend = -1;
      last_dst_blend = -1;
      GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);

      // Confine the carried pass to the window its own render was clipped to
      // (FB_X_CLIP / FB_Y_CLIP at the drop), mapped DC px -> EFB px with the
      // same transform apply_tile_clip uses. Without this a zoomed scope pass
      // paints over the entire screen instead of sitting inside its circle.
      if (carry_clip_w)
      {
        s32 sx = (s32)(carry_clip_x * s_clip_sx + s_clip_ox);
        s32 sy = (s32)(carry_clip_y * s_clip_sy + s_clip_oy);
        s32 sw = (s32)(carry_clip_w * s_clip_sx);
        s32 sh = (s32)(carry_clip_h * s_clip_sy);
        if (sx < 0) { sw += sx; sx = 0; }
        if (sy < 0) { sh += sy; sy = 0; }
        if (sx + sw > rmode->fbWidth)   sw = rmode->fbWidth   - sx;
        if (sy + sh > rmode->efbHeight) sh = rmode->efbHeight - sy;
        if (sw > 0 && sh > 0)
          GX_SetScissor((u32)sx, (u32)sy, (u32)sw, (u32)sh);
      }
    }

    const int seg_as = segs[seg].as_pass;
    // FOG(): forget which mode the fog stage holds. Segment starts reprogram
    // TEV stages wholesale (AUTOSORT()'s select pass in particular reuses the
    // very stage indices the fog blend lives in), so the first fogged strip of
    // every segment must rebuild it from scratch rather than trust the cache.
    last_fog_mode = -1;
    // The FMV YUV program must never cross a segment boundary still resident.
    // The per-strip toggle below only unwinds it when a NON-FMV strip follows
    // in the same segment, so an FMV strip that happens to be the last one of
    // its segment would otherwise leak the program — and, worse, the KCOLORs
    // it borrows — into a select pass (which reuses stages 0-3 but reloads
    // KCOLOR0/1 only once per frame) or into fogged geometry. Unwind here, then
    // let each segment's own setup build on a clean baseline.
    if (last_yuv_tev)
    {
      tev_yuv_restore(false, GX_PASSCLR, offset_fix, fog_on, fog_stage, -1);
      GX_SetNumTevStages(tev_base);
      last_tev_stages = tev_base;
      last_textured   = -1;
      last_shad_instr = -1;
      last_yuv_tev    = false;
    }
    if (seg_as == 1)
    {
      // ── AUTOSORT select pass k: leave the farthest not-yet-peeled TR
      // fragment per pixel in the Z buffer. ──────────────────────────────
      const bool first_peel = segs[seg].as_peel == 0;

      // The snapshot copy and the Z-init quad below cover the full EFB;
      // per-strip user tile clips re-apply inside the walk.
      if (tileclip_on)
      {
        s_tileclip_applied = 0;
        GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
      }

      // 1. Snapshot the compare reference: opaque(+PT) depth before peel 0,
      // the previous peel's selection before peels 1+ (the draw pass between
      // them writes no Z, so the selection is still intact). The copy filter
      // must not blend rows into a depth snapshot; restore it right after
      // for the end-of-frame display copy.
#if AUTOSORT_DEBUG_LOG
      if (s_as_dbg_armed) as_dbg_poison_refs();
#endif
      GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);
      // PixModeSync BEFORE the copy, so the pixel engine has retired the writes
      // this pass just made instead of the copy lifting stale tiles. This is
      // what the (working) RTT grab does; the snapshot only synced afterwards.
      GX_PixModeSync();
      GX_SetTexCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
      GX_SetTexCopyDst(rmode->fbWidth, rmode->efbHeight, GX_TF_Z8, GX_FALSE);
      GX_CopyTex(s_as_zref_hi, GX_FALSE);
      GX_SetTexCopyDst(rmode->fbWidth, rmode->efbHeight, GX_CTF_Z8M, GX_FALSE);
      GX_CopyTex(s_as_zref_mid, GX_FALSE);
      GX_PixModeSync();
      GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
      GX_InvalidateTexAll(); // fresh snapshot must not hit stale TMEM lines

#if AUTOSORT_DEBUG_LOG
      if (s_as_dbg_armed)
      {
        // The depth the near-park quad below writes, in the same 16-bit units
        // the snapshot holds: screen z = 1 - p5 + p6/W, times 65536.
        const float park_z = 1.0f - p5 + p6 / (vtx_min_Z * 1.0005f);
        float park_f = park_z * 65536.0f;
        if (park_f < 0.0f) park_f = 0.0f;
        if (park_f > 65535.0f) park_f = 65535.0f;
        as_dbg_census((int)segs[seg].as_peel, (u32)park_f);
      }
#endif

      // 2. Park the Z buffer just inside the near plane so the GX_LESS walk
      // can hunt for the minimum (= farthest fragment). 1.0005 keeps the
      // quad strictly off the near clip plane (same failure mode
      // DEPTH_CLIP_MARGIN() exists for).
      GX_SetColorUpdate(GX_FALSE);
      GX_SetAlphaUpdate(GX_FALSE);
      GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
      GX_SetZCompLoc(GX_TRUE);
      GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
      GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
      GX_SetNumTevStages(1);
      GX_SetNumTexGens(1);
      GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
      GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
      as_submit_zquad(dc_width, dc_height, vtx_min_Z * 1.0005f, emit_clr1);

#if AUTOSORT_DEBUG_LOG && AS_DBG_PARK_CHECK
      if (s_as_dbg_armed)
      {
        // Every pixel now holds a depth we computed ourselves. Copy it straight
        // back out: this is the EFB Z copy path under test with a known answer.
        const float park_z = 1.0f - p5 + p6 / (vtx_min_Z * 1.0005f);
        float park_f = park_z * 65536.0f;
        if (park_f < 0.0f) park_f = 0.0f;
        if (park_f > 65535.0f) park_f = 65535.0f;
        as_dbg_poison_refs();
        GX_SetCopyFilter(GX_FALSE, NULL, GX_FALSE, NULL);
        GX_PixModeSync();
        GX_SetTexCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
        GX_SetTexCopyDst(rmode->fbWidth, rmode->efbHeight, GX_TF_Z8, GX_FALSE);
        GX_CopyTex(s_as_zref_hi, GX_FALSE);
        GX_SetTexCopyDst(rmode->fbWidth, rmode->efbHeight, GX_CTF_Z8M, GX_FALSE);
        GX_CopyTex(s_as_zref_mid, GX_FALSE);
        GX_PixModeSync();
        GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter);
        GX_InvalidateTexAll();
        as_dbg_census(-1, (u32)park_f);
        as_dbg_copy_probe(vtx_min_Z * 1.0005f);
      }
#endif

      // 3. Select pipeline: TEV depth-compare kill + minimum-Z walk.
      as_setup_select_tev(first_peel);
      GX_SetNumTexGens(3);
      GX_SetNumTevStages(4);
      GX_SetZMode(GX_TRUE, GX_LESS, GX_TRUE);
      GX_SetZCompLoc(GX_FALSE); // killed fragments must not stamp Z
      GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);

      // Stage-0 order/op are select-managed per strip: force reissue.
      last_textured = -1;
      last_shad_instr = -1;
      last_alpha_fmt = -1;
      last_as_kill = 0; // as_setup_select_tev leaves the no-kill input
      in_trans_list = false; // keeps the per-poly blend block quiet
    }
    else if (seg_as == 2)
    {
      // ── AUTOSORT draw pass k: blend exactly the selected layer. Z EQUAL
      // re-rasterizes the identical geometry to identical depths, so only
      // the fragments the select pass kept (plus true co-planar ties, which
      // blend in submission order like the painter) touch the pixel. ─────
      GX_SetColorUpdate(GX_TRUE);
      GX_SetAlphaUpdate(GX_TRUE);
      GX_SetZMode(GX_TRUE, GX_EQUAL, GX_FALSE);
      GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
      GX_SetZCompLoc(GX_TRUE);
      GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
      GX_SetNumTexGens(1);
      GX_SetNumTevStages(1);
      GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
      GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
      if (offset_fix)
      {
        // Reinstate TEV stage 1 (offset color add, see frame setup): the
        // select pass reprograms stages 1-3 for its depth compare.
        GX_SetTevOrder(GX_TEVSTAGE1, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR1A1);
        GX_SetTevColorIn(GX_TEVSTAGE1, GX_CC_RASC, GX_CC_ZERO, GX_CC_ZERO, GX_CC_CPREV);
        GX_SetTevColorOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
        GX_SetTevAlphaIn(GX_TEVSTAGE1, GX_CA_ZERO, GX_CA_ZERO, GX_CA_ZERO, GX_CA_APREV);
        GX_SetTevAlphaOp(GX_TEVSTAGE1, GX_TEV_ADD, GX_TB_ZERO, GX_CS_SCALE_1, GX_TRUE, GX_TEVPREV);
      }
      last_tev_stages = 1;
      last_textured = -1;
      last_shad_instr = -1;
      last_alpha_fmt = 0; // matches the ALWAYS/ZCompLoc(TRUE) state above
      last_src_blend = -1;
      last_dst_blend = -1;
      in_trans_list = true; // per-poly TSP blend factors apply here
    }
    else if (segs[seg].as_tail)
    {
      // Strips submitted after an autosorted TR range (legacy path: PT list
      // after TR, no PT fix). The peel walk left the Z buffer parked near
      // the near plane; reset it to the far plane so these strips' GEQUAL
      // compare can pass (legacy drew them over TR-written depth).
      GX_SetColorUpdate(GX_FALSE);
      GX_SetAlphaUpdate(GX_FALSE);
      GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
      GX_SetZCompLoc(GX_TRUE);
      GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
      GX_SetNumTevStages(1);
      GX_SetNumTexGens(1);
      GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
      GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
      as_submit_zquad(dc_width, dc_height, vtx_max_Z * 0.9995f, emit_clr1);
      GX_SetColorUpdate(GX_TRUE);
      GX_SetAlphaUpdate(GX_TRUE);
      GX_SetZMode(GX_TRUE, GX_GEQUAL, GX_TRUE);
      last_z_write = true;
      last_z_func = GX_GEQUAL;
      last_textured = -1;
      last_shad_instr = -1;
      last_alpha_fmt = -1;
      // in_trans_list stays true (set by the draw passes): legacy drew
      // these strips in the translucent blend state.
    }

    // STRIP_DEDUP: every per-segment preamble above can have reprogrammed stage
    // 0 and the TEV stage count (the AUTOSORT select/draw setups, the as_tail
    // Z quad, the FMV unwind), which is exactly why each of them already resets
    // last_textured/last_shad_instr. One invalidate here covers all of them.
    texbind_cache_invalidate();
    for (; drawLST != seg_end; drawLST++)
    {
      if (ts_active && ts_idx == ts_count)
      {
        // Sorted TR range fully drawn — resume the sequential walk right
        // after it (only reached when strips follow the TR range in this
        // segment, i.e. legacy path with a PT list submitted after TR).
        ts_active = false;
        drawVTX = ts_end_vtx;
        drawMod = ts_end_mod;
      }

      // TRANS_NO_ZWRITE(): the PT list is effectively opaque and must keep
      // stamping depth. With PUNCH_THROUGH_FIX the segments run OP -> PT -> TR
      // so PT is finished before the TR boundary below ever fires; on the
      // legacy walk PT follows the TR range inside this same segment, so give
      // the write back here or those strips inherit the TR state.
      if (trans_no_zwrite && PTLST && drawLST == PTLST && !last_z_write)
      {
        GX_SetZMode(GX_TRUE, (u8)last_z_func, GX_TRUE);
        last_z_write = true;
      }

      if (drawLST == seg_trans_begin && !seg_as)
      {
        // Enable blending for the translucent list. Blend factors are set
        // per-polygon below based on TSP.SrcInstr / DstInstr.
        // (AUTOSORT() segments start at TransLST too, but manage their own
        // blend/Z state at segment start — hence the !seg_as guard.)
        // seg_trans_begin is TransLST for every normal segment; the
        // RTT_CARRY_OVERLAY() segment replays the boundary its own pass had.
        in_trans_list = true;
        last_src_blend = -1; // force first per-polygon update
        last_dst_blend = -1;
        GX_SetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);

        // TRANS_NO_ZWRITE(): stop translucent strips occluding each other (see
        // the macro at the top of the file). Kept in sync with last_z_write so
        // the per-polygon Z block below only reissues GX_SetZMode on a real
        // change, and so a later opaque/PT segment restores writing normally.
        if (trans_no_zwrite && last_z_write)
        {
          GX_SetZMode(GX_TRUE, (u8)last_z_func, GX_FALSE);
          last_z_write = false;
        }

        // Per-polygon ISP state (isp.ZWriteDis, isp.DepthMode, isp.CullMode)
        // is applied in the strip-header block further below, each behind its
        // own preset: PER_POLYGON_Z_WRITE() / ISP_DEPTH_FUNC() / ISP_CULL().
        // ISP_DEPTH_FUNC()==1 deliberately leaves this translucent list on the
        // GEQUAL painter compare (real PVR per-pixel autosort overrides
        // DepthMode for TR anyway); ==2 honors DepthMode here too. All three
        // default OFF — earlier testing (branch feature/per-poly-isp-state)
        // saw FPS regressions and glitches with DepthMode/CullMode always on,
        // so they stay opt-in per game. Suspects if a game regresses:
        // per-poly GX state churn, and the DC CullMode->GX FRONT/BACK winding
        // pairing (try ISP_CULL()==2 to swap it for this projection).

        // The sorter's range math is expressed in TransLST/PTLST/crLST, which
        // describe the DISPLAY frame — meaningless for a carried overlay, whose
        // strips are all re-parked to one depth anyway. Painter order there.
        if (trans_sort && !seg_overlay)
        {
          // Build one record per TR strip by pre-walking the range with the
          // same cursor rules as the draw loop (drawVTX/drawMod are exactly
          // TransVTX/TransMod here), then sort back-to-front. The TR range
          // ends where the PT list starts if PT was submitted after TR
          // (legacy path — with PUNCH_THROUGH_FIX() the segment split already
          // ends this segment there), else at the end of the stream.
          const VertexList *tr_end = (PTLST && PTLST > TransLST) ? PTLST : crLST;
          if (tr_end > seg_end)
            tr_end = seg_end;

          Vertex *wvtx = drawVTX;
          PolyParam *wmod = drawMod;
          // Param in effect if the first TR strip carries no header (should
          // not happen — TA lists start with a global param — but a valid
          // fallback beats reading a NULL mod).
          PolyParam *cur_mod = (wmod > listModes) ? wmod - 1 : wmod;
          const bool isp_tier = LAYER_SORT(); // layer tiers at equal depth
          int n = 0;
          for (const VertexList *l = drawLST; l != tr_end; l++)
          {
            s32 c = l->count;
            if (c < 0)
              cur_mod = wmod++;
            c &= 0x7FFF;

            float far_w = 0.0f;
            for (s32 i = 0; i < c; i++)
              if (wvtx[i].z > far_w)
                far_w = wvtx[i].z;

            // layer_sort: classify one-depth 2D layers by texture state (see
            // the preset note at the top of the file). ALL VQ shares one
            // tier: within a tier submission order is preserved, so
            // VQ-vs-VQ compositing stays legacy-identical (an address-based
            // low/high VRAM split was tried and broke the character-select
            // screen by reordering VQ against VQ).
            s16 tclass = 0;
            // LAYER_FRONT_TEX(): one named texture is an OVERLAY -- the mirror
            // of the backdrop rule below. Tested first because it is the
            // stronger claim (it beats depth, not just the tier order), so a
            // texture named in both lists resolves to "on top" instead of
            // depending on which test ran first.
            if (layer_front_tex_n && cur_mod->pcw.Texture)
            {
              const u32 a = (u32)((cur_mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
              for (int i = 0; i < layer_front_tex_n; i++)
                if (a == layer_front_tex[i])
                {
                  tclass = -1;
                  break;
                }
            }
            // LAYER_BACK_TEX(): one named texture is a BACKDROP — park it in a
            // tier above every other, so it draws first and everything else
            // composites on top of it. See the macro doc at the top of the file
            // for why this is address-keyed rather than inferred.
            if (tclass == 0 && layer_back_tex_n && cur_mod->pcw.Texture)
            {
              const u32 a = (u32)((cur_mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
              for (int i = 0; i < layer_back_tex_n; i++)
                if (a == layer_back_tex[i])
                {
                  tclass = 4;
                  break;
                }
            }
            // tclass == 0: a front or backdrop match above wins outright.
            // This was an `else if` on the single-address test; with the test
            // now a loop it has to re-check the result instead. (Was
            // `tclass != 4`, which the front tier's -1 would have slipped
            // through -- layer_sort could then have re-tiered an overlay.)
            if (tclass == 0 && isp_tier && cur_mod->pcw.Texture)
            {
              if (cur_mod->tcw.NO_PAL.PixelFmt == 2 && cur_mod->tcw.NO_PAL.VQ_Comp)
                tclass = 2; // VQ stage art: bottom layer
              else if (cur_mod->tcw.NO_PAL.PixelFmt == 6
                    && (cur_mod->tcw.PAL.PalSelect >> 4) == 2)
                tclass = 1; // stage sprites (crowd): above art, below the rest
              // A "any other 8bpp bank + real alpha blend" tier was tried
              // here to move the debris pile behind the crowd, but that
              // exact signature (fmt=6, non-crowd bank, blend 4/5) also
              // matches the fighting characters themselves, so it pulled
              // them behind the crowd too ("crowd ahead of fighters").
              // Reverted — debris needs a narrower signature (its actual
              // palette bank) than format+blend alone can provide.
            }
            else if (isp_tier && !cur_mod->pcw.Texture && c >= 3
                  && cur_mod->tsp.SrcInstr == 1 && cur_mod->tsp.DstInstr == 0
                  && (wvtx[0].col >> 24) == 0xFF)
            {
              // Untextured full-screen REPLACE plate (blend ONE/ZERO, opaque
              // vertex alpha) submitted at the shared depth: a background
              // plate the game expects per-pixel autosort to bury (HnK's
              // "truth of retribution" screen submits a full-screen black
              // one LAST — painter order blacked out the whole scene).
              // Vertex::z holds W; screen coords are x/W, y/W.
              float sminx = 1e9f, smaxx = -1e9f, sminy = 1e9f, smaxy = -1e9f;
              for (s32 i = 0; i < c; i++)
              {
                if (wvtx[i].z <= 0.0f) { sminx = 1e9f; break; } // degenerate W: not a plate
                float iw = 1.0f / wvtx[i].z;
                float sx = wvtx[i].x * iw, sy = wvtx[i].y * iw;
                if (sx < sminx) sminx = sx;
                if (sx > smaxx) smaxx = sx;
                if (sy < sminy) sminy = sy;
                if (sy > smaxy) smaxy = sy;
              }
              // DC frame is 640x480 here; smaller-res games just never match.
              if (sminx <= 1.0f && smaxx >= 639.0f && sminy <= 1.0f && smaxy >= 479.0f)
                tclass = 3; // behind even the stage art
            }

            trans_sort_recs[n].far_w = far_w;
            trans_sort_recs[n].vtx = wvtx;
            trans_sort_recs[n].mod = cur_mod;
            trans_sort_recs[n].count = (u16)c;
            trans_sort_recs[n].tr_class = tclass;
            n++;
            wvtx += c;
          }

          // Scene gate for tier 3 (background plate) ONLY. Tiers 1 (crowd)
          // and 2 (VQ) stay unconditional — this is what v8 did (no gate at
          // all) and char select/presentation both worked. v9/v10 gated
          // tier 1 off outside the battle and that's what actually broke
          // those two screens: disabling tier 1 doesn't fall back to a
          // neutral order, it moves pal-32-47 content into tier 0 where it
          // can now draw over characters that used to sit safely above it
          // (confirmed by A/B: v10 un-gated tier 2 only and fixed
          // presentation's missing character but left char select exactly
          // as broken — tier 1 was the untouched, still-gated variable in
          // both). Tier 3 is the newest, least-proven addition (only ever
          // needed for the battle's "truth of retribution" full-screen
          // plate, itself inside a >=80-VQ list), so it alone stays gated.
          int gate_c2 = 0;
          for (int i = 0; i < n; i++)
            if (trans_sort_recs[i].tr_class == 2) gate_c2++;
          const bool tier_gate_open = gate_c2 >= 80; // 52 (menus) << 80 << 119 (battle)
          if (!tier_gate_open)
            for (int i = 0; i < n; i++)
              if (trans_sort_recs[i].tr_class == 3)
                trans_sort_recs[i].tr_class = 0;

#if HOKUTO_DEBUG_LOG
          // hokuto_hack debug (see HOKUTO_DEBUG_LOG above): same approach
          // that found stage 1 and 2's debris clusters — log every tier-2
          // (VQ) strip's address and screen bbox, no address filter (each
          // stage's addresses are different — see the "VRAM address is
          // scene/stage dependent" caveat on hokuto_is_debris_tex() below).
          // Gated to tier_gate_open (the >=80-VQ battle-scene gate) and
          // throttled to 1-in-120 frames so a full playthrough doesn't
          // flood the log with menus/cutscenes or near-identical frames.
          // Look for the same signature that gave the first two stages
          // away: a small, tightly-clustered group of addresses whose
          // screen position doesn't fit the main background grid's
          // sprawling, mostly-off-screen pattern.
          static int s_hokuto_frame_throttle = 0;
          if (tier_gate_open && (s_hokuto_frame_throttle++ % 120) == 0)
          {
            for (int i = 0; i < n; i++)
            {
              TransStripRec &r = trans_sort_recs[i];
              if (r.tr_class != 2)
                continue;
              float sminx = 1e9f, smaxx = -1e9f, sminy = 1e9f, smaxy = -1e9f;
              for (u16 j = 0; j < r.count; j++)
              {
                if (r.vtx[j].z <= 0.0f) continue;
                float iw = 1.0f / r.vtx[j].z;
                float sx = r.vtx[j].x * iw, sy = r.vtx[j].y * iw;
                if (sx < sminx) sminx = sx;
                if (sx > smaxx) smaxx = sx;
                if (sy < sminy) sminy = sy;
                if (sy > smaxy) smaxy = sy;
              }
              u32 dbg_addr = (r.mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK;
              printf("[HOKUTO_STAGE] n=%d addr=%06X src=%d dst=%d x=%.0f..%.0f y=%.0f..%.0f\n",
                     i, dbg_addr, r.mod->tsp.SrcInstr, r.mod->tsp.DstInstr,
                     sminx, smaxx, sminy, smaxy);
            }
          }
#endif

          // Latch the Hokuto no Ken address hack for trans_strip_cmp() (it
          // must not call the preset getter per compare). It only refines the
          // tier-2 order layer_sort produces, so it is meaningless without it.
          s_hokuto_addr_hack = HOKUTO_HACK() && isp_tier;

          if (n > 1)
            qsort(trans_sort_recs, n, sizeof(TransStripRec), trans_strip_cmp);

          ts_idx = 0;
          ts_count = n;
          ts_end_vtx = wvtx;   // walk-end cursors, restored after the range
          ts_end_mod = wmod;
          ts_last_mod = 0;     // force state application on the first strip
          ts_active = n > 0;
        }
      }

      s32 count;
      PolyParam *stripMod = 0; // non-NULL → apply this polygon's render state below
      // LAYER_FRONT_TEX(): this strip is a named overlay and must be drawn
      // with the depth test defeated, not merely last (see the macro doc).
      bool ts_front = false;
      if (ts_active)
      {
        // Sorted translucent strip: fetched out of submission order, so the
        // count sign bit can't drive state changes anymore — re-apply render
        // state whenever the strip's param differs from the last one applied.
        const TransStripRec &r = trans_sort_recs[ts_idx++];
        count = r.count;
        drawVTX = r.vtx;
        ts_front = (r.tr_class < 0);
        if (r.mod != ts_last_mod)
        {
          stripMod = r.mod;
          ts_last_mod = r.mod;
        }
      }
      else
      {
        count = drawLST->count;
        if (count < 0)
        {
          stripMod = drawMod++;
          count &= 0x7FFF;
        }
      }

      // ── RTT_KEEP_LIST(): split the shared list by user tile clip ──────────
      // The two renders of one list are not meant to draw the same thing. The
      // game marks the half that belongs in the texture with a mode-2 (INSIDE)
      // user tile clip confining it to the target window; the rest — HUD,
      // reticle, the disc that samples the texture — carries no clip and
      // belongs on screen. Without this split the texture render also bakes in
      // the on-screen overlay, and the display render paints the magnified
      // half into the screen's top-left corner, where it Z-fights the real
      // scene (identical W values, different XY: an unwinnable fight, and
      // exactly what the game encoded the tile clip to prevent).
      //   RTT pass      -> draw ONLY tile-clipped strips.
      //   display pass  -> draw everything EXCEPT the tile-clipped strips the
      //                    RTT pass already consumed (strips submitted after
      //                    it are the new half and always draw).
      if (rtt_keep && stripMod)
        last_clip_mod = stripMod;
      bool strip_skip = false;
      if (rtt_keep && last_clip_mod)
      {
        const bool tile_clipped =
            ((listTileClip[last_clip_mod - listModes] >> 30) & 3) == 2;
        strip_skip = s_rtt_pass ? !tile_clipped
                                : (tile_clipped && drawLST < rtt_lst_end);
      }

      // DEBUG_SKIP_TEX(): bisection aid (see the macro doc at the top of the
      // file). Only strips that carry a header bring a new param, so the one in
      // effect has to be tracked to test every strip. Reuses the skip path
      // above, which already withholds the vertices and advances the cursor.
      if (stripMod)
        dbg_skip_mod = stripMod;
      if (dbg_skip_tex && dbg_skip_mod && dbg_skip_mod->pcw.Texture &&
          (u32)((dbg_skip_mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK) == dbg_skip_tex)
        strip_skip = true;

      // SUBPASS_ZCLEAR(): the FIRST time this frame a strip actually needs
      // hud_pass rescue, re-park the whole Z buffer at the far plane before
      // any of its state (texture/TEV/blend) is set up below — a clean depth
      // baseline for the HUD/cockpit layer instead of whatever the main 3D
      // scene left behind. Must run BEFORE the stripMod block, since
      // ClearDepthOnlyPass reprograms TEV/texgen state that block also
      // touches; the cache invalidation below forces it to be reissued
      // fresh for this strip afterward. Cheap: one extra vertex scan, only
      // for the single strip (if any) that triggers it per frame. Matches
      // "don't share a depth pass with the main scene" for games that
      // submit their HUD as one trailing run of strips (the common DC
      // pattern: 3D scene, then 2D-in-3D overlay). Caveat: if a game
      // interleaves HUD strips back into the middle of its 3D geometry, this
      // would wipe the main scene's depth early — opt-in and per-game like
      // every other preset here, off by default.
      if (hud_pass && subpass_zclear && !hud_zcleared_this_frame && !seg_as && count)
      {
        bool needs_rescue = false;
        for (int i = 0; i < count; i++)
          if (drawVTX[i].z < scene_near_W) { needs_rescue = true; break; }
        if (needs_rescue)
        {
          // ClearDepthOnlyPass reprograms stage 0 and the texgen count but
          // leaves the KCOLORs alone, so an FMV YUV program that was live must
          // be unwound properly here rather than just forgotten — same
          // reasoning as the segment-boundary unwind above.
          if (last_yuv_tev)
          {
            tev_yuv_restore(false, GX_PASSCLR, offset_fix, fog_on, fog_stage, -1);
            last_yuv_tev = false;
          }
          ClearDepthOnlyPass(dc_width, dc_height, vtx_max_Z, emit_clr1);
          hud_zcleared_this_frame = true;
          // Force full state reissue for this strip: ClearDepthOnlyPass
          // reprogrammed TEV stages/texgens/alpha-compare out from under it.
          last_textured   = -1;
          last_shad_instr = -1;
          last_alpha_fmt  = -1;
          last_tev_stages = 1;
          last_fog_mode   = -1;
          texbind_cache_invalidate(); // ClearDepthOnlyPass reprogrammed stage 0
        }
      }

      // STRIP_DEDUP census (mode 1). Here rather than inside SetTextureParams()
      // for two reasons: only this loop knows the strip's vertex count, and
      // running before the state block means s_texbind_* still holds the
      // PREVIOUS bind, so the hit rate it reports is mode 2's, not a model of it.
      if (g_strip_dedup_cached == 1)
      {
        if (stripMod) strip_dedup_census(stripMod, count);
        else          { s_sd_nohdr++; strip_dedup_census_inherit(count); }
      }

      if (stripMod)
      {
        // Honor the polygon's user tile clip (GX scissor). Cached inside
        // apply_tile_clip(), so params sharing the same clip cost one compare.
        // Skipped on a carried overlay: that segment already owns the scissor
        // (its pass's clip window), and a mode-0 strip clip would re-open it.
        if (tileclip_on && !seg_overlay)
          apply_tile_clip(listTileClip[stripMod - listModes]);

        if (seg_as == 1)
        {
        // ── AUTOSORT select pass per-strip state ───────────────────────────
        // Only position/Z coverage matters here (colors are masked), plus the
        // polygon's texture on stage 0 so fully transparent texels can be
        // alpha-killed instead of eating a peel layer. Everything else
        // (blend, advanced alpha, per-poly Z state) stays untouched: the
        // compare chain on stages 1-3 owns the pipeline.
        int is_textured = stripMod->pcw.Texture ? 1 : 0;
        if (is_textured != last_textured)
        {
          if (is_textured)
          {
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
          }
          else
          {
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
          }
          last_shad_instr = -1;
          texbind_cache_invalidate(); // stage 0's order/op just changed
          last_textured = is_textured;
        }
        bool as_kill = false;
        if (is_textured)
        {
          SetTextureParams(stripMod, stage0_op_owned);
          // Under decal_alpha_fix/decal_fix the caller owns stage 0's op — the
          // select pass always modulates (texA*vtxA feeds the kill).
          if (stage0_op_owned && last_shad_instr != GX_MODULATE)
          {
            GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
            last_shad_instr = GX_MODULATE;
          }
          // Same texture-alpha override as the draw pass: the kill test reads
          // stage 0's alpha, so it has to see the alpha the fragment will
          // actually blend with and not the texel's ignored one.
          int tev_amode = 0;
          if (ignore_tex_alpha && stripMod->tsp.IgnoreTexA)
            tev_amode = (stripMod->tsp.ShadInstr >= 2) ? 1 : 2;
          if (tev_amode || last_tev_amode)
          {
            tev_stage0_alpha_mode(tev_amode, GX_MODULATE);
            last_tev_amode = tev_amode;
          }
          // Same vertex-alpha forcing as the draw pass, so the kill sees the
          // alpha the fragment will actually blend with.
          u32 fmt = stripMod->tcw.NO_PAL.PixelFmt;
          if (tev_amode)
            force_vtx_alpha_opaque = !stripMod->tsp.UseAlpha;
          else if (vtx_alpha_honor)
            // Hardware rule only: UseAlpha==0 is the DC's own "ignore vertex
            // alpha". No format-based override, so a game that fades via vertex
            // alpha on an ARGB1555 surface actually fades.
            force_vtx_alpha_opaque = !stripMod->tsp.UseAlpha;
          else if (RGB565_OPAQUE_ALPHA())
            force_vtx_alpha_opaque = (fmt == 0 || fmt == 1) || !stripMod->tsp.UseAlpha;
          else
            force_vtx_alpha_opaque = (fmt == 0) || !stripMod->tsp.UseAlpha;
          // Kill only where "alpha == 0 => invisible" provably holds: plain
          // modulate shading with a straight src-alpha blend. Any other
          // combination (decal alpha, dst-color factors, IgnoreTexA) can
          // show alpha-0 fragments, which then must occupy their layer.
          as_kill = stripMod->tsp.ShadInstr == 1 && !stripMod->tsp.IgnoreTexA
                 && stripMod->tsp.SrcInstr == 4
                 && (stripMod->tsp.DstInstr == 5 || stripMod->tsp.DstInstr == 1);
        }
        else
          force_vtx_alpha_opaque = false;
        if ((int)as_kill != last_as_kill)
        {
          GX_SetTevAlphaIn(GX_TEVSTAGE3, GX_CA_ZERO, GX_CA_ZERO,
                           as_kill ? GX_CA_APREV : GX_CA_KONST, GX_CA_ZERO);
          last_as_kill = (int)as_kill;
        }
        }
        else
        {
        // ── Normal / AUTOSORT-draw per-strip state ─────────────────────────
        int is_textured = stripMod->pcw.Texture ? 1 : 0;
        if (is_textured != last_textured)
        {
          if (is_textured)
          {
            GX_SetNumTexGens(1);
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_MODULATE);
          }
          else
          {
            GX_SetNumTexGens(0);
            GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORDNULL, GX_TEXMAP_NULL, GX_COLOR0A0);
            GX_SetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
            last_shad_instr = -1; // force TEVSTAGE0 op to be reapplied on the next textured poly
          }
          last_textured = is_textured;
          texbind_cache_invalidate(); // stage 0's order/op just changed
        }

        // FOG(): pick up this polygon's TSP.FogCtrl and point the fog TEV
        // stage at it. The stage is appended after the frame's pinned base
        // stages, so a No-Fog polygon (mode 2) simply drops back to the base
        // count and rasterizes with the legacy pipeline.
        //
        // With fog on this also OWNS the stage count, which is why the
        // offset_fix branch below is an else: stage 1 stays pinned for the
        // whole frame there (see tev_base) so the fog stage index never moves.
        if (fog_on)
        {
          strip_fog_mode = (int)stripMod->tsp.FogCtrl;
          if (strip_fog_mode != last_fog_mode)
          {
            if (strip_fog_mode != 2)
              FogSetStage(fog_stage, strip_fog_mode);
            last_fog_mode = strip_fog_mode;
          }
          const int tev_stages = tev_base + ((strip_fog_mode == 2) ? 0 : 1);
          if (tev_stages != last_tev_stages)
          {
            GX_SetNumTevStages(tev_stages);
            last_tev_stages = tev_stages;
          }
        }
        // Enable TEV stage 1 (offset color add, configured once above) only
        // for textured polys that actually carry an offset color, so
        // everything else keeps single-stage fill rate.
        else if (offset_fix)
        {
          int tev_stages = (is_textured && stripMod->pcw.Offset) ? 2 : 1;
          if (tev_stages != last_tev_stages)
          {
            GX_SetNumTevStages(tev_stages);
            last_tev_stages = tev_stages;
          }
        }

        if (is_textured)
        {
          SetTextureParams(stripMod, stage0_op_owned);

          // TSP.ShadInstr==2 (DecalAlpha) needs GX_DECAL instead of GX_MODULATE on
          // TEVSTAGE0 (see DECAL_ALPHA_FIX() above for why), and ShadInstr==0
          // (Decal) needs GX_REPLACE (see DECAL_FIX()). Gated on stage0_op_owned
          // so the off path never reads tsp.ShadInstr here — SetTextureParams()
          // above already set GX_MODULATE unconditionally in that case.
          if (stage0_op_owned)
          {
            int tev_op = GX_MODULATE;
            if (decal_alpha_fix && stripMod->tsp.ShadInstr == 2)
              tev_op = GX_DECAL;
            else if (decal_fix && stripMod->tsp.ShadInstr == 0)
              tev_op = GX_REPLACE;
            if (tev_op != last_shad_instr)
            {
              GX_SetTevOp(GX_TEVSTAGE0, tev_op);
              last_shad_instr = tev_op;
            }
          }

          // Real PVR hardware decides this per-polygon via TSP.UseAlpha, not pixel format.
          // UseAlpha==0 means the hardware forces vertex alpha to 1.0 before modulation
          // (vertex alpha must not be allowed to multiply texture alpha to zero).
          // UseAlpha==1 means vertex alpha is used as supplied.
          // Regression fix: ARGB1555 (fmt 0) and RGB565 (fmt 1) textures are commonly
          // drawn with vertex alpha left at 0 even when UseAlpha==1 (e.g. Test Drive 6's
          // menu/HUD text, an ARGB1555 cutout font): the game relies on the texture's
          // own alpha, not the vertex alpha, to gate visibility. Always force opaque for
          // these two formats; defer to TSP.UseAlpha for everything else (e.g. ARGB4444).
          //
          // IGNORE_TEX_ALPHA() takes precedence over all three: TSP.IgnoreTexA
          // pins texA to 1.0 (block just below), which leaves the vertex alpha
          // as the polygon's ONLY alpha. Forcing it opaque there would throw
          // away the fade the game is asking for, and the ARGB1555 hack's whole
          // premise - "the game leans on the TEXTURE alpha" - is the one thing
          // IgnoreTexA says is false.
          int tev_amode = 0;
          if (ignore_tex_alpha && stripMod->tsp.IgnoreTexA)
            tev_amode = (stripMod->tsp.ShadInstr >= 2) ? 1 : 2;
          if (tev_amode || last_tev_amode)
          {
            tev_stage0_alpha_mode(tev_amode,
                                  stage0_op_owned ? last_shad_instr : GX_MODULATE);
            last_tev_amode = tev_amode;
          }
          u32 fmt = stripMod->tcw.NO_PAL.PixelFmt;
          if (tev_amode)
            force_vtx_alpha_opaque = !stripMod->tsp.UseAlpha;
          else if (vtx_alpha_honor)
            // Hardware rule only: UseAlpha==0 is the DC's own "ignore vertex
            // alpha". No format-based override, so a game that fades via vertex
            // alpha on an ARGB1555 surface actually fades.
            force_vtx_alpha_opaque = !stripMod->tsp.UseAlpha;
          else if (RGB565_OPAQUE_ALPHA())
            force_vtx_alpha_opaque = (fmt == 0 || fmt == 1) || !stripMod->tsp.UseAlpha;
          else
            force_vtx_alpha_opaque = (fmt == 0) || !stripMod->tsp.UseAlpha;

          // This is more accurate for alpha. May cost CPU cycles.
          // Skipped in the punch-through segment: its alpha test (GEQUAL
          // PT_ALPHA_REF, set once at segment start) must not be overwritten.
          if (ADVANCED_ALPHA() && !seg_is_pt)
          {
            int alpha_fmt = 0;
            if (BLEND_MODE()) {
              // fps_boost gains even 2 FPS in Castlevania but the alpha isn't correct anymore
              bool blend_fps_boost = BLEND_FPS_BOOST();
              bool blend_alpha_independent = (stripMod->tsp.SrcInstr < 4 && stripMod->tsp.DstInstr < 4);
              if (blend_fps_boost && drawLST != TransLST) { // New in alpha 0.39
                  alpha_fmt = 0;
              } else if (decal_alpha_fix && stripMod->tsp.ShadInstr == 2) { // Was there in alpha0.38
                  alpha_fmt = 0;
              } else if (blend_alpha_independent) { // New in alpha 0.39
                  alpha_fmt = 0;
              } else if (stripMod->tsp.IgnoreTexA) { // Was there in alpha0.38
                  alpha_fmt = 0;
              } else {
                  alpha_fmt = 1; // Was 0 before
              }
            } else { // Legacy Behavior (correct for Chuchurocket & max FPS)
              alpha_fmt = (decal_alpha_fix && stripMod->tsp.ShadInstr == 2) ? 0 : (stripMod->tsp.IgnoreTexA ? 0 : 1);
            }

            if (alpha_fmt != last_alpha_fmt)
            {
              if (alpha_fmt)
              {
                GX_SetAlphaCompare(GX_GREATER, 0, GX_AOP_AND, GX_ALWAYS, 0);
                GX_SetZCompLoc(GX_FALSE);
              }
              else
              {
                GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
                GX_SetZCompLoc(GX_TRUE);
              }
              last_alpha_fmt = alpha_fmt;
            }
          }
        }
        else
        {
          // Untextured polygon — vertex alpha is meaningful as-is, never override it.
          force_vtx_alpha_opaque = false;
        }

        // ── FMV TEV YUV program toggle (fmv_format=tev) ──────────────────────
        // s_tex_is_yuv_tev was set by SetTextureParams just above, so this has
        // to run AFTER the texture block — which is also why it re-syncs the
        // last_* caches the fog/offset/texture blocks above already consumed
        // for this strip: those blocks ran believing the ordinary pipeline was
        // in place, and either this program or the unwind out of it invalidates
        // what they decided.
        if (fmv_tev)
        {
          const bool want_yuv = is_textured && s_tex_is_yuv_tev;
          // Both arms below reprogram TEV stage 0 (the YUV program claims it,
          // the unwind hands it back), so neither may be followed by a skipped
          // bind that assumes stage 0 is still a plain texture op.
          if (want_yuv || last_yuv_tev) texbind_cache_invalidate();
          if (want_yuv)
          {
            if (!last_yuv_tev)
            {
              tev_yuv_setup_full();
              last_yuv_tev = true;
            }
            else
            {
              // Still in FMV, but a new param went through SetTextureParams
              // (and possibly the decal fix), which resets stage 0 to
              // MODULATE/DECAL. Put the YUV stage 0 back; stages 1-7 are
              // untouched by that path and stay as they are.
              tev_yuv_stage0();
            }
            if (last_tev_stages != 8)
            {
              GX_SetNumTevStages(8);
              last_tev_stages = 8;
            }
            last_shad_instr = -1; // stage 0 no longer holds a plain texture op
            // The fog stage lives at index tev_base (1 or 2) — inside the
            // range this program owns. The fog block runs BEFORE this one, so
            // leaving its cache stale would make the next FMV strip reinstall
            // FogSetStage straight over YUV stage 1 or 2 and wreck the matrix.
            // Claim the cache instead: fog is simply not applied to an FMV
            // quad while the program is live, and the unwind below reinstalls
            // the fog stage unconditionally for the strip that follows.
            last_fog_mode = strip_fog_mode;
          }
          else if (last_yuv_tev)
          {
            int op = GX_MODULATE;
            if (decal_alpha_fix && is_textured && stripMod->tsp.ShadInstr == 2)
              op = GX_DECAL;
            else if (decal_fix && is_textured && stripMod->tsp.ShadInstr == 0)
              op = GX_REPLACE;
            // last_fog_mode is this strip's mode: the fog block above already
            // ran and cached it, but the program overwrote the stage it lives
            // in, so hand it to the restore to reinstall.
            tev_yuv_restore(is_textured != 0, op, offset_fix,
                            fog_on, fog_stage, last_fog_mode);
            last_shad_instr = is_textured ? op : -1;
            int stages;
            if (fog_on)
              stages = tev_base + ((last_fog_mode == 2) ? 0 : 1);
            else
              stages = (offset_fix && is_textured && stripMod->pcw.Offset) ? 2 : 1;
            GX_SetNumTevStages(stages);
            last_tev_stages = stages;
            last_yuv_tev = false;
          }
        }

        // ── Per-polygon Z state (ISP.ZWriteDis + ISP.DepthMode) ──────────────
        // Real DC hardware honors both per polygon, and GX carries the compare
        // func and the write mask in a single GX_SetZMode() call, so the two
        // are cached together and re-issued only when either changes.
        //   ppz_write      (PER_POLYGON_Z_WRITE): honor ZWriteDis, else always
        //                  write (fixes e.g. Test Drive 6 sprites).
        //   isp_depth_func (ISP_DEPTH_FUNC): 0=off (GEQUAL painter, legacy),
        //                  1=honor DepthMode on the OP/PT lists only (TR stays
        //                  GEQUAL, real PVR autosorts there), 2=every list.
        // See the macro comments at the top of the file for the DepthMode->GX
        // func 1:1 mapping and why the compare direction is preserved.
        // AUTOSORT() draw passes pin Z to EQUAL/no-write — per-poly Z state
        // must not disturb that (real PVR ignores DepthMode under autosort
        // for the TR list anyway).
        if ((ppz_write || isp_depth_func) && !seg_as)
        {
          bool z_write = ppz_write ? !stripMod->isp.ZWriteDis : true;
          // TRANS_NO_ZWRITE() has to win over the polygon's own ZWriteDis:
          // the preset's whole statement is "the TR list must not stamp
          // depth", and these polys carry ZWriteDis=0. Without this,
          // ppz_write (default ON) re-enables the write on every strip and
          // silently undoes the boundary setting above.
          if (trans_no_zwrite && in_trans_list) z_write = false;
          // PCW_LIST() mode 2: a polygon that calls itself Translucent should
          // not stamp depth either, whichever range our TA filed it in.
          if (pcw_list == 2 && stripMod->pcw.ListType == ListType_Translucent)
            z_write = false;
          int z_func = GX_GEQUAL;
          if (isp_depth_func == 2 || (isp_depth_func == 1 && !in_trans_list))
            z_func = (int)stripMod->isp.DepthMode;
          if (z_write != last_z_write || z_func != last_z_func)
          {
            GX_SetZMode(GX_TRUE, (u8)z_func, z_write ? GX_TRUE : GX_FALSE);
            last_z_write = z_write;
            last_z_func  = z_func;
          }
        }
        }

        // ── Per-polygon backface culling (ISP.CullMode) ──────────────────────
        // Fix inside-out geometry in games that lean on hardware culling
        // instead of submitting both windings. Table + swap option built once
        // per frame above (dc_cull_to_gx / isp_cull). Shared by the AUTOSORT()
        // select AND draw passes: both must rasterize identical coverage or
        // the EQUAL-depth draw pass loses its selected fragments.
        if (isp_cull)
        {
          int cull = dc_cull_to_gx[stripMod->isp.CullMode];
          if (cull != last_cull)
          {
            GX_SetCullMode((u8)cull);
            last_cull = cull;
          }
        }

        // Per-polygon blend mode: match TSP.SrcInstr / DstInstr for the translucent
        // Absolutely necessary for Resident Evil 3
        if (BLEND_MODE() && in_trans_list)
        {
          int src = (int)stripMod->tsp.SrcInstr;
          int dst = (int)stripMod->tsp.DstInstr;
          if (src != last_src_blend || dst != last_dst_blend)
          {
            GX_SetBlendMode(GX_BM_BLEND, dc_src_to_gx[src], dc_dst_to_gx[dst], GX_LO_CLEAR);
            last_src_blend = src;
            last_dst_blend = dst;
          }
        }
        // PCW_LIST(): same thing for a polygon our TA filed OUTSIDE the
        // translucent range although its own PCW says Translucent (see the
        // macro doc at the top of the file). Taking over the blend state out
        // here means also putting it back: -2 is "GX_BM_NONE", which cannot
        // collide with the -1 the translucent boundary resets to.
        else if (BLEND_MODE() && pcw_list && !seg_as)
        {
          const bool poly_trans = (stripMod->pcw.ListType == ListType_Translucent);
          const int src = poly_trans ? (int)stripMod->tsp.SrcInstr : -2;
          const int dst = poly_trans ? (int)stripMod->tsp.DstInstr : -2;
          if (src != last_src_blend || dst != last_dst_blend)
          {
            if (poly_trans)
              GX_SetBlendMode(GX_BM_BLEND, dc_src_to_gx[src], dc_dst_to_gx[dst], GX_LO_CLEAR);
            else
              GX_SetBlendMode(GX_BM_NONE, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
            last_src_blend = src;
            last_dst_blend = dst;
          }
        }
      }

      // ── hud_pass: rescue a near-clipped 2D HUD strip ─────────────────────
      // Re-park every vertex sitting nearer than the projection's near plane
      // exactly onto the plane. x,y are W-prescaled (screen x = x/W), so scaling
      // x,y,z by the same ratio keeps the screen position bit-identical while
      // moving the vertex just inside the near plane, where the XF unit no longer
      // clips it. The strip is then drawn GX_ALWAYS + Z-write off so it clears
      // the tight range and composites on top. Gated to non-AUTOSORT segments
      // (those own the Z pipeline) and to strips that actually cross the plane,
      // so it is one min-Z compare per strip when on and untouched when off.
      bool hud_strip = false;
      if (seg_overlay && count)
      {
        // RTT_CARRY_OVERLAY(): this strip was submitted for a pass we never
        // rendered, so its depth means nothing in this frame's projection —
        // it can sit anywhere, including outside the near/far planes, where
        // the XF unit would clip it away entirely (the "we see nothing at
        // all" case). Re-park the whole strip onto the near plane with the
        // hud_pass math (x,y are W-prescaled, so scaling x,y,z by the same
        // ratio keeps the screen position bit-identical) and draw it
        // GX_ALWAYS + no Z-write: it can neither be hidden by the scene
        // already in the EFB nor stamp depth that would hide what follows.
        // Blending still comes from the strip's own TSP, so a translucent
        // scope surround composites as it did in its own pass.
        // Screen position is NOT touched: the carried pass submits ordinary
        // full-screen-space coordinates, and the window it was meant to be
        // confined to is applied as a GX scissor at segment start instead.
        for (int i = 0; i < count; i++)
        {
          const float r = clamp_carry_W / drawVTX[i].z;
          drawVTX[i].x *= r;
          drawVTX[i].y *= r;
          drawVTX[i].z  = clamp_carry_W;
        }
        GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_FALSE);
        hud_strip = true;  // reuse the per-strip Z-state restore below
      }
      else if (hud_pass && !seg_as && count)
      {
        const float clamp_W = scene_near_W * 1.002f; // land just inside the near plane
        for (int i = 0; i < count; i++)
        {
          if (drawVTX[i].z < scene_near_W)
          {
            const float r = clamp_W / drawVTX[i].z;
            drawVTX[i].x *= r;
            drawVTX[i].y *= r;
            drawVTX[i].z  = clamp_W;
            hud_strip = true;
          }
        }
        // mode 2 writes the near-plane Z it just clamped to, so later scene
        // geometry (farther) fails GEQUAL over these pixels and the HUD stays
        // on top; mode 1 leaves Z untouched (pure overlay).
        if (hud_strip)
          GX_SetZMode(GX_TRUE, GX_ALWAYS, hud_pass == 2 ? GX_TRUE : GX_FALSE);
      }

      // ── layer_front_tex: draw a named overlay strip with depth defeated ──
      // The sort already pinned it after every other translucent strip; this
      // is the other half of "on top". GX_ALWAYS so nothing already in the
      // EFB can reject it, Z-write off so it stamps no depth of its own (it
      // is last in the range, so there is nothing left for it to occlude and
      // no reason to leave a near-plane wall behind for the next segment).
      // Vertices are NOT moved -- unlike hud_pass this is not a near-clip
      // rescue, the geometry is on screen already, it was just losing the
      // compositing order. Reuses hud_strip purely for the per-strip state
      // restore at the end of the loop body.
      //
      // NOT an `else if` on the chain above: hud_pass's branch is entered for
      // EVERY strip once the preset is on and only sets state for the ones
      // that actually crossed the near plane, so chaining onto it would make
      // this override vanish in any game that also runs hud_pass. The
      // !hud_strip guard is what keeps the two from fighting -- if a rescue
      // above already pinned the Z state for this strip, its choice stands
      // (hud_pass=2 deliberately WRITES the near-plane Z, and stomping that
      // here would undo the mode the user picked).
      if (ts_front && count && !hud_strip)
      {
        GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_FALSE);
        hud_strip = true;
      }

      // POLY_OFFSET(): PT list only — nudge co-planar decals/shadows/road-
      // marks a hair closer than the opaque geometry beneath them (see the
      // macro doc at the top of the file), so they win the depth tie instead
      // of flickering. Runs before the hud_pass rescue above already ran
      // (which only touches strips that crossed the near plane), so the two
      // never fight over the same vertices in the common case.
      if (seg_is_pt && poly_offset_tier > 0 && count)
        ApplyPolyOffset(drawVTX, count, poly_offset_tier);

#if RTT_DEBUG_LOG
      if (s_rtt_pass && count)
      {
        if (strip_skip) s_rtt_skipped++;
        else
        {
          s_rtt_drawn++;
          // Screen bbox of what this pass really rasterises — if it never
          // covers the clip window the grab is black for a boring reason.
          for (int i = 0; i < count; i++)
          {
            const float z = drawVTX[i].z;
            if (z <= 0.0f) continue;
            const float iw = 1.0f / z;
            const float sx = drawVTX[i].x * iw, sy = drawVTX[i].y * iw;
            if (sx < s_rtt_bx0) s_rtt_bx0 = sx;
            if (sx > s_rtt_bx1) s_rtt_bx1 = sx;
            if (sy < s_rtt_by0) s_rtt_by0 = sy;
            if (sy > s_rtt_by1) s_rtt_by1 = sy;
          }
        }
      }
#endif
#if LOGO_DEBUG_LOG
      // What GX was ACTUALLY told for this strip, as opposed to what the DC
      // asked for (the [LOGO] #nnn lines above). The gap between the two is
      // where a correct submission turns into a wrong picture: a blend factor
      // that never got applied because BLEND_MODE() is off, a Z func still on
      // the frame-wide GEQUAL painter compare because isp_depth_func is off,
      // a strip withheld by the RTT list split, or vertex alpha forced opaque.
      // -1 means "never overridden this frame, still the frame-start default".
      const bool logo_sig_strip = stripMod && stripMod->pcw.Texture
                               && logo_is_hunted(stripMod);
      if (LOGO_ARMED() && (s_logo_draw_n < LOGO_MAX_STRIPS || logo_sig_strip))
      {
        // Vertex::z holds W (view depth, larger = farther). The projection
        // maps it to NDC z = -p5 + p6/W, which GX turns into a depth that
        // INCREASES toward the camera -- so the frame-wide GX_GEQUAL means
        // "nearer or equal wins". Printing it makes the ordering between
        // strips readable instead of something to work out from W by hand.
        float zn0 = 1e30f, zn1 = -1e30f;
        for (int lzi = 0; lzi < count; lzi++)
        {
          const float zw = drawVTX[lzi].z;
          const float zn = (zw != 0.0f) ? (-p5 + p6 / zw) : 0.0f;
          if (zn < zn0) zn0 = zn;
          if (zn > zn1) zn1 = zn;
        }
        printf("[LOGO] draw#%03u n=%d skip=%d tex=%d trans=%d pt=%d as=%d hud=%d "
               "zfunc=%d zwrite=%d blend=%d/%d tev_stages=%d alpha_fmt=%d "
               "vtxA_forced=%d amode=%d cull=%d clr1=%d W=%.5f..%.5f ndcZ=%.4f..%.4f\n",
               s_logo_draw_n, count, (int)strip_skip, last_textured,
               (int)in_trans_list, (int)seg_is_pt, (int)seg_as, (int)hud_strip,
               last_z_func, (int)last_z_write, last_src_blend, last_dst_blend,
               last_tev_stages, last_alpha_fmt, (int)force_vtx_alpha_opaque,
               last_tev_amode, last_cull, (int)emit_clr1,
               count ? drawVTX[0].z : 0.0f, count ? drawVTX[count - 1].z : 0.0f,
               zn0, zn1);
        // The hunted strip only: what GX was handed for it, and the decoded
        // texels the TX unit will read. This is the half of the picture the
        // raw-VRAM thumbnail in the pass dump cannot show.
        if (logo_sig_strip && s_logo_dec_n < LOGO_MAX_DECODED)
        {
          s_logo_dec_n++;
          printf("[LOGO] draw#%03u ^^ HUNTED (tsp=%08X tcw=%08X ignA=%u shad=%u "
                 "useA=%u src=%u dst=%u)\n",
                 s_logo_draw_n, (u32)stripMod->tsp.full, (u32)stripMod->tcw.full,
                 (unsigned)stripMod->tsp.IgnoreTexA, (unsigned)stripMod->tsp.ShadInstr,
                 (unsigned)stripMod->tsp.UseAlpha, (unsigned)stripMod->tsp.SrcInstr,
                 (unsigned)stripMod->tsp.DstInstr);
          logo_dump_decoded("whole texture, as GX will sample it");
          fflush(stdout);
        }
        s_logo_draw_n++;
      }
#endif
      if (strip_skip)
      {
        // Not for this render (see the RTT_KEEP_LIST() split above). State was
        // still applied, so the next drawn strip inherits a correct pipeline;
        // only the vertices are withheld, and the cursor advances past them.
        drawVTX += count;
      }
      else if (count)
      {
        // For ARGB1555/4444 textures the DC game may leave vertex alpha = 0,
        // expecting the hardware to ignore it. Force alpha = 0xFF so GX_MODULATE
        // does not multiply the texture alpha away. force_vtx_alpha_opaque is
        // loop-invariant (it only changes with the strip's PolyParam), so fold
        // it into an unconditional OR mask and keep the per-vertex loops
        // branch-free.
        const u32 alpha_or = force_vtx_alpha_opaque ? 0xFF000000u : 0u;

        // SEAM_FIX(): inset this strip's UV rectangle by half a texel on every
        // side, so GX_LINEAR taps stay inside the sprite's own texels (no wrap /
        // atlas-neighbour bleed → no black seam), matching what GX_NEAR does for
        // free. Affine per axis: u' = u*su + ou, mapping [umin,umax] onto
        // [umin+½texel, umax-½texel]. su=1/ou=0 (identity) when the preset is off,
        // when the texture size is unknown, or when the strip is flat in that
        // axis, so the else-path below stays bit-for-bit the legacy output.
        f32 su = 1.0f, ou = 0.0f, sv = 1.0f, ov = 0.0f;
        if (seam_fix)
        {
          f32 umin = drawVTX->u, umax = drawVTX->u;
          f32 vmin = drawVTX->v, vmax = drawVTX->v;
          for (int i = 1; i < count; i++)
          {
            const f32 u = drawVTX[i].u, v = drawVTX[i].v;
            if (u < umin) umin = u; else if (u > umax) umax = u;
            if (v < vmin) vmin = v; else if (v > vmax) vmax = v;
          }
          const f32 uspan = umax - umin, vspan = vmax - vmin;
          if (uspan > 1e-5f && uspan > 2.0f * g_seam_half_u)
          { su = (uspan - 2.0f * g_seam_half_u) / uspan; ou = umin + g_seam_half_u - su * umin; }
          if (vspan > 1e-5f && vspan > 2.0f * g_seam_half_v)
          { sv = (vspan - 2.0f * g_seam_half_v) / vspan; ov = vmin + g_seam_half_v - sv * vmin; }
        }

        // FOG(): only the two LUT modes have to be evaluated here — per-vertex
        // fog (mode 1) already carries its coefficient in the offset colour's
        // alpha, exactly where the fog TEV stage reads it from, and No Fog
        // (mode 2) has no stage to feed. Hoisted out of the loop so the
        // ordinary path keeps its branch-free inner loop.
        const bool fog_lut = (strip_fog_mode == 0 || strip_fog_mode == 3);

        // INF_VTX: only on a frame where vert_base() produced a W = 0 vertex
        // (1/W = +inf, x/y NaN) is a strip checked for one. Normal frames pay
        // nothing here.
        bool inf_split = false;
        if (g_inf_vtx_cached && g_inf_vtx_seen)
        {
          for (int i = 0; i < count; i++)
            if (!(drawVTX[i].z > 0.0f)) { inf_split = true; break; }
        }

        if (inf_split)
        {
          // Draw the runs of finite vertices between the infinite ones, each as
          // its own strip of 3+ (Flycast drops such vertices; the PS3 cut rule).
          // Per-vertex attributes are exactly the ones the path below sends, in
          // the same order -- the VCD does not change. A run that starts at an
          // odd index repeats its first vertex: the degenerate first triangle
          // keeps every later one on its original winding for culling. A run
          // never needs more vertices than the strip it came from.
          auto emit = [&](const Vertex& v)
          {
            GX_Position3f32(v.x, v.y, -v.z);
            GX_Color1u32(HOST_TO_LE32(v.col | alpha_or));
            if (emit_clr1)
            {
              if (fog_lut)
                GX_Color1u32(HOST_TO_LE32((v.spc & 0x00FFFFFFu) | (FogTableLookup(v.z) << 24)));
              else
                GX_Color1u32(HOST_TO_LE32(v.spc));
            }
            GX_TexCoord2f32(v.u * su + ou, v.v * sv + ov);
          };
          int i = 0;
          while (i < count)
          {
            while (i < count && !(drawVTX[i].z > 0.0f)) i++;
            const int s = i;
            while (i < count && drawVTX[i].z > 0.0f) i++;
            const int n = i - s;
            if (n < 3)
              continue;
            const int dup = s & 1;
            GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, n + dup);
            if (dup)
              emit(drawVTX[s]);
            for (int k = s; k < i; k++)
              emit(drawVTX[k]);
            GX_End();
          }
          drawVTX += count;
        }
        else
        {
        GX_Begin(GX_TRIANGLESTRIP, GX_VTXFMT0, count);
        if (emit_clr1)
        {
          // VCD carries CLR1 this frame: every vertex must submit it, in
          // attribute order POS, CLR0, CLR1, TEX0.
          if (fog_lut)
          {
            // Overwrite CLR1's alpha with the table's coefficient for this
            // vertex's depth. The offset colour's own alpha is unused by the
            // offset TEV stage (it passes APREV through), so nothing is lost.
            while (count--)
            {
              GX_Position3f32(drawVTX->x, drawVTX->y, -drawVTX->z);
              GX_Color1u32(HOST_TO_LE32(drawVTX->col | alpha_or));
              GX_Color1u32(HOST_TO_LE32((drawVTX->spc & 0x00FFFFFFu)
                                        | (FogTableLookup(drawVTX->z) << 24)));
              GX_TexCoord2f32(drawVTX->u * su + ou, drawVTX->v * sv + ov);
              drawVTX++;
            }
          }
          else
          while (count--)
          {
            GX_Position3f32(drawVTX->x, drawVTX->y, -drawVTX->z);
            GX_Color1u32(HOST_TO_LE32(drawVTX->col | alpha_or));
            GX_Color1u32(HOST_TO_LE32(drawVTX->spc));
            GX_TexCoord2f32(drawVTX->u * su + ou, drawVTX->v * sv + ov);
            drawVTX++;
          }
        }
        else
        while (count--)
        {
          GX_Position3f32(drawVTX->x, drawVTX->y, -drawVTX->z);
          GX_Color1u32(HOST_TO_LE32(drawVTX->col | alpha_or));
          GX_TexCoord2f32(drawVTX->u * su + ou, drawVTX->v * sv + ov);
          drawVTX++;
        }
        GX_End();
        } // INF_VTX: end of the normal (uncut) path
      }

      // hud_pass: undo the per-strip ALWAYS / no-write override so the next
      // strip resumes the painter baseline. last_z_* is updated too, so if the
      // per-poly Z presets (ppz_write / isp_depth_func) are active the next
      // strip re-applies its own mode from here, exactly like the AUTOSORT tail.
      if (hud_strip)
      {
        // TRANS_NO_ZWRITE(): restore to the baseline this range actually has,
        // not unconditionally to "writing" -- inside the TR range the baseline
        // is no-write, and re-enabling it here would let the rest of the list
        // start occluding again halfway through.
        const bool restore_zw = !(trans_no_zwrite && in_trans_list);
        GX_SetZMode(GX_TRUE, GX_GEQUAL, restore_zw ? GX_TRUE : GX_FALSE);
        last_z_write = restore_zw;
        last_z_func  = GX_GEQUAL;
      }

      // sceGuDrawArray(GU_TRIANGLE_STRIP,GU_TEXTURE_32BITF|GU_COLOR_8888|GU_VERTEX_32BITF|GU_TRANSFORM_3D,count,0,drawVTX);

      //			drawVTX+=count;
    }

    if (seg_is_pt)
    {
      // Undo the PT alpha test before the translucent segment — and before the
      // next frame when there is no translucent list, since GX alpha-compare
      // state persists across frames. This matches the alpha_fmt==0 state of
      // the ADVANCED_ALPHA() block above, so tell its cache about it.
      GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
      GX_SetZCompLoc(GX_TRUE);
      last_alpha_fmt = 0;
    }

    if (seg_overlay && carry_clip_w)
    {
      // Re-open the scissor: GX scissor state persists across frames, and this
      // is the last segment, so leaving the scope window applied would clip
      // the NEXT frame down to it. (Back to the compose band, not the whole
      // EFB, when this pass owns only part of the frame.)
      split_open_scissor();
    }

    if (seg_as == 2 && segs[seg].as_last)
    {
      // Last peel drawn: back to the frame's painter Z baseline for whatever
      // follows (legacy tail segment / next frame's first states).
      GX_SetZMode(GX_TRUE, GX_GEQUAL, GX_TRUE);
      last_z_write = true;
      last_z_func  = GX_GEQUAL;
      GX_SetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
      GX_SetZCompLoc(GX_TRUE);
      last_alpha_fmt = 0;
    }
  }

  // Per-polygon culling may have left GX culling enabled; the 2D present path
  // and next frame's background quad both assume GX_CULL_NONE.
  if (last_cull != GX_CULL_NONE)
    GX_SetCullMode(GX_CULL_NONE);

  // RTT_KEEP_LIST(): a PVR render does NOT consume the TA list — the ISP/TSP
  // just walk the tile arrays, which stay valid until TA_LIST_INIT. So a game
  // may legitimately render the SAME accumulated list twice: once into a
  // texture with one FB_W_SOF1 + clip window, then again to the display with
  // another. Silent Scope does exactly that (see the macro doc at the top of
  // the file). Resetting here after an RTT pass throws away the first half of
  // that list, which is why its scope disc never reached the screen.
  if (s_rtt_pass && RTT_KEEP_LIST())
    rtt_lst_end = curLST;  // everything up to here has been offered to the texture
  else
    reset_vtx_state();

  // SPLIT_COMPOSE(): a partial pass produces no picture of its own. Leave the
  // result sitting in the EFB — nothing clears it but the clear-on-copy that is
  // being skipped here — for the next viewport's pass to draw beside, and let
  // split_compose_present() copy the assembled frame out once.
  //
  // The GPU IS drained before returning, though, even under ASYNC_RENDER():
  // reset_vtx_state() just recycled the per-frame texture arena, and the next
  // pass would decode its textures straight into slots these draws are still
  // sampling from.
  if (s_cmp_pass)
  {
    fp_GX_DrawDone();
    return;
  }

  // ASYNC_RENDER() (display frames only): skip the blocking GX_DrawDone() —
  // the queue + deferred wait happens after GX_CopyDisp below. RTT passes
  // keep the legacy full sync, the game reads the result back right away.
  const bool async_render = ASYNC_RENDER() && !s_rtt_pass;
  if (!async_render)
    fp_GX_DrawDone();

  if (s_rtt_pass)
  {
    // Render-to-texture frame: nothing reaches the display. Copy the EFB back
    // into emulated VRAM at FB_W_SOF1 (and leave the EFB cleared) instead.
    // No present, no fb_stamp_present_magic(): FB_W_SOF1 is a texture here,
    // not the scanout framebuffer.
    rtt_copy_efb_to_vram();
    return;
  }

  // VBL_FLIP_FIX(): flip at the vblank, not now -- a second render in the same
  // vblank copies over this back buffer and only the last one is shown.
  const bool vflip = VBL_FLIP_FIX();
  if (vflip && ((s_gx_pending && s_gx_pending_vf) || s_vf_pending))
    s_toyr_vrep++; // [TOYR]: a frame of this vblank is replaced before it was shown
  GX_CopyDisp(frameBuffer[fb], GX_TRUE);
  if (async_render)
  {
    // Queue a draw-done token after the display copy and return without
    // waiting: gx_sync_pending() (next frame / next present path) waits on it
    // and only then flips VI to this buffer. Toggling fb makes the next frame
    // render into the other XFB, so the CPU never copies into the buffer VI
    // is about to scan out — true double buffering.
    // VBL_FLIP_FIX(): no toggle yet -- the flip (VBlank()) swaps fb.
    s_gx_done_irq = false; // must clear BEFORE queuing the token (irq race)
    GX_SetDrawDone();
    s_gx_pending = true;
    s_gx_pending_fb = fb;
    s_gx_pending_vf = vflip;
    if (!vflip)
      fb ^= 1;
  }
  else
  {
    // GX_CopyDisp was issued immediately before this block. Wait until GX has
    // completely finished writing the XFB before the CPU draws the FPS text.
    fp_GX_DrawDone();

    DrawXfbStatusOverlays(frameBuffer[fb]);

    if (vflip)
      s_vf_pending = true;   // VBlank() flips it and swaps fb
    else
    {
      s_vf_pending = false;
      VIDEO_SetNextFramebuffer(frameBuffer[fb]);
      VIDEO_Flush();
    }
  }

  s_did_3d_render = true;
  s_vbl_3d_present = true; // VBL_FB_FIX(): this vblank must not blit VRAM over it

  // Mark the VRAM framebuffer as "produced by the PVR / already on screen".
  // VBlank() checks this magic word and only presents the VRAM framebuffer
  // when it has been overwritten by a non-PVR (CPU/2D) writer.
  fb_stamp_present_magic();

  wii_audio_frame();
  // VIDEO_WaitVSync() // vsync speed limit removed — don't block the SH4 thread
}

// ============================
// FRAMEBUFFER PRESENT (VRAM scanout -> GX)
// ============================
//
// Reads the Dreamcast framebuffer out of VRAM (at FB_R_SOF1) as a 640x480
// image and draws it as a fullscreen textured quad, then copies to the Wii
// framebuffer and presents.  Shared by the StartRender 2D-blit path and the
// vblank-driven present in VBlank().
// The DC source framebuffer may be smaller/narrower than the fb2d_tex scratch
// texture (declared at file scope above DoRender, shared with the
// RENDER_TO_TEXTURE() write-back); we decode the real region into the top
// area of it and present only that sub-rect via UVs.

void PresentFramebuffer()
{
  // SPLIT_COMPOSE(): the 2D path is about to overwrite the EFB, so anything
  // still being composed in it has to go out (or be dropped) first.
  if (s_cmp_active)
    split_compose_present();

  // ASYNC_RENDER(): a queued 3D frame may still be in flight — wait and apply
  // its deferred flip first, or the stale pending flip would override this
  // present on the next DoRender. This path itself stays fully synchronous.
  gx_sync_pending();

  // ── Derive the source framebuffer geometry from FB_R_SIZE / FB_R_CTRL ──────
  // (devcast RenderFramebuffer).  FB_R_SIZE is a raw u32 here:
  //   bits  0-9  fb_x_size, 10-19 fb_y_size, 20-29 fb_modulus.
  u32 fb_x_size  =  FB_R_SIZE        & 0x3FF;
  u32 fb_y_size  = (FB_R_SIZE >> 10) & 0x3FF;
  u32 fb_modulus = (FB_R_SIZE >> 20) & 0x3FF;
  u32 fb_depth   = FB_R_CTRL.fb_depth;

  if(DEBUG_MESSAGE() || LOGO_ARMED()) printf("[FB] PresentFramebuffer FB_R_SIZE=%08X (x=%u y=%u mod=%u) depth=%u SOF1=%08X\n",
    (u32)FB_R_SIZE, fb_x_size, fb_y_size, fb_modulus, fb_depth, FB_R_SOF1);

  if (fb_x_size == 0 || fb_y_size == 0)
    return;   // nothing configured to scan out

  // width/modulus expressed in pixels for the 16-bit (0555/565) formats.
  int src_w   = (int)((fb_x_size + 1) << 1);   // pixels per line (16bpp word == 1 pixel)
  int src_h   = (int)(fb_y_size + 1);
  int mod_px  = (int)((fb_modulus > 0 ? (fb_modulus - 1) : 0) << 1); // gap pixels per line
  int bpp     = 2;                              // bytes per pixel (16bpp paths)

  // For 24/32bpp scanout the stride math differs; fall back to treating the
  // pixels as 16bpp so we at least show something rather than a torn line.
  // (DC selfboot 2D content is virtually always 0555/565.)

  // Clamp the decoded region to the scratch texture.
  int cpy_w = src_w > FB2D_W ? FB2D_W : src_w;
  int cpy_h = src_h > FB2D_H ? FB2D_H : src_h;

  u32 addr = (FB_R_SOF1 & 0x00FFFFFF);

  // Decode line-by-line into the 4x4-tiled RGB565 scratch texture, honoring the
  // real source stride (line width + modulus gap).
  for (int y = 0; y < cpy_h; y++)
  {
    u32 line_addr = addr;
    for (int x = 0; x < cpy_w; x++)
    {
      u32 off64 = fast_ConvOffset32toOffset64(line_addr);
      u16 px = *host_ptr_xor((u16*)&params.vram[off64]);

      // Convert 1555 -> 565 when needed so the GX texture format is uniform.
      if (fb_depth != 1) // fbde_0555 (or non-565): RGB555 -> RGB565
      {
        u16 r = (px >> 10) & 0x1F;
        u16 g = (px >>  5) & 0x1F;
        u16 b =  px        & 0x1F;
        px = (u16)((r << 11) | (g << 6) | b);
      }

      // 4x4 tile address inside fb2d_tex.
      u16 *dst = &fb2d_tex[((y / 4) * (FB2D_W / 4) + (x / 4)) * 16
                           + (y % 4) * 4 + (x % 4)];
      *dst = px;

      line_addr += bpp;
    }
    // Advance to the next source line by the full source width + modulus gap,
    // regardless of how much we clamped into the scratch texture.
    addr += (u32)((src_w + mod_px) * bpp);
  }
  DCFlushRange(fb2d_tex, sizeof(fb2d_tex));

  // TMEM_CACHE(): fb2d_tex is re-decoded at the same address every present and
  // the per-frame invalidate in DoRender is off — drop its stale TMEM lines.
  if (TMEM_CACHE())
    GX_InvalidateTexAll();

  // Texture is uniformly RGB565 now.
  GXTexObj texobj;
  GX_InitTexObj(&texobj, fb2d_tex, FB2D_W, FB2D_H, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
  GX_InitTexObjLOD(&texobj, GX_LINEAR, GX_LINEAR, 0, 0, 0, GX_FALSE, GX_FALSE, GX_ANISO_1);
  GX_LoadTexObj(&texobj, GX_TEXMAP0);

  // UV sub-rect: only the decoded cpy_w x cpy_h region holds real pixels.
  float u1 = (float)cpy_w / (float)FB2D_W;
  float v1 = (float)cpy_h / (float)FB2D_H;

  // VTXFMT1: XY+UV only, leaves VTXFMT0 (3D path) undisturbed.
  GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_POS,  GX_POS_XY,  GX_F32, 0);
  GX_SetVtxAttrFmt(GX_VTXFMT1, GX_VA_TEX0, GX_TEX_ST,  GX_F32, 0);
  GX_ClearVtxDesc();
  GX_SetVtxDesc(GX_VA_POS,  GX_DIRECT);
  GX_SetVtxDesc(GX_VA_TEX0, GX_DIRECT);
  GX_SetNumChans(0);
  // The 3D path may have left TEV stage 1 active (OFFSET_COLOR_FIX with an
  // offset poly drawn last); with 0 channels its raster input would be junk.
  GX_SetNumTevStages(1);
  GX_SetNumTexGens(1);
  GX_SetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
  GX_SetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLORNULL);
  GX_SetTevOp(GX_TEVSTAGE0, GX_REPLACE);
  GX_SetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);
  GX_SetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);

  Mtx44 ortho;
  guOrtho(ortho, 0, 480, 0, 640, 0, 1);
  GX_LoadProjectionMtx(ortho, GX_ORTHOGRAPHIC);
  Mtx mv;
  guMtxIdentity(mv);
  GX_LoadPosMtxImm(mv, GX_PNMTX0);

  // A user-tile-clipped strip may have left a sub-rect scissor applied (see
  // apply_tile_clip), and a composed pass leaves both a sub-rect scissor and a
  // shifted viewport origin; this fullscreen quad must not inherit either.
  // Preset-gated so the legacy state flow is untouched.
  if (SPLIT_SCREEN() || SPLIT_COMPOSE())
  {
    s_cmp_scissor_on = false;
    GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
    GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
    s_tileclip_applied = 0;
  }

  // In 4:3 mode, draw the 2D framebuffer into a centred 4:3 sub-rectangle
  // so logo screens and 2D content have the same correct framing as 3D.
  float x0_2d, x1_2d;
  if (RATIO_FULL_WIDTH())
  {
    x0_2d = 0.f;
    x1_2d = 640.f;
  }
  else
  {
    // 4:3 inside 16:9: side bars are (1 - 3/4) / 2 * 640 = 80 px each side
    const float ratio = (4.f / 3.f) / (16.f / 9.f); // 0.75
    float margin = (640.f * (1.f - ratio)) * 0.5f;   // 80 px
    x0_2d = margin;
    x1_2d = 640.f - margin;
  }

  GX_Begin(GX_QUADS, GX_VTXFMT1, 4);
    GX_Position2f32(x0_2d,   0); GX_TexCoord2f32(0,  0);
    GX_Position2f32(x1_2d,   0); GX_TexCoord2f32(u1, 0);
    GX_Position2f32(x1_2d, 480); GX_TexCoord2f32(u1, v1);
    GX_Position2f32(x0_2d, 480); GX_TexCoord2f32(0,  v1);
  GX_End();

  fp_GX_DrawDone();
  GX_CopyDisp(frameBuffer[fb], GX_TRUE);

  // Overlay menu: CPU text painted into the XFB, so wait for the display copy
  // before touching it. Only pay this extra sync while the menu is up.
  if (InGameMenu_IsOpen())
  {
    fp_GX_DrawDone();
    DrawXfbIngameMenu(frameBuffer[fb]);
  }

  VIDEO_SetNextFramebuffer(frameBuffer[fb]);
  VIDEO_Flush();
  wii_audio_frame();
  // VIDEO_WaitVSync() // Not necessary here (don't block the SH4 thread)

  // Mark these framebuffer contents as shown.  The texture has already been
  // sampled from VRAM above, so stamping the read origin now only affects what
  // the *next* VBlank sees: it will re-present only if the game overwrites the
  // framebuffer (clobbering the marker) before then.
  fb_stamp_present_magic_at(FB_R_SOF1);
}

// ============================
// VBLANK (vblank-driven framebuffer present)
// ============================
//
// Called at the start of every vblank (from SPG.cpp).  devcast presents the
// VRAM framebuffer here whenever no 3D render happened that frame
// (Renderer_if.cpp rend_vblank -> RenderFramebuffer).  We do the same, but
// detect the "needs present" condition via the in-VRAM magic word:
//
//   * If the framebuffer read origin (FB_R_SOF1) still holds FB_PRESENT_MAGIC,
//     the on-screen image is the PVR's last render -> nothing new to show.
//   * If the magic is gone, a non-PVR writer (CPU / 2D blit) has refreshed the
//     framebuffer -> scan it out of VRAM and present it.
void VBlank()
{
  s_toyr_vbl++; // [TOYR] cadence counter (one add per vblank)

  // ASYNC_RENDER(): if the queued frame finished since last vblank, put it on
  // screen now (non-blocking) — without this, a game that stops submitting
  // frames (static menu) would never show its last rendered frame.
  gx_present_if_done();

  // SPLIT_COMPOSE() backstop: a composed frame whose viewports never covered
  // enough of the canvas to trip the coverage test goes out here, so the screen
  // still refreshes whatever shape the game's split is. It waits for a whole
  // vblank with no new pass first — a frame the game is still adding viewports
  // to must not be flipped half-drawn (see s_cmp_vb_passes). Must run before
  // the fb_needs_present() check below, which would otherwise see a framebuffer
  // this frame has not stamped yet and blit stale VRAM over it.
  if (s_cmp_active)
  {
    if (s_cmp_passes == s_cmp_vb_passes)
      split_compose_present();
    else
      s_cmp_vb_passes = s_cmp_passes;
  }

  // VBL_FB_FIX(): read AFTER the compose backstop above, so a composed frame it
  // just flushed counts as this vblank's 3D frame. Cleared every vblank.
  const bool vbl_3d = s_vbl_3d_present;
  s_vbl_3d_present = false;

  if (!FB_R_CTRL.fb_enable)
    return;   // display output disabled

  // VBL_FB_FIX(): a 3D frame went out since the last vblank (or a composed one is
  // still being assembled in the EFB): the VRAM framebuffer holds no 3D picture,
  // blitting it now would replace that frame with a stale image. Re-arm the
  // marker on what is scanned out instead, so only a CPU write from here on
  // asks for a VRAM present -- Flycast: render_called + per-vblank fb watch.
  if ((vbl_3d || s_cmp_active) && VBL_FB_FIX())
  {
    if (g_scene_log_cached && fb_needs_present())
      g_scn_vfb_gated++; // [2D]
    fb_stamp_present_magic_at(FB_R_SOF1);
    s_toyr_gate++;
    return;
  }

  if (!fb_needs_present())
    return;   // on-screen image is still the PVR render; nothing new

  if (ShouldSkipFrame())
    return;

  if(DEBUG_MESSAGE() || LOGO_ARMED()) printf("[PATH] VBlank-FB present: FB_R_SOF1=%08X fb_depth=%d\n",
    FB_R_SOF1, (int)FB_R_CTRL.fb_depth);

  s_toyr_vfb++;
  if (g_scene_log_cached)
    g_scn_vfb++; // [2D]
  PresentFramebuffer();
  s_did_3d_render = false;
  FrameCount++;
}

// ============================
// SCOPE_DEBUG_LOG: per-render-pass dump ([SS] lines)
// ============================
//
// Games that composite several PVR renders per frame (Silent Scope's sniper
// scope: a bit-24 pass plus the display pass) can't be reasoned about from the
// [PATH] one-liners alone — we need to know which pass owns which geometry.
// This walks ONLY the strips submitted since the previous RENDER_START, so each
// dump describes exactly one pass, and prints where every strip lands on screen.
//
// Triggered by the appearance of a bit-24 pass (plus one baseline burst at boot)
// and rate limited in render passes, so it fires on the scope moment and stays
// quiet the rest of the time. A heartbeat line runs unconditionally.
#if SCOPE_DEBUG_LOG
#define SS_BURST        9   // passes per burst — enough for 2-3 whole frames
#define SS_QUIET_PASSES 250 // render passes of quiet between bursts
#define SS_BOOT_PASSES  12  // always dump this many at startup (baseline)
#define SS_HEARTBEAT    300 // proof-of-life line every N passes, always
#define SS_MAX_STRIPS   48
#define SS_MAX_EXTRA    24  // extra tile-clipped strips shown past the cap

// Everything here is counted in RENDER PASSES, not frames. A frame counter is
// the wrong clock for this: a scene that stalls, frame-skips, or never reaches
// the display path stops advancing FrameCount, and the logger would go silent
// exactly where we need it. Passes always tick.
static u32 s_ss_pass_no     = 0; // every StartRender, ever
static u32 s_ss_burst       = 0; // passes logged in the current burst
static u32 s_ss_quiet_until = 0; // pass number the next burst may start at
static u32 s_ss_seen_all    = 0; // passes since the last heartbeat
static u32 s_ss_seen_b24    = 0; //  ... of which had FB_W_SOF1 bit 24 set
// Last bit-24 render target seen, so a later pass sampling it can be spotted:
// that strip is the one compositing the scope/mirror back onto the screen, and
// it is the single most important line in the whole dump.
static u32 s_ss_rtt_addr    = 0;
static u32 s_ss_rtt_end     = 0;
static const VertexList *s_ss_prev_lst = lists;     // cursors at the PREVIOUS
static const Vertex     *s_ss_prev_vtx = vertices;  // RENDER_START — the start
static const PolyParam  *s_ss_prev_mod = listModes; // of this pass's geometry

static void ss_dump_pass()
{
  // DoRender/reset_vtx_state() rewound the buffers since last time: this pass
  // starts at the origin again.
  if (curLST < s_ss_prev_lst)
  {
    s_ss_prev_lst = lists;
    s_ss_prev_vtx = vertices;
    s_ss_prev_mod = listModes;
  }

  const bool b24 = (FB_W_SOF1 & 0x1000000) != 0;
  s_ss_pass_no++;
  s_ss_seen_all++;
  if (b24)
    s_ss_seen_b24++;

  // Heartbeat: unconditional, cheap, and the single most useful line if the
  // dump itself never appears — it proves StartRender is running and says how
  // many of the passes carry bit 24, i.e. whether there is anything to capture.
  if ((s_ss_pass_no % SS_HEARTBEAT) == 0)
  {
    printf("[SS] alive pass=%u frame=%u passes_since=%u bit24_since=%u rtt=%d\n",
           s_ss_pass_no, (u32)FrameCount, s_ss_seen_all, s_ss_seen_b24,
           get_render_to_texture_preset());
    fflush(stdout);
    s_ss_seen_all = 0;
    s_ss_seen_b24 = 0;
  }

  // Burst trigger: finish one already running, otherwise start one at boot (for
  // a baseline) or the moment a bit-24 pass shows up — which is precisely the
  // scope/mirror moment we care about, and never during ordinary play.
  bool want = (s_ss_burst != 0);
  if (!want && s_ss_pass_no >= s_ss_quiet_until)
    want = b24 || (s_ss_pass_no <= SS_BOOT_PASSES);

  if (!want)
  {
    s_ss_prev_lst = curLST;   // keep the cursors tracking while quiet
    s_ss_prev_vtx = curVTX;
    s_ss_prev_mod = curMod;
    return;
  }

  const u32 xclip = FB_X_CLIP.full;
  const u32 yclip = FB_Y_CLIP.full;

  printf("[SS] === pass=%u (burst %u/%d) frame=%u W_SOF1=%08X bit24=%d R_SOF1=%08X\n",
         s_ss_pass_no, s_ss_burst + 1, SS_BURST, (u32)FrameCount,
         (u32)FB_W_SOF1, b24 ? 1 : 0, (u32)FB_R_SOF1);
  printf("[SS]     W_CTRL=%08X pack=%d stride=%u XCLIP=%u..%u YCLIP=%u..%u tclip=%08X\n",
         (u32)FB_W_CTRL, (int)(FB_W_CTRL & 7),
         (u32)((FB_W_LINESTRIDE & 0x1FF) * 8),
         (u32)(xclip & 0x7FF), (u32)((xclip >> 16) & 0x7FF),
         (u32)(yclip & 0x3FF), (u32)((yclip >> 16) & 0x3FF),
         ta_tileclip);

  const VertexList *l   = s_ss_prev_lst;
  const Vertex     *vtx = s_ss_prev_vtx;
  const PolyParam  *mod = s_ss_prev_mod;
  const PolyParam  *cur = (mod > listModes) ? mod - 1 : mod;

  printf("[SS]     strips=%d verts=%d TRat=%d PTat=%d minW=%.5f maxW=%.2f\n",
         (int)(curLST - l), (int)(curVTX - vtx),
         TransLST ? (int)(TransLST - lists) : -1,
         PTLST    ? (int)(PTLST    - lists) : -1,
         vtx_min_Z, vtx_max_Z);

  // Remember this pass's RTT target so a LATER pass sampling it can be flagged.
  if (b24)
  {
    u32 rw = ((xclip >> 16) & 0x7FF) + 1 - (xclip & 0x7FF);
    u32 rh = ((yclip >> 16) & 0x3FF) + 1 - (yclip & 0x3FF);
    u32 st = (FB_W_LINESTRIDE & 0x1FF) * 8;
    if (st == 0) st = rw * 2;
    s_ss_rtt_addr = FB_W_SOF1 & VRAM_MASK & ~3u;
    s_ss_rtt_end  = s_ss_rtt_addr + st * rh;
  }

  u32 lt_count[8];
  for (int i = 0; i < 8; i++) lt_count[i] = 0;
  u32 tcmode_count[4] = { 0, 0, 0, 0 };
  u32 rtt_sampler_count = 0;
  u32 extra_printed = 0; // tile-clipped strips shown past the head cap

  int idx = 0;
  for (; l != curLST; l++, idx++)
  {
    s32 c = l->count;
    if (c < 0)
      cur = mod++;
    c &= 0x7FFF;

    const u32 tex_addr = (u32)((cur->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
    const u32 tc_word  = listTileClip[cur - listModes];
    lt_count[cur->pcw.ListType & 7]++;
    tcmode_count[(tc_word >> 30) & 3]++;

    // Is this strip sampling the last bit-24 render target? That strip is the
    // one compositing the scope/mirror back onto the screen, so it is printed
    // whatever its index — it is the whole point of the capture. Same for any
    // strip carrying a real user tile clip (that is how a game confines a
    // picture-in-picture), which the head cap was hiding.
    const bool samples_rtt = cur->pcw.Texture && s_ss_rtt_end &&
                             tex_addr >= s_ss_rtt_addr && tex_addr < s_ss_rtt_end;
    if (samples_rtt)
      rtt_sampler_count++;

    // Tile-clipped strips can be hundreds per pass; a handful shows where the
    // window is and the summary counts the rest. RTT samplers are never capped.
    bool show_clip = ((tc_word >> 30) & 3) != 0 && extra_printed < SS_MAX_EXTRA;
    if (show_clip)
      extra_printed++;

    if (idx < SS_MAX_STRIPS || samples_rtt || show_clip)
    {
      // Screen bbox: x,y are W-prescaled (screen x = x/W), same math the
      // [HOKUTO_STAGE] dump uses. W is the raw view depth (larger = farther).
      float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
      float minw = 1e30f, maxw = -1e30f;
      for (s32 i = 0; i < c; i++)
      {
        const float z  = vtx[i].z;
        const float iw = (z != 0.0f) ? 1.0f / z : 0.0f;
        const float sx = vtx[i].x * iw, sy = vtx[i].y * iw;
        if (sx < minx) minx = sx;
        if (sx > maxx) maxx = sx;
        if (sy < miny) miny = sy;
        if (sy > maxy) maxy = sy;
        if (z  < minw) minw = z;
        if (z  > maxw) maxw = z;
      }
      const char *cls = (PTLST    && l >= PTLST)    ? "PT"
                      : (TransLST && l >= TransLST) ? "TR" : "OP";
      printf("[SS] %s#%03d %s lt=%d cnt=%2d tex=%d addr=%06X fmt=%d scan=%d st=%d %dx%d "
             "src=%d dst=%d zw=%d dm=%d cull=%d uc=%d x=%.0f..%.0f y=%.0f..%.0f "
             "W=%.5f..%.2f tc=%08X\n",
             samples_rtt ? "**RTT** " : " ",
             idx, cls, (int)cur->pcw.ListType, (int)c, (int)cur->pcw.Texture,
             tex_addr,
             (int)cur->tcw.NO_PAL.PixelFmt, (int)cur->tcw.NO_PAL.ScanOrder,
             (int)cur->tcw.NO_PAL.StrideSel,
             8 << cur->tsp.TexU, 8 << cur->tsp.TexV,
             (int)cur->tsp.SrcInstr, (int)cur->tsp.DstInstr,
             (int)cur->isp.ZWriteDis, (int)cur->isp.DepthMode, (int)cur->isp.CullMode,
             (int)cur->pcw.User_Clip,
             minx, maxx, miny, maxy, minw, maxw,
             tc_word);
    }
    vtx += c;
  }
  if (idx > SS_MAX_STRIPS)
    printf("[SS]  ... %d strips past the head cap (only RTT samplers and "
           "tile-clipped strips among them were listed)\n", idx - SS_MAX_STRIPS);
  printf("[SS]     SUMMARY lt: OP=%u TR=%u PT=%u other=%u | tileclip: off=%u m1=%u "
         "INSIDE=%u OUTSIDE=%u | sampling RTT %06X: %u strips\n",
         lt_count[0], lt_count[2], lt_count[3],
         lt_count[1] + lt_count[4] + lt_count[5] + lt_count[6] + lt_count[7],
         tcmode_count[0], tcmode_count[1], tcmode_count[2], tcmode_count[3],
         s_ss_rtt_addr, rtt_sampler_count);

  s_ss_prev_lst = curLST;
  s_ss_prev_vtx = curVTX;
  s_ss_prev_mod = curMod;

  // stdout is a FILE on the SD card (InitRenderer freopens it to /ndclog.txt),
  // so it is fully buffered — without this, everything logged since the last
  // block boundary is lost if the console is powered off instead of exited
  // cleanly, which is exactly how you leave a stuck scene.
  fflush(stdout);

  if (++s_ss_burst >= SS_BURST)
  {
    s_ss_burst = 0;
    s_ss_quiet_until = s_ss_pass_no + SS_QUIET_PASSES;
  }
}
#endif // SCOPE_DEBUG_LOG

// ============================
// START RENDERING
// ============================

// ─────────────────────────────────────────────────────────────────────────────
// LOGO_DEBUG_LOG: per-render-pass dump ([LOGO] lines)
// See the big comment next to the #define at the top of this file for what
// each line is for. Everything below compiles to nothing when the gate is 0.
// ─────────────────────────────────────────────────────────────────────────────
#if LOGO_DEBUG_LOG

static u32 s_logo_pass_no = 0; // every StartRender, ever
static u32 s_logo_seen    = 0; // passes since the last heartbeat
// Cursors at the PREVIOUS StartRender: everything submitted since then is
// exactly this pass's geometry (the same bookkeeping ss_dump_pass uses).
static const VertexList *s_logo_prev_lst = lists;
static const Vertex     *s_logo_prev_vtx = vertices;
static const PolyParam  *s_logo_prev_mod = listModes;
// Texture addresses already thumbnailed in the current pass, so a scene that
// draws one atlas across twenty strips still costs one dump.
static u32 s_logo_tex_done[LOGO_MAX_TEX];
static u32 s_logo_tex_n = 0;

// Does this parameter reference the texture being hunted? A PVR viewer may
// report either the TCW's raw TexAddr field (8-byte units) or the byte address
// it expands to, and guessing wrong turns the trigger into a silent no-op --
// which is indistinguishable from "the texture was never drawn". Accept both
// readings rather than make the capture depend on that guess.
static INLINE bool logo_is_hunted_tex(const PolyParam *pp)
{
#if LOGO_TRIGGER_TEX || LOGO_TRIGGER_TEX2
  const u32 byte_addr = (u32)((pp->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
  // Both slots folded at compile time: an unused one is literally 0 == 0, so
  // guard each on its own constant rather than on the pair.
#if LOGO_TRIGGER_TEX
  if (byte_addr == ((u32)LOGO_TRIGGER_TEX & VRAM_MASK)
   || byte_addr == (((u32)LOGO_TRIGGER_TEX << 3) & VRAM_MASK))
    return true;
#endif
#if LOGO_TRIGGER_TEX2
  if (byte_addr == ((u32)LOGO_TRIGGER_TEX2 & VRAM_MASK)
   || byte_addr == (((u32)LOGO_TRIGGER_TEX2 << 3) & VRAM_MASK))
    return true;
#endif
  return false;
#else
  (void)pp;
  return false;
#endif
}

// Hunted by texture address OR by TSP word. Kept separate from
// logo_is_hunted_tex() because the pass-level thumbnail bookkeeping is keyed
// on the texture and only wants the address half.
static INLINE bool logo_is_hunted(const PolyParam *pp)
{
  if (logo_is_hunted_tex(pp)) return true;
#if LOGO_TRIGGER_TSP || LOGO_TRIGGER_TSP2
  const u32 t = (u32)pp->tsp.full & (u32)LOGO_TRIGGER_TSP_MASK;
#if LOGO_TRIGGER_TSP
  if (t == ((u32)LOGO_TRIGGER_TSP & (u32)LOGO_TRIGGER_TSP_MASK)) return true;
#endif
#if LOGO_TRIGGER_TSP2
  if (t == ((u32)LOGO_TRIGGER_TSP2 & (u32)LOGO_TRIGGER_TSP_MASK)) return true;
#endif
#endif
#if LOGO_TRIGGER_FIELDS & 1
  // Additive (SrcAlpha/One) AND ignoring the texture alpha.
  if (pp->tsp.IgnoreTexA && pp->tsp.SrcInstr == 4 && pp->tsp.DstInstr == 1)
    return true;
#endif
#if LOGO_TRIGGER_FIELDS & 2
  // 256x256 ARGB1555 VQ with IgnoreTexA. TexU/TexV 5 = 8 << 5 = 256.
  if (pp->tsp.IgnoreTexA && pp->tcw.NO_PAL.VQ_Comp
      && pp->tcw.NO_PAL.PixelFmt == 0
      && pp->tsp.TexU == 5 && pp->tsp.TexV == 5)
    return true;
#endif
  return false;
}

// Worth a line in the census even when it sits in the opaque range: anything
// that ignores its texture alpha, blends additively, or is a VQ ARGB1555
// surface. Keeps the table about translucency instead of about scenery.
static INLINE bool logo_is_interesting(const PolyParam *m)
{
  if (!m->pcw.Texture) return false;
  return m->tsp.IgnoreTexA
      || (m->tsp.SrcInstr == 4 && m->tsp.DstInstr == 1)
      || (m->tcw.NO_PAL.VQ_Comp && m->tcw.NO_PAL.PixelFmt == 0);
}

// The last texture handed to GX_TEXMAP0, recorded at the bind itself so the
// draw dump does not have to guess which slot a strip ended up on.
static struct
{
  const u16 *pixels;   // K0 (cached) pointer to the DECODED data
  u32 fmt;             // GX_TF_*
  u32 w, h;
  u32 src_addr;        // the DC texture address it was decoded from
  int hit;             // 1 = served from cache, 0 = decoded on this bind
  int valid;
} s_logo_bind;

static void logo_note_texbind(const PolyParam *mod, GXTexObj *obj, int cache_hit)
{
  // GX_GetTexObjData returns a PHYSICAL address (val[3] << 5); the same
  // MEM_PHYSICAL_TO_K0 round-trip yuv_tev_bind_uv() uses gets a readable
  // pointer back.
  s_logo_bind.pixels   = (const u16 *)MEM_PHYSICAL_TO_K0(GX_GetTexObjData(obj));
  s_logo_bind.fmt      = (u32)GX_GetTexObjFmt(obj);
  s_logo_bind.w        = (u32)GX_GetTexObjWidth(obj);
  s_logo_bind.h        = (u32)GX_GetTexObjHeight(obj);
  s_logo_bind.src_addr = (u32)((mod->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
  s_logo_bind.hit      = cache_hit;
  s_logo_bind.valid    = 1;
}

// The decoded texture as the TX unit reads it: GX 4x4 block layout, in the GX
// format the decoder chose. Same ASCII ramp and the same census as
// logo_dump_texture() so the two can be read side by side -- if the source
// dump shows a picture and this one does not, the bug is in the decode or the
// cache, and if both show it then nothing is wrong with the texture at all
// and the answer is in the draw state on the line above.
//   space = alpha 0 texel, '.' = opaque black ... '@' = opaque white.
static void logo_dump_decoded(const char *what)
{
  if (!s_logo_bind.valid || !s_logo_bind.pixels)
  {
    printf("[LOGO]   decoded: no bind recorded for this strip\n");
    return;
  }
  const u32 fmt = s_logo_bind.fmt;
  const u32 w   = s_logo_bind.w;
  const u32 h   = s_logo_bind.h;
  printf("[LOGO]   decoded %s: gxfmt=%u(%s) %ux%u data=%08X src=%06X cache=%s\n",
         what, (unsigned)fmt,
         fmt == GX_TF_RGB5A3 ? "RGB5A3" : fmt == GX_TF_RGB565 ? "RGB565"
              : fmt == GX_TF_CMPR ? "CMPR" : fmt == GX_TF_CI8 ? "CI8"
              : fmt == GX_TF_CI4 ? "CI4" : fmt == GX_TF_RGBA8 ? "RGBA8" : "?",
         (unsigned)w, (unsigned)h, (u32)(unat)s_logo_bind.pixels,
         s_logo_bind.src_addr, s_logo_bind.hit ? "HIT" : "decoded now");

  if ((fmt != GX_TF_RGB5A3 && fmt != GX_TF_RGB565) || w < 4 || h < 4)
  {
    printf("[LOGO]   (only RGB5A3/RGB565 are sampled here - grid skipped)\n");
    return;
  }

  static const char ramp[10] = ".:-=+*#%@";
  char line[LOGO_TEX_COLS + 1];
  u32 n_clear = 0, n_opaque = 0;
  int lmin = 255, lmax = 0;
  u16 hist_val[8];
  u32 hist_cnt[8];
  u32 hist_n = 0, hist_other = 0;

  for (u32 ty = 0; ty < LOGO_TEX_ROWS; ty++)
  {
    for (u32 tx = 0; tx < LOGO_TEX_COLS; tx++)
    {
      u32 x = (u32)(((float)tx + 0.5f) / (float)LOGO_TEX_COLS * (float)w);
      u32 y = (u32)(((float)ty + 0.5f) / (float)LOGO_TEX_ROWS * (float)h);
      if (x >= w) x = w - 1;
      if (y >= h) y = h - 1;
      const u16 d = s_logo_bind.pixels[GX_TexOffs(x, y, w)];

      u32 hk = 0;
      for (; hk < hist_n; hk++)
        if (hist_val[hk] == d) { hist_cnt[hk]++; break; }
      if (hk == hist_n)
      {
        if (hist_n < 8) { hist_val[hist_n] = d; hist_cnt[hist_n] = 1; hist_n++; }
        else hist_other++;
      }

      int a, r, g, b;
      if (fmt == GX_TF_RGB565)
      {
        a = 255;
        r = (((d >> 11) & 31) * 255) / 31;
        g = (((d >>  5) & 63) * 255) / 63;
        b = ((  d       & 31) * 255) / 31;
      }
      else if (d & 0x8000)          // RGB5A3, opaque half: 1 RRRRR GGGGG BBBBB
      {
        a = 255;
        r = (((d >> 10) & 31) * 255) / 31;
        g = (((d >>  5) & 31) * 255) / 31;
        b = ((  d       & 31) * 255) / 31;
      }
      else                          // RGB5A3, blended half: 0 AAA RRRR GGGG BBBB
      {
        a = (((d >> 12) &  7) * 255) / 7;
        r = (((d >>  8) & 15) * 255) / 15;
        g = (((d >>  4) & 15) * 255) / 15;
        b = ((  d       & 15) * 255) / 15;
      }
      const int lum = (r * 77 + g * 151 + b * 28) >> 8;
      if (lum < lmin) lmin = lum;
      if (lum > lmax) lmax = lum;
      if (a == 0) { n_clear++;  line[tx] = ' '; }
      else        { n_opaque++; line[tx] = ramp[(lum * 8) / 255]; }
    }
    line[LOGO_TEX_COLS] = 0;
    printf("[LOGO]   [%s]\n", line);
  }

  printf("[LOGO]   decoded %u texels: alpha0=%u alpha>0=%u luma=%d..%d\n",
         (unsigned)(LOGO_TEX_COLS * LOGO_TEX_ROWS), n_clear, n_opaque, lmin, lmax);
  printf("[LOGO]   decoded values (raw -> A R G B):");
  for (u32 hk = 0; hk < hist_n; hk++)
  {
    const u16 d = hist_val[hk];
    int a, r, g, b;
    if (fmt == GX_TF_RGB565)   { a = 255; r = (d >> 11) & 31; g = (d >> 5) & 63; b = d & 31; }
    else if (d & 0x8000)       { a = 7;   r = (d >> 10) & 31; g = (d >> 5) & 31; b = d & 31; }
    else                       { a = (d >> 12) & 7; r = (d >> 8) & 15; g = (d >> 4) & 15; b = d & 15; }
    printf(" %04X=%u(%d,%d,%d,%d)", d, hist_cnt[hk], a, r, g, b);
  }
  if (hist_other)
    printf(" +%u more", hist_other);
  printf("\n");
}

// One source texel -> 8-bit ARGB. Mirrors the real converters (ABGR1555 /
// ABGR0565 / ABGR4444 near the top of this file) so the thumbnail shows what
// the decoder sees rather than offering a second opinion.
static void logo_texel_argb(u32 fmt, u16 s, int *a, int *r, int *g, int *b)
{
  switch (fmt)
  {
  case 0: // ARGB1555 - one bit of alpha
    *a = (s & 0x8000) ? 255 : 0;
    *r = (((s >> 10) & 31) * 255) / 31;
    *g = (((s >>  5) & 31) * 255) / 31;
    *b = ((  s       & 31) * 255) / 31;
    break;
  case 1: // RGB565 - no alpha channel at all, always opaque
    *a = 255;
    *r = (((s >> 11) & 31) * 255) / 31;
    *g = (((s >>  5) & 63) * 255) / 63;
    *b = ((  s       & 31) * 255) / 31;
    break;
  case 2: // ARGB4444
    *a = (((s >> 12) & 15) * 255) / 15;
    *r = (((s >>  8) & 15) * 255) / 15;
    *g = (((s >>  4) & 15) * 255) / 15;
    *b = ((  s       & 15) * 255) / 15;
    break;
  default: // YUV422 / bump / anything else: the luma byte only. Not colour-
           // exact, but enough to tell "there is a shape in here" from
           // "this block is uniform".
    *a = 255;
    *r = *g = *b = (s >> 8) & 255;
    break;
  }
}

// Print a window of a strip's SOURCE texture as ASCII, read out of emulated
// VRAM. (u0,u1,v0,v1) selects the region: 0,1,0,1 for the whole texture, or the
// strip's own UV rectangle to see exactly the texels that reach the screen --
// which is the only view that means anything for a quad sampling an 8x8 corner
// of a 256x256 atlas.
//   space = transparent texel, '.' = opaque black ... '@' = opaque white.
// A correct SEGA logo is mostly blank with a few bright letters standing out.
// A block that comes back all '@' is a genuinely white texture and explains a
// white screen by itself; all-blank means the polygon has nothing to draw and
// the white must be coming from the background or the blend state instead.
//
// This walks the raw DC data with the same rules texture_TW / texture_VQ /
// Plannar use (Morton twiddle, mip base offset, host_ptr_xor for the DC
// little-endian u16s sitting in big-endian Wii RAM), and deliberately does NOT
// consult the texture cache: it says what the GAME wrote, so a wrong picture
// on screen can be blamed on -- or cleared of -- the decode/cache path.
static void logo_dump_texture(const PolyParam *pp, float u0, float u1,
                              float v0, float v1, const char *what)
{
  const u32  fmt  = pp->tcw.NO_PAL.PixelFmt;
  const bool pal  = (fmt == 5 || fmt == 6);
  const bool isvq = pp->tcw.NO_PAL.VQ_Comp != 0;
  const bool mip  = pp->tcw.NO_PAL.MipMapped != 0;
  // StrideSel / ScanOrder only exist on a non-palettised TCW; those bits are
  // PalSelect otherwise, and reading them there would be nonsense.
  const bool scan = !pal && pp->tcw.NO_PAL.ScanOrder != 0; // 1 = linear/planar
  const bool strd = !pal && pp->tcw.NO_PAL.StrideSel != 0;

  const u32 base = (u32)((pp->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
  u32 w = 8u << pp->tsp.TexU;
  u32 h = 8u << pp->tsp.TexV;
  if (mip) h = w;            // mipmapped DC textures are always square
  // Stride-selected surfaces decoded 512 px wide - but only under the modes
  // where norm_text() still rewrites w. Under STRIDE_TEXCTL() the decode width
  // IS the declared width and the stride moves to the source pitch, so report
  // that instead or the dump describes a texture the decoder never produced.
  u32 pitch = w;
  if (scan && strd)
  {
    if (STRIDE_TEXCTL()) pitch = stride_src_pitch(pp, w, h, base);
    else                 pitch = w = 512;
  }

  // FAST/NORMAL/QUALITY stamp 0xDEADBEEF over the first u32 of the source once
  // they have decoded a texture, so seeing it here is not corruption -- it is
  // proof the cache has already been through this address. The first two
  // texels of the thumbnail are that sentinel, not picture data.
  const u32 sentinel = *(u32 *)&params.vram[base & (VRAM_MASK & ~3u)];

  printf("[LOGO]   tex %06X %ux%u fmt=%u(%s) vq=%d scan=%d stride=%d mip=%d "
         "pitch=%u filt=%u clampUV=%u%u flipUV=%u%u mipD=%u palsel=%u first_u32=%08X%s"
         " | window %s: u=%.3f..%.3f v=%.3f..%.3f = texels x %.0f..%.0f y %.0f..%.0f\n",
         base, w, h, (unsigned)fmt,
         fmt == 0 ? "ARGB1555" : fmt == 1 ? "RGB565" : fmt == 2 ? "ARGB4444"
                  : fmt == 3 ? "YUV422" : fmt == 4 ? "BUMP"
                  : fmt == 5 ? "PAL4" : fmt == 6 ? "PAL8" : "?",
         (int)isvq, (int)scan, (int)strd, (int)mip, (unsigned)pitch,
         (unsigned)pp->tsp.FilterMode,
         (unsigned)pp->tsp.ClampU, (unsigned)pp->tsp.ClampV,
         (unsigned)pp->tsp.FlipU,  (unsigned)pp->tsp.FlipV,
         (unsigned)pp->tsp.MipMapD,
         pal ? (unsigned)pp->tcw.PAL.PalSelect : 0u,
         sentinel,
         sentinel == 0xDEADBEEF ? " (DEADBEEF = cache sentinel, already decoded)" : "",
         what, u0, u1, v0, v1,
         u0 * w, u1 * w, v0 * h, v1 * h);

  if (pal)
  {
    // A palettised texture is meaningless without its TLUT, and the mip base
    // offset differs per bit depth. Say so instead of printing a lie; the
    // logo polygon this probe was written for is not palettised anyway.
    printf("[LOGO]   (palettised source - thumbnail skipped, needs the TLUT)\n");
    return;
  }

  // Where the full-size level starts. TCW points at the 1x1 mip, levels are
  // packed small->large, and for VQ the codebook stays at the base while only
  // the index map moves -- exactly what twidle_tex() does.
  u32 data_base = base;
  const u32 cb_base = base; // VQ codebook, never moved by the mip offset
  if (isvq)
    data_base = base + (mip ? VQMipPoint[pp->tsp.TexU + 3] : 2048u);
  else if (mip)
    data_base = base + OtherMipPoint[pp->tsp.TexU + 3] * 2u;

  static const char ramp[10] = ".:-=+*#%@";
  char line[LOGO_TEX_COLS + 1];
  u32 n_clear = 0, n_opaque = 0, n_white = 0;
  int lmin = 255, lmax = 0;
  // Distinct source values in the window. A quad that paints one flat colour
  // shows up as a single entry covering every sample, which is the whole
  // question for a full-screen fill.
  u16 hist_val[8];
  u32 hist_cnt[8];
  u32 hist_n = 0, hist_other = 0;

  for (u32 ty = 0; ty < LOGO_TEX_ROWS; ty++)
  {
    for (u32 tx = 0; tx < LOGO_TEX_COLS; tx++)
    {
      // Sample texel centres across the window, clamped inside the texture so
      // a rect ending exactly at 1.0 does not read the row past the last one.
      float fx = (u0 + (u1 - u0) * ((float)tx + 0.5f) / (float)LOGO_TEX_COLS) * (float)w;
      float fy = (v0 + (v1 - v0) * ((float)ty + 0.5f) / (float)LOGO_TEX_ROWS) * (float)h;
      if (fx < 0.0f) fx = 0.0f;
      if (fy < 0.0f) fy = 0.0f;
      u32 x = (u32)fx, y = (u32)fy;
      if (x >= w) x = w - 1;
      if (y >= h) y = h - 1;
      u16 s;
      if (isvq)
      {
        // 2x2 block index, then the block's four codebook words in the same
        // (0,0) (0,1) (1,0) (1,1) order texture_VQ unpacks them.
        const u32 bi   = twop(x & ~1u, y & ~1u, w, h) / 4u;
        const u8  idx  = *host_ptr_xor(&params.vram[(data_base + bi) & VRAM_MASK]);
        const u32 wsel = (x & 1u) * 2u + (y & 1u);
        s = *host_ptr_xor((u16 *)&params.vram[(cb_base + idx * 8u + wsel * 2u) & (VRAM_MASK & ~1u)]);
      }
      else
      {
        const u32 off = scan ? (y * w + x) * 2u : twop(x, y, w, h) * 2u;
        s = *host_ptr_xor((u16 *)&params.vram[(data_base + off) & (VRAM_MASK & ~1u)]);
      }

      u32 hk = 0;
      for (; hk < hist_n; hk++)
        if (hist_val[hk] == s) { hist_cnt[hk]++; break; }
      if (hk == hist_n)
      {
        if (hist_n < 8) { hist_val[hist_n] = s; hist_cnt[hist_n] = 1; hist_n++; }
        else hist_other++;
      }

      int a, r, g, b;
      logo_texel_argb(fmt, s, &a, &r, &g, &b);
      const int lum = (r * 77 + g * 151 + b * 28) >> 8;
      if (lum < lmin) lmin = lum;
      if (lum > lmax) lmax = lum;
      if (a == 0)
      {
        n_clear++;
        line[tx] = ' ';
      }
      else
      {
        n_opaque++;
        if (r > 240 && g > 240 && b > 240) n_white++;
        line[tx] = ramp[(lum * 8) / 255];
      }
    }
    line[LOGO_TEX_COLS] = 0;
    printf("[LOGO]   |%s|\n", line);
  }

  printf("[LOGO]   sampled %u texels: clear=%u opaque=%u pure_white=%u luma=%d..%d\n",
         (unsigned)(LOGO_TEX_COLS * LOGO_TEX_ROWS), n_clear, n_opaque, n_white, lmin, lmax);
  printf("[LOGO]   colours in window (raw -> A R G B):");
  for (u32 hk = 0; hk < hist_n; hk++)
  {
    int ha, hr, hg, hb;
    logo_texel_argb(fmt, hist_val[hk], &ha, &hr, &hg, &hb);
    printf(" %04X=%u(%d,%d,%d,%d)", hist_val[hk], hist_cnt[hk], ha, hr, hg, hb);
  }
  if (hist_other)
    printf(" +%u more", hist_other);
  printf("\n");

  // First eight source u16s verbatim. If the thumbnail looks wrong these say
  // whether the bytes are plausible picture data, all-zero, all-FFFF (white),
  // or byte-swapped.
  printf("[LOGO]   raw u16 @%06X:", data_base);
  for (u32 i = 0; i < 8; i++)
    printf(" %04X", *host_ptr_xor((u16 *)&params.vram[(data_base + i * 2u) & (VRAM_MASK & ~1u)]));
  printf("\n");
}

#if LOGO_CENSUS_EVERY
static u32 s_logo_census_n = 0;

// Inventory of this pass: how many strips landed in each list, and the
// distinct (TSP, TCW) materials among the translucent/punch-through ones plus
// any "interesting" opaque one. Runs on quiet passes too, so a session that
// never trips the signature still says what was on screen.
//
// Walks VertexLists rather than PolyParams so it can report the class our
// renderer actually gave each strip (which list range it landed in) NEXT TO
// the PCW's own ListType. The first Headhunter capture had those two
// disagreeing, and a census that printed only one of them would have hidden
// it.
static void logo_census()
{
  if (s_logo_census_n >= LOGO_CENSUS_MAX) return;
  s_logo_census_n++;

  const VertexList *l   = s_logo_prev_lst;
  const PolyParam  *mod = s_logo_prev_mod;
  const PolyParam  *cur = (mod > listModes) ? mod - 1 : mod;

  u32 cls_n[3] = { 0, 0, 0 };          // OP, TR, PT by list range
  u32 lt_n[8]  = { 0, 0, 0, 0, 0, 0, 0, 0 }; // by pcw.ListType
  u32 n_tex = 0, n_ignA = 0, n_add = 0, n_vq1555 = 0, n_strips = 0;

  u32 k_tsp[LOGO_CENSUS_SLOTS], k_tcw[LOGO_CENSUS_SLOTS], k_cnt[LOGO_CENSUS_SLOTS];
  u8  k_cls[LOGO_CENSUS_SLOTS];
  u32 k_n = 0, k_over = 0;

  for (; l != curLST; l++)
  {
    s32 c = l->count;
    if (c < 0)
      cur = mod++;
    n_strips++;

    const int cls = (PTLST    && l >= PTLST)    ? 2
                  : (TransLST && l >= TransLST) ? 1 : 0;
    cls_n[cls]++;
    lt_n[cur->pcw.ListType & 7]++;
    if (!cur->pcw.Texture) continue;
    n_tex++;
    if (cur->tsp.IgnoreTexA) n_ignA++;
    if (cur->tsp.SrcInstr == 4 && cur->tsp.DstInstr == 1) n_add++;
    if (cur->tcw.NO_PAL.VQ_Comp && cur->tcw.NO_PAL.PixelFmt == 0
        && cur->tsp.TexU == 5 && cur->tsp.TexV == 5) n_vq1555++;

    if (cls == 0 && !logo_is_interesting(cur)) continue;

    u32 i = 0;
    for (; i < k_n; i++)
      if (k_tsp[i] == (u32)cur->tsp.full && k_tcw[i] == (u32)cur->tcw.full)
      { k_cnt[i]++; break; }
    if (i == k_n)
    {
      if (k_n < LOGO_CENSUS_SLOTS)
      {
        k_tsp[k_n] = (u32)cur->tsp.full;
        k_tcw[k_n] = (u32)cur->tcw.full;
        k_cnt[k_n] = 1;
        k_cls[k_n] = (u8)cls;
        k_n++;
      }
      else k_over++;
    }
  }

  printf("[LOGO] census #%u pass=%u frame=%u strips=%u | range OP=%u TR=%u PT=%u "
         "| pcw.lt 0=%u 1=%u 2=%u 3=%u 4=%u other=%u\n",
         s_logo_census_n, s_logo_pass_no, (u32)FrameCount, n_strips,
         cls_n[0], cls_n[1], cls_n[2],
         lt_n[0], lt_n[1], lt_n[2], lt_n[3], lt_n[4],
         lt_n[5] + lt_n[6] + lt_n[7]);
  printf("[LOGO] census   textured=%u ignoreTexA=%u additive(src4/dst1)=%u "
         "vq_argb1555_256=%u\n", n_tex, n_ignA, n_add, n_vq1555);

  static const char *clsname[3] = { "OP", "TR", "PT" };
  for (u32 i = 0; i < k_n; i++)
  {
    TSP t; t.full = k_tsp[i];   // through the union, not a pointer cast
    TCW w; w.full = k_tcw[i];
    printf("[LOGO] census   [%02u] %s n=%-3u tsp=%08X tcw=%08X | ignA=%u shad=%u "
           "useA=%u src=%u dst=%u filt=%u | fmt=%u vq=%u scan=%u mip=%u %ux%u "
           "addr=%06X\n",
           i, clsname[k_cls[i]], k_cnt[i], k_tsp[i], k_tcw[i],
           (unsigned)t.IgnoreTexA, (unsigned)t.ShadInstr, (unsigned)t.UseAlpha,
           (unsigned)t.SrcInstr, (unsigned)t.DstInstr, (unsigned)t.FilterMode,
           (unsigned)w.NO_PAL.PixelFmt, (unsigned)w.NO_PAL.VQ_Comp,
           (unsigned)w.NO_PAL.ScanOrder, (unsigned)w.NO_PAL.MipMapped,
           8u << t.TexU, 8u << t.TexV,
           (u32)((w.NO_PAL.TexAddr << 3) & VRAM_MASK));
  }
  if (k_over)
    printf("[LOGO] census   ... +%u more distinct materials past the %u slots\n",
           k_over, (unsigned)LOGO_CENSUS_SLOTS);
  if (s_logo_census_n == LOGO_CENSUS_MAX)
    printf("[LOGO] census   budget spent (%u) - no more censuses\n",
           (unsigned)LOGO_CENSUS_MAX);
  fflush(stdout);
}
#endif // LOGO_CENSUS_EVERY

// One dumped render pass: header, then every strip submitted since the
// previous StartRender, then a thumbnail for the first few distinct textures.
static void logo_dump_pass()
{
  // DoRender/reset_vtx_state() rewound the buffers since last time, so this
  // pass starts from the origin again. Keyed off the rewind COUNTER, not off
  // "curLST moved backwards": a scene that submits the same strip count every
  // frame (this one submits exactly 2) leaves the cursor at the same address
  // pass after pass, and the old test read that as an empty pass.
  static u32 s_logo_seen_seq = 0;
  if (g_vtx_reset_seq != s_logo_seen_seq)
  {
    s_logo_seen_seq = g_vtx_reset_seq;
    s_logo_prev_lst = lists;
    s_logo_prev_vtx = vertices;
    s_logo_prev_mod = listModes;
  }

  s_logo_pass_no++;
  s_logo_seen++;

  // Heartbeat: unconditional and cheap. If the dumps themselves never appear,
  // this line still proves StartRender is running and says how far in we are,
  // which distinguishes "the screen never renders" from "the probe is off".
  if ((s_logo_pass_no % LOGO_HEARTBEAT) == 0)
  {
    printf("[LOGO] alive pass=%u frame=%u since=%u\n",
           s_logo_pass_no, (u32)FrameCount, s_logo_seen);
    fflush(stdout);
    s_logo_seen = 0;
  }

#if LOGO_CENSUS_EVERY
  if ((s_logo_pass_no % LOGO_CENSUS_EVERY) == 0)
    logo_census();
#endif

  // Signature trigger: does this pass reference the texture being hunted? One
  // walk over the pass's parameter headers (a few dozen, not the vertices), so
  // it is cheap enough to run on every pass including the quiet ones.
  bool want_sig = false;
#if LOGO_TRIGGER_TEX || LOGO_TRIGGER_TEX2 || LOGO_TRIGGER_TSP || LOGO_TRIGGER_TSP2 || LOGO_TRIGGER_FIELDS
  // '<' not '!=': a walk that starts past its end would run through the whole
  // 8K param array.
#if LOGO_SIG_FIRST_PASS
  if (s_logo_sig_used < LOGO_SIG_MAX && s_logo_pass_no >= LOGO_SIG_FIRST_PASS)
#else
  if (s_logo_sig_used < LOGO_SIG_MAX)  // LOGO_SIG_FIRST_PASS == 0: no delay
#endif
  {
    for (const PolyParam *m = s_logo_prev_mod; m < curMod; m++)
      if (m->pcw.Texture && logo_is_hunted(m))
      {
        want_sig = true;
        break;
      }
    // Spend the budget on passes that actually fired, not on passes that
    // merely looked: a surface that stays on screen would otherwise dump
    // every frame for as long as it is visible.
    if (want_sig && ++s_logo_sig_used >= LOGO_SIG_MAX)
      printf("[LOGO] signature budget spent (%u passes) - no more sig dumps\n",
             (unsigned)LOGO_SIG_MAX);
  }
#endif

  // Dump every pass at boot, then sample one in LOGO_EVERY until the window
  // closes -- enough to land several times on any boot logo, and quiet after.
  // The signature trigger overrides all of it, including the closed window.
  s_logo_dump_now = want_sig
                 || (s_logo_pass_no <= LOGO_HEAD_PASSES)
                 || (s_logo_pass_no <= LOGO_LAST_PASS
                     && (s_logo_pass_no % LOGO_EVERY) == 0);
  if (!s_logo_dump_now)
  {
    s_logo_prev_lst = curLST;  // keep the cursors tracking while quiet
    s_logo_prev_vtx = curVTX;
    s_logo_prev_mod = curMod;
    return;
  }

  s_logo_tex_n  = 0;
  s_logo_draw_n = 0;
  s_logo_dec_n  = 0;

  const u32 xclip = FB_X_CLIP.full;
  const u32 yclip = FB_Y_CLIP.full;

  printf("[LOGO] === pass=%u frame=%u sig=%d W_SOF1=%08X bit24=%d R_SOF1=%08X "
         "R_CTRL(en=%d depth=%d) W_CTRL=%08X pack=%d stride=%u\n",
         s_logo_pass_no, (u32)FrameCount, (int)want_sig, (u32)FB_W_SOF1,
         (FB_W_SOF1 & 0x1000000) ? 1 : 0, (u32)FB_R_SOF1,
         (int)FB_R_CTRL.fb_enable, (int)FB_R_CTRL.fb_depth,
         (u32)FB_W_CTRL, (int)(FB_W_CTRL & 7),
         (u32)((FB_W_LINESTRIDE & 0x1FF) * 8));
  printf("[LOGO]     XCLIP=%u..%u YCLIP=%u..%u tclip=%08X BORDER_COL=%08X "
         "BACKGND_T=%08X BACKGND_D=%08X ISP_FEED_CFG=%08X (presort bit0=%d)\n",
         (u32)(xclip & 0x7FF), (u32)((xclip >> 16) & 0x7FF),
         (u32)(yclip & 0x3FF), (u32)((yclip >> 16) & 0x3FF),
         ta_tileclip, (u32)VO_BORDER_COL,
         (u32)ISP_BACKGND_T, (u32)ISP_BACKGND_D,
         (u32)ISP_FEED_CFG, (int)((ISP_FEED_CFG & 1) != 0));

  const VertexList *l   = s_logo_prev_lst;
  const Vertex     *vtx = s_logo_prev_vtx;
  const PolyParam  *mod = s_logo_prev_mod;
  const PolyParam  *cur = (mod > listModes) ? mod - 1 : mod;

  printf("[LOGO]     strips=%d verts=%d TRat=%d PTat=%d W=%.5f..%.2f\n",
         (int)(curLST - l), (int)(curVTX - vtx),
         TransLST ? (int)(TransLST - lists) : -1,
         PTLST    ? (int)(PTLST    - lists) : -1,
         vtx_min_Z, vtx_max_Z);

  int idx = 0;
  for (; l != curLST; l++, idx++)
  {
    s32 c = l->count;
    if (c < 0)
      cur = mod++;
    c &= 0x7FFF;

    // The hunted strip is the whole point of the capture: print it whatever
    // its index, and thumbnail its texture even if the per-pass budget is up.
    const u32 strip_tex = cur->pcw.Texture
                        ? (u32)((cur->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK) : 0u;
    const bool is_sig = cur->pcw.Texture && logo_is_hunted(cur);

    if (idx < LOGO_MAX_STRIPS || is_sig)
    {
      // Screen bbox: x,y are W-prescaled, so screen x = x/W (the same maths
      // the [SS] and [HOKUTO_STAGE] dumps use). W is the raw view depth.
      float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
      float minw = 1e30f, maxw = -1e30f;
      float minu = 1e30f, maxu = -1e30f, minv = 1e30f, maxv = -1e30f;
      for (s32 i = 0; i < c; i++)
      {
        const float z  = vtx[i].z;
        const float iw = (z != 0.0f) ? 1.0f / z : 0.0f;
        const float sx = vtx[i].x * iw, sy = vtx[i].y * iw;
        if (sx < minx) minx = sx;
        if (sx > maxx) maxx = sx;
        if (sy < miny) miny = sy;
        if (sy > maxy) maxy = sy;
        if (z  < minw) minw = z;
        if (z  > maxw) maxw = z;
        if (vtx[i].u < minu) minu = vtx[i].u;
        if (vtx[i].u > maxu) maxu = vtx[i].u;
        if (vtx[i].v < minv) minv = vtx[i].v;
        if (vtx[i].v > maxv) maxv = vtx[i].v;
      }
      const char *cls = (PTLST    && l >= PTLST)    ? "PT"
                      : (TransLST && l >= TransLST) ? "TR" : "OP";

      printf("[LOGO] #%03d %s lt=%d n=%2d tex=%d isp=%08X tsp=%08X tcw=%08X "
             "x=%.0f..%.0f y=%.0f..%.0f W=%.5f..%.2f uv=%.3f..%.3f/%.3f..%.3f "
             "col0=%08X spc0=%08X tc=%08X\n",
             idx, cls, (int)cur->pcw.ListType, (int)c, (int)cur->pcw.Texture,
             (u32)cur->isp.full, (u32)cur->tsp.full, (u32)cur->tcw.full,
             minx, maxx, miny, maxy, minw, maxw,
             minu, maxu, minv, maxv,
             c > 0 ? (u32)vtx[0].col : 0u, c > 0 ? (u32)vtx[0].spc : 0u,
             listTileClip[cur - listModes]);
      // Second line: the DC state words spelled out field by field, because
      // "82400000 / 949004F6" is exactly what a PVR viewer shows, and
      // comparing the two side by side is how a wrong bitfield gets caught.
      printf("[LOGO]      isp: depth=%u cull=%u zwdis=%u tex=%u off=%u gour=%u uv16=%u "
             "| tsp: shad=%u ignA=%u useA=%u src=%u dst=%u ssel=%u dsel=%u fog=%u "
             "cclamp=%u sup=%u | pcw: uv16=%u gour=%u off=%u tex=%u col=%u vol=%u shd=%u\n",
             (unsigned)cur->isp.DepthMode, (unsigned)cur->isp.CullMode,
             (unsigned)cur->isp.ZWriteDis, (unsigned)cur->isp.Texture,
             (unsigned)cur->isp.Offset, (unsigned)cur->isp.Gouraud,
             (unsigned)cur->isp.UV_16b,
             (unsigned)cur->tsp.ShadInstr, (unsigned)cur->tsp.IgnoreTexA,
             (unsigned)cur->tsp.UseAlpha, (unsigned)cur->tsp.SrcInstr,
             (unsigned)cur->tsp.DstInstr, (unsigned)cur->tsp.SrcSelect,
             (unsigned)cur->tsp.DstSelect, (unsigned)cur->tsp.FogCtrl,
             (unsigned)cur->tsp.ColorClamp, (unsigned)cur->tsp.SupSample,
             (unsigned)cur->pcw.UV_16bit, (unsigned)cur->pcw.Gouraud,
             (unsigned)cur->pcw.Offset, (unsigned)cur->pcw.Texture,
             (unsigned)cur->pcw.Col_Type, (unsigned)cur->pcw.Volume,
             (unsigned)cur->pcw.Shadow);

      // Every vertex, not just v0: PCW.Gouraud=0 means the PVR flat-shades
      // from ONE of them, and a per-vertex alpha fade is invisible in v0 alone.
      // col is post-ABGR8888 (RGBA byte order), so alpha is the top byte.
      for (s32 vi = 0; vi < c && vi < 8; vi++)
        printf("[LOGO]      v%d screen=(%.1f,%.1f) W=%.5f uv=(%.4f,%.4f) "
               "col=%08X (a=%u) spc=%08X\n",
               (int)vi,
               vtx[vi].z != 0.0f ? vtx[vi].x / vtx[vi].z : 0.0f,
               vtx[vi].z != 0.0f ? vtx[vi].y / vtx[vi].z : 0.0f,
               vtx[vi].z, vtx[vi].u, vtx[vi].v,
               (u32)vtx[vi].col, (unsigned)(vtx[vi].col >> 24),
               (u32)vtx[vi].spc);

      if (cur->pcw.Texture && (s_logo_tex_n < LOGO_MAX_TEX || is_sig))
      {
        bool seen = false;
        for (u32 k = 0; k < s_logo_tex_n; k++)
          if (s_logo_tex_done[k] == strip_tex) { seen = true; break; }
        if (is_sig)
          printf("[LOGO]   ^^ this is the hunted texture (LOGO_TRIGGER_TEX)\n");
        // The whole texture once (atlas context), then the rectangle this
        // strip actually samples -- for a full-screen quad reading an 8x8
        // corner, only the second one describes what reaches the screen.
        if (!seen)
        {
          if (s_logo_tex_n < LOGO_MAX_TEX)
            s_logo_tex_done[s_logo_tex_n++] = strip_tex;
          logo_dump_texture(cur, 0.0f, 1.0f, 0.0f, 1.0f, "WHOLE TEXTURE");
        }
        logo_dump_texture(cur, minu, maxu, minv, maxv, "THIS STRIP'S UV RECT");
      }
    }
    vtx += c;
  }
  if (idx > LOGO_MAX_STRIPS)
    printf("[LOGO]  ... %d more strips past the head cap\n", idx - LOGO_MAX_STRIPS);

  s_logo_prev_lst = curLST;
  s_logo_prev_vtx = curVTX;
  s_logo_prev_mod = curMod;

  // stdout is a FILE on the SD card (InitRenderer freopens it to /ndclog.txt),
  // so it is fully buffered: without this, everything logged since the last
  // block boundary is lost when the console is powered off instead of exited
  // cleanly -- which is exactly how you leave a stuck screen.
  fflush(stdout);
}
#endif // LOGO_DEBUG_LOG

// ============================================================================
// DEBUG_FB2D(): "is the 2D FRAMEBUFFER preset worth trying on this game?"
// ============================================================================
//
// A bit-24 render pass (FB_W_SOF1 & 0x1000000) that no other consumer claims
// is exactly what FRAMEBUFFER_2D() acts on: with the preset ON it becomes a
// present, with it OFF the pass is dropped and the screen only refreshes when
// VBlank()'s magic-word check happens to notice. The catch is that the two
// [PATH] 2D-blit / 2D-after-3D lines live INSIDE the FRAMEBUFFER_2D() branch,
// so they only ever printed once the preset was already on — you could not
// learn from a log that turning it on would change anything. This runs BEFORE
// the branch, on the same passes, whatever the preset is set to.
//
// Rate limited on purpose: stdout is a file on the SD card, and a game that
// hits this path every frame would turn the log into a write storm. The first
// FB2D_LOG_BURST of each kind go out in full, then one line every
// FB2D_LOG_EVERY hits carries the running total so a long session's log tail
// still shows the path is live.
#define FB2D_LOG_BURST 8
#define FB2D_LOG_EVERY 600

static u32 s_fb2d_hits[2] = { 0, 0 };   // [0] = 2D-blit, [1] = 2D-after-3D

static void fb2d_log_candidate(bool after_3d, u32 VtxCnt)
{
  const int  k     = after_3d ? 1 : 0;
  const u32  n     = ++s_fb2d_hits[k];
  const bool burst = (n <= FB2D_LOG_BURST);

  if (!burst && (n % FB2D_LOG_EVERY) != 0)
    return;

  const char *path = after_3d ? "2D-after-3D" : "2D-blit";

  // The preset's own state decides what this line is telling the user: with it
  // off the pass is about to be thrown away (actionable), with it on it is
  // about to be presented (confirmation that the preset is doing the work).
  if (FRAMEBUFFER_2D())
    printf("[PATH] %s : FRAMEBUFFER_2D PRESET is ON (pass presented) "
           "FB_W_SOF1=%08X FB_R_SOF1=%08X fb_depth=%d VtxCnt=%d hits=%u\n",
           path, (u32)FB_W_SOF1, (u32)FB_R_SOF1, (int)FB_R_CTRL.fb_depth,
           (int)VtxCnt, n);
  else
    printf("[PATH] %s : Try Enabling FRAMEBUFFER_2D PRESET "
           "(pass dropped) FB_W_SOF1=%08X FB_R_SOF1=%08X fb_depth=%d "
           "VtxCnt=%d hits=%u\n",
           path, (u32)FB_W_SOF1, (u32)FB_R_SOF1, (int)FB_R_CTRL.fb_depth,
           (int)VtxCnt, n);

  if (n == FB2D_LOG_BURST)
    printf("[PATH] %s : (further hits logged every %d)\n", path, FB2D_LOG_EVERY);

  // See the /ndclog.txt note in logo_dump_pass(): without this the tail is lost
  // when the console is powered off instead of exited cleanly.
  fflush(stdout);
}

#if SCENE_DEBUG_LOG
extern u32 g_scn_raw_left;        // ta.cpp: [RAW] blocks still to print (0 = dump off)
static u32 s_scn_pass_no     = 0; // every StartRender, ever
static u32 s_scn_burst       = 0; // passes logged in the current burst
static u32 s_scn_quiet_until = 0; // pass number the next burst may start at
static bool s_scn_was_off    = false; // a pass went by with SCENE LOG off

// ── [2D] part of SCENE LOG (2027-01-01, Code Veronica dark cell) ─────────────
// Two different things get called "2D", and only the first is FRAMEBUFFER_2D():
//   a) pictures that reach the screen through VRAM: a bit-24 pass, or the CPU/DMA
//      writing the framebuffer. This renderer never writes its 3D picture to
//      VRAM (only the marker at pixel 0, and RTT), so if the sampled framebuffer
//      contents change, the game did it. No hook in the VRAM write path needed.
//   b) flat polygons (all vertices at one W) laid over the scene: fades, black
//      masks, HUD. They go through the TA like the rest; the preset is not
//      involved. Full-screen ones are followed on EVERY pass.
// Also counted: textures that point into the framebuffer, i.e. the game re-using
// the picture it just rendered, which needs the 3D frame in VRAM.
#define SCN_2D_LINES 250 // change-triggered [2D] lines per run
#define SCN_2D_LIST  60  // flat strips listed per dump

static int s_2d_lines = 0;
static u32 s_2d_b24 = 0, s_2d_b24_empty = 0, s_2d_fbw = 0, s_2d_fbtex = 0;

struct ScnFlat { float x0, y0, x1, y1, w; int cover; int inf; bool flat; };

// Screen box of a strip (x,y are W-prescaled), share of 640x480 it covers in %,
// and how many vertices have 1/W = +inf (W = 0: INF_VTX drops those).
static void scn_flat_box(const Vertex *v, s32 c, ScnFlat &o)
{
  o.x0 = o.y0 = 1e30f; o.x1 = o.y1 = -1e30f;
  o.w = 0.0f; o.cover = 0; o.inf = 0; o.flat = false;
  float w0 = 1e30f, w1 = 0.0f;
  for (s32 i = 0; i < c; i++)
  {
    const float z = v[i].z;
    if (!(z > 0.0f)) { o.inf++; continue; }
    const float x = v[i].x / z, y = v[i].y / z;
    if (x < o.x0) o.x0 = x;
    if (x > o.x1) o.x1 = x;
    if (y < o.y0) o.y0 = y;
    if (y > o.y1) o.y1 = y;
    if (z < w0) w0 = z;
    if (z > w1) w1 = z;
  }
  if (c - o.inf < 3)
    return;
  o.w    = w0;
  o.flat = (w1 - w0) <= 0.001f * w1;
  const float cx0 = o.x0 > 0.0f ? o.x0 : 0.0f, cx1 = o.x1 < 640.0f ? o.x1 : 640.0f;
  const float cy0 = o.y0 > 0.0f ? o.y0 : 0.0f, cy1 = o.y1 < 480.0f ? o.y1 : 480.0f;
  if (cx1 > cx0 && cy1 > cy0)
    o.cover = (int)((cx1 - cx0) * (cy1 - cy0) * (100.0f / (640.0f * 480.0f)) + 0.5f);
}

// True when a texture address (64-bit layout) lies inside the framebuffer at
// `sof` (32-bit layout; both banks of one 32-bit range share one 64-bit range).
static bool scn_tex_in_fb(u32 tex, u32 sof, u32 bytes)
{
  const u32 lo = (sof & 0x3FFFFC) << 1;
  return tex >= lo && tex < lo + bytes * 2;
}

static void scn_2d_totals()
{
  printf("[2D] totals: bit24 passes=%u (%u empty) | game wrote framebuffer=%u times | VRAM "
         "pictures shown=%u refused by VBL_FB_FIX=%u | strips textured from framebuffer=%u\n",
         s_2d_b24, s_2d_b24_empty, s_2d_fbw, g_scn_vfb, g_scn_vfb_gated, s_2d_fbtex);
}

// Every pass while SCENE LOG is on. Prints on change only.
static void scn_2d_watch(bool b24)
{
  if (b24)
  {
    s_2d_b24++;
    if (curVTX == vertices) s_2d_b24_empty++;
    if (s_2d_b24 <= 8)
      printf("[2D] bit24 pass=%u W_SOF1=%08X vtx=%d: this is what 2D FRAMEBUFFER / RTT act on\n",
             s_scn_pass_no, (u32)FB_W_SOF1, (int)(curVTX - vertices));
  }

  // a) framebuffer contents, sampled every 32 pixels; pixel 0 (our marker) is
  //    never on the grid.
  const u32 stride = (FB_W_LINESTRIDE & 0x1FF) * 8;
  static struct { u32 base, hash; } fb[4];
  static int fb_n = 0;
  const u32 sof[2] = { (u32)FB_W_SOF1 & VRAM_MASK & ~3u, (u32)FB_R_SOF1 & VRAM_MASK & ~3u };
  for (int k = 0; k < 2 && !b24 && stride; k++)
  {
    if (k == 1 && sof[1] == sof[0])
      break;
    u32 hash = 2166136261u, lit = 0;
    for (u32 y = 16; y < 480; y += 32)
      for (u32 x = 16; x < 640; x += 32)
      {
        const u32 px = vri(sof[k] + y * stride + x * 2);
        hash = (hash ^ px) * 16777619u;
        if (px) lit++;
      }
    int s = 0;
    while (s < fb_n && fb[s].base != sof[k]) s++;
    const bool known = s < fb_n;
    if (!known)
    {
      if (fb_n == 4)
        continue;
      fb[fb_n++].base = sof[k];
    }
    else if (fb[s].hash == hash)
      continue;
    else
      s_2d_fbw++;
    fb[s].hash = hash;
    if (s_2d_lines < SCN_2D_LINES)
    {
      s_2d_lines++;
      printf("[2D] framebuffer %06X %s pass=%u: %u of 300 samples not black\n", sof[k],
             known ? "WRITTEN BY THE GAME" : "first seen", s_scn_pass_no, lit);
    }
  }

  // b) full-screen flat layers, and textures taken from the framebuffer.
  int full = 0, top = -1, fbtex = 0;
  u32 top_col = 0, top_tsp = 0, top_tex = 0;
  float top_w = 0.0f;
  const Vertex    *v   = vertices;
  const PolyParam *mod = listModes, *cur = mod;
  for (const VertexList *l = lists; l != curLST; l++)
  {
    s32 c = l->count;
    if (c < 0)
      cur = mod++;
    c &= 0x7FFF;
    const u32 tex = (u32)((cur->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
    if (cur->pcw.Texture && (scn_tex_in_fb(tex, sof[0], stride * 480)
                          || scn_tex_in_fb(tex, sof[1], stride * 480)))
      fbtex++;
    if (c >= 3)
    {
      ScnFlat b;
      scn_flat_box(v, c, b);
      if (b.flat && b.cover >= 70)
      {
        full++;
        if ((cur->pcw.ListType & 7) == 2) // the last translucent one is on top
        {
          top     = (int)(l - lists);
          top_col = v[0].col;
          top_tsp = cur->tsp.full;
          top_tex = cur->pcw.Texture ? tex : 0xFFFFFFFFu;
          top_w   = b.w;
        }
      }
    }
    v += c;
  }
  s_2d_fbtex += fbtex;

  static int p_full = -1, p_fbtex = 0;
  static bool p_top = false;
  static u32 p_col = 0, p_tsp = 0, p_tex = 0;
  bool chg = full != p_full || (top >= 0) != p_top || top_tsp != p_tsp || top_tex != p_tex
          || (fbtex != 0) != (p_fbtex != 0);
  for (int sh = 0; sh < 32; sh += 8) // a fade: one line per 1/8 of the way
  {
    const int d = (int)((top_col >> sh) & 0xFF) - (int)((p_col >> sh) & 0xFF);
    if (d >= 32 || d <= -32) chg = true;
  }
  if (!chg || s_2d_lines >= SCN_2D_LINES)
    return;
  p_full = full; p_top = top >= 0; p_col = top_col; p_tsp = top_tsp; p_tex = top_tex;
  p_fbtex = fbtex;
  s_2d_lines++;
  printf("[2D] pass=%u strips=%d full-screen layers=%d fb-textured=%d", s_scn_pass_no,
         (int)(curLST - lists), full, fbtex);
  if (top >= 0)
    printf(" | top TR #%d ABGR=%08X W=%g tsp=%08X tex=%s%06X", top, top_col, top_w, top_tsp,
           top_tex == 0xFFFFFFFFu ? "none/" : "", top_tex & 0xFFFFFF);
  printf("%s\n", s_2d_lines == SCN_2D_LINES ? " (last one: line budget spent)" : "");
  fflush(stdout);
}

// Part of a dump: every flat strip, plus any strip losing vertices to W = 0.
static void scn_2d_list()
{
  scn_2d_totals();
  int n = 0;
  const Vertex    *v   = vertices;
  const PolyParam *mod = listModes, *cur = mod;
  for (const VertexList *l = lists; l != curLST; l++)
  {
    s32 c = l->count;
    if (c < 0)
      cur = mod++;
    c &= 0x7FFF;
    ScnFlat b;
    scn_flat_box(v, c, b);
    // Opaque flat strips are mostly walls facing the camera: only large ones.
    if (b.inf || (b.flat && ((cur->pcw.ListType & 7) != 0 || b.cover >= 25)))
    {
      if (n++ < SCN_2D_LIST)
      {
        printf("[2D]  #%04d lt=%u cnt=%d W=%g cover=%d%% x=%.0f..%.0f y=%.0f..%.0f ABGR=%08X/%08X "
               "src=%u dst=%u shad=%u dm=%u zw=%u fog=%u",
               (int)(l - lists), (u32)(cur->pcw.ListType & 7), (int)c, b.w, b.cover,
               b.x0, b.x1, b.y0, b.y1, v[0].col, c > 0 ? v[c - 1].col : 0,
               (u32)cur->tsp.SrcInstr, (u32)cur->tsp.DstInstr, (u32)cur->tsp.ShadInstr,
               (u32)cur->isp.DepthMode, (u32)cur->isp.ZWriteDis, (u32)cur->tsp.FogCtrl);
        if (cur->pcw.Texture)
          printf(" tex=%06X fmt=%u", (u32)((cur->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK),
                 (u32)cur->tcw.NO_PAL.PixelFmt);
        if (b.inf)
          printf(" INF=%d (vertices at 1/W=inf, not drawn)", b.inf);
        printf("\n");
      }
    }
    v += c;
  }
  if (n > SCN_2D_LIST)
    printf("[2D]  ... %d more\n", n - SCN_2D_LIST);
}

// This walks the whole frame, [lists, curLST), rather than tracking cursors
// from the previous dump the way ss_dump_pass() does. DoRender() ends in
// reset_vtx_state() (RTT_KEEP_LIST aside), so a pass always starts at the
// buffer origin and this IS the pass's geometry — the same span StartRender's
// own VtxCnt measures. The cursor scheme was a trap here: it only notices a
// rewind when the new pass is SHORTER than the last one, so a frame that grew
// would be reported with just the difference.
static void scene_dump_pass()
{
  s_scn_pass_no++;
  const bool b24 = (FB_W_SOF1 & 0x1000000) != 0;

  // Modifier volumes of THIS pass: taken and cleared on every pass.
  const u32 mv_op = g_scn_mv_hdr[0], mv_tr = g_scn_mv_hdr[1], mv_tri = g_scn_mv_tri;
  g_scn_mv_hdr[0] = g_scn_mv_hdr[1] = g_scn_mv_tri = 0;

  // Cut / switch-on trigger: single-pass dumps at these offsets, so a short scene
  // is caught, and so is how its light changes. A game that alternates two
  // very different passes would look like a cut every time: SCN_CHASE_GAP
  // bounds that.
  static const u16 s_chase_at[] = { 3, 40, 80, 120, 160, 200 };
  static const int CHASE_N = (int)(sizeof(s_chase_at) / sizeof(s_chase_at[0]));
  static u32 s_chase_t0    = 0;       // pass the series started at
  static int s_chase_i     = CHASE_N; // next offset; CHASE_N = no series running
  static int s_last_strips = 0;
  {
    const int  strips = (int)(curLST - lists);
    const int  d      = (strips > s_last_strips) ? strips - s_last_strips
                                                 : s_last_strips - strips;
    const int  big    = (strips > s_last_strips) ? strips : s_last_strips;
    const bool turned_on = s_scn_was_off; // passes went by unlogged
    const bool cut       = !b24 && strips >= 32 && d * 4 > big
                        && (s_scn_pass_no - s_chase_t0) >= SCN_CHASE_GAP;
    s_scn_was_off = false;
    if (!b24)
      s_last_strips = strips;
    if (turned_on || cut)
    {
      s_chase_t0 = s_scn_pass_no;
      s_chase_i  = 0;
      printf("[SCN] >>> %s at pass=%u strips=%d: dumps follow\n",
             turned_on ? "switched on" : "scene cut", s_scn_pass_no, strips);
    }
  }
  if (s_chase_i < CHASE_N && s_scn_burst == 0
      && (s_scn_pass_no - s_chase_t0) >= s_chase_at[s_chase_i])
  {
    s_chase_i++;
    s_scn_burst = SCN_BURST - 1; // one pass only, no [RAW] blocks
  }
  scn_2d_watch(b24);

  // Heartbeat: unconditional, cheap, and the single most useful line if the
  // burst dump below never appears — it proves StartRender is running at all,
  // and whether geometry is reaching it, even while the game shows nothing.
  if ((s_scn_pass_no % SCN_HEARTBEAT) == 0)
  {
    printf("[SCN] alive pass=%u frame=%u bit24=%d W_SOF1=%08X R_SOF1=%08X fb_depth=%d "
           "strips=%d vtx=%d TRat=%d PTat=%d fb2d_preset=%d rtt_preset=%d\n",
           s_scn_pass_no, (u32)FrameCount, b24 ? 1 : 0, (u32)FB_W_SOF1, (u32)FB_R_SOF1,
           (int)FB_R_CTRL.fb_depth,
           (int)(curLST - lists), (int)(curVTX - vertices),
           TransLST ? (int)(TransLST - lists) : -1,
           PTLST    ? (int)(PTLST    - lists) : -1,
           get_framebuffer_2d(), get_render_to_texture_preset());
    scn_2d_totals();
    fflush(stdout);
  }

  // Burst trigger: finish one already running, otherwise start a fresh one the
  // moment the quiet window elapses — no event to wait for, unlike [SS]/[LOGO]:
  // this is meant to keep sampling ordinary gameplay indefinitely, not just a
  // boot window or an RTT moment.
  bool want = (s_scn_burst != 0) || (s_scn_pass_no >= s_scn_quiet_until);

  if (!want)
    return;

  // [RAW]: the first burst pass also arms the raw TA dump (ta.cpp), which prints
  // the next SCN_RAW_BLOCKS 32-byte blocks the game submits, unparsed.
  if (s_scn_burst == 0)
    g_scn_raw_left = SCN_RAW_BLOCKS;

  printf("[SCN] === pass=%u (burst %u/%d) frame=%u bit24=%d W_SOF1=%08X R_SOF1=%08X fb_depth=%d\n",
         s_scn_pass_no, s_scn_burst + 1, SCN_BURST, (u32)FrameCount, b24 ? 1 : 0,
         (u32)FB_W_SOF1, (u32)FB_R_SOF1, (int)FB_R_CTRL.fb_depth);

  const VertexList *l   = lists;
  const Vertex     *vtx = vertices;
  const PolyParam  *mod = listModes;
  const PolyParam  *cur = mod;

  // OPat is the LIST_ORDER() signal: an opaque list that opened AFTER the
  // translucent one (OPat > TRat) is drawn last by the submission-order walk,
  // so its geometry paints over the whole scene. TRat=0 with lt=0 strips at the
  // end of the dump below is the same story seen from the other side.
  printf("[SCN]     strips=%d verts=%d TRat=%d PTat=%d OPat=%d minW=%.5f maxW=%.2f "
         "fb2d_preset=%d rtt_preset=%d list_order=%d\n",
         (int)(curLST - l), (int)(curVTX - vtx),
         TransLST  ? (int)(TransLST  - lists) : -1,
         PTLST     ? (int)(PTLST     - lists) : -1,
         OpaqueLST ? (int)(OpaqueLST - lists) : -1,
         vtx_min_Z, vtx_max_Z,
         get_framebuffer_2d(), get_render_to_texture_preset(),
         get_list_order_preset());
  {
    // Everything a multi-pass / mirror / RTT frame is decided from. Read the
    // headers of a burst against each other: same frame= with different W_SOF1
    // or clip bands = several viewports per frame; bit24=1 = render to texture.
    const u32 xc = FB_X_CLIP.full, yc = FB_Y_CLIP.full;
    u32 rx0 = 0xFFFFFFFFu, ry0 = 0xFFFFFFFFu, rx1 = 0xFFFFFFFFu, ry1 = 0xFFFFFFFFu;
    const bool rgn_ok = split_region_bounds(&rx0, &ry0, &rx1, &ry1);
    printf("[SCN]     W_CTRL=%08X pack=%d stride=%u XCLIP=%u..%u YCLIP=%u..%u tclip=%08X "
           "R_SIZE=%08X R_CTRL=%08X SCALER=%08X\n",
           (u32)FB_W_CTRL, (int)(FB_W_CTRL & 7), (u32)((FB_W_LINESTRIDE & 0x1FF) * 8),
           (u32)(xc & 0x7FF), (u32)((xc >> 16) & 0x7FF),
           (u32)(yc & 0x3FF), (u32)((yc >> 16) & 0x3FF), ta_tileclip,
           (u32)FB_R_SIZE, (u32)FB_R_CTRL.full, (u32)SCALER_CTL.full);
    printf("[SCN]     REGION=%08X(%s %d..%d,%d..%d) PARAM_BASE=%08X PARAMCFG=%08X FEEDCFG=%08X "
           "GLOBCLIP=%08X SHADSCALE=%08X HALFOFF=%08X CULLVAL=%08X PERPVAL=%08X\n",
           (u32)REGION_BASE, rgn_ok ? "ok" : "unparsed",
           (int)rx0, (int)rx1, (int)ry0, (int)ry1,
           (u32)PARAM_BASE, (u32)FPU_PARAM_CFG, (u32)ISP_FEED_CFG,
           (u32)TA_GLOB_TILE_CLIP, (u32)FPU_SHAD_SCALE, (u32)HALF_OFFSET,
           (u32)FPU_CULL_VAL, (u32)FPU_PERP_VAL);

    // How the game can darken a scene besides drawing something over it.
    printf("[SCN]     FOG preset=%d index=%d COL_RAM=%08X COL_VERT=%08X DENSITY=%08X "
           "CLAMP=%08X..%08X table",
           get_fog_preset(), get_fog_index_preset(), (u32)FOG_COL_RAM, (u32)FOG_COL_VERT,
           (u32)FOG_DENSITY, (u32)FOG_CLAMP_MIN, (u32)FOG_CLAMP_MAX);
    for (int i = 0; i < 128; i += 8)
      printf(" %04X", (u32)(FOG_TABLE[i] & 0xFFFF));
    printf(" %04X\n", (u32)(FOG_TABLE[127] & 0xFFFF));

    printf("[SCN]     MODVOL received: OP hdr=%u TR hdr=%u tri=%u (never drawn) "
           "SHADSCALE bit8=%u (1 = darken by factor %u/256)\n",
           mv_op, mv_tr, mv_tri, (u32)((FPU_SHAD_SCALE >> 8) & 1), (u32)(FPU_SHAD_SCALE & 0xFF));

    // Background plane, raw: ISP TSP TCW, then the vertices (x y z ... colour).
    const u32 bgt = ISP_BACKGND_T;
    const u32 bga = (PARAM_BASE & 0xF00000) + ((bgt >> 3) & 0x1FFFFF) * 4;
    printf("[SCN]     BG T=%08X D=%08X at %06X:", bgt, (u32)ISP_BACKGND_D, bga);
    for (u32 i = 0; i < 12; i++)
      printf(" %08X", (u32)vri(bga + i * 4));
    printf("\n");
  }

  // [SCN] LIGHT: every vertex colour of the pass, [0] = OP, [1] = TR. Tells
  // "the game sent a lit room" from "the game sent a dark one".
  struct LightRow { u32 n, black, r, g, b, peak; } light[2];
  memset(light, 0, sizeof(light));
  int tr_extra = 0, strips_shown = 0;

  u32 lt_count[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };

  // [SIG] state histogram (2026-11-09, Soldier of Fortune: most world textures
  // black). The per-strip list below is capped at SCN_MAX_STRIPS and a SOF frame
  // is far bigger, so this walks EVERY strip and groups them by the whole render
  // state that can turn a textured surface black: list type, blend factors,
  // ShadInstr, UseAlpha/IgnoreTexA, Col_Type, Offset/Gouraud, fog, texture
  // format, and two derived bits: vertex-0 RGB == 0 ("blk") and vertex-0 alpha
  // == 0 ("a0"). One line per distinct state, n = strips in it, so
  // "tex=1 blk=1 n=900" reads straight off as "900 textured strips multiply
  // their texture by a zero vertex colour".
  struct SigRow { u32 key; u32 n; u32 first; u32 addr; u32 tsp; u32 tcw; u32 col; u32 spc; };
  static const int SIG_MAX = 48;
  SigRow sig[SIG_MAX];
  int    sig_n = 0;
  u32    sig_lost = 0;

  int idx = 0;
  for (; l != curLST; l++, idx++)
  {
    s32 c = l->count;
    if (c < 0)
      cur = mod++;
    c &= 0x7FFF;

    lt_count[cur->pcw.ListType & 7]++;

    if ((cur->pcw.ListType & 7) == 0 || (cur->pcw.ListType & 7) == 2)
    {
      LightRow &lr = light[(cur->pcw.ListType & 7) ? 1 : 0];
      for (s32 i = 0; i < c; i++)
      {
        const u32 vc = vtx[i].col;
        const u32 r = vc & 0xFF, g = (vc >> 8) & 0xFF, b = (vc >> 16) & 0xFF;
        lr.n++; lr.r += r; lr.g += g; lr.b += b;
        if ((r | g | b) == 0) lr.black++;
        if (r > lr.peak) lr.peak = r;
        if (g > lr.peak) lr.peak = g;
        if (b > lr.peak) lr.peak = b;
      }
    }

    {
      const u32 vcol = (c > 0) ? vtx[0].col : 0;
      const u32 blk  = ((vcol & 0x00FFFFFFu) == 0) ? 1u : 0u;
      const u32 a0   = ((vcol >> 24) == 0)         ? 1u : 0u;
      const u32 key  = ((u32)cur->pcw.ListType & 7)
                     | ((u32)cur->pcw.Texture      << 3)
                     | ((u32)cur->tsp.SrcInstr     << 4)
                     | ((u32)cur->tsp.DstInstr     << 7)
                     | ((u32)cur->tsp.ShadInstr    << 10)
                     | ((u32)cur->tsp.UseAlpha     << 12)
                     | ((u32)cur->tsp.IgnoreTexA   << 13)
                     | ((u32)cur->pcw.Col_Type     << 14)
                     | ((u32)cur->pcw.Offset       << 16)
                     | ((u32)cur->pcw.Gouraud      << 17)
                     | ((u32)cur->isp.ZWriteDis    << 18)
                     | ((u32)cur->tsp.FogCtrl      << 19)
                     | ((u32)cur->tcw.NO_PAL.PixelFmt << 21)
                     | ((u32)cur->tcw.NO_PAL.VQ_Comp  << 24)
                     | ((u32)cur->tcw.NO_PAL.MipMapped << 25)
                     | (blk << 26) | (a0 << 27);
      int s = 0;
      for (; s < sig_n; s++)
        if (sig[s].key == key) break;
      if (s == sig_n)
      {
        if (sig_n < SIG_MAX)
        {
          sig[s].key   = key;  sig[s].n = 0;
          sig[s].first = (u32)idx;
          sig[s].addr  = (u32)((cur->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
          sig[s].tsp   = cur->tsp.full;
          sig[s].tcw   = cur->tcw.full;
          sig[s].col   = vcol;
          sig[s].spc   = (c > 0) ? vtx[0].spc : 0;
          sig_n++;
        }
        else
          s = -1;
      }
      if (s >= 0) sig[s].n++; else sig_lost++;
    }

    const bool show = idx < SCN_MAX_STRIPS
                   || ((cur->pcw.ListType & 7) == 2 && tr_extra++ < SCN_MAX_TR);
    if (show)
      strips_shown++;
    if (show)
    {
      // Screen bbox: x,y are W-prescaled (screen x = x/W), same math the
      // [SS]/[LOGO] dumps use. W is the raw view depth (larger = farther).
      float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
      float minw = 1e30f, maxw = -1e30f;
      float minu = 1e30f, maxu = -1e30f, minv = 1e30f, maxv = -1e30f;
      for (s32 i = 0; i < c; i++)
      {
        if (vtx[i].u < minu) minu = vtx[i].u;
        if (vtx[i].u > maxu) maxu = vtx[i].u;
        if (vtx[i].v < minv) minv = vtx[i].v;
        if (vtx[i].v > maxv) maxv = vtx[i].v;
        const float z  = vtx[i].z;
        const float iw = (z != 0.0f) ? 1.0f / z : 0.0f;
        const float sx = vtx[i].x * iw, sy = vtx[i].y * iw;
        if (sx < minx) minx = sx;
        if (sx > maxx) maxx = sx;
        if (sy < miny) miny = sy;
        if (sy > maxy) maxy = sy;
        if (z  < minw) minw = z;
        if (z  > maxw) maxw = z;
      }
      // Class comes from the strip's OWN PCW.ListType, not from where it sits
      // relative to TransLST/PTLST: a game that opens the TR list first puts
      // TransLST at the buffer origin, and a position-based label then calls
      // every strip "TR" — including the opaque ones (that is exactly how the
      // Puyo Puyo background hid in the first capture).
      const u32 lt = cur->pcw.ListType & 7;
      const char *cls = (lt == 0) ? "OP" : (lt == 2) ? "TR"
                      : (lt == 4) ? "PT" : "MV";
      const u32 tex_addr = (u32)((cur->tcw.NO_PAL.TexAddr << 3) & VRAM_MASK);
      // ct = PCW.Col_Type (0 packed, 1 float, 2 intensity mode 1, 3 mode 2).
      // Printed so a strip here can be matched against an external dump by its
      // full render STATE, the one identifier that does not depend on either
      // tool's address convention.
      printf("[SCN] #%03d %s lt=%d cnt=%2d tex=%d addr=%06X fmt=%d vq=%d pal=%d %dx%d "
             "src=%d dst=%d shad=%d usea=%d ita=%d zw=%d dm=%d cull=%d ct=%d col=%08X "
             "uc=%d tc=%08X x=%.0f..%.0f y=%.0f..%.0f W=%.5f..%.2f "
             "off=%d gou=%d fog=%d mip=%d clr=%d spc=%08X tsp=%08X tcw=%08X "
             "u=%.2f..%.2f v=%.2f..%.2f\n",
             idx, cls, (int)cur->pcw.ListType, (int)c, (int)cur->pcw.Texture,
             tex_addr, (int)cur->tcw.NO_PAL.PixelFmt, (int)cur->tcw.NO_PAL.VQ_Comp,
             (int)cur->tcw.PAL.PalSelect,
             8 << cur->tsp.TexU, 8 << cur->tsp.TexV,
             (int)cur->tsp.SrcInstr, (int)cur->tsp.DstInstr,
             (int)cur->tsp.ShadInstr, (int)cur->tsp.UseAlpha, (int)cur->tsp.IgnoreTexA,
             (int)cur->isp.ZWriteDis, (int)cur->isp.DepthMode, (int)cur->isp.CullMode,
             (int)cur->pcw.Col_Type, vtx[0].col,
             (int)cur->pcw.User_Clip, listTileClip[cur - listModes],
             minx, maxx, miny, maxy, minw, maxw,
             (int)cur->pcw.Offset, (int)cur->pcw.Gouraud, (int)cur->tsp.FogCtrl,
             (int)cur->tcw.NO_PAL.MipMapped, (int)cur->tsp.ColorClamp,
             (c > 0) ? vtx[0].spc : 0u, (u32)cur->tsp.full, (u32)cur->tcw.full,
             minu, maxu, minv, maxv);
    }
    vtx += c;
  }
  if (idx > strips_shown)
    printf("[SCN]  ... %d more strips not shown\n", idx - strips_shown);
  for (int i = 0; i < 2; i++)
    if (light[i].n)
      printf("[SCN]     LIGHT %s: vtx=%u mean RGB=%u,%u,%u peak=%u black=%u%%\n",
             i ? "TR" : "OP", light[i].n, light[i].r / light[i].n, light[i].g / light[i].n,
             light[i].b / light[i].n, light[i].peak, light[i].black * 100 / light[i].n);
  {
    // One line per distinct render state over ALL strips (see the [SIG] note
    // above). first= is the strip index of its first member, addr/col/spc/tsp/
    // tcw are that first member's, so any row can be matched to a #NNN line or
    // fed to debug_skip_tex=0x<addr> to see what it draws.
    static const char *const ltn[8] = { "OP", "OPmv", "TR", "TRmv", "PT", "5", "6", "7" };
    for (int s = 0; s < sig_n; s++)
    {
      const u32 k = sig[s].key;
      printf("[SIG] n=%5u %s tex=%u src=%u dst=%u shad=%u usea=%u ita=%u ct=%u off=%u gou=%u "
             "zw=%u fog=%u fmt=%u vq=%u mip=%u blk=%u a0=%u | first=#%u addr=%06X col=%08X "
             "spc=%08X tsp=%08X tcw=%08X\n",
             sig[s].n, ltn[k & 7], (k >> 3) & 1, (k >> 4) & 7, (k >> 7) & 7, (k >> 10) & 3,
             (k >> 12) & 1, (k >> 13) & 1, (k >> 14) & 3, (k >> 16) & 1, (k >> 17) & 1,
             (k >> 18) & 1, (k >> 19) & 3, (k >> 21) & 7, (k >> 24) & 1, (k >> 25) & 1,
             (k >> 26) & 1, (k >> 27) & 1,
             sig[s].first, sig[s].addr, sig[s].col, sig[s].spc, sig[s].tsp, sig[s].tcw);
    }
    if (sig_lost)
      printf("[SIG] ... %u strips in states beyond the first %d not counted\n", sig_lost, SIG_MAX);
  }
  // PT is ListType 4 (ta.h), not 3 — 3 is the translucent modifier volume.
  printf("[SCN]     SUMMARY lt: OP=%u TR=%u PT=%u modvol=%u other=%u\n",
         lt_count[0], lt_count[2], lt_count[4], lt_count[1] + lt_count[3],
         lt_count[5] + lt_count[6] + lt_count[7]);
  scn_2d_list();

  // stdout is a FILE on the SD card (InitRenderer freopens it to /ndclog.txt),
  // so it is fully buffered — without this, everything logged since the last
  // block boundary is lost if the console is powered off instead of exited
  // cleanly, which is exactly how you leave a stuck/blank scene.
  fflush(stdout);

  if (++s_scn_burst >= SCN_BURST)
  {
    s_scn_burst = 0;
    s_scn_quiet_until = s_scn_pass_no + SCN_QUIET_PASSES;
  }
}
#endif // SCENE_DEBUG_LOG

// ── [TET] Sega Tetris slowdown probe (2026-11-09) ────────────────────────────
// Report: ~100% speed at the start of the game, ~50% once the well fills with
// shiny blocks, although every block is the same. One line per TET_WINDOW
// StartRender passes (~2 s), written to /ndclog.txt, so the log of a run shows
// the slowdown AS the block count grows. It answers, in this order:
//   1. [TET] time split. fr = wall ms per pass (spd = 16.68/fr, i.e. % of 60 Hz);
//      rend = ms inside DoRender (texture decodes and in-render GP waits are
//      inside it); gxw = ms blocked on the GP over ALL waits; dec = ms decoding
//      textures (n = decodes per pass); bind = SetTextureParams calls per pass.
//        - rend tracks fr             -> the renderer is the cost; read 2-5.
//        - rend flat, fr grows        -> SH4/TA is the cost, not the renderer.
//        - gxw large inside rend      -> GPU fill bound (overdraw), see fill=.
//        - dec/n grows with the blocks-> the shiny texture is re-decoded
//                                        (cache miss every strip or frame).
//   2. [TET] geometry of the HEAVIEST pass of the window, by list: strips and
//      vertices for OP/TR/PT/modvol, how many are textured, carry an Offset
//      (specular) colour, blend additively (Src One / Dst One), are fogged.
//   3. [TET] fill. Sum of screen bounding-box areas / 640x480, per list, from
//      every TET_FILL_EVERY-th pass. 3.0x on TR = every pixel blended 3 times.
//      Bounding box, so it over-counts rotated strips (upper bound).
//   4. [TET] presets that multiply per-strip cost (sorts, offset stage, seam).
//   5. [TETS] the heaviest pass's strips grouped by full render state, and
//      [TETT] grouped by texture (addr = VRAM, so the same shiny texture on all
//      blocks shows as ONE row with a big n).
// Cost: one walk over the strips per pass (~50-80 cycles/strip, well under 0.1 ms
// at a few hundred strips) plus a per-vertex bbox pass on 1 pass in 4. Flip the
// if(1) in tet_census_pass() to if(0) to silence it; the accumulators stay.
// OFF (if(0)) since 2026-11-09: ONE capture ruled the renderer out. In a heavy
// well (~2000-2300 strips, 14-16K vertices/frame, 7 v/st) rend was 1.2-1.4 ms of a
// 24-29 ms frame, gxw=0.00 (the GPU never made the CPU wait), dec=0 (no texture
// re-decode, 6-8 shared 256x32 block textures), fill ~7x but irrelevant. The time
// is on the CPU side: SH4 per-vertex work (non-AICA cost scaled ~linearly with
// vertices/frame) plus AICA, which swings with vox (37 voices = 69%, 63 voices =
// 54% at similar geometry). Safe to re-enable (flip both if(1) back) to compare.
#define TET_WINDOW     120   // StartRender passes per report
#define TET_FILL_EVERY 4     // bbox fill scan on 1 pass in N (power of two)
#define TET_ROWS       24    // distinct render states kept per pass
#define TET_TEXS       16    // distinct textures kept per pass
#define TET_TOP        8     // [TETS]/[TETT] rows printed

struct TetRow { u32 key, n, verts, tsp, tcw, col; };
struct TetTex { u32 tcw, tsp, n, verts; };
struct TetPass
{
  u32 frame, strips, verts;
  u32 cs[4], cv[4];                       // OP, TR, PT, modvol/other: strips, verts
  u32 textured, offs, add, fog, nozw;
  int rows_n, tex_n;
  u32 rows_lost, tex_lost;
  TetRow rows[TET_ROWS];
  TetTex tex[TET_TEXS];
};

static TetPass s_tet_cur, s_tet_best;
static u32     s_tet_pass_no = 0;
static u32     s_tet_win_n = 0, s_tet_win_rtt = 0, s_tet_win_strips = 0, s_tet_win_verts = 0;
static u64     s_tet_win_t0 = 0;
static float   s_tet_fill[4] = { 0, 0, 0, 0 };
static u32     s_tet_fill_n = 0;

static double tet_ms(u64 t) { return (double)ticks_to_microsecs(t) / 1000.0; }

static void tet_report()
{
  const double n    = (double)s_tet_win_n;
  const double wall = tet_ms(TET_TICKS() - s_tet_win_t0);
  const double fr   = wall / n;
  const TetPass *b  = &s_tet_best;

  printf("[TET] pass=%u win=%u rtt=%u drawn=%u fr=%.1fms spd=%.0f%% | rend=%.2f gxw=%.2f dec=%.2f(n=%.1f) "
         "bind=%.0f ms/pass | strips avg=%.0f max=%u verts avg=%.0f max=%u v/st=%.1f rend=%.1fus/strip\n",
         s_tet_pass_no, s_tet_win_n, s_tet_win_rtt, s_tet_drawn, fr, 16.683 * 100.0 / fr,
         tet_ms(s_tet_rend) / n, tet_ms(s_tet_gxw) / n, tet_ms(s_tet_dec_t) / n,
         (double)s_tet_dec / n, (double)s_tet_binds / n,
         (double)s_tet_win_strips / n, b->strips, (double)s_tet_win_verts / n, b->verts,
         s_tet_win_strips ? (double)s_tet_win_verts / (double)s_tet_win_strips : 0.0,
         // rend over strips of ALL passes in the window; frameskipped passes add strips but no rend
         // time, so read this one only when drawn == win.
         s_tet_win_strips ? tet_ms(s_tet_rend) * 1000.0 / (double)s_tet_win_strips : 0.0);
  printf("[TET]   heaviest pass (frame=%u): OP s=%u v=%u | TR s=%u v=%u | PT s=%u v=%u | mv/other s=%u v=%u"
         " | textured=%u offset=%u additive=%u fogged=%u zwrite_off=%u | states=%d%s textures=%d%s\n",
         b->frame, b->cs[0], b->cv[0], b->cs[1], b->cv[1], b->cs[2], b->cv[2], b->cs[3], b->cv[3],
         b->textured, b->offs, b->add, b->fog, b->nozw,
         b->rows_n, b->rows_lost ? "+" : "", b->tex_n, b->tex_lost ? "+" : "");
  {
    const float fn = s_tet_fill_n ? (float)s_tet_fill_n : 1.0f;
    const float o = s_tet_fill[0] / fn, t = s_tet_fill[1] / fn, p = s_tet_fill[2] / fn;
    printf("[TET]   fill (bbox/640x480, %u samples): OP=%.2fx TR=%.2fx PT=%.2fx total=%.2fx\n",
           s_tet_fill_n, o, t, p, o + t + p);
  }
  printf("[TET]   presets: tex_cache=%d trans_sort=%d autosort=%d offset_col=%d seam=%d fog=%d "
         "fixed_depth=%d hud_pass=%d punch=%d layer_sort=%d graphics=%d\n",
         get_texture_cache_preset(), (int)TRANS_SORT(), AUTOSORT(), (int)OFFSET_COLOR_FIX(),
         (int)SEAM_FIX(), (int)FOG(), get_fixed_depth_preset(), HUD_PASS(),
         (int)PUNCH_THROUGH_FIX(), (int)LAYER_SORT(), get_graphism_preset());

  // Top rows by strip count, copied so the sort cannot disturb the saved pass.
  {
    TetRow r[TET_ROWS];
    const int rn = b->rows_n;
    memcpy(r, b->rows, sizeof(TetRow) * rn);
    for (int i = 1; i < rn; i++)
    {
      TetRow v = r[i];
      int j = i;
      while (j > 0 && r[j - 1].n < v.n) { r[j] = r[j - 1]; j--; }
      r[j] = v;
    }
    for (int i = 0; i < rn && i < TET_TOP; i++)
    {
      const u32 k = r[i].key;
      const u32 lt = k & 7;
      printf("[TETS] n=%3u v=%4u %s tex=%u src=%u dst=%u shad=%u usea=%u ita=%u off=%u gou=%u fog=%u zw=%u dm=%u"
             " | col=%08X tsp=%08X tcw=%08X\n",
             r[i].n, r[i].verts, lt == 0 ? "OP" : lt == 2 ? "TR" : lt == 4 ? "PT" : "MV",
             (k >> 3) & 1, (k >> 4) & 7, (k >> 7) & 7, (k >> 10) & 3, (k >> 12) & 1, (k >> 13) & 1,
             (k >> 14) & 1, (k >> 15) & 1, (k >> 16) & 3, (k >> 18) & 1, (k >> 19) & 7,
             r[i].col, r[i].tsp, r[i].tcw);
    }
  }
  {
    TetTex t[TET_TEXS];
    const int tn = b->tex_n;
    memcpy(t, b->tex, sizeof(TetTex) * tn);
    for (int i = 1; i < tn; i++)
    {
      TetTex v = t[i];
      int j = i;
      while (j > 0 && t[j - 1].n < v.n) { t[j] = t[j - 1]; j--; }
      t[j] = v;
    }
    TCW tc; TSP ts;
    for (int i = 0; i < tn && i < TET_TOP; i++)
    {
      tc.full = t[i].tcw; ts.full = t[i].tsp;
      printf("[TETT] n=%3u v=%4u addr=%06X fmt=%d vq=%d mip=%d scan=%d stride=%d %dx%d filt=%d mipd=%d sup=%d"
             " clampUV=%d%d flipUV=%d%d | tsp=%08X tcw=%08X\n",
             t[i].n, t[i].verts, (u32)((tc.NO_PAL.TexAddr << 3) & VRAM_MASK),
             (int)tc.NO_PAL.PixelFmt, (int)tc.NO_PAL.VQ_Comp, (int)tc.NO_PAL.MipMapped,
             (int)tc.NO_PAL.ScanOrder, (int)tc.NO_PAL.StrideSel,
             8 << ts.TexU, 8 << ts.TexV, (int)ts.FilterMode, (int)ts.MipMapD, (int)ts.SupSample,
             (int)ts.ClampU, (int)ts.ClampV, (int)ts.FlipU, (int)ts.FlipV, t[i].tsp, t[i].tcw);
    }
  }
  fflush(stdout); // fully buffered file on the SD card: a power-cycle loses the tail otherwise
}

// Called at the top of StartRender, before any path that returns.
static void tet_census_pass()
{
  if (0)
  {
    s_tet_pass_no++;
    if (s_tet_win_n == 0)
      s_tet_win_t0 = TET_TICKS();

    TetPass *p = &s_tet_cur;
    memset(p, 0, sizeof(*p));
    p->frame = (u32)FrameCount;

    const bool do_fill = ((s_tet_pass_no & (TET_FILL_EVERY - 1)) == 0);
    float fill[4] = { 0, 0, 0, 0 };

    // Same walk as scene_dump_pass(): count < 0 marks a new param header.
    const VertexList *l   = lists;
    const Vertex     *vtx = vertices;
    const PolyParam  *mod = listModes;
    const PolyParam  *cur = mod;
    for (; l != curLST; l++)
    {
      s32 c = l->count;
      if (c < 0)
        cur = mod++;
      c &= 0x7FFF;

      const u32 lt  = cur->pcw.ListType & 7;
      const int cl  = (lt == 0) ? 0 : (lt == 2) ? 1 : (lt == 4) ? 2 : 3;
      const u32 tex = cur->pcw.Texture ? 1u : 0u;
      p->strips++;  p->verts += (u32)c;
      p->cs[cl]++;  p->cv[cl] += (u32)c;
      p->textured += tex;
      p->offs     += cur->pcw.Offset ? 1u : 0u;
      p->fog      += cur->tsp.FogCtrl ? 1u : 0u;
      p->nozw     += cur->isp.ZWriteDis ? 1u : 0u;
      if (cur->tsp.SrcInstr == 1 && cur->tsp.DstInstr == 1)
        p->add++;

      const u32 key = lt
                    | (tex << 3)
                    | ((u32)cur->tsp.SrcInstr   << 4)
                    | ((u32)cur->tsp.DstInstr   << 7)
                    | ((u32)cur->tsp.ShadInstr  << 10)
                    | ((u32)cur->tsp.UseAlpha   << 12)
                    | ((u32)cur->tsp.IgnoreTexA << 13)
                    | ((u32)cur->pcw.Offset     << 14)
                    | ((u32)cur->pcw.Gouraud    << 15)
                    | ((u32)cur->tsp.FogCtrl    << 16)
                    | ((u32)cur->isp.ZWriteDis  << 18)
                    | ((u32)cur->isp.DepthMode  << 19);
      int s = 0;
      for (; s < p->rows_n; s++)
        if (p->rows[s].key == key) break;
      if (s == p->rows_n)
      {
        if (p->rows_n < TET_ROWS)
        {
          TetRow *r = &p->rows[p->rows_n++];
          r->key = key; r->n = 0; r->verts = 0;
          r->tsp = cur->tsp.full; r->tcw = cur->tcw.full;
          r->col = (c > 0) ? vtx[0].col : 0u;
        }
        else
          s = -1;
      }
      if (s >= 0) { p->rows[s].n++; p->rows[s].verts += (u32)c; }
      else        p->rows_lost++;

      if (tex)
      {
        const u32 tcw = cur->tcw.full;
        const u32 tu  = cur->tsp.TexU, tv = cur->tsp.TexV;
        int t = 0;
        for (; t < p->tex_n; t++)
        {
          const TetTex *e = &p->tex[t];
          TSP es; es.full = e->tsp;
          if (e->tcw == tcw && es.TexU == tu && es.TexV == tv) break;
        }
        if (t == p->tex_n)
        {
          if (p->tex_n < TET_TEXS)
          {
            TetTex *e = &p->tex[p->tex_n++];
            e->tcw = tcw; e->tsp = cur->tsp.full; e->n = 0; e->verts = 0;
          }
          else
            t = -1;
        }
        if (t >= 0) { p->tex[t].n++; p->tex[t].verts += (u32)c; }
        else        p->tex_lost++;
      }

      if (do_fill && c > 0)
      {
        // Screen bbox of the strip, clamped to the 640x480 canvas. x,y are
        // W-prescaled (screen = x/W), same math as the [SCN] strip lines.
        float minx = 1e30f, maxx = -1e30f, miny = 1e30f, maxy = -1e30f;
        for (s32 i = 0; i < c; i++)
        {
          const float z  = vtx[i].z;
          const float iw = (z != 0.0f) ? 1.0f / z : 0.0f;
          const float sx = vtx[i].x * iw, sy = vtx[i].y * iw;
          if (sx < minx) minx = sx;
          if (sx > maxx) maxx = sx;
          if (sy < miny) miny = sy;
          if (sy > maxy) maxy = sy;
        }
        if (minx < 0.f) minx = 0.f;
        if (miny < 0.f) miny = 0.f;
        if (maxx > 640.f) maxx = 640.f;
        if (maxy > 480.f) maxy = 480.f;
        if (maxx > minx && maxy > miny)
          fill[cl] += (maxx - minx) * (maxy - miny);
      }
      vtx += c;
    }

    s_tet_win_n++;
    s_tet_win_strips += p->strips;
    s_tet_win_verts  += p->verts;
    if (FB_W_SOF1 & 0x1000000)
      s_tet_win_rtt++;
    if (do_fill)
    {
      for (int i = 0; i < 4; i++)
        s_tet_fill[i] += fill[i] / (640.f * 480.f);
      s_tet_fill_n++;
    }
    if (s_tet_win_n == 1 || p->strips > s_tet_best.strips)
      memcpy(&s_tet_best, p, sizeof(TetPass));

    if (s_tet_win_n >= TET_WINDOW)
    {
      tet_report();
      s_tet_win_n = s_tet_win_rtt = s_tet_win_strips = s_tet_win_verts = 0;
      s_tet_fill[0] = s_tet_fill[1] = s_tet_fill[2] = s_tet_fill[3] = 0.f;
      s_tet_fill_n = 0;
      s_tet_gxw = s_tet_rend = s_tet_dec_t = 0;
      s_tet_dec = s_tet_binds = s_tet_drawn = 0;
    }
  }
}

// ── [TOYR] Toy Racer flicker census ─────────────────────────────────────────
// TEMPORARY (2026-11-10), now OFF (if(0) in toyr_census_pass() and in
// InitRenderer's ARMED line) -- safe to re-enable: flip both to if(1).
//
// Round 1 (2026-11-10, split_screen=both) found: Toy Racer renders TWO passes
// per vblank -- 20 strips from PARAM_BASE 000000, then 0.4 ms later the
// 1138-strip scene from 400000 (ta_ctx_fix splits them) -- and the presented
// frame counter rose by TWO per pair: VBlank() blitted the VRAM framebuffer over
// every 3D frame -> VBL_FB_FIX(). [MAD] structure clean (only the known
// off-screen dummy sprite), dec=0, skip=0, arena fine: not TA data, not textures.
// Round 2 keys the comparison by PARAM_BASE context (a "role"): every pass is
// compared with the previous pass of the SAME context, so the two-pass frame no
// longer fakes RET/GONE/JUMP; and it prints what decides how the pair reaches
// the screen.
//
// Per pass line:
//   role=N PB=  context this pass renders (PARAM_BASE & 0xF00000), its role slot
//   prev=path   StartRender exit the PREVIOUS pass took: RENDER (drawn+shown),
//               split_draw / split_partial (composed into a band, not shown),
//               skipped, RTT_render, 2D_blit... (s_sr_name)
//   fc=+N       frames presented since the previous pass; vbl=+N vblanks
//   vfb=+N      VBlank() VRAM framebuffer blits since the previous pass (should
//               stay 0 in a 3D game with vbl_fb_fix=on); cmp=+N composed frames
//               shown; gate=+N vblanks where VBL_FB_FIX() refused the VRAM blit;
//               rep=+N frames VBL_FLIP_FIX() let a later render of the same
//               vblank replace before they were ever shown (Toy Racer: the
//               20-strip pass, once per frame)
//   strips/verts per list class; hdr/new/gone/ret/chg against the same role's
//               previous passes (ret = header present 2 passes ago, absent last
//               pass, back now = the A-B-A of a real flicker)
//   dec/binds/wraps/arena/wf  texture cache during the previous render
//   W=/R= FB_W_SOF1/FB_R_SOF1, XC=/YC= FB_X_CLIP/FB_Y_CLIP raw, LS= line stride
//               in bytes, RB= REGION_BASE, BGT= ISP_BACKGND_T
// Flags: EMPTY/RET/GONE/JUMP (same role), SKIP, DEC, SLOW, ARENA, and VFB = a
// VRAM blit AND a 3D present in the same interval (the round-1 flicker).
// Printed: the first 20 passes, 4 consecutive passes at the start of every
// 120-pass window (SAMPLE: both passes of a pair with their registers), every
// anomalous pass (first 300, then every 10th) with [TOYRD] header detail under
// the first 80, and a [TOYR] WIN summary every 120 passes.
#define TOYR_MAX      128   // distinct strip headers kept per pass
#define TOYR_HT       256   // hash slots (power of two, <= 50% load)
#define TOYR_ROLES    2     // PARAM_BASE contexts tracked at once (LRU)
#define TOYR_DETAIL   4     // [TOYRD] lines per kind under an anomaly line
#define TOYR_BASELINE 20    // passes always printed
#define TOYR_WINDOW   120   // passes per WIN summary
#define TOYR_SAMPLE   4     // consecutive passes printed at the start of each window

struct ToyrEnt { u32 h, pcw, tsp, tcw, isp, n, verts, lt, tex; };
struct ToyrFrame
{
  u32 strips, verts, nent, ent_lost;
  u32 cs[4], cv[4];
  ToyrEnt e[TOYR_MAX];
  u16 ht[TOYR_HT];                // entry index + 1, 0 = empty slot
};
struct ToyrRole
{
  u32 pb;                         // PARAM_BASE & 0xF00000 of this context
  u32 n;                          // passes recorded (0 = slot free)
  u32 last;                       // s_toyr_n when last used (LRU)
  ToyrFrame f[3];                 // ring: current, previous, the one before
};
static ToyrRole s_toyr_role[TOYR_ROLES];
static u32 s_toyr_n = 0;          // non-RTT passes seen, all roles
static u32 s_toyr_rtt = 0;        // bit-24 passes seen (not compared)
static u32 s_toyr_lines = 0;      // anomaly lines printed so far

static int toyr_find(const ToyrFrame *f, u32 h)
{
  u32 s = (h >> 7) & (TOYR_HT - 1);
  for (u32 k = 0; k < TOYR_HT; k++)
  {
    const u32 v = f->ht[s];
    if (!v) return -1;
    if (f->e[v - 1].h == h) return (int)v - 1;
    s = (s + 1) & (TOYR_HT - 1);
  }
  return -1;
}

// Entry index for h, adding it when absent (fresh = true, caller fills the entry).
// -1 = table full (counted in ent_lost).
static int toyr_add(ToyrFrame *f, u32 h, bool &fresh)
{
  u32 s = (h >> 7) & (TOYR_HT - 1);
  fresh = false;
  for (u32 k = 0; k < TOYR_HT; k++)
  {
    const u32 v = f->ht[s];
    if (!v)
    {
      if (f->nent >= TOYR_MAX) { f->ent_lost++; return -1; }
      f->ht[s] = (u16)(f->nent + 1);
      fresh = true;
      return (int)f->nent++;
    }
    if (f->e[v - 1].h == h) return (int)v - 1;
    s = (s + 1) & (TOYR_HT - 1);
  }
  f->ent_lost++;
  return -1;
}

static void toyr_print_ent(const char *what, const ToyrEnt *e)
{
  TSP ts; ts.full = e->tsp;
  if (e->tex)
  {
    TCW tc; tc.full = e->tcw;
    printf("[TOYRD] %-4s %s n=%3u v=%4u tex addr=%06X fmt=%d vq=%d mip=%d scan=%d stride=%d %dx%d "
           "src=%u dst=%u shad=%u usea=%u | pcw=%08X isp=%08X tsp=%08X tcw=%08X\n",
           what, e->lt == 0 ? "OP" : e->lt == 2 ? "TR" : e->lt == 4 ? "PT" : "MV",
           e->n, e->verts, (u32)((tc.NO_PAL.TexAddr << 3) & VRAM_MASK),
           (int)tc.NO_PAL.PixelFmt, (int)tc.NO_PAL.VQ_Comp, (int)tc.NO_PAL.MipMapped,
           (int)tc.NO_PAL.ScanOrder, (int)tc.NO_PAL.StrideSel, 8 << ts.TexU, 8 << ts.TexV,
           (unsigned)ts.SrcInstr, (unsigned)ts.DstInstr, (unsigned)ts.ShadInstr,
           (unsigned)ts.UseAlpha, e->pcw, e->isp, e->tsp, e->tcw);
  }
  else
    printf("[TOYRD] %-4s %s n=%3u v=%4u untextured src=%u dst=%u shad=%u usea=%u "
           "| pcw=%08X isp=%08X tsp=%08X\n",
           what, e->lt == 0 ? "OP" : e->lt == 2 ? "TR" : e->lt == 4 ? "PT" : "MV",
           e->n, e->verts, (unsigned)ts.SrcInstr, (unsigned)ts.DstInstr,
           (unsigned)ts.ShadInstr, (unsigned)ts.UseAlpha, e->pcw, e->isp, e->tsp);
}

// StartRender exits taken since the last call, as "name+name" ("none" if none).
// render_path_dump() may zero s_sr_path behind our back: a counter below its
// snapshot counts from zero.
static void toyr_paths(char *out, u32 sz, u32 *snap)
{
  u32 len = 0;
  out[0] = 0;
  for (u32 i = 0; i < SR_PATHS; i++)
  {
    const u32 now = s_sr_path[i];
    const u32 d = (now >= snap[i]) ? now - snap[i] : now;
    snap[i] = now;
    if (d && len + 2 < sz)
    {
      const int w = snprintf(out + len, sz - len, "%s%s", len ? "+" : "", s_sr_name[i]);
      if (w > 0) len += (u32)w;
      if (len >= sz) len = sz - 1;
    }
  }
  if (!out[0]) snprintf(out, sz, "none");
}

// Called at the top of StartRender_inner, before any path that returns.
static void toyr_census_pass()
{
  if (0) // OFF (2026-11-10): answered; flip with the ARMED line in InitRenderer
  {
    // Counters of other subsystems, sampled so each line shows what happened
    // SINCE the previous pass (= during the previous render and the vblank).
    static u64 p_t = 0;
    static u32 p_vbl = 0, p_fc = 0, p_dec = 0, p_binds = 0, p_drawn = 0, p_skip = 0;
    static u32 p_vfb = 0, p_cmp = 0, p_gate = 0, p_rep = 0;
    static u32 p_snap[SR_PATHS];
    static bool p_arena = true;
    // Window accumulators (reset by the WIN summary).
    static u32 w_n = 0, w_rtt = 0, w_vh[4] = { 0, 0, 0, 0 };
    static u32 w_smin = 0xFFFFFFFFu, w_smax = 0;
    static u32 w_dec = 0, w_decmax = 0, w_vfb = 0, w_cmp = 0, w_gate = 0, w_fc = 0, w_rep = 0;
    static u32 w_an[8] = { 0, 0, 0, 0, 0, 0, 0, 0 }; // empty ret gone jump skip dec slow vfb
    static double w_dt_min = 1e9, w_dt_max = 0.0, w_dt_sum = 0.0;

    const u64 now = TET_TICKS();
    const u32 vbl_d   = s_toyr_vbl - p_vbl;
    const u32 fc_d    = (u32)FrameCount - p_fc;   // SPG.cpp zeroes FrameCount once a second
    const u32 dec_d   = s_tet_dec - p_dec;
    const u32 binds_d = s_tet_binds - p_binds;
    const u32 drawn_d = s_tet_drawn - p_drawn;
    const u32 skip_d  = s_sr_path[SR_SKIPPED] >= p_skip ? s_sr_path[SR_SKIPPED] - p_skip : s_sr_path[SR_SKIPPED];
    const u32 vfb_d   = s_toyr_vfb - p_vfb;
    const u32 cmp_d   = s_toyr_cmp - p_cmp;
    const u32 gate_d  = s_toyr_gate - p_gate;
    const u32 rep_d   = s_toyr_vrep - p_rep;
    const double dt   = p_t ? tet_ms(now - p_t) : 0.0;
    char prev_path[64];
    toyr_paths(prev_path, sizeof(prev_path), p_snap);
    p_t = now; p_vbl = s_toyr_vbl; p_fc = (u32)FrameCount; p_dec = s_tet_dec;
    p_binds = s_tet_binds; p_drawn = s_tet_drawn; p_skip = s_sr_path[SR_SKIPPED];
    p_vfb = s_toyr_vfb; p_cmp = s_toyr_cmp; p_gate = s_toyr_gate; p_rep = s_toyr_vrep;
    w_vfb += vfb_d; w_cmp += cmp_d; w_gate += gate_d; w_rep += rep_d;
    if (fc_d < 64) w_fc += fc_d;   // skip the once-a-second FrameCount reset

    // Render-to-texture passes are separate renders with their own geometry;
    // counted only, never compared.
    if (FB_W_SOF1 & 0x1000000)
    {
      s_toyr_rtt++; w_rtt++;
      return;
    }

    // Role = the PARAM_BASE context; a new one takes a free slot or the LRU one.
    const u32 pb = PARAM_BASE & 0xF00000;
    int ri = -1;
    for (int i = 0; i < TOYR_ROLES; i++)
      if (s_toyr_role[i].n && s_toyr_role[i].pb == pb) { ri = i; break; }
    if (ri < 0)
    {
      for (int i = 0; i < TOYR_ROLES; i++)
      {
        if (s_toyr_role[i].n == 0) { ri = i; break; }
        if (ri < 0 || s_toyr_role[i].last < s_toyr_role[ri].last) ri = i;
      }
      s_toyr_role[ri].pb = pb;
      s_toyr_role[ri].n = 0;
    }
    ToyrRole *R = &s_toyr_role[ri];
    R->last = s_toyr_n + 1;

    const u32 idx = R->n % 3;
    ToyrFrame *f = &R->f[idx];
    memset(f->ht, 0, sizeof(f->ht));
    f->strips = f->verts = f->nent = f->ent_lost = 0;
    for (int i = 0; i < 4; i++) f->cs[i] = f->cv[i] = 0;

    // Same walk as tet_census_pass(): count < 0 marks a new param header.
    {
      const VertexList *l   = lists;
      const PolyParam  *mod = listModes;
      const PolyParam  *cur = mod;
      for (; l != curLST; l++)
      {
        s32 c = l->count;
        if (c < 0)
          cur = mod++;
        c &= 0x7FFF;

        const u32 lt = cur->pcw.ListType & 7;
        const int cl = (lt == 0) ? 0 : (lt == 2) ? 1 : (lt == 4) ? 2 : 3;
        f->strips++;  f->verts += (u32)c;
        f->cs[cl]++;  f->cv[cl] += (u32)c;

        const u32 pcw = cur->pcw.full, tsp = cur->tsp.full, tcw = cur->tcw.full, isp = cur->isp.full;
        u32 h = pcw * 2654435761u;
        h = (h ^ (h >> 15)) + tsp * 2246822519u;
        h = (h ^ (h >> 13)) + tcw * 3266489917u;
        h = (h ^ (h >> 16)) + isp * 668265263u;
        h ^= h >> 15;
        bool fresh;
        const int ei = toyr_add(f, h, fresh);
        if (ei >= 0)
        {
          ToyrEnt *e = &f->e[ei];
          if (fresh)
          {
            e->h = h; e->pcw = pcw; e->tsp = tsp; e->tcw = tcw; e->isp = isp;
            e->n = 0; e->verts = 0; e->lt = lt; e->tex = cur->pcw.Texture ? 1u : 0u;
          }
          e->n++; e->verts += (u32)c;
        }
      }
    }

    const ToyrFrame *p1 = (R->n >= 1) ? &R->f[(idx + 2) % 3] : 0;
    const ToyrFrame *p2 = (R->n >= 2) ? &R->f[(idx + 1) % 3] : 0;
    u32 e_new = 0, e_gone = 0, e_ret = 0, e_chg = 0;
    const ToyrEnt *ret_e[TOYR_DETAIL], *gone_e[TOYR_DETAIL];
    u32 ret_n = 0, gone_n = 0;
    if (p1)
    {
      for (u32 i = 0; i < f->nent; i++)
      {
        const ToyrEnt *e = &f->e[i];
        const int j = toyr_find(p1, e->h);
        if (j < 0)
        {
          e_new++;
          if (p2 && toyr_find(p2, e->h) >= 0)
          {
            e_ret++;
            if (ret_n < TOYR_DETAIL) ret_e[ret_n++] = e;
          }
        }
        else if (p1->e[j].n != e->n)
          e_chg++;
      }
      for (u32 i = 0; i < p1->nent; i++)
        if (toyr_find(f, p1->e[i].h) < 0)
        {
          e_gone++;
          if (gone_n < TOYR_DETAIL) gone_e[gone_n++] = &p1->e[i];
        }
    }
    R->n++;
    s_toyr_n++;
    const u32 pass_no = s_toyr_n;

    // Anomaly flags (geometry ones against the same role only).
    const bool a_empty = p1 && f->strips == 0 && p1->strips > 0;
    const bool a_ret   = e_ret > 0;
    const bool a_gone  = p1 && e_gone >= 3 && e_gone * 4 >= p1->nent;
    const bool a_jump  = p1 && p1->verts >= 200 &&
                         (f->verts * 10 < p1->verts * 7 || f->verts * 10 > p1->verts * 14);
    const bool a_skip  = skip_d > 0;
    const bool a_dec   = dec_d >= 16;
    const bool a_dt    = dt > 70.0;
    const bool a_vfb   = vfb_d > 0 && fc_d > vfb_d && fc_d < 64; // VRAM blit + 3D present together
    const bool arena_changed = (s_plus_arena_ok != p_arena);
    p_arena = s_plus_arena_ok;
    const bool anomaly = a_empty || a_ret || a_gone || a_jump || a_skip || a_dec || a_dt ||
                         a_vfb || arena_changed;

    // Window accumulators.
    w_n++;
    w_vh[vbl_d > 3 ? 3 : vbl_d]++;
    if (f->strips < w_smin) w_smin = f->strips;
    if (f->strips > w_smax) w_smax = f->strips;
    w_dec += dec_d; if (dec_d > w_decmax) w_decmax = dec_d;
    if (dt > 0.0)
    {
      if (dt < w_dt_min) w_dt_min = dt;
      if (dt > w_dt_max) w_dt_max = dt;
      w_dt_sum += dt;
    }
    w_an[0] += a_empty; w_an[1] += a_ret; w_an[2] += a_gone; w_an[3] += a_jump;
    w_an[4] += a_skip;  w_an[5] += a_dec; w_an[6] += a_dt;   w_an[7] += a_vfb;

    bool printed = false;
    const bool sample = ((pass_no - 1) % TOYR_WINDOW) < TOYR_SAMPLE;
    bool want = (pass_no <= TOYR_BASELINE) || sample;
    bool detail = false;
    if (anomaly)
    {
      s_toyr_lines++;
      if (s_toyr_lines <= 300 || (s_toyr_lines % 10) == 0) want = true;
      if (s_toyr_lines <= 80  || (s_toyr_lines % 10) == 0) detail = true;
    }
    if (want)
    {
      char fl[80]; fl[0] = 0;
      if (a_empty) strcat(fl, " EMPTY");
      if (a_ret)   strcat(fl, " RET");
      if (a_gone)  strcat(fl, " GONE");
      if (a_jump)  strcat(fl, " JUMP");
      if (a_skip)  strcat(fl, " SKIP");
      if (a_dec)   strcat(fl, " DEC");
      if (a_dt)    strcat(fl, " SLOW");
      if (a_vfb)   strcat(fl, " VFB");
      if (arena_changed) strcat(fl, " ARENA");
      if (sample && !anomaly) strcat(fl, " sample");
      printf("[TOYR] #%u role=%d PB=%06X prev=%s fc=%u(+%u) vbl=+%u vfb=+%u cmp=+%u gate=+%u rep=+%u dt=%.1fms%s"
             " | strips=%u verts=%u OP %u/%u TR %u/%u PT %u/%u MV %u/%u"
             " | hdr=%u new=%u gone=%u ret=%u chg=%u lost=%u | dec=%u binds=%u wraps=%u arena=%d wf=%u"
             " | skip=%u drawn=%u rtt=%u | W=%08X R=%08X XC=%08X YC=%08X LS=%u RB=%08X BGT=%08X\n",
             pass_no, ri, pb, prev_path, (u32)FrameCount, fc_d, vbl_d, vfb_d, cmp_d, gate_d,
             rep_d, dt, fl[0] ? fl : "",
             f->strips, f->verts, f->cs[0], f->cv[0], f->cs[1], f->cv[1], f->cs[2], f->cv[2],
             f->cs[3], f->cv[3], f->nent, e_new, e_gone, e_ret, e_chg, f->ent_lost,
             dec_d, binds_d, g_texc_wraps_frame, s_plus_arena_ok ? 1 : 0, s_plus_wrap_frames,
             skip_d, drawn_d, s_toyr_rtt, (u32)FB_W_SOF1, (u32)FB_R_SOF1,
             (u32)FB_X_CLIP.full, (u32)FB_Y_CLIP.full, (u32)((FB_W_LINESTRIDE & 0x1FF) * 8),
             (u32)REGION_BASE, (u32)ISP_BACKGND_T);
      printed = true;
      if (detail)
      {
        for (u32 i = 0; i < ret_n; i++)  toyr_print_ent("RET",  ret_e[i]);
        for (u32 i = 0; i < gone_n; i++) toyr_print_ent("GONE", gone_e[i]);
      }
    }

    if (w_n >= TOYR_WINDOW)
    {
      printf("[TOYR] WIN passes=%u rtt=%u | vbl/pass 0:%u 1:%u 2:%u 3+:%u | dt min/avg/max=%.1f/%.1f/%.1f ms"
             " | strips min/max=%u/%u | presented=%u vram_blits=%u composed=%u gated=%u replaced_unseen=%u"
             " | anomalies empty=%u ret=%u gone=%u jump=%u skip=%u dec=%u slow=%u vfb=%u"
             " | dec sum=%u max=%u | presets: tex_cache=%d frameskip=%d render_delay=%d split_screen=%d"
             " ta_ctx_fix=%d ta_arena_fix=%d vbl_fb_fix=%d vbl_flip_fix=%d async=%d arena_carries=%u\n",
             w_n, w_rtt, w_vh[0], w_vh[1], w_vh[2], w_vh[3],
             w_dt_min > 1e8 ? 0.0 : w_dt_min, w_n ? w_dt_sum / (double)w_n : 0.0, w_dt_max,
             w_smin == 0xFFFFFFFFu ? 0u : w_smin, w_smax, w_fc, w_vfb, w_cmp, w_gate, w_rep,
             w_an[0], w_an[1], w_an[2], w_an[3], w_an[4], w_an[5], w_an[6], w_an[7],
             w_dec, w_decmax, get_texture_cache_preset(), get_frameskip_preset(),
             get_render_delay_preset(), get_split_screen_preset(), get_ta_ctx_fix_preset(),
             get_ta_arena_fix_preset(), get_vbl_fb_fix_preset(), get_vbl_flip_fix_preset(),
             get_async_render_preset(), s_arena_carries);
      printed = true;
      w_n = w_rtt = 0;
      w_rep = 0;
      w_vh[0] = w_vh[1] = w_vh[2] = w_vh[3] = 0;
      w_smin = 0xFFFFFFFFu; w_smax = 0;
      w_dec = w_decmax = w_vfb = w_cmp = w_gate = w_fc = 0;
      for (int i = 0; i < 8; i++) w_an[i] = 0;
      w_dt_min = 1e9; w_dt_max = 0.0; w_dt_sum = 0.0;
    }
    if (printed)
      fflush(stdout); // fully buffered file on the SD card: a power-cycle loses the tail otherwise
  }
}

// The real STARTRENDER handler. StartRender() (after ResetRenderer) wraps it
// for TA_CTX_FIX(): it may present the buffer as ending at a TA_LIST_INIT mark.
static void StartRender_inner()
{
  u32 VtxCnt = curVTX - vertices;
  VertexCount += VtxCnt;
  // Strips this pass. Pointer arithmetic once per render -- no per-strip or
  // per-vertex cost, so unlike the hotblocks probe this can stay on during a
  // timing run. vertices-per-strip is what decides whether the render loop's
  // per-STRIP work or its per-VERTEX work is worth attacking.
  StripCount += (u32)(curLST - lists);
  // Dispatch census (see render_path_dump): what StartRender was ASKED to do,
  // before any of the branches below decide whether it happens.
  s_sr_calls++;
  s_sr_strips += (u32)(curLST - lists);
  if (VtxCnt == 0) s_sr_vtx0++;

#if SCOPE_DEBUG_LOG
  ss_dump_pass();   // must run BEFORE any path below returns
#endif

#if LOGO_DEBUG_LOG
  logo_dump_pass(); // same rule: must run BEFORE any path below returns
#endif

#if SCENE_DEBUG_LOG
  if (g_scene_log_cached)
    scene_dump_pass(); // same rule: must run BEFORE any path below returns
  else
    s_scn_was_off = true;
#endif

  tet_census_pass(); // [TET] Sega Tetris slowdown probe; same rule, runs before any return
  toyr_census_pass(); // [TOYR] Toy Racer flicker census; same rule, runs before any return

  // SYS GATE: run the skipped slices first, so the countdowns below start at the
  // next slice end as they do with the update every slice.
  sys_sync();
  const int rd_mode = get_render_delay_preset();
  if (rd_mode == 1)
  {
    // Hardware-like staggered render-done IRQs: ISP, TSP, then Video
    // (originaldave_'s values — fixes games that pace off render-done,
    // e.g. Marvel vs Capcom 2 reporting >100% speed but rendering ~7 FPS).
    // SPG.cpp counts these down and raises each IRQ separately;
    // render_end_pending_cycles must stay 0 so the legacy single-burst
    // path there never double-fires.
    render_isp_pending_cycles = 800000;
    render_tsp_pending_cycles = 850000;
    render_vd_pending_cycles  = 900000;
    render_end_pending_cycles = 0;
  }
  else if (rd_mode == 2)
  {
    // FLYCAST: the single burst (all three render-done IRQs, as Flycast's
    // rend_end_render), min(450000 + 100 x TA bytes, 1500000) cycles out;
    // 4096 when no TA_LIST_INIT came since the last render. The TA byte
    // count is an estimate, 32 per vertex and 32 per strip, taken from what
    // the decoder built: counting the real bytes would cost the store-queue
    // path (one call per 32-byte block) a load/add/store each, and the cap
    // is reached at ~10.5 KB (~330 vertices) anyway, so only light frames
    // see the difference.
    s32 rd = 4096;
    if (s_rd_list_init)
    {
      const u32 ta_bytes = 32u * (VtxCnt + (u32)(curLST - lists));
      rd = (ta_bytes >= (1500000u - 450000u) / 100u) ? 1500000
                                                    : 450000 + (s32)ta_bytes * 100;
    }
    render_isp_pending_cycles = 0;
    render_tsp_pending_cycles = 0;
    render_vd_pending_cycles  = 0;
    render_end_pending_cycles = rd;
  }
  else
  {
    render_end_pending_cycles = VtxCnt * 15;
    if (render_end_pending_cycles < 50000)
      render_end_pending_cycles = 50000;
  }
  sys_kick(); // SYS GATE: plan again with the new countdowns
  s_rd_list_init = false;

  // NOTE on frame-skip: the ShouldSkipFrame() checks below must come AFTER
  // render_end_pending_cycles is set so the game's timing loop receives the
  // render-done interrupt on schedule even for skipped frames.  They must
  // also come AFTER the render-to-texture dispatch: RTT passes produce
  // texture data the game reads back, not displayed frames — skipping one
  // corrupts the texture, and letting it advance the FRAMESKIP_1/2 counter
  // can phase-lock the skip onto every *displayed* frame in games that do
  // one RTT pass + one main render per frame.

  if (FB_W_SOF1 & 0x1000000)
  {
    // Render-to-texture: bit 24 in the write address targets the 64-bit
    // texture area (mirrors, TV screens, some menu effects). With the preset
    // on and real geometry submitted, render the frame and copy it back into
    // VRAM at FB_W_SOF1 instead of dropping it / treating it as a 2D present.
    if (RENDER_TO_TEXTURE() && VtxCnt > 0)
    {
      // Target size from the pixel clip registers (extracted manually — see
      // the ISP_BACKGND_T note in DoRender() about bitfields on the Wii).
      u32 xclip = FB_X_CLIP.full;
      u32 yclip = FB_Y_CLIP.full;
      u32 rtt_w = ((xclip >> 16) & 0x7FF) + 1 - (xclip & 0x7FF); // clip max is inclusive
      u32 rtt_h = ((yclip >> 16) & 0x3FF) + 1 - (yclip & 0x3FF);

      // Not every game programs FB_X_CLIP/FB_Y_CLIP for its RTT pass; some
      // leave the previous frame's full-screen clip in place and describe the
      // target through FB_W_LINESTRIDE alone. The old code collapsed anything
      // it didn't like to 8x8, i.e. it rendered a 64-pixel thumbnail and wrote
      // that back as the texture — visually indistinguishable from "RTT does
      // nothing". Derive a usable size instead, and only fall back to 8 when
      // there is genuinely nothing to go on.
      u32 stride_px = ((FB_W_LINESTRIDE & 0x1FF) * 8) / 2; // 8 bytes/unit, 16bpp
      if ((s32)rtt_w < 8 || rtt_w > FB2D_W || rtt_w > (u32)rmode->fbWidth)
        rtt_w = stride_px;                                  // stride wins over a bogus clip
      if ((s32)rtt_w < 8 || rtt_w > FB2D_W || rtt_w > (u32)rmode->fbWidth)
        rtt_w = 8;                                          // nothing usable
      if ((s32)rtt_h < 8)
        rtt_h = 8;
      // Clamp (don't discard) a target taller than what we can render/copy:
      // the top rtt_h lines are still the right pixels, a 8-line stub never is.
      if (rtt_h > FB2D_H)               rtt_h = FB2D_H;
      if (rtt_h > (u32)rmode->efbHeight) rtt_h = (u32)rmode->efbHeight;

      if(DEBUG_MESSAGE() || LOGO_ARMED()) printf("[PATH] RTT: FB_W_SOF1=%08X %ux%u packmode=%d stride=%d VtxCnt=%d\n",
        FB_W_SOF1, rtt_w, rtt_h, (int)(FB_W_CTRL & 7), (int)((FB_W_LINESTRIDE & 0x1FF) * 8), VtxCnt);

      s_rtt_x = xclip & 0x7FF;   // clip ORIGIN: the window's position in the
      s_rtt_y = yclip & 0x3FF;   // pass's screen space (usually, but not
      s_rtt_w = rtt_w;           // always, 0,0)
      s_rtt_h = rtt_h;
      s_rtt_pass = true;
      { const u64 _rt0 = PERF_TICKS(); const u32 _fpg0 = g_fp.gxw; DoRender(); { const u64 _rd = PERF_TICKS() - _rt0; RenderTicks += _rd; TET_REND_DONE(_rd); } g_fp.gxw_rend += g_fp.gxw - _fpg0; }
      s_rtt_pass = false;
      s_sr_path[SR_RTT_RENDER]++;
      return; // not a presented frame: no FrameCount++, display untouched
    }

    // RTT_CARRY_OVERLAY(): don't render this pass to a texture, but hand its
    // geometry to the next display frame as a proper overlay instead of leaving
    // it to leak (see the macro doc at the top of the file). Everything stays in
    // the buffers exactly where it is — only the bookkeeping moves.
    if (RTT_CARRY_OVERLAY() && VtxCnt > 0 && curLST > lists)
    {
      if(DEBUG_MESSAGE() || LOGO_ARMED()) printf("[PATH] RTT-carry: FB_W_SOF1=%08X strips=%d VtxCnt=%d TR=%d\n",
        FB_W_SOF1, (int)(curLST - lists), VtxCnt, TransLST ? (int)(TransLST - lists) : -1);

      carry_lst_end   = curLST;
      carry_trans_lst = TransLST;   // may be 0: an all-opaque carried pass

      // The window this pass was rendering into (same registers the real RTT
      // path reads). Only trusted when it is a real sub-rect; a stale
      // full-screen clip leaves carry_clip_w at 0 and nothing is scissored.
      {
        u32 cx = FB_X_CLIP.full;
        u32 cy = FB_Y_CLIP.full;
        u32 cw = ((cx >> 16) & 0x7FF) + 1 - (cx & 0x7FF);
        u32 ch = ((cy >> 16) & 0x3FF) + 1 - (cy & 0x3FF);
        if ((s32)cw >= 8 && cw <= 1280 && (s32)ch >= 8 && ch <= 1024)
        {
          carry_clip_x = cx & 0x7FF;
          carry_clip_y = cy & 0x3FF;
          carry_clip_w = cw;
          carry_clip_h = ch;
        }
      }

      carry_frame_lst = curLST;     // the display frame starts here
      carry_frame_vtx = curVTX;
      carry_frame_mod = curMod;

      // Give the display frame a clean list-boundary and depth-range slate; the
      // carried pass keeps its own copies above. Vertex/list cursors are NOT
      // rewound — that is the whole point, the geometry has to survive.
      TransLST = 0;  TransVTX = 0;  TransMod = 0;
      PTLST    = 0;  PT_VTX   = 0;  PT_Mod   = 0;
      global_regd = false;
      vtx_min_Z = 131072;
      vtx_max_Z = 0;
      s_sr_path[SR_RTT_CARRY]++;
      return; // no present, no FrameCount++ — this pass was never a frame
    }

    // DEBUG_FB2D(): this pass reached the FRAMEBUFFER_2D() decision — no RTT
    // consumer claimed it — so it is exactly what the preset acts on. Logged
    // here, outside the branch, so the answer is the same whether the preset
    // is on or off. Deliberately ahead of ShouldSkipFrame() below: a skipped
    // frame is still evidence that the game uses this path.
    if (DEBUG_FB2D())
      fb2d_log_candidate(s_did_3d_render, VtxCnt);

    if(FRAMEBUFFER_2D()){
      if (s_did_3d_render)
      {
        if(DEBUG_MESSAGE() || LOGO_ARMED()) printf("[PATH] 2D-after-3D: FB_W_SOF1=%08X FB_R_SOF1=%08X fb_depth=%d VtxCnt=%d\n",
          FB_W_SOF1, FB_R_SOF1, (int)FB_R_CTRL.fb_depth, VtxCnt);
        s_did_3d_render = false;
        gx_sync_pending(); // ASYNC_RENDER(): apply the queued frame's flip first
        fp_GX_DrawDone();
        GX_CopyDisp(frameBuffer[fb], GX_TRUE);

        // Overlay menu: wait for the display copy before painting CPU text
        // into the XFB. Only while the menu is actually up.
        if (InGameMenu_IsOpen())
        {
          fp_GX_DrawDone();
          DrawXfbIngameMenu(frameBuffer[fb]);
        }

        VIDEO_SetNextFramebuffer(frameBuffer[fb]);
        VIDEO_Flush();
        wii_audio_frame();
        // VIDEO_WaitVSync() // Not necessary here (don't block the SH4 thread)
        s_vbl_3d_present = true; // VBL_FB_FIX(): a 3D frame just went out
        FrameCount++;
        s_sr_path[SR_2D_AFTER_3D]++;
        return;
      }

      if (ShouldSkipFrame())
      {
        s_sr_path[SR_2D_SKIPPED]++;
        return;   // skip the 2D present, same as the VBlank() path
      }

      if(DEBUG_MESSAGE() || LOGO_ARMED()) printf("[PATH] 2D-blit: FB_W_SOF1=%08X FB_R_SOF1=%08X fb_depth=%d VtxCnt=%d\n",
        FB_W_SOF1, FB_R_SOF1, (int)FB_R_CTRL.fb_depth, VtxCnt);

      PresentFramebuffer();
      FrameCount++;
      s_sr_path[SR_2D_BLIT]++;
      return;
    } else {
      s_sr_path[SR_BIT24_DROPPED]++;
      return; // just return
    }
  }

  // ── SPLIT_COMPOSE(): multi-pass split-screen composition ──────────────────
  // See the block above DoRender() for the mechanism. A pass that writes only
  // part of the framebuffer is drawn into its band of the EFB and NOT
  // presented; the assembled frame goes out once, when its passes cover the
  // canvas, when the next frame's first pass arrives, or at the vblank.
  if (SPLIT_COMPOSE())
  {
    u32 wx0 = 0, wy0 = 0, wx1 = 0, wy1 = 0, shift = 0;
    u32 rgn[4] = { 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu, 0xFFFFFFFFu }; // "unparsed"
    const bool partial = split_pass_window(&wx0, &wy0, &wx1, &wy1, &shift, rgn);

    // Diagnostic: the first passes after the preset is switched on, then quiet.
    // Everything the decision was made from is here, so a game using a scheme
    // this doesn't recognise can be read straight out of /ndclog.txt.
    {
      const int preset_now = get_split_screen_preset();
      if (preset_now != s_cmp_log_preset) { s_cmp_log_preset = preset_now; s_cmp_log_seen = 0; }
      if (s_cmp_log_seen < SPLIT_LOG_PASSES)
      {
        s_cmp_log_seen++;
        const u32 xc = FB_X_CLIP.full, yc = FB_Y_CLIP.full;
        printf("[2P] pass=%u frame=%u W_SOF1=%08X R_SOF1=%08X stride=%u "
               "XCLIP=%u..%u YCLIP=%u..%u RGNBASE=%08X rgn=%d..%d,%d..%d "
               "PARAMCFG=%08X canvas=%.0fx%.0f -> win=%u..%u,%u..%u shift=%u %s "
               "(active=%d passes=%u strips=%d vtx=%u)\n",
               s_cmp_log_seen, (u32)FrameCount, (u32)FB_W_SOF1, (u32)FB_R_SOF1,
               (u32)((FB_W_LINESTRIDE & 0x1FF) * 8),
               (u32)(xc & 0x7FF), (u32)((xc >> 16) & 0x7FF),
               (u32)(yc & 0x3FF), (u32)((yc >> 16) & 0x3FF),
               (u32)REGION_BASE,
               (int)rgn[0], (int)rgn[2], (int)rgn[1], (int)rgn[3], // -1 = unparsed
               (u32)FPU_PARAM_CFG,
               s_cmp_canvas_w, s_cmp_canvas_h,
               wx0, wx1, wy0, wy1, shift, partial ? "PARTIAL" : "FULL",
               (int)s_cmp_active, s_cmp_passes, (int)(curLST - lists), VtxCnt);
        fflush(stdout); // see the "/ndclog.txt tail is lost without fflush" note
      }
    }

    if (partial)
    {
      s32 dy0 = (s32)wy0 + (s32)shift;
      s32 dy1 = (s32)wy1 + (s32)shift;

      // Landing on ground a pass of the frame in progress already covered means
      // that frame is finished and this pass belongs to the next one. That is
      // what ends the frame for a game whose viewports don't tile the canvas.
      // A shared boundary line is not "covered ground" (see the helper).
      if (split_pass_overlaps_frame((s32)wx0, dy0, (s32)wx1, dy1))
        split_compose_present();

      if (!s_cmp_active)
      {
        // First pass of a composed frame. Its FB_W_SOF1 anchors the frame, so
        // its own placement is 0 by construction; the frameskip verdict is
        // taken once here and applies to every pass of the frame (deciding it
        // per pass would drop half a picture).
        s_cmp_active   = true;
        s_cmp_base     = FB_W_SOF1 & VRAM_MASK;
        s_cmp_passes   = 0;
        s_cmp_skip     = ShouldSkipFrame();
        s_cmp_rc_n     = 0;
        s_cmp_cov_area = 0;
        shift = 0; dy0 = (s32)wy0; dy1 = (s32)wy1;
      }

      s_cmp_passes++;
      if (s_cmp_rc_n < CMP_MAX_RECTS)
      {
        s32 *r = s_cmp_rc[s_cmp_rc_n++];
        r[0] = (s32)wx0; r[1] = dy0; r[2] = (s32)wx1; r[3] = dy1;
      }
      s_cmp_cov_area += (u32)(wx1 - wx0 + 1) * (u32)(dy1 - dy0 + 1);

      if (s_cmp_skip)
      {
        reset_vtx_state();  // whole composed frame is being dropped
        s_sr_path[SR_SPLIT_PARTIAL]++;
        return;
      }

      s_cmp_dx0 = wx0; s_cmp_dx1 = wx1;
      s_cmp_dy0 = (u32)dy0; s_cmp_dy1 = (u32)dy1;
      s_cmp_shift_y = (float)shift;
      s_cmp_pass = true;
      { const u64 _rt0 = PERF_TICKS(); const u32 _fpg0 = g_fp.gxw; DoRender(); { const u64 _rd = PERF_TICKS() - _rt0; RenderTicks += _rd; TET_REND_DONE(_rd); } g_fp.gxw_rend += g_fp.gxw - _fpg0; }          // draws into the band; no copy, no present
      s_cmp_pass = false;
      s_cmp_scissor_on = false;

      // Canvas covered -> show it now rather than waiting for the vblank
      // backstop. 7/8 rather than the whole thing so a split with an unpainted
      // divider between the viewports still counts as complete.
      if (s_cmp_cov_area * 8 >= (u32)(s_cmp_canvas_w * s_cmp_canvas_h) * 7)
        split_compose_present();
      s_sr_path[SR_SPLIT_DRAW]++;
      return;
    }

    // A full-screen pass covers everything anyway (and, since nothing cleared
    // the EFB, it draws straight on top of whatever was composed there), so the
    // composition is over — drop it and take the ordinary single-pass path,
    // whose own copy presents the result.
    s_cmp_active    = false;
    s_cmp_passes    = 0;
    s_cmp_vb_passes = 0xFFFFFFFFu;
  }

  // ── Frame-skip early-out (3D display frames only, see NOTE above) ─────────
  if (ShouldSkipFrame())
  {
    reset_vtx_state();   // discard this frame's geometry; free the buffers
    s_sr_path[SR_SKIPPED]++;
    return;              // no GX calls — saves ~10-15 ms on a heavy frame
  }

  if(DEBUG_MESSAGE() || LOGO_ARMED()) printf("[PATH] 3D: FB_W_SOF1=%08X FB_R_SOF1=%08X VtxCnt=%d lists=%d\n",
    FB_W_SOF1, FB_R_SOF1, VtxCnt, (int)(curLST - lists));

  { const u64 _rt0 = PERF_TICKS(); const u32 _fpg0 = g_fp.gxw; DoRender(); { const u64 _rd = PERF_TICKS() - _rt0; RenderTicks += _rd; TET_REND_DONE(_rd); } g_fp.gxw_rend += g_fp.gxw - _fpg0; }

  FrameCount++;
  s_sr_path[SR_RENDER]++;
}

void EndRender() {}



// ============================
// VertexDecoder struct: Handles the accumulation of vertex data into strips.
// ============================

// TA_LIST_DEBUG_LOG: when did each list actually open and close, and at which
// strip? Two lines per list per frame, rate-limited, so it can ride along in a
// build that is otherwise quiet.
//
// This is the other half of the Headhunter question. PCW_LIST() fixes the
// PICTURE by honouring each polygon's own ListType; this says whether the TA
// was right to file them where it did. Expect, for a frame of that menu:
//   start lt=0 @0 ... end lt=0 @18   (18 strips in the opaque list)
//   start lt=2 @18 ... end lt=2 @18  (translucent list opened EMPTY, at the end)
// which means the game never sent an End Of List before its translucent
// polygons - our TA is doing what the hardware doc says (ListType is only read
// at list start), so either the doc is wrong or something upstream is being
// missed. Set back to 0 once the answer is in.
#define TA_LIST_DEBUG_LOG 0
#if TA_LIST_DEBUG_LOG
static u32 s_talist_lines = 0;
#define TA_LIST_MAX_LINES 60
#endif

struct VertexDecoder
{
  // list handling
  __forceinline static void StartList(u32 ListType)
  {
#if TA_LIST_DEBUG_LOG
    if (s_talist_lines < TA_LIST_MAX_LINES)
    {
      s_talist_lines++;
      printf("[TALIST] start lt=%u @strip %d\n",
             (unsigned)ListType, (int)(curLST - lists));
      fflush(stdout);
    }
#endif
    if (ListType == ListType_Translucent)
    {
      TransLST = curLST;
      TransVTX = curVTX;
      TransMod = curMod;
    }
    else if (ListType == ListType_Punch_Through)
    {
      PTLST = curLST;
      PT_VTX = curVTX;
      PT_Mod = curMod;
    }
    else if (ListType == ListType_Opaque)
    {
      // LIST_ORDER(): only meaningful when this fires AFTER the translucent
      // list has already opened — a game submitting OP first (the usual order)
      // leaves OpaqueLST below TransLST and the draw path ignores it entirely.
      OpaqueLST = curLST;
      OpaqueVTX = curVTX;
      OpaqueMod = curMod;
    }
  }
  __forceinline static void EndList(u32 ListType)
  {
#if TA_LIST_DEBUG_LOG
    if (s_talist_lines < TA_LIST_MAX_LINES)
    {
      s_talist_lines++;
      printf("[TALIST] end   lt=%u @strip %d%s\n",
             (unsigned)ListType, (int)(curLST - lists),
             s_talist_lines == TA_LIST_MAX_LINES ? "  (budget spent)" : "");
      fflush(stdout);
    }
#endif
  }

  // FLOAT_COLOR_FIX(): saturating version of FLCOL(), see the macro doc.
  static u32 FLCOL_SAT(const float *col)
  {
    s32 A = (s32)(col[0] * 255.0f);
    s32 R = (s32)(col[1] * 255.0f);
    s32 G = (s32)(col[2] * 255.0f);
    s32 B = (s32)(col[3] * 255.0f);

    if (!s_flcol_used_logged)
    {
      s_flcol_used_logged = true;
      printf("[flcol] float vertex colours in use, clamp active\n");
      fflush(stdout);
    }
    // One test for the usual case: all four already inside 0..255.
    if ((u32)(A | R | G | B) > 255u)
    {
      if ((R | G | B) < 0 && !s_flcol_neg_logged)
      {
        s_flcol_neg_logged = true;
        printf("[flcol] negative colour clamped to 0: A=%f R=%f G=%f B=%f\n",
               col[0], col[1], col[2], col[3]);
        fflush(stdout);
      }
      colclamp(0, 255, A);
      colclamp(0, 255, R);
      colclamp(0, 255, G);
      colclamp(0, 255, B);
    }
    return ((u32)A << 24) | ((u32)B << 16) | ((u32)G << 8) | (u32)R;
  }

  static u32 FLCOL(float *col)
  {
    if (g_float_color_fix_cached)
      return FLCOL_SAT(col);

    u32 A = col[0] * 255;
    u32 R = col[1] * 255;
    u32 G = col[2] * 255;
    u32 B = col[3] * 255;
    if (A > 255)
      A = 255;
    if (R > 255)
      R = 255;
    if (G > 255)
      G = 255;
    if (B > 255)
      B = 255;

    return (A << 24) | (B << 16) | (G << 8) | R;
  }
  // Real PVR Intensity (Gouraud) mode: each vertex carries a scalar intensity;
  // the final RGB is the polygon's FaceColor (curFaceColor*, set by
  // AppendPolyParam1/2B/4B) scaled by that intensity. Alpha comes straight
  // from curFaceColorA, not from the intensity scalar. Gated behind
  // g_vertex_color_cached (refreshed once per frame in reset_vtx_state(),
  // see its decl above) — off keeps the original flat grayscale behavior
  // untouched for every game that hasn't opted in.
  static u32 INTESITY(float inte)
  {
    if (!g_vertex_color_cached)
    {
      u32 C = inte * 255;
      if (C > 255)
        C = 255;
      return (0xFF << 24) | (C << 16) | (C << 8) | (C);
    }

    s32 R = (s32)(curFaceColorR * inte * 255.0f);
    s32 G = (s32)(curFaceColorG * inte * 255.0f);
    s32 B = (s32)(curFaceColorB * inte * 255.0f);
    s32 A = (s32)(curFaceColorA * 255.0f);
    colclamp(0, 255, R);
    colclamp(0, 255, G);
    colclamp(0, 255, B);
    colclamp(0, 255, A);
    return ((u32)A << 24) | ((u32)B << 16) | ((u32)G << 8) | (u32)R;
  }

  // Offset-color flavor of INTESITY(): the vertex's offset intensity scalar
  // scales the polygon's FaceOffset color (curFaceOffs*, set by
  // AppendPolyParam2B). Alpha is left 0 — the offset TEV stage only adds RGB
  // and passes the previous stage's alpha through. Callers only invoke this
  // when curPolyOffsMask is set, so OFFSET_COLOR_FIX() is already known on.
  static u32 OFFS_INTESITY(float inte)
  {
    s32 R = (s32)(curFaceOffsR * inte * 255.0f);
    s32 G = (s32)(curFaceOffsG * inte * 255.0f);
    s32 B = (s32)(curFaceOffsB * inte * 255.0f);
    colclamp(0, 255, R);
    colclamp(0, 255, G);
    colclamp(0, 255, B);
    return ((u32)B << 16) | ((u32)G << 8) | (u32)R;
  }

  // [OVF] DEBUG (2026-11-06, Maximum Speed: far scenery missing). The 38K
  // vertex cap below calls reset_vtx_state(), which DISCARDS every strip already
  // collected for the frame (and the dynamic near/far range with it); whatever
  // the game submits afterwards is all that gets drawn. A scene that is simply
  // big enough to hit it loses its first half.
  // OFF: never fired in Maximum Speed (ovf_total=0), safe to re-enable (if(1)).
  static void dbg_vtx_overflow()
  {
    g_dbg_vtx_ovf++;
    if (0)
    {
      if (g_dbg_vtx_ovf <= 30 || (g_dbg_vtx_ovf % 100) == 0)
      {
        printf("[OVF] #%u vertex cap hit: vtx=%d/%d strips=%d/%d params=%d TransLST=%d PTLST=%d frame=%u "
               "-> reset_vtx_state() DROPS the frame collected so far\n",
               g_dbg_vtx_ovf, (int)(curVTX - vertices), (int)(sizeof(vertices) / sizeof(vertices[0])),
               (int)(curLST - lists), (int)(sizeof(lists) / sizeof(lists[0])),
               (int)(curMod - listModes),
               TransLST ? (int)(TransLST - lists) : -1,
               PTLST    ? (int)(PTLST    - lists) : -1,
               (u32)FrameCount);
        fflush(stdout);
      }
    }
  }

  // Polys
#define glob_param_bdc                 \
  if ((curVTX - vertices) > 38 * 1024) \
  {                                    \
    dbg_vtx_overflow();                \
    reset_vtx_state();                 \
  }                                    \
  global_regd = true;                  \
  curMod->pcw = pp->pcw;               \
  curMod->isp = pp->isp;               \
  curMod->tsp = pp->tsp;               \
  curMod->tcw = pp->tcw;               \
  if (g_split_screen_cached || g_rtt_keep_cached || SCOPE_DEBUG_LOG || LOGO_DEBUG_LOG || g_scene_log_cached) \
    listTileClip[curMod - listModes] = ta_tileclip; \
  /* FOG(): with the offset colour dropped, keep its ALPHA anyway - that is the per-vertex fog coefficient. */ \
  curPolyOffsMask = pp->pcw.Offset ? (g_offset_color_fix_cached ? 0xFFFFFFFFu : (g_fog_cached ? 0xFF000000u : 0u)) : 0u;

  __forceinline static void fastcall AppendPolyParam0(TA_PolyParam0 *pp)
  {
    glob_param_bdc;
  }
  __forceinline static void fastcall AppendPolyParam1(TA_PolyParam1 *pp)
  {
    glob_param_bdc;
    curFaceColorR = pp->FaceColorR;
    curFaceColorG = pp->FaceColorG;
    curFaceColorB = pp->FaceColorB;
    curFaceColorA = pp->FaceColorA;
    // Type 1 carries no face offset color — clear the scratch so a stale
    // value from an earlier Type 2 polygon can't leak into OFFS_INTESITY().
    curFaceOffsR = curFaceOffsG = curFaceOffsB = 0.0f;
  }
  __forceinline static void fastcall AppendPolyParam2A(TA_PolyParam2A *pp)
  {
    glob_param_bdc;
  }
  __forceinline static void fastcall AppendPolyParam2B(TA_PolyParam2B *pp)
  {
    curFaceColorR = pp->FaceColorR;
    curFaceColorG = pp->FaceColorG;
    curFaceColorB = pp->FaceColorB;
    curFaceColorA = pp->FaceColorA;
    // Face offset (specular) color, consumed by OFFS_INTESITY() when
    // OFFSET_COLOR_FIX() is on. Offset alpha is not used by the hardware.
    curFaceOffsR = pp->FaceOffsetR;
    curFaceOffsG = pp->FaceOffsetG;
    curFaceOffsB = pp->FaceOffsetB;
  }
  __forceinline static void fastcall AppendPolyParam3(TA_PolyParam3 *pp)
  {
    glob_param_bdc;
  }
  __forceinline static void fastcall AppendPolyParam4A(TA_PolyParam4A *pp)
  {
    glob_param_bdc;
  }
  __forceinline static void fastcall AppendPolyParam4B(TA_PolyParam4B *pp)
  {
    // Only volume 0's face color is used: AppendPolyVertex10/13A/14A (the
    // intensity vertex handlers for two-volume polys) only ever read
    // BaseInt0, never blending in volume 1.
    curFaceColorR = pp->FaceColor0R;
    curFaceColorG = pp->FaceColor0G;
    curFaceColorB = pp->FaceColor0B;
    curFaceColorA = pp->FaceColor0A;
    // Type 4 carries no face offset color (see Type 1 note above).
    curFaceOffsR = curFaceOffsG = curFaceOffsB = 0.0f;
  }

  // Poly Strip handling
  // UPDATE SPRITES ON EDIT !
  __forceinline static void StartPolyStrip()
  {
    curLST->ptr = curVTX;
    g_ta_strip_open = true; // TA_ARENA_FIX(): reset_vtx_state() carries it
  }

  __forceinline static void EndPolyStrip()
  {
    g_ta_strip_open = false;
    // TA_ARENA_FIX(): record the strip only if its count is one the draw loop
    // can walk (0..0x7FFF, its flagged-count mask) and both arenas still have
    // a slot after this one. The last lists[]/listModes[] slot is never
    // advanced past, so StartPolyStrip / glob_param_bdc always write in bounds.
    if (g_ta_arena_cached)
    {
      const s32 n = (s32)(curVTX - curLST->ptr);
      if (g_ta_full || (u32)n > 0x7FFFu || curLST >= lists + TA_LST_N - 1 ||
          (global_regd && curMod >= listModes + TA_MOD_N - 1))
      {
        ta_strip_drop(n);
        return;
      }
    }
    curLST->count = (curVTX - curLST->ptr);
    if (global_regd)
    {
      curLST->count |= 0x80000000;
      global_regd = false;
      curMod++;
    }
    curLST++;
  }

// Standard vertex projection macro. PVR 'Z' is actually 1/W.
//
// Guard against zero/negative/NaN Z values that can arrive when the game reads
// back EFB (framebuffer) data that the emulator hasn't rendered yet (e.g.
// Castlevania: Resurrection shadow/reflection pass).  A bad Z causes W=1/Z to
// become infinity or NaN, which then corrupts vtx_min_Z / vtx_max_Z, blows up
// the projection matrix in DoRender(), and ultimately desyncs the GX FIFO
// producing "GFX Fifo Opcode unknown (0x64)".
//
// Clamping to 0.0001f keeps W finite and pushes the vertex safely to the far
// plane where it is invisible but harmless.
//
// NOTE: the comparison below is intentionally "_z >= 0.0001f" (not "_z < 0.0001f")
// so that NaN falls into the clamp. Per IEEE-754, every relational comparison
// against NaN is false, so "NaN < 0.0001f" is false and a "<"-based ternary lets
// NaN pass through unclamped, defeating the whole point of this guard.
// FIXED_DEPTH_*(): with fixed near/far planes the scene range is never used,
// so the min/max tracking (2 float compares + branches on EVERY TA vertex,
// including sprites) is skipped entirely. g_fixed_depth_cached is refreshed
// once per frame in reset_vtx_state() like the other cached preset flags.
#define vert_base(dst, _x, _y, _z) /*VertexCount++;*/         \
  float _safe_z = (_z >= g_vert_z_clamp) ? _z : g_vert_z_clamp; \
  float W = 1.0f / _safe_z;                                   \
  /* [DEPTH] debug: raw 1/W census, OFF (if(0)), see the [DEPTH] line. */ \
  if (0)                                                      \
  {                                                           \
    if (!(_z >= 0.0001f))  g_dbg_z_lt4++;                     \
    if (!(_z >= 0.00001f)) g_dbg_z_lt5++;                     \
    if (!(_z > 0.0f))      g_dbg_z_zero++;                    \
  }                                                           \
  /* INF_VTX: NaN/negative 1/W were clamped above, so W is 0 */\
  /* only for 1/W = +inf. Flag the frame; the strip loop cuts */\
  /* such vertices out (it scans only flagged frames). */     \
  if (!(W > 0.0f))                                            \
    g_inf_vtx_seen = true;                                    \
  curVTX[dst].x = VTX_TFX(_x) * W;                           \
  curVTX[dst].y = VTX_TFY(_y) * W;                           \
  if (!g_fixed_depth_cached)                                  \
  {                                                           \
    if (W > 0.0f && W < vtx_min_Z)                           \
      vtx_min_Z = W;                                          \
    if (W > 0.0f && W > vtx_max_Z)                           \
      vtx_max_Z = W;                                          \
  }                                                           \
  curVTX[dst].z = W; /*Linearly scaled later*/

  // Poly Vertex handlers
  // TA_ARENA_FIX(): every poly vertex handler (all 15 types; the 64-byte ones
  // in their A half) starts here, so this is the one vertex-arena stop for
  // polys. g_ta_vtx_stop is 0xFFFFFFFF with the preset off: never taken.
#define vert_cvt_base \
  if ((u32)curVTX > g_ta_vtx_stop) ta_vtx_full(); \
  vert_base(0, vtx->xyz[0], vtx->xyz[1], vtx->xyz[2])

  // Handlers for various PVR vertex types (Packed color, Float color, Intensity, etc.)
  //(Non-Textured, Packed Color)
  __forceinline static void AppendPolyVertex0(TA_Vertex0 *vtx)
  {
    vert_cvt_base;
    curVTX->col = ABGR8888(vtx->BaseCol);
    curVTX->spc = 0; // non-textured: no offset color on PVR

    curVTX++;
  }

  //(Non-Textured, Floating Color)
  __forceinline static void AppendPolyVertex1(TA_Vertex1 *vtx)
  {
    vert_cvt_base;
    curVTX->col = FLCOL(&vtx->BaseA);
    curVTX->spc = 0;

    curVTX++;
  }

  //(Non-Textured, Intensity)
  __forceinline static void AppendPolyVertex2(TA_Vertex2 *vtx)
  {
    vert_cvt_base;
    curVTX->col = INTESITY(vtx->BaseInt);
    curVTX->spc = 0;

    curVTX++;
  }

  //(Textured, Packed Color)
  __forceinline static void AppendPolyVertex3(TA_Vertex3 *vtx)
  {
    vert_cvt_base;
    curVTX->col = ABGR8888(vtx->BaseCol);
    curVTX->spc = ABGR8888(vtx->OffsCol) & curPolyOffsMask;

    curVTX->u = vtx->u;
    curVTX->v = vtx->v;

    curVTX++;
  }

  //(Textured, Packed Color, 16bit UV)
  __forceinline static void AppendPolyVertex4(TA_Vertex4 *vtx)
  {
    vert_cvt_base;
    curVTX->col = ABGR8888(vtx->BaseCol);
    curVTX->spc = ABGR8888(vtx->OffsCol) & curPolyOffsMask;

    curVTX->u = CVT16UV(vtx->u);
    curVTX->v = CVT16UV(vtx->v);

    curVTX++;
  }

  //(Textured, Floating Color)
  __forceinline static void AppendPolyVertex5A(TA_Vertex5A *vtx)
  {
    vert_cvt_base;

    curVTX->u = vtx->u;
    curVTX->v = vtx->v;
  }
  __forceinline static void AppendPolyVertex5B(TA_Vertex5B *vtx)
  {
    curVTX->col = FLCOL(&vtx->BaseA);
    curVTX->spc = curPolyOffsMask ? FLCOL(&vtx->OffsA) : 0;
    curVTX++;
  }

  //(Textured, Floating Color, 16bit UV)
  __forceinline static void AppendPolyVertex6A(TA_Vertex6A *vtx)
  {
    vert_cvt_base;

    curVTX->u = CVT16UV(vtx->u);
    curVTX->v = CVT16UV(vtx->v);
  }
  __forceinline static void AppendPolyVertex6B(TA_Vertex6B *vtx)
  {
    curVTX->col = FLCOL(&vtx->BaseA);
    curVTX->spc = curPolyOffsMask ? FLCOL(&vtx->OffsA) : 0;
    curVTX++;
  }

  //(Textured, Intensity)
  __forceinline static void AppendPolyVertex7(TA_Vertex7 *vtx)
  {
    vert_cvt_base;
    curVTX->u = vtx->u;
    curVTX->v = vtx->v;

    curVTX->col = INTESITY(vtx->BaseInt);
    curVTX->spc = curPolyOffsMask ? OFFS_INTESITY(vtx->OffsInt) : 0;

    curVTX++;
  }

  //(Textured, Intensity, 16bit UV)
  __forceinline static void AppendPolyVertex8(TA_Vertex8 *vtx)
  {
    vert_cvt_base;
    curVTX->col = INTESITY(vtx->BaseInt);
    curVTX->spc = curPolyOffsMask ? OFFS_INTESITY(vtx->OffsInt) : 0;

    curVTX->u = CVT16UV(vtx->u);
    curVTX->v = CVT16UV(vtx->v);

    curVTX++;
  }

  //(Non-Textured, Packed Color, with Two Volumes)
  __forceinline static void AppendPolyVertex9(TA_Vertex9 *vtx)
  {
    vert_cvt_base;
    curVTX->col = ABGR8888(vtx->BaseCol0);
    curVTX->spc = 0;

    curVTX++;
  }

  //(Non-Textured, Intensity,	with Two Volumes)
  __forceinline static void AppendPolyVertex10(TA_Vertex10 *vtx)
  {
    vert_cvt_base;
    curVTX->col = INTESITY(vtx->BaseInt0);
    curVTX->spc = 0;

    curVTX++;
  }

  //(Textured, Packed Color,	with Two Volumes)
  __forceinline static void AppendPolyVertex11A(TA_Vertex11A *vtx)
  {
    vert_cvt_base;

    curVTX->u = vtx->u0;
    curVTX->v = vtx->v0;

    curVTX->col = ABGR8888(vtx->BaseCol0);
    curVTX->spc = ABGR8888(vtx->OffsCol0) & curPolyOffsMask;
  }
  __forceinline static void AppendPolyVertex11B(TA_Vertex11B *vtx)
  {
    curVTX++;
  }

  //(Textured, Packed Color, 16bit UV, with Two Volumes)
  __forceinline static void AppendPolyVertex12A(TA_Vertex12A *vtx)
  {
    vert_cvt_base;

    curVTX->u = CVT16UV(vtx->u0);
    curVTX->v = CVT16UV(vtx->v0);

    curVTX->col = ABGR8888(vtx->BaseCol0);
    curVTX->spc = ABGR8888(vtx->OffsCol0) & curPolyOffsMask;
  }
  __forceinline static void AppendPolyVertex12B(TA_Vertex12B *vtx)
  {
    curVTX++;
  }

  //(Textured, Intensity,	with Two Volumes)
  __forceinline static void AppendPolyVertex13A(TA_Vertex13A *vtx)
  {
    vert_cvt_base;
    curVTX->u = vtx->u0;
    curVTX->v = vtx->v0;
    curVTX->col = INTESITY(vtx->BaseInt0);
    curVTX->spc = curPolyOffsMask ? OFFS_INTESITY(vtx->OffsInt0) : 0;
  }
  __forceinline static void AppendPolyVertex13B(TA_Vertex13B *vtx)
  {
    curVTX++;
  }

  //(Textured, Intensity, 16bit UV, with Two Volumes)
  __forceinline static void AppendPolyVertex14A(TA_Vertex14A *vtx)
  {
    vert_cvt_base;
    curVTX->u = CVT16UV(vtx->u0);
    curVTX->v = CVT16UV(vtx->v0);
    curVTX->col = INTESITY(vtx->BaseInt0);
    curVTX->spc = curPolyOffsMask ? OFFS_INTESITY(vtx->OffsInt0) : 0;
  }
  __forceinline static void AppendPolyVertex14B(TA_Vertex14B *vtx)
  {
    curVTX++;
  }

  // Sprites
  __forceinline static void AppendSpriteParam(TA_SpriteParam *spr)
  {
    TA_SpriteParam *pp = spr;
    glob_param_bdc;
    // Sprites carry one packed offset color in the header, shared by all 4
    // vertices (masked to 0 when PCW.Offset is off or the fix is disabled).
    curSpriteSpc = ABGR8888(pp->OffsCol) & curPolyOffsMask;
    // Sprites have no per-vertex colour: this one header value is the colour
    // of all four corners. White when the preset is off = the old hardcode.
    curSpriteCol = g_sprite_color_cached ? ABGR8888(pp->BaseCol) : 0xFFFFFFFFu;
  }

// Sprite Vertex Handlers
/*
__forceinline
static void AppendSpriteVertex0A(TA_Sprite0A* sv)
{

}
__forceinline
static void AppendSpriteVertex0B(TA_Sprite0B* sv)
{

}
*/
#define sprite_uv(indx, u_name, v_name) \
  curVTX[indx].u = CVT16UV(sv->u_name); \
  curVTX[indx].v = CVT16UV(sv->v_name);

  // Sprites are converted to 4-vertex triangle strips.
  __forceinline static void AppendSpriteVertexA(TA_Sprite1A *sv)
  {
    // TA_ARENA_FIX(): a sprite writes curVTX[0..3] across A and B, and the
    // stop leaves exactly 4 slots after it.
    if ((u32)curVTX > g_ta_vtx_stop)
      ta_vtx_full();
    StartPolyStrip();
    curVTX[0].col = curSpriteCol;
    curVTX[1].col = curSpriteCol;
    curVTX[2].col = curSpriteCol;
    curVTX[3].col = curSpriteCol;
    curVTX[0].spc = curSpriteSpc;
    curVTX[1].spc = curSpriteSpc;
    curVTX[2].spc = curSpriteSpc;
    curVTX[3].spc = curSpriteSpc;

    {
      vert_base(2, sv->x0, sv->y0, sv->z0);
    }
    {
      vert_base(3, sv->x1, sv->y1, sv->z1);
    }

    curVTX[1].x = sv->x2;
  }
  __forceinline static void AppendSpriteVertexB(TA_Sprite1B *sv)
  {

    {
      vert_base(1, curVTX[1].x, sv->y2, sv->z2);
    }
    {
      vert_base(0, sv->x3, sv->y3, sv->z2);
    }

    sprite_uv(2, u0, v0);
    sprite_uv(3, u1, v1);
    sprite_uv(1, u2, v2);
    sprite_uv(0, u0, v2); // or sprite_uv(u2,v0); ?

    curVTX += 4;
    //			VertexCount+=4;

    // EndPolyStrip();
    g_ta_strip_open = false;
    // TA_ARENA_FIX(): same arena checks as EndPolyStrip (the count is always 4).
    if (g_ta_arena_cached &&
        (g_ta_full || curLST >= lists + TA_LST_N - 1 ||
         (global_regd && curMod >= listModes + TA_MOD_N - 1)))
    {
      ta_strip_drop((s32)(curVTX - curLST->ptr));
      return;
    }
    curLST->count = 4;
    if (global_regd)
    {
      curLST->count |= 0x80000000;
      global_regd = false;
      curMod++;
    }
    curLST++;
  }

  // ModVolumes
  __forceinline static void AppendModVolParam(TA_ModVolParam *modv)
  {
  }

  // ModVol Strip handling
  __forceinline static void StartModVol(TA_ModVolParam *param)
  {
    g_scn_mv_hdr[(param->pcw.ListType & 2) ? 1 : 0]++; // [SCN] MODVOL
  }
  __forceinline static void ModVolStripEnd()
  {
  }

  // Mod Volume Vertex handlers
  __forceinline static void AppendModVolVertexA(TA_ModVolA *mvv)
  {
    g_scn_mv_tri++; // [SCN] MODVOL
  }
  __forceinline static void AppendModVolVertexB(TA_ModVolB *mvv)
  {
  }
  __forceinline static void SetTileClip(u32 xmin, u32 ymin, u32 xmax, u32 ymax)
  {
    // User Tile Clip control parameter: rect in 32-pixel tile units, max
    // inclusive (already masked to 6/5 bits by the ta.h caller).
    ta_tileclip_rect = (xmin << 24) | (ymin << 16) | (xmax << 8) | ymax;
    ta_tileclip      = (ta_tileclip & 0xC0000000u) | ta_tileclip_rect;
  }
  __forceinline static void TileClipMode(u32 mode)
  {
    // PCW.User_Clip of a global param — ta.h only calls this when Group_En=1,
    // so the mode persists across ungrouped params like real hardware.
    ta_tileclip = (mode << 30) | ta_tileclip_rect;
  }
  // Misc
  __forceinline static void ListCont()
  {
  }
  __forceinline static void ListInit()
  {
  // reset_vtx_state();
    // ta.h drops StripStarted here without an EndPolyStrip: no strip is open
    // any more, so reset_vtx_state() must not carry one (TA_ARENA_FIX()).
    g_ta_strip_open = false;
  }
  __forceinline static void SoftReset()
  {
  // reset_vtx_state();
    g_ta_strip_open = false; // same as ListInit
  }
};
// Setup related

// ============================
// Vertex Decoding-Converting
// ============================

void SetFpsText(char *text)
{
  strcpy(fps_text, text);
  // No printf here: the text contains literal '%' so printf(text) is UB
  // (it mangled/doubled the line in the log), and SPG.cpp already prints
  // the same string with a newline right after calling us.
  // if (!IsFullscreen)
  {
    // SetWindowText((HWND)emu.GetRenderTarget(), fps_text);
  }
}

// ============================
// Initialize the Wii Video and GX subsystem.
// ============================

bool InitRenderer()
{
  // Diagnostic file logger
  printf("Log to file check ndclog.txt\n");
#if (SCOPE_DEBUG_LOG || RTT_DEBUG_LOG) && SCOPE_LOG_TO_CONSOLE
  // Deliberately NOT redirecting: the whole point of the [SS] capture is to read
  // it live. Everything keeps going wherever libogc's stdout points (Dolphin log
  // window / USB Gecko). Restore the redirect by setting SCOPE_LOG_TO_CONSOLE 0.
  printf("[Init Renderer] Logging to console (ndclog.txt redirect skipped)\n");
#else
  // "a", not "w": wii_boot_log() has already appended this run's boot section
  // (device mounts, MEM2 budget) to the same file, and wii_boot_log_reset()
  // truncated it once at start-up. Opening with "w" here would wipe exactly the
  // lines a start-up bug report needs. Tell the boot logger to stop touching
  // the file first - from here on stdout IS that file, and a second handle
  // appending to it would interleave two write positions.
  wii_boot_log_stop();
  freopen("/ndclog.txt", "a", stdout);
  printf("[Init Renderer] Logging started\n");
  // Land this one immediately: it is the marker that says the renderer was
  // reached at all, which is the first thing to check when a log stops early.
  fflush(stdout);
#endif
#if SCOPE_DEBUG_LOG
  // Unambiguous marker: if this line never appears, the build did not pick up
  // SCOPE_DEBUG_LOG and there is no point looking for [SS] lines at all.
  printf("[SS] scope pass logger ARMED (burst=%d, quiet=%d passes, heartbeat=%d)\n",
         SS_BURST, SS_QUIET_PASSES, SS_HEARTBEAT);
  fflush(stdout);
#endif
#if AUTOSORT_DEBUG_LOG
  // If this line is missing from ndclog.txt the build did not pick up
  // AUTOSORT_DEBUG_LOG and there is no point looking for [AS] lines.
  printf("[AS] autosort probe ARMED (burst=%d, quiet=%d frames, grid=%dx%d)\n",
         AS_DBG_BURST, AS_DBG_QUIET, AS_DBG_GRID_X, AS_DBG_GRID_Y);
  fflush(stdout);
#endif
#if LOGO_DEBUG_LOG
  // If this line is missing from ndclog.txt the build did not pick up
  // LOGO_DEBUG_LOG and there is no point looking for [LOGO] lines.
  printf("[LOGO] boot-screen probe ARMED (every pass up to %d, then 1 in %d until pass %d, heartbeat=%d)\n",
         LOGO_HEAD_PASSES, LOGO_EVERY, LOGO_LAST_PASS, LOGO_HEARTBEAT);
  fflush(stdout);
#endif
#if SCENE_DEBUG_LOG
  // If this line is missing from ndclog.txt, scene_log was OFF at boot (menu
  // row SCENE LOG on page 8 LOGS, or scene_log=on in game_presets.cfg) and
  // there is no point looking for [SCN] lines.
  if (SCENE_LOG())
  {
    printf("[SCN] scene pass logger ARMED v3 (burst=%d, quiet=%d passes, heartbeat=%d, + scene cuts)\n",
           SCN_BURST, SCN_QUIET_PASSES, SCN_HEARTBEAT);
    fflush(stdout);
  }
#endif
  // [P4] palette-texture decode census (Super Puzzle Fighter: 4bpp_optimized /
  // ci4_fast collapse the FPS, i4_stub is fine). OFF (2026-11-13): answered, see
  // the [P4] header above SetTextureParams() -> PAL_STRIDE_FIX(). Flip with
  // p4_render_tick(), p4_bind() and p4_decoded().
  if (0)
  {
    printf("[P4] palette-texture census ARMED ([P4] 4bpp/8bpp window every %d renders when a palette "
           "texture was bound; [P4D] per decode: first %d per kind, then every 100th; "
           "4bpp=%d 8bpp=%d tex_cache=%d)\n",
           P4_WINDOW, P4_DETAIL, get_4bpp_preset(), get_8bpp_preset(), get_texture_cache_preset());
    fflush(stdout);
  }
  // [TET] Sega Tetris slowdown probe: if this line is missing from ndclog.txt
  // the build did not pick it up. Off with tet_census_pass() (if(0)); flip both together.
  if (0)
  {
    printf("[TET] census ARMED (report every %d passes: [TET] time split + heaviest pass + fill, "
           "[TETS] by state, [TETT] by texture)\n", TET_WINDOW);
    fflush(stdout);
  }
  // If this line is missing from ndclog.txt the build did not pick up the
  // [DEPTH]/[OVF] census (DoRender + glob_param_bdc), and there is nothing to look for.
  // OFF with the census itself (if(0)); flip both together.
  if (0)
  {
    printf("[DEPTH] census ARMED ([DEPTH] first 6 renders then every 120th; [OVF] on every 38K vertex-cap wipe)\n");
    fflush(stdout);
  }
  // [TOYR] Toy Racer flicker census (toyr_census_pass, StartRender_inner): if this
  // line is missing from ndclog.txt the build did not pick it up. Flip with it.
  if (0)
  {
    printf("[TOYR] census ARMED v2 (per PARAM_BASE role; first %d passes, %d-pass SAMPLE every %d, "
           "anomalies EMPTY/RET/GONE/JUMP/SKIP/DEC/SLOW/VFB/ARENA, [TOYRD] detail under the first 80; "
           "[TOYR] WIN summary every %d passes; vbl_fb_fix=%d)\n",
           TOYR_BASELINE, TOYR_SAMPLE, TOYR_WINDOW, TOYR_WINDOW, get_vbl_fb_fix_preset());
    fflush(stdout);
  }
  // [TACTX] (StartRender wrapper, issue #16 flicker): OFF with tactx_log()
  // (see there); flip both together.
  if (0)
  {
    printf("[TACTX] ARMED (line per render that finds a TA_LIST_INIT mark or an open strip, "
           "first 100 then every 50th; ta_ctx_fix=%d)\n", get_ta_ctx_fix_preset());
    fflush(stdout);
  }
  // [VPS] viewport-per-render census (Magforce 2P flicker, vps_census() above
  // StartRender): OFF with vps_census() (answered, see there); flip both together.
  if (0)
  {
    printf("[VPS] census ARMED (burst of 20 consecutive renders every 400 (40 max), "
           "[VPS] NEW line per novel clip/SOF1/ctx signature (120 max), WIN every 240 renders)\n");
    fflush(stdout);
  }
  // [MAD] census (DoRender, issue #16): if this line is missing from ndclog.txt
  // the build did not pick it up. OFF with the census itself; flip both together.
  if (0)
  {
    printf("[MAD] census ARMED ([MAD] line on every render with an anomaly, first 200 then every 10th; "
           "heartbeat every 120 renders; up to 3 strip dumps per line)\n");
    fflush(stdout);
  }
  // Obtain the preferred video mode from the system
  // This will correspond to the settings in the Wii menu
  rmode = VIDEO_GetPreferredMode(NULL);

  // Adjust video mode based on region.
  switch (rmode->viTVMode >> 2)
  {
  case VI_NTSC: // 480 lines (NTSC 60hz)
    break;
  case VI_PAL: // 576 lines (PAL 50hz)
    rmode = &TVPal576IntDfScale;
    rmode->xfbHeight = 480;
    rmode->viYOrigin = (VI_MAX_HEIGHT_PAL - 480) / 2;
    rmode->viHeight = 480;
    break;
  default: // 480 lines (PAL 60Hz)
    break;
  }

  // Force single-sample, full 24-bit colour. rmode->aa selects a
  // 16-bit (RGB565) EFB further below, which dithers to hide banding —
  // that dither noise was previously masked by the deflicker blur and
  // becomes visible once the blur is removed. Pixel accuracy matters
  // more here than the TV anti-aliasing this mode is meant for.
  // rmode->aa = GX_FALSE;

  // Set up the video registers with the chosen mode (devkit wii example)
  VIDEO_Configure(rmode);

  // Allocate memory for the display in the uncached region (devkit wii example)
  // allocate 2 framebuffers for double buffering
  frameBuffer[0] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
  frameBuffer[1] = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
  
  // Set up the video registers with the chosen mode (devkit wii example)
  VIDEO_Configure(rmode);
  // Tell the video hardware where our display memory is (devkit wii example)
  VIDEO_SetNextFramebuffer(frameBuffer[fb]);
  // Make the display visible or invisible (devkit wii example)
  VIDEO_SetBlack(TRUE); // FALSE doesn't seems to change anything here
  // Flush the video register changes to the hardware (devkit wii example)
  VIDEO_Flush();
  // Wait for Video setup to complete
  VIDEO_WaitVSync();
  if (rmode->viTVMode & VI_NON_INTERLACE)
    VIDEO_WaitVSync();

  // fb = fb ^ 1; (invert value)
  fb ^= 1;

  // setup the fifo and then init the flipper
  memset(gp_fifo, 0, DEFAULT_FIFO_SIZE);

  GX_Init(gp_fifo, DEFAULT_FIFO_SIZE);
  // Draw-done interrupt callback for ASYNC_RENDER()'s non-blocking vblank
  // present (gx_present_if_done). Registered unconditionally: with the preset
  // off it only sets an unused flag.
  GX_SetDrawDoneCallback(gx_drawdone_cb);
  ApplyGraphismPreset();  // LOW/NORMAL filter + GX / lod_bias / aniso presets

  printf("vram_buffer: %08X\n", (u32)vram_buffer);

  // clears the bg to color and clears the z buffer
  // GX_SetCopyClear(background, 0x00ffffff);

  // other gx setup
  // Standard GX display/copy settings.
  GX_SetViewport(0, 0, rmode->fbWidth, rmode->efbHeight, 0, 1);
  f32 yscale = GX_GetYScaleFactor(rmode->efbHeight, rmode->xfbHeight);
  u32 xfbHeight = GX_SetDispCopyYScale(yscale);
  GX_SetScissor(0, 0, rmode->fbWidth, rmode->efbHeight);
  GX_SetDispCopySrc(0, 0, rmode->fbWidth, rmode->efbHeight);
  GX_SetDispCopyDst(rmode->fbWidth, xfbHeight);
  GX_SetCopyFilter(rmode->aa, rmode->sample_pattern, GX_TRUE, rmode->vfilter); // GX_FALSE or GX_TRUE ?
  GX_SetFieldMode(rmode->field_rendering, ((rmode->viHeight == 2 * rmode->xfbHeight) ? GX_ENABLE : GX_DISABLE));

  if (rmode->aa)
    GX_SetPixelFmt(GX_PF_RGB565_Z16, GX_ZC_LINEAR);
  else
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);

  GX_SetCullMode(GX_CULL_NONE);
  GX_CopyDisp(frameBuffer[fb], GX_TRUE);
  GX_SetDispCopyGamma(GX_GM_1_0);

  // AUTOSORT() depth-peeling buffers (MEM2) — allocated unconditionally so
  // the preset can be toggled from the menu at any time; ~700 KB.
  as_init();

  // setup the vertex descriptor
  // tells the flipper to expect direct data

  // Signed subtraction: an exhausted arena has Hi < Lo, and the old unsigned
  // form wrapped that to ~4096 MB -- the log then read as "plenty of room"
  // when it was in fact overrun. A negative number says what really happened.
  printf("MEM1 free: %.2f MB\n", (s32)((u8*)SYS_GetArena1Hi() - (u8*)SYS_GetArena1Lo()) / 1024.f / 1024);
  printf("MEM2 free: %.2f MB\n", (s32)((u8*)SYS_GetArena2Hi() - (u8*)SYS_GetArena2Lo()) / 1024.f / 1024.f);

  printf("sizeof TextureCacheDesc: %d\n", sizeof(TextureCacheDesc));
  printf("sizeof GXTexObj: %d\n", sizeof(GXTexObj));
  printf("sizeof GXTlutObj: %d\n", sizeof(GXTlutObj));

  // Commit the start-up block to the card. From the freopen above, stdout is a
  // block-buffered FILE on SD: without this, everything printed between here
  // and the first ~4 KB of run-time logging sits in the buffer and is lost
  // unless the user exits cleanly. A bug report from someone who just powered
  // the console off then shows a log that stops at the last wii_boot_log()
  // line, which reads as "it died right there" when in fact it ran fine.
  // One flush at init - nothing per frame - so it costs nothing measurable.
  fflush(stdout);

  tex_cache_init(); // must be after vram_buffer is allocated by _vmem_reserve()

  return TileAccel.Init();
}

void TermRenderer()
{
  gx_sync_pending(); // don't tear down with a queued async frame in flight
  TileAccel.Term();
}

// ============================
// EXIT QUIESCE  (wii/wii_exit.cpp)
// ============================
// Called on the way out of the in-game exit combo, before libogc's shutdown
// runs. ASYNC_RENDER() leaves a frame queued in the FIFO (draws + CopyDisp +
// GX_SetDrawDone) that nothing on this path will ever wait on or present.
//
// This deliberately does NOT go through gx_sync_pending(): that blocks in
// GX_WaitDrawDone(), and a GP that is not going to finish would hang us right
// there. GX_AbortFrame() resets the CP instead and is bounded (libogc's
// __GX_WaitAbort spins on the time base, not on the GPU). Doing it here also
// disarms libogc's own __gx_onreset, which does GX_Flush() *before*
// GX_AbortFrame() - and that Flush pushes 32 more bytes into the write-gather
// pipe, which stalls the CPU if the FIFO is full and the GP is stuck.
extern "C" void gxRend_ExitQuiesce(void)
{
  GX_AbortFrame();
  s_gx_pending  = false;
  s_gx_pending_vf = false;
  s_gx_pending_due = false;
  s_vf_pending  = false;
  s_gx_done_irq = false;
}

// ============================
// RESET RENDERER
// ============================

void ResetRenderer(bool Manual)
{
  gx_sync_pending(); // ASYNC_RENDER(): settle the in-flight frame before reset
  TileAccel.Reset(Manual);
  tex_cache_init(); // clear texture cache on reset
  VertexCount = 0;
  FrameCount = 0;
}

// ── TA_CTX_FIX(): StartRender() wrapper ─────────────────────────────────────
// [TACTX] DEBUG (2026-11-09, issue #16 flicker). TEMPORARY, on for the test
// round: one line per StartRender() that finds a TA_LIST_INIT mark or a strip
// still open (first 100, then every 50th), saying which context the render
// asked for (PARAM_BASE), which one the TA is building (TA_ISP_BASE at the last
// list init), how much data sits before/after the mark, and what was done.
// "SPLIT" = the fix acted. "SAME-CTX" / "NO-INIT" while the flicker is on screen
// = the theory does not cover this game. Flip if(1) -> if(0) here and in
// InitRenderer's ARMED line once it has answered.
static u32 s_tactx_lines = 0, s_tactx_split = 0, s_tactx_same = 0, s_tactx_noinit = 0;
static void tactx_log(const char *what, u32 param_ctx, const TaCtxMark &mk,
                      VertexList *end_lst, Vertex *end_vtx, bool strip_open)
{
  // OFF (2026-11-09): answered. Magforce Racing renders PARAM_BASE=000000
  // while building 400000 on nearly every frame (SPLIT, same=0, noinit=0),
  // flicker gone with ta_ctx_fix (user-CONFIRMED).
  // Re-read 2026-11-10 for Toy Racer, OFF again: SPLIT on every frame too
  // (PARAM_BASE 000000 = a 20-strip list built before the 400000 list init,
  // 1137 strips after it), same=0 noinit=0 carries=0 -- the split works, the
  // flicker was VBlank()'s VRAM blit (VBL_FB_FIX). Safe to re-enable: flip
  // if(0) back to if(1) here and in InitRenderer's ARMED line.
  if (0)
  {
    s_tactx_lines++;
    if (s_tactx_lines <= 100 || (s_tactx_lines % 50) == 0)
    {
      const bool mv = mk.valid;
      printf("[TACTX] #%u %s frame=%u PARAM_BASE=%06X build_ctx=%06X TA_ISP_BASE=%06X inits=%u "
             "before: strips=%d vtx=%d | after: strips=%d vtx=%d | strip_open=%d "
             "| splits=%u same=%u noinit=%u arena_carries=%u\n",
             s_tactx_lines, what, (u32)FrameCount, (u32)(PARAM_BASE & 0xFFFFFF),
             g_ta_build_ctx, (u32)(TA_ISP_BASE & 0xFFFFFF), mk.inits,
             mv ? (int)(mk.lst - lists) : (int)(end_lst - lists),
             mv ? (int)(mk.vtx - vertices) : (int)(end_vtx - vertices),
             mv ? (int)(end_lst - mk.lst) : 0, mv ? (int)(end_vtx - mk.vtx) : 0,
             (int)strip_open, s_tactx_split, s_tactx_same, s_tactx_noinit,
             s_arena_carries);
      fflush(stdout);
    }
  }
}

// One list boundary of the new list, moved with it: kept (rebased by `d*`)
// when it was opened at/after the mark, cleared when it still points at the
// older data the render just consumed.
template <class L, class V, class M>
static void tactx_rebase(L *&lst, V *&vtx, M *&mod, const TaCtxMark &mk)
{
  if (lst && lst >= mk.lst)
  {
    lst = lists + (lst - mk.lst);
    vtx = vtx ? vertices + (vtx - mk.vtx) : 0;
    mod = mod ? listModes + (mod - mk.mod) : 0;
  }
  else
  {
    lst = 0; vtx = 0; mod = 0;
  }
}

// ── [VPS] viewport-per-render census (Magforce Racing 2P flicker) ───────────
// TEMPORARY (2026-11-11), ON for the test round. Called at the very top of
// StartRender(), BEFORE the ta_ctx split and whatever split_screen is set to, so
// it sees what the game really sends: how many renders per vblank, which
// framebuffer / clip / region each one targets, how the TA list is cut, and
// which path the PREVIOUS render ended up taking (prev=, from the s_sr_path
// deltas). Output, all in /ndclog.txt:
//   [VPS] #n NEW ...  one line per NOVEL register signature (last 16 remembered),
//                     so entering 2P prints the new shapes whenever that happens
//   [VPS] #n ...     a burst of 20 consecutive renders every 400 (40 bursts max):
//                     the SEQUENCE is what shows "view A, view B, view A"
//   [VPS] WIN ...    every 240 renders: renders-per-vblank histogram
// Flip if(1) -> if(0) here and in InitRenderer's ARMED line once it has answered.
static u32 s_vps_n = 0, s_vps_new = 0;
static u32 s_vps_sig[16], s_vps_sig_n = 0, s_vps_sig_pos = 0;
static u32 s_vps_last_vbl = 0, s_vps_in_vbl = 0, s_vps_hist[5];
static u32 s_vps_path_prev[SR_PATHS];

static void vps_census(u32 param_ctx, const TaCtxMark &mk, bool strip_open)
{
  // OFF (2026-11-11): answered. Magforce Racing = one render per viewport
  // (2P: YCLIP 0..255 / 255..543; 3P/4P: quadrants via X+Y clip), same
  // FB_W_SOF1 per frame, double-buffered 156000/556000, rgn=none. Two compose
  // bugs found and fixed (shared boundary row = "new frame"; bounding-box
  // coverage), user-CONFIRMED 2P and 3P/4P. Safe to re-enable: flip if(0) back
  // to if(1) here and in InitRenderer's ARMED line.
  if (0)
  {
    const u32 n   = s_vps_n++;
    const u32 vbl = s_toyr_vbl;

    // Renders per vblank: bucket the vblank that just ended (0 = vblank with no
    // render at all, 4 = four or more).
    if (n != 0 && vbl != s_vps_last_vbl)
    {
      u32 b = s_vps_in_vbl; if (b > 4) b = 4;
      s_vps_hist[b]++;
      u32 gap = vbl - s_vps_last_vbl;
      if (gap > 1) s_vps_hist[0] += (gap - 1 > 1000) ? 1000 : (gap - 1);
      s_vps_in_vbl = 0;
    }
    s_vps_last_vbl = vbl;
    s_vps_in_vbl++;

    // Previous render's exit path (delta of the dispatch counters).
    const char *prev[3] = { 0, 0, 0 };
    u32 np = 0;
    for (u32 i = 0; i < SR_PATHS; i++)
    {
      if (s_sr_path[i] != s_vps_path_prev[i] && np < 3) prev[np++] = s_sr_name[i];
      s_vps_path_prev[i] = s_sr_path[i];
    }

    const bool would_split = mk.valid && TA_CTX_FIX() && param_ctx != g_ta_build_ctx &&
                             rtt_lst_end == 0 && carry_lst_end == 0 && mk.lst > lists;
    const int  strips = (int)(curLST - lists);
    const int  vtx    = (int)(curVTX - vertices);

    // Signature over the registers that describe WHERE a render lands.
    u32 sig = 0x811C9DC5u;
#define VPS_MIX(x) sig = (sig ^ (u32)(x)) * 0x01000193u
    VPS_MIX(FB_X_CLIP.full); VPS_MIX(FB_Y_CLIP.full); VPS_MIX(FB_W_SOF1);
    VPS_MIX(FB_W_LINESTRIDE); VPS_MIX(REGION_BASE); VPS_MIX(param_ctx);
    VPS_MIX(g_ta_build_ctx); VPS_MIX(would_split); VPS_MIX(strips > 0);
    VPS_MIX(ta_tileclip); VPS_MIX(FB_R_SOF1);
#undef VPS_MIX
    bool is_new = true;
    for (u32 i = 0; i < s_vps_sig_n; i++)
      if (s_vps_sig[i] == sig) { is_new = false; break; }
    if (is_new)
    {
      s_vps_sig[s_vps_sig_pos] = sig;
      s_vps_sig_pos = (s_vps_sig_pos + 1) & 15;
      if (s_vps_sig_n < 16) s_vps_sig_n++;
    }

    const bool in_burst = ((n % 400) < 20) && (n / 400) < 40;
    const bool log_new  = is_new && s_vps_new < 120;
    if (log_new) s_vps_new++;

    if (in_burst || log_new)
    {
      // Region array bounds (self-validating walk, same as the 2P compose code).
      char rgn[40];
      u32 rx0, ry0, rx1, ry1;
      if (split_region_bounds(&rx0, &ry0, &rx1, &ry1))
        sprintf(rgn, "%u..%u,%u..%u", rx0, rx1, ry0, ry1);
      else
        sprintf(rgn, "none");

      // Distinct per-poly user tile clips in the buffer (stored only while
      // split_screen / a scene log asks for them -- see tcstore). Up to 5: a
      // 4-way split is 4 viewports + a full-screen HUD clip.
      u32 tc[5] = { 0, 0, 0, 0, 0 }, tcn = 0;
      s32 nm = (s32)(curMod - listModes);
      if (nm > 8 * 1024) nm = 8 * 1024;
      for (s32 i = 0; i < nm; i++)
      {
        const u32 w = listTileClip[i];
        if (w == 0) continue;
        u32 k = 0;
        while (k < tcn && k < 5 && tc[k] != w) k++;
        if (k == tcn) { if (tcn < 5) tc[tcn] = w; tcn++; }
      }
      char tcs[64];
      {
        int o = 0;
        tcs[0] = 0;
        for (u32 k = 0; k < tcn && k < 5; k++)
          o += sprintf(tcs + o, k ? ",%08X" : "%08X", tc[k]);
      }

      // Rects already composed into the frame in progress (SPLIT_COMPOSE).
      char rcs[112];
      {
        int o = 0;
        rcs[0] = 0;
        for (u32 k = 0; k < s_cmp_rc_n && k < 4; k++)
          o += sprintf(rcs + o, "%s%d..%d,%d..%d", k ? ";" : "",
                       (int)s_cmp_rc[k][0], (int)s_cmp_rc[k][2],
                       (int)s_cmp_rc[k][1], (int)s_cmp_rc[k][3]);
        if (s_cmp_rc_n > 4) sprintf(rcs + o, ";+%u", s_cmp_rc_n - 4);
      }

      const bool mv = mk.valid;
      printf("[VPS] #%u%s vbl=%u fc=%u pb=%06X isp=%06X bld=%06X mk=%d/%u strips=%d vtx=%d "
             "pre=%d/%d post=%d/%d open=%d | W_SOF1=%08X R_SOF1=%08X stride=%u "
             "xc=%u..%u yc=%u..%u rgn@%06X=%s | tcnow=%08X tcpoly=%u[%s] tcstore=%d "
             "| %s ctxfix=%d scr=%d cmp=%d/%u area=%u rc=[%s] | prev=%s%s%s%s%s\n",
             n, is_new ? " NEW" : "", vbl, (u32)FrameCount,
             (u32)(PARAM_BASE & 0xFFFFFF), (u32)(TA_ISP_BASE & 0xFFFFFF), g_ta_build_ctx,
             (int)mv, mk.inits, strips, vtx,
             mv ? (int)(mk.lst - lists) : strips, mv ? (int)(mk.vtx - vertices) : vtx,
             mv ? (int)(curLST - mk.lst) : 0,     mv ? (int)(curVTX - mk.vtx) : 0,
             (int)strip_open,
             (u32)FB_W_SOF1, (u32)FB_R_SOF1, (u32)((FB_W_LINESTRIDE & 0x1FF) * 8),
             (u32)(FB_X_CLIP.full & 0x7FF), (u32)((FB_X_CLIP.full >> 16) & 0x7FF),
             (u32)(FB_Y_CLIP.full & 0x3FF), (u32)((FB_Y_CLIP.full >> 16) & 0x3FF),
             (u32)(REGION_BASE & 0xFFFFFF), rgn,
             ta_tileclip, tcn, tcs, (int)(g_split_screen_cached || g_scene_log_cached),
             would_split ? "SPLIT" : (!mv ? (strip_open ? "NOINIT" : "NOMARK")
                                          : (param_ctx == g_ta_build_ctx ? "SAME-CTX" : "NOSPLIT")),
             get_ta_ctx_fix_preset(), get_split_screen_preset(),
             (int)s_cmp_active, s_cmp_passes, s_cmp_cov_area, rcs,
             np ? prev[0] : "none",
             np > 1 ? "+" : "", np > 1 ? prev[1] : "",
             np > 2 ? "+" : "", np > 2 ? prev[2] : "");
      if (log_new || (n % 400) == 19) fflush(stdout);
    }

    if ((n % 240) == 239)
    {
      printf("[VPS] WIN renders=%u vbl=%u | renders-per-vblank: 0:%u 1:%u 2:%u 3:%u 4+:%u | new_shapes=%u\n",
             n + 1, vbl, s_vps_hist[0], s_vps_hist[1], s_vps_hist[2], s_vps_hist[3],
             s_vps_hist[4], s_vps_new);
      for (u32 i = 0; i < 5; i++) s_vps_hist[i] = 0;
      fflush(stdout);
    }
  }
}

void StartRender()
{
  const u32 param_ctx = PARAM_BASE & 0xF00000;
  const bool strip_open = g_ta_strip_open;
  const TaCtxMark mk = g_ta_mark;   // reset_vtx_state() drops the global copy
  vps_census(param_ctx, mk, strip_open);   // [VPS] TEMPORARY, see above

  if (!mk.valid)
  {
    if (strip_open)
    {
      s_tactx_noinit++;
      tactx_log("NO-INIT (render mid-list, no TA_LIST_INIT since the last reset)",
                param_ctx, mk, curLST, curVTX, strip_open);
    }
    StartRender_inner();
    return;
  }

  // A mark is only taken with RTT_KEEP_LIST / RTT_CARRY_OVERLAY idle, but they
  // can have started since (an RTT pass between the list init and now).
  const bool split = TA_CTX_FIX() && param_ctx != g_ta_build_ctx &&
                     rtt_lst_end == 0 && carry_lst_end == 0 && mk.lst > lists;
  if (!split)
  {
    if (param_ctx == g_ta_build_ctx)
      s_tactx_same++;
    tactx_log(param_ctx == g_ta_build_ctx ? "SAME-CTX (legacy: render everything)"
                                          : "NOT-SPLIT (preset off / RTT keep-carry)",
              param_ctx, mk, curLST, curVTX, strip_open);
    StartRender_inner();
    return;
  }

  // The new list as it stands: its end cursors and its own list boundaries.
  VertexList *end_lst = curLST;
  Vertex     *end_vtx = curVTX;
  PolyParam  *end_mod = curMod;
  const bool  end_regd = global_regd;
  VertexList *n_trans_lst = TransLST, *n_pt_lst = PTLST, *n_op_lst = OpaqueLST;
  Vertex     *n_trans_vtx = TransVTX, *n_pt_vtx = PT_VTX, *n_op_vtx = OpaqueVTX;
  PolyParam  *n_trans_mod = TransMod, *n_pt_mod = PT_Mod, *n_op_mod = OpaqueMod;
  Vertex     *open_ptr = strip_open ? curLST->ptr : 0;

  s_tactx_split++;
  tactx_log("SPLIT (render the older list only, new list moved to the buffer start)",
            param_ctx, mk, end_lst, end_vtx, strip_open);

  // Present the buffer as if it ended at the mark.
  curLST = mk.lst;  curVTX = mk.vtx;  curMod = mk.mod;
  global_regd = false;
  TransLST  = mk.trans_lst; TransVTX  = mk.trans_vtx; TransMod  = mk.trans_mod;
  PTLST     = mk.pt_lst;    PT_VTX    = mk.pt_vtx;    PT_Mod    = mk.pt_mod;
  OpaqueLST = mk.op_lst;    OpaqueVTX = mk.op_vtx;    OpaqueMod = mk.op_mod;
  vtx_min_Z = mk.zmin;      vtx_max_Z = mk.zmax;

  const u32 seq0 = g_ta_reset_seq;
  s_ta_ctx_rendering = true;
  StartRender_inner();
  s_ta_ctx_rendering = false;

  if (g_ta_reset_seq == seq0)
  {
    // This path kept the buffer (an RTT pass in keep/carry mode, a dropped
    // bit-24 pass...): put everything back exactly as it was -- legacy.
    curLST = end_lst;  curVTX = end_vtx;  curMod = end_mod;
    global_regd = end_regd;
    TransLST  = n_trans_lst; TransVTX  = n_trans_vtx; TransMod  = n_trans_mod;
    PTLST     = n_pt_lst;    PT_VTX    = n_pt_vtx;    PT_Mod    = n_pt_mod;
    OpaqueLST = n_op_lst;    OpaqueVTX = n_op_vtx;    OpaqueMod = n_op_mod;
    g_ta_mark = mk;
    return;
  }

  // The buffer was rewound: move the new list's head to its start. memmove,
  // every source sits at or above its destination.
  const s32 nv = (s32)(end_vtx - mk.vtx);
  const s32 nl = (s32)(end_lst - mk.lst);
  const s32 nm = (s32)(end_mod - mk.mod);
  {
    // +4 vertex slots: a 64-byte vertex / sprite half-written at end_vtx.
    s32 slots = nv + 4;
    const s32 room = (s32)((vertices + TA_VTX_N) - mk.vtx);
    if (slots > room) slots = room;
    if (slots > 0) memmove(vertices, mk.vtx, (size_t)slots * sizeof(Vertex));
  }
  // +1 strip slot (the open strip's ptr) and +1 header slot (a pending header).
  if (nl + 1 > 0) memmove(lists, mk.lst, (size_t)(nl + 1) * sizeof(VertexList));
  if (nm + 1 > 0)
  {
    memmove(listModes, mk.mod, (size_t)(nm + 1) * sizeof(PolyParam));
    memmove(listTileClip, listTileClip + (mk.mod - listModes), (size_t)(nm + 1) * sizeof(u32));
  }
  curVTX = vertices + nv;
  curLST = lists + nl;
  curMod = listModes + nm;
  global_regd = end_regd;
  if (strip_open && open_ptr >= mk.vtx)
    curLST->ptr = vertices + (open_ptr - mk.vtx);
  else if (strip_open)
    curLST->ptr = vertices;   // cannot happen (a list init closes strips)

  TransLST = n_trans_lst; TransVTX = n_trans_vtx; TransMod = n_trans_mod;
  PTLST    = n_pt_lst;    PT_VTX   = n_pt_vtx;    PT_Mod   = n_pt_mod;
  OpaqueLST = n_op_lst;   OpaqueVTX = n_op_vtx;   OpaqueMod = n_op_mod;
  tactx_rebase(TransLST,  TransVTX,  TransMod,  mk);
  tactx_rebase(PTLST,     PT_VTX,    PT_Mod,    mk);
  tactx_rebase(OpaqueLST, OpaqueVTX, OpaqueMod, mk);

  // The moved vertices are this frame's depth range and inf scan now.
  for (s32 i = 0; i < nv; i++)
  {
    const float W = vertices[i].z;
    if (!(W > 0.0f))
      g_inf_vtx_seen = true;
    if (!g_fixed_depth_cached && W > 0.0f)
    {
      if (W < vtx_min_Z) vtx_min_Z = W;
      if (W > vtx_max_Z) vtx_max_Z = W;
    }
  }
}

// Thread Start
bool ThreadStart()
{
  return true;
}

// Thread End
void ThreadEnd()
{
}

// List Cont
void ListCont()
{
  TileAccel.ListCont();
}

// List Init
void ListInit()
{
  TileAccel.ListInit();
  s_rd_list_init = true;   // RENDER_DELAY=FLYCAST: new TA data for the next render

  // TA_CTX_FIX(): mark where the new list starts, with everything needed to
  // render the data before it on its own. Taken whatever the preset (cheap,
  // once per list); StartRender() decides. No mark when the buffer holds no
  // strip, or while RTT_KEEP_LIST / RTT_CARRY_OVERLAY own the buffer layout.
  g_ta_build_ctx = TA_ISP_BASE & 0xF00000;
  g_ta_mark.inits++;
  if (curLST > lists && rtt_lst_end == 0 && carry_lst_end == 0)
  {
    g_ta_mark.valid     = true;
    g_ta_mark.lst       = curLST;    g_ta_mark.vtx    = curVTX;    g_ta_mark.mod    = curMod;
    g_ta_mark.trans_lst = TransLST;  g_ta_mark.trans_vtx = TransVTX;  g_ta_mark.trans_mod = TransMod;
    g_ta_mark.pt_lst    = PTLST;     g_ta_mark.pt_vtx    = PT_VTX;    g_ta_mark.pt_mod    = PT_Mod;
    g_ta_mark.op_lst    = OpaqueLST; g_ta_mark.op_vtx    = OpaqueVTX; g_ta_mark.op_mod    = OpaqueMod;
    g_ta_mark.zmin      = vtx_min_Z; g_ta_mark.zmax      = vtx_max_Z;
  }
  else
    g_ta_mark.valid = false;
}

// Soft Reset
void SoftReset()
{
  TileAccel.SoftReset();
}

// VRAM locked Write
void VramLockedWrite(vram_block *bl)
{
}

#include <vector>
#include <string>
using namespace std;

// ==============
// Attempts to find and boot a 'boot.cdi' image from the SD/USB root.
// ==============

int GetFile(char *szFileName, char *szParse = 0, u32 flags = 0)
{
  if (FILE *f = fopen("/boot.cdi", "rb"))
  {
    fclose(f);
    strcpy(szFileName, "/boot.cdi");
    return 1;
  }
  else
    return 0;
}