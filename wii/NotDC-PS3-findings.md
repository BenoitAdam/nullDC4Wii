# What NullDC4Wii can adapt from NotDC-PS3

Date: 2026-12-20. Method: source comparison of both trees, plus the PS3 plan files and their hardware logs.

**All gains in this file are PS3 hardware results. Nothing here is measured on a Wii.** The two CPUs differ, so use the
numbers to choose an order, not to predict Wii speed.

Both projects share the nullDC base, so much of the code maps directly. PS3 paths below are relative to the
NotDC-PS3 root.

## Already in NullDC4Wii

These PS3 items need no work: FPU pin, T forward, CR0 branch, inline fsqrt, fschg without sync, dynamic inline cache,
bcache, fastmem, static link guard, and the Kamui, Shinobi and X3 idle rules.

## Speed: worth porting

| Order | Item | PS3 source | PS3 result |
|---|---|---|---|
| 1 | SYS GATE + BATCH | `dc/sh4/sys_gate.h`, `dc/sh4/sh4_interpreter.cpp`, `ps3/ps3_jit_gate.h` | Gate: updates 112K/s to 28K/s, Crazy Taxi full-speed windows 86.3% to 94.5%. Batch: not measured alone |
| 2 | IDLE SKIP | `dc/sh4/rec_v2/idle_loop.h`, `ps3/ps3_jit_idle.h` | Crazy Taxi +3.0% at the same load |
| 3 | Native NAOMI vertex loops | `ps3/ps3_jit_nlloop.h`, `ps3/ps3_jit_ndloop.h` | DOA2 90% to 100% speed; Shenmue II at 40-45K vertices 89.8% to 94.0% |
| 4 | CRI IDLE | `dc/sh4/rec_v2/idle_wait.h`, `ps3/ps3_idlewait.cpp` | Default ON after a Code Veronica test; no percentage found |
| 5 | CYCLE CHECK, LOOPS ONLY | `ps3/ps3_driver.cpp` (`cycle_poll_needed`) | +1.9% at the same load |
| 6 | RAM SQ Direct | `do_sqw_nommu` | Not measured alone |

### 1. SYS GATE + BATCH

- The Wii calls `UpdateSystem_no_event()` at every timeslice: about 112K times/s at 200 MHz with 1792-cycle slices.
- The gate counts the slices and calls the update only when a timer, PVR, AICA DMA or medium-tick event is due.
- BATCH then runs the skipped slices as one step per module. Port both: on PS3, the gate alone did not reduce the
  per-slice work.
- Timer, SPG and AICA register accesses need hooks, so that the game never sees the skipped slices.
- The PS3 gate does nothing useful while the `sched` preset is ON: it then runs at every slice.

### 2. IDLE SKIP

- It ends the timeslice when a loop turn writes no memory and changes no SH4 register.
- It is a general rule. The Wii has only fixed code patterns and the x30 cycle bill.
- Keep the register-hash check. The first PS3 version had none, and Sonic Adventure fell from 30 to 20 fps.

### 3. Native NAOMI vertex loops

- A hash of the SH4 code finds the loop at any address. C code then replaces it.
- The same NAOMI 0.9 code is in 8 games: DOA2, Crazy Taxi, Crazy Taxi 2, Power Stone 2, Shenmue II, Daytona USA 2001,
  Fighting Vipers 2 and Project Justice.
- Wii changes: 32-byte cache lines (the PS3 code clears 128), and output to the Wii TA decoder.
- Separate loops exist for Virtua Fighter 3tb (`ps3_jit_nlloop08.h`) and the Ninja library (`ps3_jit_nsloop.h`).

### 4. CRI IDLE

- It skips the empty turns of the CRI audio library's idle thread.
- Games with the timed form include Code Veronica, Skies of Arcadia, Sonic Adventure 2, Jet Set Radio and Quake 3.
- It uses the SYS GATE slice counter. Port item 1 first, or adapt the time source.

### 5. CYCLE CHECK, LOOPS ONLY

- Only blocks that can close a loop check the cycle count. Forward-only blocks skip the check.
- The generated code is also smaller.

### 6. RAM SQ Direct

- A store-queue flush to main RAM becomes a direct 32-byte copy. The change is small.

## Fixes and features

| Item | Wii state | Work |
|---|---|---|
| FB Mark END | The Wii marks the first framebuffer pixel. On PS3, a mark at the last pixel fixed green textures in CvS2 and Power Stone 2 | Small. First check that the Wii shows this bug |
| CHD discs | The file list shows `.chd`, but no CHD reader exists | Medium: `plugs/ImgReader/chd.cpp` and `deps/`. Check the RAM use |
| Cheats | Not present | Small: `ps3/ps3_cheats.cpp`, 181 lines |
| Modifier volumes (shadows) | The TA handlers in `gxRend.cpp` are empty | Large: the GX part is new code, and it costs fill rate |
| AICA DSP (reverb) | `dsp_step()` is a stub | Large: the PS3 runs it on an SPE. Probably too slow for the Wii CPU |

## Do not port

| Item | Reason |
|---|---|
| CONSTPROP, T COPY, GUARD REUSE | No measurable gain on PS3 |
| SPE and RSX code | PS3 hardware only |
| MFOCRF, JIT SCHEDULE | Made for the PS3 PPE |
| Windows CE MMU | More than 2,000 lines, and probably too slow on the Wii |

## License

NotDC-PS3 is GPL-3.0. The NullDC4Wii `LICENSE` file says MIT. Settle this before you copy code from other authors.

## How to ship each item

Each item gets a runtime preset, default OFF, until a test on real hardware confirms it: a `game_presets.cfg` key and
a menu row, as `CLAUDE.md` says.
