/*
    game_presets.cpp - Per-game preset system for NullDC4Wii

    Config file format (game_presets.cfg — loadGamePresets() in wii/main.cpp
    picks the folder, on SD or on USB):

        ;; comment
        [keyword]           <- case-insensitive substring matched against filename
        [kw1][kw2][kw3]     <- a section may list several aliases; the section
                                applies if ANY of them matches the filename
                                (e.g. [streetfighter32][doubleimpact][double impact]).
                                The FIRST alias is the canonical name shown in
                                the options menu. Any number of aliases per section.
        <kw1><kw2>          <- angle brackets are the SAME alias match as
                                square brackets, but ONLY apply on real Wii U
                                hardware running vWii (see main.cpp g_is_wiiu,
                                set from WiiDRC_Inited() — independent of
                                whether a GamePad is actually paired). [square]
                                and <angle> alias groups may be mixed freely
                                on one line, in any order, any number of
                                times; if ANY group on the line uses <angle>
                                brackets, the whole section is Wii-U-gated.
                                Put the <angle> section BEFORE the plain
                                [square] section for the same game (first
                                match wins, more specific first — same rule
                                as before):
                                    <segatetris><sega tetris>   ; Wii U
                                    accuracy_int=accurate
                                    [segatetris][sega tetris]   ; Wii (fallback)
                                    accuracy_int=fast
                                A real Wii simply fails the Wii U gate and
                                falls through to the plain section below it.
        accuracy_int=fast   <- only fields listed are overridden.
                                fast | balanced | accurate: SH4 interpreter
                                timing (timeslice + peripheral polling)
        accuracy_fpu=fast   <- fast | balanced | accurate: FIPR/FTRV
                                intermediate precision (interpreter only;
                                the dynarec's switch is jit_fipr)
        graphics=low        <- low | normal. TEXTURE FILTER ONLY:
                                low=GX_NEAR (point sampling, best for 240p
                                games whose art already matches the output
                                resolution), normal=GX_LINEAR (bilinear).
                                The former high/extra levels were just a fixed
                                (lod_bias, bias clamp, aniso) bundle glued onto
                                normal; those are the three separate keys below
                                now. Old configs saying high/extra still load —
                                they map to normal, and a log line points at
                                gx=/lod_bias=/aniso= for the rest.
        gx=on               <- on/off (GX_ENABLE/GX_DISABLE), the biasclamp +
                                edgelod pair of GX_InitTexObjLOD() — the only
                                two GX_DISABLE/GX_ENABLE arguments that call
                                takes (see gxRend.cpp ApplyGraphismPreset).
                                biasclamp stops lod_bias from pushing a
                                minified texel past the point where its
                                footprint no longer covers the pixel (blur /
                                shimmer on steep surfaces); edgelod computes
                                the LOD from adjacent instead of diagonal
                                texels. off (default) = legacy. NOTE aniso
                                below forces edgelod on by itself — libogc
                                requires it whenever maxaniso > 1.
        lod_bias=0.0        <- -1 | -0.75 | -0.5 | 0.0 | 0.5, texture LOD bias
                                added to the computed LOD before the mip /
                                filter decision. Negative sharpens (samples a
                                larger level than the footprint asks for),
                                positive blurs. 0.0 (default) is the hardware
                                default and a true no-op.
        aniso=0x            <- 0x | 2x | 4x, anisotropic filtering: the TX unit
                                iterates its square filter along the axis of
                                anisotropy, one extra filter cycle per level
                                (sharper textures on surfaces seen at a steep
                                angle, at texture fill-rate cost). Hollywood
                                only implements 1x/2x/4x — there is no 8x mode;
                                an old aniso=8x line loads clamped to 4x.
                                REQUIRES mipmap=fast or mipmap=trilinear: the
                                TX unit only iterates anisotropy when the min
                                filter is GX_LIN_MIP_LIN, which needs a
                                generated mip chain, so aniso does NOTHING on a
                                game left at mipmap=off (the default). Asking
                                for 2x/4x does promote an already-mipmapped
                                texture to trilinear on its own.
                                0x (default) = off.
        8bpp=i8_stub
        vq_cmpr=on          <- on/off, decodes VQ textures to GX CMPR (DXT1,
                                4 bits/texel) instead of 16bpp. Only useful with
                                tex_cache=very_fast_plus: at that size a VQ
                                texture fits its address-derived cache slot, so
                                it no longer overruns the neighbouring texture
                                (the classic very_fast VQ corruption) and no
                                longer needs the overflow arena. Costs a second
                                lossy pass on top of VQ, so smooth gradients
                                band. 565 VQ source only; 1555/4444 keep the
                                16bpp path since CMPR has no usable alpha.
                                Default off.
        jojo_fix=on         <- on/off, enables the gxRend.cpp TLUT-checksum-skip
                                and CACHE_FAST PalSelect-masking optimizations
                                (see plugs/drkPvr/gxRend.cpp JOJO_FIX()).
                                Default off leaves every other game's
                                texture caching/palette behavior unchanged.
        decal_alpha=on      <- on/off, selects ShadInstr==2 (DecalAlpha) blending.
                                off=legacy GX_MODULATE (faster, wrong transparency)
                                on=correct DecalAlpha shading (GX_DECAL).
        speed_limiter=on    <- on/off, caps emulation at real-hardware (100%) speed.
                                off=uncapped (may run >100% on light frames, default)
                                on=sleeps the difference each vblank so speed never
                                  exceeds 100% (never penalizes frames already at
                                  or below 100%; see plugs/drkPvr/SPG.cpp).
        render_delay=on     <- off/on/flycast, HOLLY IRQ timing (see
                                plugs/drkPvr/SPG.cpp RENDER_DELAY()). Games
                                that pace their main loop off the TA
                                list-complete / render-done interrupts break
                                when those fire (nearly) instantly: emulation
                                speed reads >100% while the game renders only
                                a few frames per second (Marvel vs Capcom 2).
                                on (or hw) delays each list-complete IRQ by
                                200 SH4 cycles and staggers render-done
                                ISP/TSP/Video at 800k/850k/900k cycles after
                                STARTRENDER. flycast (default; Flycast's rule,
                                other_fix.md 2.4): instant list IRQs, all
                                three render-done IRQs after 450000 + 100 per
                                TA byte, at most 1500000 cycles. off (legacy):
                                instant list IRQs and one render-done burst
                                after VtxCnt*15 (min 50000) cycles.
        arm7_speed=1        <- 0/1/2, ARM7 sound-CPU speed divider stage:
                                effective clock = ~10 MHz >> stage (see
                                plugs/vbaARM/arm_aica.cpp). The AICA driver
                                free-runs its poll/scan main loop far more
                                than any driver needs, so 1 (half) or 2
                                (quarter) reclaims host CPU. Default 0
                                (off/legacy); per-game, verify music/SFX
                                timing by ear before keeping — stage 2 has
                                been found to break audio timing.
        arm7_batch=4        <- 1/2/4/8/16, ARM7 slice batching: the sound CPU runs
                                once every N AICA updates with the cycles of
                                all N (plugs/vbaARM/arm_aica.cpp). Same ARM
                                clock and same audio sample stepping; only the
                                SH4<->ARM interleave gets coarser (N x ~37 us),
                                which cuts cache-switch cost. 1 (default) =
                                every update; 4 is the default since
                                2026-09-17 (Castlevania +1.5% speed, arm
                                7.4% -> 6.2%; Sega Tetris agreed). This one
                                DOES change emulated timing: 8 and 16 make
                                Castlevania wobble loud/quiet, so set
                                arm7_batch=1 for any game that sounds off.
        arm7_str_align=on   <- on/off, an ARM7 word store to an address that is
                                not a multiple of 4 writes the aligned word,
                                unrotated, as the real ARM7DI and Flycast do
                                (plugs/vbaARM/arm_mem.cpp). Default on. off (legacy)
                                scatters the 4 bytes from the unaligned address
                                and corrupts two words: ChuChu Rocket's echoing,
                                slow-motion effects. Covers all three ARM7
                                engines. Logs [ARM7] unaligned STR lines either
                                way. With it on, mute_pcm16 is not needed.
        arm7_reset_fix=on   <- on/off, an ARM7 reset enters SVC mode (the
                                ARMv3 ARM7DI has no System mode) and clears the
                                FIQ latch, as Flycast does (plugs/vbaARM/
                                arm7.cpp). Default on. off (legacy) entered
                                System mode and kept a stale FIQ latch.
        aica_race=on        <- on/off, Flycast's AICA timing rules: G2 DMA end
                                sets ADEN the right way round and advances the
                                addresses at the end, a busy DMA ignores a new
                                start, SB_ADST reads apply the double-DMA rule,
                                SCIEB/MCIEB writes take effect at once, and an
                                AICA write that raises the SH4 interrupt gives
                                the ARM7 at least 50 more cycles. Default on.
                                off = legacy.
        aica_dma_read=on    <- on/off, the AICA G2 DMA in the sound RAM ->
                                system RAM direction (SB_ADDIR=1), as Flycast:
                                source and destination swapped, same transfer
                                and end interrupt. Default on. off = legacy,
                                which refused it ("AICA DMA: SB_ADDIR==1 ...
                                not supported") and left the buffer stale.
                                World Series Baseball 2K2 does this copy, but
                                its black menu was mmio64_fix, not this.
        aica_ca_clamp=on    <- on/off, GAME WORKAROUND (default off): the CA
                                (play position) read never reports within 3
                                samples of the loop end (Flycast 788cbfb64, for
                                some Visual Concepts sports games). Real
                                hardware does not do this; set it per game.
        arm7_jit=2          <- 0..5 (off/on = 0/1), ARM7 sound-CPU recompiler
                                (see plugs/vbaARM/arm7_jit.cpp). 0 runs the
                                cached interpreter; 1 translates ARM code to
                                PPC with the same results and timing; 2
                                (default) also links blocks directly instead
                                of returning to the dispatcher after every
                                branch. Both 1 and 2 Wii-confirmed. 3 also
                                does the dispatcher's work in emitted code and
                                caches each return's last target (MOV pc,lr /
                                LDMFD ..pc); Wii-measured about 1.5% less
                                ARM cost than 2. 4 also runs LDM/STM
                                (push/pop) inline (Wii-measured: ARM cost
                                -7% vs 2). 5 also uses one branch per
                                instruction for the time-slice test and lets
                                EQ/NE/MI/PL reuse the previous result.
                                5 is the default since 2026-09-17 (measured
                                fastest; every level keeps the interpreter's
                                exact timing, and the arm7di tests run at
                                every boot).
                                With jit_ccalls=on it prints [ARMJIT] counters.
                                The arm7di conformance tests run
                                once at ARM init and a failure falls back to
                                the interpreter.
        sh4_clock=175      <- 150..200, SH4 underclock: effective SH4 core
                                clock in MHz (clamped to [150,200]; see
                                plugins/plugin_types.h SH4_CLOCK_EFF). 200
                                (default) is real-Dreamcast full speed. Lower
                                budgets fewer emulated SH4 cycles per audio/
                                video/RTC frame, so the Wii host renders more
                                output frames per second (smoother), at the
                                cost of the emulated machine acting like a
                                slower Dreamcast — CPU-heavy games drop
                                internal frames. Audio stays in sync (the AICA
                                anchor scales with the same clock). A pure
                                performance knob — A/B per game.
        jit_ici=0           <- 0/1/2, NUMERIC (atoi: jit_ici=on reads as 0).
                               What a guest CCR.ICI (I-cache invalidate) write
                               does to the compiled-code cache. 0 = clear the
                               whole 6 MB cache, the legacy default, always
                               correct and free per frame but worth ~10 ms of
                               recompile storm each time. 1 = ignore it (only
                               safe with jit_sbp=2; otherwise a game that did
                               rewrite code runs the stale translation).
                               2 = ignore it AND force jit_sbp=2 for the run,
                               so the per-block guard covers what the clear
                               used to. 2 is the only combination worth A/B-ing
                               and the one that cannot be set half-way.
        jit_link_guard=on   <- on/off, a static block exit is linked (patched
                               to `b target`) only if its 3 words are still the
                               ones that asked for the link. A code-cache clear
                               in between (jit_ici=0, cache threshold) can put
                               the new target right on the old exit, and the
                               patch then breaks that block: a freeze that comes
                               and goes with code layout. Off still logs each
                               stale site as [LINK] in /ndclog.txt. Default on.
        jit_sbp=1           <- 0/1/2/3, JIT_SBP (Stale Block Protection). Gates
                                all three defenses against executing stale or
                                self-modified translations (see
                                dc/sh4/rec_v2/driver.cpp): the boot-entry cache
                                flush at 0x..08300 / 0x..10000 (IP.BIN -> game
                                binary transition), the runtime block-check
                                guard (a source compare emitted at each
                                guarded block's entry), and the full cache
                                clear on a guard failure. 1 guards the
                                addresses known to self-modify (DOA2LE, Shenmue
                                1/2); 2 guards every RAM block, which is slow
                                but catches unknown cases. 3 is the Wii U
                                "Reloaded code check": as 1, plus Marvel vs
                                Capcom 2's character-module cache at
                                0CE30000..0CE5FFFF, where every instruction of
                                a guarded block is compared (head+tail alone
                                passes when a new round reloads a different
                                module at the same address, leaving the AI
                                frozen in match 2). Default 1 (known).
                                0 reproduces the legacy zero-protection
                                behavior, for A/B comparison only.
        dma_fix=on          <- on/off, bundles the ch2/PVR/Sort/AICA-G2 DMA
                                correctness fixes found by diffing against the
                                verified-working NullDC PSP port (see
                                dc/sh4/dmac.cpp, dc/pvr/pvr_sb_regs.cpp,
                                dc/aica/aica_if.cpp): correct CHCR TE/DE
                                writeback (real SH4 sets TE and never clears
                                DE), no SB_C2DSTAT clobber, no bogus PVR-DMA
                                alignment check, the Sort-DMA link-sentinel fix
                                (WinCE games), and deferred (non-instant) AICA
                                G2-DMA completion + SB_E2ST. Default on. off
                                reproduces the legacy pre-fix behavior, for A/B
                                comparison only.
        mmucr_fix=2         <- 0/1/2, or off/bits/full; on = 1 (bits).
                                Reads the SH4 MMU control register at its real
                                bits; the 28-bit bitfield in dc/sh4/ccn.h reads
                                AT/TI/URC from the wrong bits on big endian, so
                                games that map the store queues through the
                                TLB (Rez, Ikaruga, Sonic Shuffle, Border Down)
                                stall after the BIOS logo. 1 = mask reads +
                                Flycast write handler (the cause). 2 = 1 + the
                                Flycast TLB rules that go with it (PS3-tested
                                set). Default 1. 0 = legacy.
        fastmem=on          <- on/off, PPC-MMU fastmem for the SH4 dynarec
                                (wii/wii_fastmem.cpp). Worth ~+20% FPS, so it
                                stays ON by default. One user has reported that
                                it stops the emulator booting while a USB drive
                                is mounted - see the USB note in wii_fastmem.cpp;
                                the workaround is to turn this off on that setup.
                                Maps the DC address
                                space at EA 0-0x1FFFFFFF via segment regs +
                                a hashed page table so JIT loads/stores are
                                branchless (rlwinm+load, no compares, no
                                table lookup); MMIO/SQ/BIOS accesses DSI-
                                fault once and get back-patched to slow-path
                                trampolines. Default off (legacy inline
                                table). Experimental — A/B per game.
        bcache=on           <- on/off, flat dynamic-branch dispatch cache for
                                the SH4 dynarec (blockmanager.cpp bm_bcache).
                                Dynamic jumps (jmp/rts/bsrf) hit one 8-byte
                                {addr, code} entry = one data cache line,
                                instead of chasing cache[] -> DynarecBlock
                                across two lines + a counter write. Default
                                off (legacy). Perf preset — A/B per game.
        dyn_ic=2            <- 0/1/2, per-site inline cache on the SH4
                                dynarec's dynamic branch exits. bcache still
                                ends every dynamic exit in a `bctr` the 750CL
                                cannot predict; most of those exits never
                                change target (JSR @Rn to a fixed callee, and
                                the JSR->RTS;NOP trampoline idiom common in 3D
                                inner loops). Bakes the first-seen target into
                                the site as xoris/cmplwi/bne/b: two ALU ops and
                                a predicted direct branch, no loads, no bctr.
                                Stacks with bcache (which becomes the miss
                                path). Wii-measured 2026-09-07: mode 1
                                (JSR/JMP only) was a wash (+0.3%) — the win is
                                almost entirely RTS sites; mode 2 measured
                                +0.98% steady-state SPEED% on a CPU-bound
                                scene. 0=off, 1=JSR/JMP sites only, 2=also RTS
                                (default — the mode that measured).
        fpu_pin=on          <- on/off, pins SH4 fr0-15 to real PPC FPU
                                registers f14-f29 for the whole session (see
                                wii_driver.cpp FPU_PIN), the same scheme int
                                GPRs already use. Speeds up geometry-heavy
                                games (fadd/fmul/fmac/fipr/ftrv/cvt_* stop
                                round-tripping through memory). xf[] (the
                                FTRV matrix bank) is never pinned. New and
                                unproven — default off. Perf preset — A/B
                                per game, especially anything 3D-transform
                                heavy.
        jit_align=on        <- on/off, pads each SH4-dynarec block entry to a
                                32-byte Broadway L1 cache line (see
                                wii_driver.cpp ngen_Compile). Every branch/link
                                target then begins on a clean line boundary
                                instead of possibly splitting its first fetch.
                                Cache-hygiene only, no logic change; marginal.
                                Default off. Perf preset — A/B per game.
        ifb_flush=on        <- on/off, narrows the register bracket around
                                interpreter fallbacks (see wii_driver.cpp
                                ifb_bracket). Every opcode that falls back to
                                the interpreter has always been wrapped in a
                                FULL register-file spill (15 stw + 15 lwz, plus
                                32 more FP ops when fpu_pin is on) even though
                                the handler touches ~2 registers. 28 opcodes
                                take this path, including div1, addc, subc,
                                addv, subv, negc, rotcl, rotcr, cmp/str, xtrct,
                                swap.b, mac.l, mac.w and tas.b. div1 is the
                                costly one — the SH4 has no divide instruction,
                                so a 32-bit software division is ~32 div1 and
                                pays the bracket every time. The GPR set and
                                the float file are decided independently: `lds
                                Rn,FPSCR` needs only Rn but must spill fr[],
                                `ldc Rn,SR` needs every GPR but no float, and
                                fcnvds/fcnvsd need float only. Closed
                                allow-list; anything unlisted (trapa, sleep,
                                illegal, double-precision FPU) keeps the full
                                everything-spill, so unlisted is slow, never
                                wrong. Default off. Perf preset — A/B per game,
                                especially anything doing integer division.
        ifb_probe=on        <- on/off, counts interpreter fallbacks per opcode
                                and prints an [IFB] breakdown to /ndclog.txt
                                once a second: total ifb/sec, the narrowable
                                share, and the bracket memory-op rate with and
                                without ifb_flush. Use it to decide whether
                                ifb_flush is worth testing on a given game.
                                Costs 4 instructions per fallback site, so turn
                                it off for timing runs. Diagnostic, default off.
        jit_newops=on       <- on/off, dynarecs nine opcodes that had always
                                fallen back to the interpreter: stc SR, stc.l
                                SR, ldc.l SR, ldc SR, lds FPSCR, lds.l FPSCR,
                                rotcl, rotcr and tas.b. In every case the code
                                to compile them already existed and simply was
                                not reachable — eight had hand-written decoder
                                handlers in dc/sh4/rec_v2/decoder.cpp never
                                referenced from the opcode table, and stc SR
                                had dec_generic's DM_ReadSRF mode with no table
                                row pointing at it — so each execution paid a
                                shop_ifb call-out plus its register bracket.
                                stc SR is the one that measured: top fallback in
                                several ChuChu Rocket scenes at up to 96k/s.
                                With this on, all nine stop reaching ifb_flush's
                                allow-list entirely. Changes SH4 core codegen,
                                so default off — A/B per game, and use
                                ifb_probe first to see if a game issues enough
                                of these to be worth it.
        jit_hotblocks=on    <- on/off, diagnostic. Counts executions per
                                compiled SH4 block and prints the hottest ones
                                to /ndclog.txt once a second as [HOT] lines,
                                each with its codegen density — PPC bytes
                                emitted per SH4 opcode — plus a full SH4 + PPC
                                dump of the top block twice per session. Use it
                                to find where the dynarec actually spends the
                                frame and whether the code it emitted for that
                                block is any good; ifb_probe answers the same
                                question for the interpreter-fallback path,
                                this covers everything else. Costs 4
                                instructions at every block entry, so turn it
                                off for timing runs. Default off.
        jit_tfwd=on         <- on/off, forwards the SH4 T bit from the register
                                it was just computed in straight to the branch
                                that consumes it. sr_T is not pinned, so a
                                compare followed by bt/bf — the commonest shape
                                there is on SH4 — was emitting "stw T; lwz T"
                                back to back: same address, same register, a
                                load-hit-store stall on Broadway to recover a
                                value that never left. Found with jit_hotblocks
                                on the #1 block of a ChuChu scene. The store
                                stays (a later block may read T); only the
                                reload goes, and only when the compare is the
                                immediately preceding op. Perf preset, changes
                                SH4 codegen — default off, A/B per game.
        jit_fmov=on         <- on/off, the same load-hit-store fix as jit_tfwd
                                but on the FPU path, and it needs fpu_pin=on
                                and fastmem=on to do anything. With fr0-15
                                pinned to PPC f14-f29, every fmov.s/fmov.d was
                                still routing through a GPR — "lwz; stw ctx;
                                lfs" on a load, "stfs ctx; lwz; stw" on a store
                                — because the pinned-FPR direct path existed
                                only for the legacy memory shapes, not the
                                fastmem ones. This emits lfs/stfs at the access
                                itself and teaches the DSI backpatcher the four
                                float shapes. Found with jit_hotblocks: block
                                8C1074E6 in ChuChu (3 fmov.s + fschg) compiled
                                4 SH4 opcodes into 288 bytes. Perf preset,
                                changes SH4 codegen — default off, A/B per game.
        jit_carry=on        <- on/off, dynarecs the SH4 carry/overflow
                                arithmetic that always called the interpreter:
                                addc, subc, negc, addv, subv, div1, plus
                                cmp/str, xtrct, swap.b and clrmac. SHIL had no
                                opcode that could produce a value AND the new T
                                bit, so all ten went through shop_ifb; they now
                                have real shil ops with PPC codegen that maps T
                                onto XER[CA]/XER[OV] (the shapes Evoca uses in
                                seta-gx's SH2 recompiler). Expect TENTHS of a
                                percent, not a breakthrough: with ifb_flush on,
                                a fallback is ~35-45 cycles and Castlevania
                                runs ~49.5k/s of them = ~0.3% of the frame.
                                Run ifb_probe first to see if a game issues
                                enough of these to be worth measuring.
                                ALSO A CORRECTNESS FIX: the interpreter's div1
                                skipped the `q ^ M ^ carry` step, so T was
                                wrong whenever the bit shifted out of Rn was
                                set or M was 1 (signed division). Mostly
                                invisible because MatchDiv32 replaces the
                                32-step idiom with a real divide. Perf preset,
                                changes SH4 codegen — default off, A/B per game.
        jit_mac=on          <- on/off, dynarecs mac.l and mac.w, the last two
                                opcodes with no dynarec path at all. The two
                                @Rm+/@Rn+ reads become ordinary shop_readm ops
                                so they go through FASTMEM instead of the
                                interpreter's ReadMem; the 64-bit accumulate
                                that is left is mullw/mulhw + addc/adde inline.
                                Kept separate from jit_carry because these are
                                the only ops in that batch that touch memory —
                                bisect them on their own if something breaks.
                                ALSO makes saturation mode work: SR.S=1 used to
                                be fatal or silent (mac.l did verify(sr.S==0)
                                and died, mac.w printed a line and skipped the
                                instruction INCLUDING both post-increments).
                                Expect nothing for most games — the SH4 has a
                                real FPU, so MAC is far rarer on it than on the
                                SH2 this came from. Run ifb_probe first. Perf
                                preset, changes SH4 codegen — default off.

        jit_fschg=on        <- on/off, skips the UpdateFPSCR() C call on `fschg`.
                                fschg toggles FPSCR.SZ and nothing else, so the
                                FP bank cannot swap and the host rounding mode
                                cannot change — all UpdateFPSCR() has left to do
                                is keep old_fpscr in step, which is one stw.
                                Without this, every fschg emits (with fpu_pin on)
                                16 stfs + a C call + 16 lfs. Dreamcast T&L
                                brackets its vertex loop with fschg for
                                pair-width fmov, so it fires ~2.3 times per
                                transformed vertex: measured at ~1.3 M/s in
                                ChuChu mouse mania, of which 0.05% actually
                                changed a bank. frchg and ldc/ldc.l to FPSCR are
                                untouched and keep the full call. Originally
                                +12-13% on branch chuchu_frameskip_speed;
                                re-measured on main 2026-09-11 at ~+10% in
                                ChuChu mouse mania (matched load), null in
                                Castlevania — that game does not run fschg hot.
                                Perf preset, changes SH4 codegen — default ON.

        jit_cr0=on          <- on/off, a conditional block exit branches on the
                                PowerPC CR0 bit the compare already set, instead
                                of mfcr/rlwinm/stw/cmpi to rebuild it. sr_T is
                                still written, as the constant each path implies
                                (on the taken path T is BlockType&1 by
                                definition), so nothing assumes T is dead. Only
                                fires when the flag producer is the block's LAST
                                op — that is what guarantees nothing clobbers
                                CR0 in between. cmp/eq+bt, tst+bf and cmp/ge+bf
                                shapes qualify; a copy loop with a store between
                                the dt and the bf.s does not. Wii-measured
                                +2.8% on the DC BIOS boot phase, null in
                                Castlevania gameplay, not yet measured in
                                ChuChu. Perf preset, changes SH4 codegen —
                                default ON.

        ta_profile=on       <- on/off, DEBUG. Measures the TA decoder's share of
                                wall time and prints it as ta: on the stats
                                line. Default OFF because the bracket is per
                                32-byte TA block -- about once per Dreamcast
                                vertex, ~500 K/s -- and costs roughly 1%% of the
                                machine: libPvr_TaSQ is 9 PowerPC instructions
                                with it off and 24 with it on. With it off,
                                ta: prints --.- and vt:/v/st still work (those
                                are free). Turn it on only while working on the
                                tile accelerator.

        frame_prof=1        <- NUMERIC (0/1/2), DEBUG. Per-frame tail profiler:
                                the tool for STUTTER, as opposed to every other
                                counter in this build, which reports a
                                once-a-second AVERAGE and is the tool for
                                steady-state SPEED%%. Three bad frames a second
                                are plainly visible on screen and move a
                                one-second average by noise, so the averages
                                genuinely cannot see the thing you are chasing.

                                Keeps the last 512 emulated frames and prints,
                                every ~2 s, p50/p90/p95/p99/max frame time; the
                                mean per-bucket breakdown of a TYPICAL frame
                                (<= p50) and of the TAIL frames (>= p95); and
                                the ranked DIFFERENCE between the two. That last
                                line names the culprit outright -- sh4 / rend /
                                tex / gxw / ta / arm / aica / snd / jit / disc --
                                with the per-frame event counts (textures
                                decoded, blocks compiled, JIT cache clears,
                                sector reads, texture-arena wraps) beside it.

                                vi= counts real VI fields per frame. The SH4
                                thread never VIDEO_WaitVSync()es, so a run that
                                is all 1x is cleanly paced and a column of
                                2x/0x is present-cadence judder -- a stutter
                                that no CPU optimisation will ever fix.

                                The measured span deliberately excludes the
                                speed limiter sleep and this profiler own
                                printf, so the distribution survives having the
                                limiter on. Run with FRAMESKIP off if you can:
                                skipped frames are cheap and make the "typical"
                                population bimodal.

                                0 = off (default), 1 = summary,
                                2 = summary + one line per tail frame (use this
                                to tell one catastrophic frame apart from a
                                dozen mediocre ones). Ring is malloc-ed on first
                                use, ~30 KB, nothing while off. NOTE: this key
                                is atoi()-parsed -- `frame_prof=on` reads as 0.

        disc_bulk=on        <- on/off. Serves a run of GD-ROM sectors with ONE
                                fseek + fread instead of one per sector
                                (plugs/ImgReader/iso9660.cpp). GDI/ISO images
                                only; CDI and MDS still read per sector.

                                Found with frame_prof on Street Fighter Alpha 3:
                                the pre-fight load produced a 115 ms frame --
                                five to six dropped frames of visible hitch --
                                with disc=63.22 ms spread over rd=68 calls, so
                                roughly 0.9 ms each. The bytes were never the
                                problem: FillReadBuffer() asks for up to 32
                                sectors at a time and the reader answered with
                                32 separate fseek+fread pairs through libfat,
                                and the fseek before each one discards whatever
                                stdio had buffered, so nothing amortises.

                                Only coalesces what is provably one contiguous
                                run inside one track (the bound does not assume
                                the track table is sorted). Single sectors,
                                negative file offsets, short reads and missing
                                tracks all fall through to the original
                                per-sector path, which is untouched, so the two
                                agree byte for byte.

                                Default OFF: it changes the disc read path, so
                                A/B it against a known-good boot first. Watch
                                disc= and rd= in the [FPROF] tail lines.

        cdi_hdr_fix=on      <- on/off, where a .cdi (DiscJuggler) image keeps its
                                header. Only V3.5 stores the offset from the
                                end of the file; V2 and V3 store an absolute
                                one (cdirip). Default on. off (legacy) read V2
                                from byte 0 and V3 from the end, found 0
                                sessions and refused the image (Crazy Taxi PAL,
                                a V3 CDI). V3.5 images are read the same either
                                way. Applied when the image is opened.
        gdrom_delay=3600    <- NUMERIC, KB/s the GD-ROM DMA may move. 0 = off
                                (legacy: the whole request moves in one
                                synchronous burst, roughly 500x a real drive).
                                1800 is about a real GD-ROM (12x CD).

                                THIS is the loading-screen fix, not disc_bulk.
                                frame_prof measured a 172 ms frame on SFA3 --
                                disc=118.65 ms over rd=114 calls, i.e. 7.5 MB
                                moved between two vblanks, a ten-field freeze.

                                That is not slow I/O, which is worth saying
                                because it was the first theory and it was
                                wrong. The disc census reads cnt(32:118) and
                                bulk=120 runs: 32 sectors a call, coalesced,
                                near 60 MB/s. Nothing is inefficient; the
                                loader is simply unpaced.

                                A byte budget is credited from elapsed SH4
                                cycles in SlowUpdate() and spent by
                                UpdateGDRom(), which moves what it can afford
                                and returns to be resumed next tick. SB_GDST
                                stays 1 by itself because the transfer really
                                is unfinished, so the completion path needs no
                                surgery -- that is what makes it safe. An
                                earlier attempt that held the COMPLETION in the
                                scheduler instead hung after the Dreamcast
                                logo. Do not reinvent that one.

                                Higher = shorter load, bigger per-frame bite.
                                3600 is a good start. Default OFF; A/B it and
                                watch for a game that times out.

        cable=2             <- (0|1|2 or composite|rgb|vga; alias cable_type), what video cable the emulated
                                Dreamcast believes is attached. 0 = composite
                                (legacy default), 1 = RGB SCART, 2 = VGA.

                                On 0 and 1 the guest takes its refresh rate
                                from the broadcast byte in dc_flash.bin, so a
                                PAL flash gives a 50 Hz guest. A Wii set to
                                EDTV/HDTV 480p can only output 60 Hz, and then
                                one emulated frame in five has to be held an
                                extra field, permanently. frame_prof measured
                                exactly that on SFA3: VI 1x:387 2x:88 3+:15
                                over 512 frames, ~60.2 Hz out against a
                                49.92 Hz guest. A cadence mismatch is not
                                something CPU work can fix.

                                cable=2 (VGA) is 640x480 progressive at 60 Hz
                                by definition, whatever region the flash is,
                                so it lines the guest up with a 480p console
                                exactly and drops the 17%% PAL slowdown too.
                                The catch is real Dreamcast behaviour: a game
                                that does not support VGA refuses to boot and
                                says so. Per-game is exactly the right place
                                to record which ones those are.
        flash_broadcast=disc <- off/disc/ntsc (or 0/1/2), the broadcast byte of
                                the flash's factory partition, which picks
                                50 or 60 Hz on composite/RGB. Default disc.
                                off (legacy) leaves the flash alone, so a PAL flash
                                gives a 50 Hz guest. disc sets NTSC when the
                                disc's IP.BIN lists J or U and PAL when it lists
                                only E (GDIs always read NTSC: the GDI reader
                                patches their area to JUE). ntsc always sets
                                NTSC, as Flycast does. The flash's own byte is
                                put back before the flash is saved. Unlike
                                cable=2 no game refuses to boot over it; it
                                only changes games that take their refresh
                                rate from the flash (most do: Rayman 2, CvS2).

        jit_ccalls=on       <- on/off, DEBUG probe. Counts every C function the
                                dynarec still calls out to and prints a [CC]
                                block once a second with per-second AND
                                per-frame rates: scheduler tick, interrupt
                                dispatch, bm_GetCode, do_sqw (store queue ->
                                TA), UpdateSR, UpdateFPSCR, fsqrt, fsrra,
                                ReadMem/WriteMem (i.e. the inline + fastmem
                                fast path was missed), mac saturation.
                                Counters sit inside the callees, so this is
                                far cheaper than jit_hotblocks (which costs a
                                measured 12.6%) — but still re-measure SPEED%
                                with it off. Use it to pick the next target
                                instead of guessing from the emitter.
                                Debug preset — default off.

        blockcopy=on        <- on/off, store-queue and DMA block transfers
                               copy in bulk instead of running the memory
                               dispatcher once per 32-bit word (do_sqw did
                               8 calls per non-TA flush).
        jit_fsqrt=on        <- on/off, inlines fsqrt as frsqrte + Newton-
                               Raphson instead of calling newlib sqrtf
                               (a 25-iteration bit loop). Bit-exact.
        jit_fipr=on         <- on/off, the dynarec's fipr/ftrv sum in double
                               and round to single once, as the SH4 does,
                               instead of after every fmadds. Fewer wrong
                               low bits when the terms cancel. Default off.
        div32_fix=on        <- on/off, the dynarec's matched rotcl/div1 divide
                               is a 64/32 divide in one's complement, as the
                               SH4 chain really is (Flycast). Default on. off
                               (legacy) did 32/32 and dropped the high word:
                               wrong quotients for every unsigned 64/32 and
                               about 1 in 3 signed divides (BIOS, Sonic
                               Adventure, Rayman 2 use it). Read when code is
                               COMPILED, so set it before launching.
        interp_fix=on       <- on/off, the SH4 interpreter's div1, addv, subv,
                               mul.l, mac.w and mac.l give the manual's result
                               (dc/sh4/sh4_cpu.cpp). Default on. off (legacy):
                               div1 wrong on 3 steps in 4, signed overflow in
                               C for addv/subv/mul.l, mac.w with S=1 skipped,
                               mac.l with S=1 a hang. Matters in interpreter
                               mode and wherever the dynarec falls back.
        gdrom_stat_fix=on   <- on/off, the drive's position reports (REQ_STAT,
                               GET_SCD) give the real FAD, track and ctrl/ADR
                               from the TOC, in Flycast's layout. Default on.
                               off (legacy): REQ_STAT read FAD 45150 back as
                               176 on big endian, GET_SCD format 1 had every
                               byte one late. BIOS CD player, CD music timing.
        gdrom_hang_fix=on   <- on/off, rare drive commands are answered like a
                               real drive (abort, clamp, ignore) instead of a
                               die()/verify() that freezes the Wii: unknown ATA
                               command, EXEC_DIAG, IDENTIFY_DEV, CD_READ2
                               length, GET_TOC/SET_MODE length, DRVSEL/COMMAND
                               writes, GD-DMA length 0 or longer than its read,
                               2340-byte sectors. Default on.
        toc_fix=on          <- on/off, the TOC the BIOS and games read: ADR 1
                               on every real track (GDI/MDS stored 0), a data
                               lead-out entry (CTRL 4, ADR 1), the GDI's
                               single-density lead-out from track 2's file size
                               (not a fixed 13085), and the GDI session table
                               (session 2 starts at track 3; a typo wrote it
                               into session 1). Default on. Read when the disc
                               is opened / the TOC is built.
        spg_fix=on          <- on/off, video timing as Flycast: the interlace
                               field bit toggles once per frame (it flipped on
                               every scanline), the HBlank interrupt follows
                               SPG_HBLANK_INT (mode 0 compare line, mode 2 every
                               line; it fired only at vblank start), and
                               SPG_VBLANK_INT resets to 0x00150104. Default on.
        ta_guard=on         <- on/off, a bad tile-accelerator record (list-set
                               type, reserved types 3/6, a polygon header with
                               no valid type) is skipped. off (legacy): die(),
                               a hang, or a call through a wild pointer.
                               Default on.
        gdrom_spinup=on     <- on/off, with no disc the drive reports BUSY for 3
                               emulated seconds after a reset, then NODISC, so
                               the BIOS plays its swirl intro. Default on.
        rtc_host=on         <- on/off, the Dreamcast clock is set from the Wii's
                               clock at every boot (Flycast). off (legacy): it
                               resumed from the value saved at the last exit.
                               Also fixes the DST correction (+1 h, was +24 h).
                               Default on.
        idle_kamui=on       <- on/off, the Kamui2 vsync wait loop (CvS2, Rez,
                               Ikaruga, Quake III, Rayman 2, ...) ends its
                               timeslice after one turn instead of spinning
                               ~13 turns of pure waiting per slice. Matched by
                               its exact code; emulated time per slice is
                               unchanged. Default on. Read when code is
                               COMPILED, so set it before launching.
        idle_hook=on        <- on/off, the Sega-library "while (busy) call an
                               (empty) hook" wait loop (Sega Tetris, ChuChu
                               Rocket) ends its timeslice after one turn
                               instead of spinning ~6 turns of pure waiting
                               per slice. Matched by its code shape; emulated
                               time per slice is unchanged. Default on. Read
                               when code is COMPILED, so set it before
                               launching.
        idle_shinobi=on     <- on/off, the Shinobi library's idle task walk
                               (Garou, Border Down, Sonic Shuffle, ...) leaves
                               a debt of 15 timeslices that the next interrupt
                               drops, instead of walking an empty task table
                               all slice long. Matched by its exact code.
                               Default on. Read when code is COMPILED, so set
                               it before launching.
        idle_x3=on          <- on/off, PER GAME. The idle-loop rule bills a
                               small read-only conditional block x3 (only a bf
                               or a backward bt) instead of x30, so work blocks
                               the x30 rule over-billed get their time back.
                               Costs ~x1.5 SH4 host time: helps a game below
                               its frame rate with time to spare (PS3: Jet
                               Grind Radio, Donald Duck, PSO, Sonic Adventure),
                               hurts others (Quake III, Tomb Raider, Looney
                               Tunes, Ecco). Default off. Read when code is
                               COMPILED, so set it before launching.
        idle_skip=on        <- on/off, general pure-loop idle skip (NotDC-PS3
                               findings item 2). A backward conditional loop
                               whose turn writes no guest memory and leaves no
                               SH4 register changed (checked by hashing the
                               GPRs) ends its timeslice after one turn. No
                               known library code pattern is needed, so it
                               catches wait loops the fixed Kamui/Hook/Shinobi
                               rules miss. The register hash is essential:
                               without it Sonic Adventure slows on PS3.
                               Default on. Read when code is COMPILED, so set
                               it before launching.
        cri_idle=on         <- on/off, the idle thread of CRI's sound library
                               (NotDC-PS3). Found by exact code, two forms. A
                               turn that did no work skips 16 timeslices, until
                               the next interrupt. Code Veronica, Skies of
                               Arcadia, Sonic Adventure 2, Jet Set Radio, Quake
                               3, Napple Tale. Default on. Read when code is
                               COMPILED, so set it before launching.
        jit_cycle_check=loops <- off/cold/loops (or 0/1/2; on = loops), where a
                               compiled block tests for the timeslice's end
                               (NotDC-PS3, +1.9% there). off: every block,
                               legacy code. cold: every block, the exit moved
                               out of the hot code, same timing. loops: only
                               blocks that can close a loop. Default loops. Set
                               before launching.
        ram_sq_direct=on    <- on/off, a store-queue flush to main RAM is one
                               32-byte cache-line copy, without the block-write
                               helper (NotDC-PS3). TA and VRAM flushes are
                               unchanged. Default on. Set before launching.
        mmio64_fix=on       <- on/off, word order of a 64-bit pair access
                               (fmov.d / SZ=1 fmov) on a HANDLER region: OC-RAM
                               (0x7C000000), the 32-bit VRAM window, AICA RAM,
                               the area 0/7/P4 registers. on: FRn at addr, as
                               RAM/VRAM/SQ already do (dc/mem/_vmem.cpp).
                               off = legacy little-endian split, which swapped
                               the two words on the Wii whenever a pair met
                               single-word accesses. Fixed World Series
                               Baseball 2K2's black menu (Dolphin-confirmed
                               2026-11-11).
                               Default on.
        flash_chip=on       <- on/off, the BIOS flash obeys its chip's command
                               sequences (Flycast): a program only clears bits,
                               an erase sets 0xFF, the factory partition is
                               protected, and the command bytes are no longer
                               stored as data. off (legacy): every write was
                               plain RAM. Default on.
        flash_save=on       <- on/off, the BIOS flash is written back to
                               data/dc_flash_wb.bin at exit when the session
                               changed it (BIOS settings, a game's flash data).
                               Needs flash_chip=on. Delete dc_flash_wb.bin to
                               go back to dc_flash.bin, which is never written.
                               off (legacy): never saved. Default on.
        inf_vtx=on          <- on/off, a TA vertex with 1/W = +inf (W = 0, x/y
                               NaN) is cut out of its strip instead of being
                               sent to GX: Soul Calibur's spikes and garbage
                               triangles. The finite runs around it are drawn
                               as their own strips. Default on.
        far_clamp=on        <- on/off, the depth floor for far vertices. off
                               (legacy): 1/W is floored at 0.0001, so everything
                               past W = 10000 lands on one depth and the far
                               scenery is ordered by submission alone (Maximum
                               Speed). on: floor 0.00001, W up to 100000.
                               Ignored under legacy_depth. Default on.
        tex_wrap_guard=on   <- on/off, stops the persistent texture arena from
                                recycling bytes the GPU is still sampling this
                                frame (texture corruption when the cache fills).
                                Drains the GPU once before recycling mid-frame.
        tex_clamp_fix=on    <- on/off, a cached texture uses the wrap mode
                                (clamp/flip) of the polygon drawing it, not of
                                the first polygon that decoded it. Fixes tiled
                                surfaces streaking to infinity (JSR floor).
        tlut_fix=on         <- on/off, CI4/CI8 palettes come from a per-render
                                copy of palette RAM instead of a 16-slot ring
                                the GPU can be handed back overwritten. Fixes
                                characters flickering through wrong colors at
                                full speed (SF3 3rd Strike). Default on.
        pal_stride_fix=on   <- on/off, palette textures (4bpp/8bpp) are never
                                taken for stride surfaces. Off = palette banks
                                48-63 are re-decoded on every draw (Super
                                Puzzle Fighter II X: 7 FPS). Default on.
        decal_fix=on        <- on/off, TSP Decal shading (ShadInstr 0) draws the
                                texture as-is and ignores the vertex colour,
                                like the PVR. Off = texture x vertex colour
                                (legacy). Fixes Soldier of Fortune's black
                                level. Default on.
        float_color_fix=on  <- on/off, float vertex colours saturate to 0..255
                                like the PVR. Off (default) = a negative
                                component wraps to 255, full brightness.
        ta_arena_fix=on     <- on/off, hard stops on the TA vertex/strip/param
                                arenas, and a strip still open when the render
                                starts is carried into the next frame instead
                                of ending with a garbage count. Fixes mad
                                vertices then a GX FIFO error (18 Wheeler,
                                Castlevania HALL, Test Drive 6 2P...; issue
                                #16). Off = legacy, no bounds. Default on.
        ta_ctx_fix=on       <- on/off, a render that starts after the game began
                                building the NEXT frame's list (TA_LIST_INIT,
                                another TA_ISP_BASE than PARAM_BASE) draws only
                                the finished list, like the PVR's double
                                buffer. Fixes geometry flickering away and back
                                (Magforce Racing, issue #16). Off = legacy,
                                render everything accumulated. Default on.
        vbl_fb_fix=on       <- on/off, a vblank that follows a presented 3D
                                frame never blits the VRAM framebuffer over it
                                (Flycast's render_called rule). Fixes the 3D
                                frame alternating with a stale VRAM image every
                                vblank (Toy Racer with split_screen=both). Off =
                                legacy, the magic word alone decides. Default on.
        vbl_flip_fix=on     <- on/off, a finished 3D frame is flipped to the
                                screen at the vblank, not when it is done, so of
                                two renders in one vblank only the last is
                                shown (the PVR only scans out the framebuffer).
                                Fixes Toy Racer's black screen: its near-empty
                                first pass was the frame on screen. Off =
                                legacy, every render is flipped. Default on.
        strip_dedup=1     <- 0/1/2 (NUMBER, not on/off). Skip the texture
                                bind a strip repeats from the strip before it.
                                A game drawing many copies of one model submits
                                one polygon header per copy, all carrying the
                                same TSP/TCW, and everything the bind derives
                                comes from that header alone.
                                0 = off (legacy, every textured strip re-binds)
                                1 = census only: applies state exactly as
                                    legacy, skips NOTHING, and dumps the
                                    redundancy to /ndclog.txt once a second.
                                    Run this FIRST -- it prints the hit rate
                                    mode 2 would actually get, plus the top
                                    textures by geometry, so a scene with no
                                    repeats says so in one line.
                                2 = skip repeated binds. Assumes the VRAM texels
                                    behind a repeated TCW did not change between
                                    the two strips, which is why it is opt-in.
        sched=on            <- on/off, unified cycle-deadline event scheduler
                                (dc/sh4/sh4_sched.cpp). Fires the completion/IRQ
                                events whose RELATIVE ordering matters (GD-ROM
                                read-done, ch2/PVR/AICA-DMA completion, render-
                                done, TA list-end) through one deadline queue in
                                true hardware order, instead of at their own tier
                                of the Medium/Slow/VerySlow timeslice cascade.
                                Leading suspect for the cross-game post-logo
                                stall (Rez). Default off. EXPERIMENTAL — A/B.
        gdrom_071_status=on <- on/off, SPI 0x71 drive status (from 063ba06).
                                on (default): after an SPI 0x71 reply set the
                                status the way PSP does (GdRom/CdRom_XA ->
                                PAUSE, otherwise STANDBY); Rez's disc streamer
                                needs it. off: leave it stale (legacy fallback).
        sq_vram_interleave=on <- on/off, TAWrite/TAWriteSQ direct-VRAM writes
                                (from 063ba06). on (default): honour the
                                window's bus select (SB_LMMODE0 for 0x11,
                                SB_LMMODE1 for 0x13) -- bus 1 interleaves 32->64
                                through pvr_write_area1_32, bus 0 stays linear,
                                as Flycast does. off: always linear, the legacy
                                fallback. 063ba06 interleaved unconditionally,
                                which broke HSF2; this is the corrected version
                                (Wii-confirmed on HSF2 + Rez).
        vertex_color=on <- on/off, real PVR Intensity (Gouraud) shading: each
                                vertex's scalar intensity is multiplied by the
                                polygon's FaceColor (see gxRend.cpp
                                VERTEX_COLOR()). Default off keeps the
                                old flat-grayscale behavior for every other game;
                                Crazy Taxi needs this on for its HUD arrow/dollar
                                sign to show their real color instead of gray.
        pcw_list=on         <- off/on/nozwrite. Honour a polygon's own
                               PCW.ListType for the blend state, even when the
                               TA filed it in another list's range. on = blend
                               only, nozwrite = also drop its depth write.
                               Needs blend_mode=on. Headhunter's menu needs it.
        tex_alpha=on        <- on/off, honour TSP.IgnoreTexAlpha (read the texture
                               alpha as 1.0 on the polygons that set the bit).
                               Headhunter's black ARGB1555 VQ panels need it.
        blend_mode=on       <- on/off, per-polygon TSP SrcInstr/DstInstr blend mode
                                for the translucent list (see gxRend.cpp
                                BLEND_MODE()). on (default, correct) applies the
                                polygon's actual blend factors each frame;
                                off (legacy) skips the per-polygon override and uses
                                the GX default, which is faster but renders
                                Resident Evil 3's translucent polygons incorrectly.
        fps_boost=on        <- on/off, only used when blend_mode=on (see gxRend.cpp
                                BLEND_FPS_BOOST()). on forces alpha_fmt=0 (skips the
                                alpha-test/ZCompLoc pass) for every polygon outside
                                the translucent list, saving a couple of FPS (e.g.
                                Castlevania) at the cost of incorrect alpha on some
                                opaque/punch-through polys. Default off (correct).
        punch_through=on    <- on/off, punch-through list fix (see gxRend.cpp
                                PUNCH_THROUGH_FIX()). on (default, correct) draws
                                lists in OP -> PT -> TR order with the PT list
                                alpha-tested against PT_ALPHA_REF and blending off,
                                like real PVR; off (legacy) draws PT polys last, in
                                the translucent blend state.
        offset_color=on     <- on/off, offset (specular) color (see gxRend.cpp
                                OFFSET_COLOR_FIX()). on renders textured polys as
                                PIX = base*tex + offset like real PVR (specular
                                highlights on cars/water), costing 4 bytes/vertex
                                of FIFO and a second TEV stage on offset polys;
                                off (default, legacy) drops the offset color.
        trans_sort=on       <- on/off, translucent depth sort (see gxRend.cpp
                                TRANS_SORT()). Real PVR autosorts translucent
                                pixels in hardware; on sorts the TR strips
                                back-to-front (painter's algorithm) before
                                drawing, fixing wrong overlaps in alpha-heavy
                                scenes, at some CPU cost per frame;
                                on (default) sorts back-to-front, off is the
                                legacy submission-order draw.
        autosort=2          <- 0..4, REAL per-pixel PVR autosort via GX depth
                                peeling (see gxRend.cpp AUTOSORT()). The value
                                is the max number of translucent depth LAYERS
                                composited per pixel: each layer costs ~2 extra
                                walks of the translucent geometry plus 2 EFB Z
                                copies, so this is very GPU-heavy — use 2 or 3,
                                per-game, only where trans_sort's per-strip
                                painter sort is not enough (intersecting or
                                interleaved translucent geometry). Overrides
                                trans_sort; layer_sort overrides it. Best with
                                punch_through=on. 0 (default): off.
        render_to_texture=on <- on/off/overlay/keep, render-to-texture support (see
                                gxRend.cpp RENDER_TO_TEXTURE()). Frames whose
                                write address (FB_W_SOF1) has bit 24 set target
                                the 64-bit texture area — mirrors, TV screens,
                                sniper scopes, some menu effects.
                                on renders them and copies the EFB back into
                                emulated VRAM at FB_W_SOF1 so the game can bind
                                the result as a texture, at the cost of an EFB
                                copy + CPU convert per RTT frame;
                                keep is on PLUS the render does not consume
                                the TA list, so the display render that follows
                                draws the whole accumulated list -- needed by a
                                game that renders one list twice (Silent Scope's
                                sniper scope). The shared list is split by
                                user tile clip: clipped strips go to the
                                texture, unclipped ones to the screen;
                                overlay does not resolve a texture but carries
                                the pass's geometry into the next display frame
                                and draws it last, flat on top (near-plane
                                parked, GX_ALWAYS, no Z-write) — for passes we
                                cannot resolve, e.g. Silent Scope's crosshair;
                                off (default, legacy) drops those frames, but
                                leaves their geometry in the buffers where it
                                leaks into the next frame uncontrolled.
        mipmap=fast         <- off/fast/trilinear (or 0/1/2), GX mipmap
                                generation (see gxRend.cpp MIPMAP_*()).
                                off (default) = legacy base-level-only, fastest;
                                fast = generated mip chain sampled with
                                nearest-mip bilinear — kills distant-texture
                                shimmer at near-zero GPU cost; trilinear = best
                                quality but takes 2 texture cycles/texel on
                                Hollywood, halving texture fill rate (-40% FPS
                                in Test Drive 6).
        yuv_stride=auto     <- off/auto/always (default auto). Decides the REAL
                                per-row pitch of a YUV422 source, which can be
                                smaller than the declared power-of-two texture
                                size. auto = only for a texture the YUV converter
                                wrote, i.e. an FMV frame (Bomberman, Test Drive 6,
                                Dino Crisis). always = the old behaviour, taken
                                from TA_YUV_TEX_CTRL for EVERY YUV422 texture:
                                a game that never programs that register then
                                decodes its YUV art as 16x16 and it goes black
                                (Soul Calibur character select). texctl = auto,
                                plus the real hardware stride wherever the
                                texture's TCW.StrideSel bit is set: the row pitch
                                is TEXT_CONTROL[4:0] x 32 texels. Used only as a
                                fallback when the converter never tracked the
                                surface, and applied to the SOURCE PITCH, never
                                to the declared width - rewriting the width
                                rescales every UV, which is the tearing itself.
                                texctl also covers the planar RGB path, the last
                                place still guessing a blind 512. Try texctl
                                first if a movie is still sliced under auto;
                                always only after that.
        yuv_twiddle_fix=on  <- on/off (default off). Fixes TWIDDLED YUV422
                                textures (static YUV art, not FMV): the legacy
                                decoder swapped the two u16 halves of each source
                                u32 and read luma/chroma from the wrong byte, so
                                the picture collapses onto a green<->magenta
                                duotone. Virtua Fighter 3tb "FIRST MATCH".
        seam_fix=on         <- on/off (default off), half-texel UV inset via a
                                per-texture GX matrix (see gxRend.cpp SEAM_FIX()).
                                Stops GX_LINEAR from sampling past a sprite's own
                                texels, killing the thin black "seam" line between
                                2D tiles/sprites without dropping to GX_NEAR. Keeps
                                wrap/tiling intact (sub-texel shift only).
        fog=on              <- on/off (default off). Per-polygon PVR2 fog (see
                                gxRend.cpp FOG()): honours each polygon's
                                TSP.FogCtrl - look-up table (FOG_TABLE +
                                FOG_DENSITY, colour FOG_COL_RAM), per-vertex
                                (coefficient = the vertex's offset-colour alpha,
                                colour FOG_COL_VERT), no fog, and LUT mode 2.
                                Evaluated per vertex on the CPU and blended by one
                                extra TEV stage. Gives racers/outdoor games their
                                distance haze back instead of hard geometry that
                                pops in. Costs 4 bytes/vertex plus a TEV stage on
                                fogged polygons only.
        fog_index=off       <- on/off, on indexes the fog table with
                                FOG_DENSITY / W (the PVR's 1/W depth, as Flycast's
                                GLES path) instead of W * FOG_DENSITY (off).
                                Only matters with fog=on. Default off.
        fixed_depth=1       <- 0/1/2, fixed depth projection (see gxRend.cpp
                                FIXED_DEPTH_*()). 0 (default, legacy) tracks the
                                scene's min/max depth on every TA vertex to fit
                                the Z range each frame; 1 (wide) and 2 (tight)
                                skip that per-vertex tracking and project with
                                fixed near/far planes — slightly faster vertex
                                decode, but a coarser Z buffer. wide covers
                                W=[0.0001..100000] (safe everywhere, may
                                Z-fight); tight covers W=[0.1..25000] (much
                                finer Z, but geometry outside that range clips,
                                so per-game only).
        legacy_depth=on     <- reproduce the depth pipeline exactly as it stood
                                at commit 1bb8c27, the last state known to render
                                certain games correctly. Three things differ from
                                today and all three are restored together: fixed
                                planes NEAR=0.001 / FAR=10000*1.001; vert_base
                                clamps 1/W at 0.001 instead of 0.0001; and no
                                per-vertex min/max tracking or margin/HUD vertex
                                fixups. The clamp is the part fixed_depth cannot
                                express, which is why no fixed_depth value
                                reproduces 1bb8c27. Overrides fixed_depth.
        depth_clip=1        <- 0/1/2, real-Wii Z-clip workaround (see gxRend.cpp
                                DEPTH_CLIP_*()). Dolphin never Z-clips, so
                                menus/intros that sit on or beyond the depth
                                planes show there but vanish on real hardware.
                                0 (default, legacy) leaves XF clipping on;
                                1 pads the dynamic near plane by 0.1% so the
                                nearest 2D layer can't land exactly on it;
                                2 disables XF clipping entirely (Dolphin
                                behaviour: out-of-range Z clamps instead of
                                the poly vanishing).
        hud_pass=2          <- 0/1/2 (default 0=off), rescue the 2D HUD that
                                fixed_depth=tight clips (see gxRend.cpp HUD_PASS()).
                                Tight's near plane (W=0.1) fixes 3D Z-fighting but
                                clips the HUD, which parks nearer than that; this
                                re-parks the HUD onto the near plane (screen
                                position preserved) and draws it GX_ALWAYS.
                                1 = overlay (no Z-write) — HUD may be overdrawn by
                                geometry drawn after it. 2 = protect (Z-write at
                                the near plane) — later scene polys fail GEQUAL so
                                the HUD stays on top; avoid on games with a large
                                near-clipped quad drawn early (it would stamp the
                                whole scene's depth). Companion to fixed_depth=2 —
                                a no-op without it.
        subpass_zclear=on   <- on/off, sub-pass depth-only Z clear (see gxRend.cpp
                                SUBPASS_ZCLEAR()). Re-parks the whole Z buffer at a
                                known W (a full-canvas GX_ALWAYS quad, color/alpha
                                writes off — GX has no partial/depth-only EFB clear
                                outside a real copy-out) WITHOUT touching color, so
                                a geometry group drawn right after (e.g. a
                                hud_pass=2 PROTECT-mode overlay) starts from a
                                clean depth baseline instead of whatever the main
                                scene left behind. off (default): single shared
                                depth pass, legacy. on: re-park before that later
                                pass — opt-in per-game, since a game that
                                interleaves HUD strips back into the middle of its
                                3D geometry would have its main scene's depth
                                wiped early.
        poly_offset=1       <- 0..3, native polygon offset / Z bias tier (see
                                gxRend.cpp POLY_OFFSET()). Real hardware has no
                                glPolygonOffset-style register — no programmable
                                shaders means there is no way to nudge a
                                fragment's post-transform Z from the pixel
                                pipeline. The GX equivalent is a Z-TEXTURE in ADD
                                mode (GX_SetZTexture): every fragment drawn while
                                it's bound gets a constant bias added to its depth
                                before the Z test/write, a slope-independent
                                "units" bias. Applied to the Punch-Through (PT)
                                list, where the Dreamcast pipes co-planar decals /
                                shadows / road-markings that PVR's tile order used
                                to sort for free. 0 (default): off, legacy.
                                1..3: increasing bias strength tier (see
                                s_poly_offset_frac[] in gxRend.cpp).
        async_render=on     <- on/off, async GPU present (see gxRend.cpp
                                ASYNC_RENDER()). off (default, legacy) blocks the
                                CPU in GX_DrawDone() until the GPU finishes the
                                frame; on queues the frame and returns at once —
                                the SH4 core emulates the next frame while the
                                GPU draws, and the finished frame is presented
                                at the start of the next one. One frame of
                                extra display latency; big FPS gain whenever
                                the GPU takes a meaningful slice of the frame.
        tmem_cache=on       <- on/off, persistent GPU texture cache (see gxRend.cpp
                                TMEM_CACHE()). off (default, legacy) invalidates
                                the GPU's 1MB texture cache (TMEM) every frame,
                                re-fetching every texel from RAM; on invalidates
                                only when a texture is actually re-decoded, so
                                unchanged textures stay cached across frames —
                                more texture fill rate.
        cdda=on             <- on/off, CD audio (Red Book) music (see sgc_if.cpp
                                CDDA_FIX()). off (default, legacy) leaves the
                                AICA EXTS0 input silent, so games that play
                                music as CD audio tracks have no music; on pulls
                                the playing track's sectors from the disc image
                                (~75 reads/s) and mixes them into the output.
        cdda_pause_fix=on   <- on/off, a CD-audio PAUSE (SPI_CD_SEEK parameter 4)
                                keeps the play position, as nullDC-v1, Reicast
                                and Flycast do (dc/gdrom/gdromv3.cpp). Default
                                on. off (legacy) moves the head to FAD 150 and
                                reports STANDBY, so music resumed after a pause
                                restarts from the disc start or stays silent
                                (ChuChu Rocket, Looney Tunes Space Race).
        cdda_state_fix=on   <- on/off, Flycast's CD-audio state machine
                                (NOINFO/PLAYING/PAUSED/TERMINATED): a seek
                                pauses, a resume plays only a pause, a data read
                                stops the audio, the end is >= and reads "ended
                                normally", end FAD 0 = end of disc, a disc
                                change stops it. Default on. off = legacy single
                                "playing" flag.
        cdda_clock=realtime <- realtime/emulated (also on/off), which clock CD
                                audio music follows. realtime (default): it
                                gets its own ASND voice fed 75 sectors per REAL
                                second, as the real drive streams it, so it
                                keeps its tempo and pitch when the game runs
                                below 100% (wii/wii_audio.cpp CD voice, sgc_if.cpp
                                cdda_rt_pump). The drive position, "ended" and
                                repeat count the game reads move by what was
                                actually played. emulated (legacy): one sector
                                per 588 emulated AICA samples, so the music
                                slows down/crackles with the game. Needs cdda on.
        sound_clock=realtime <- realtime/emulated (also on/off), PER GAME,
                                default emulated. Which clock the ARM7 sound CPU
                                and the AICA follow (plugs/vbaARM/arm_aica.cpp).
                                realtime: SEQUENCED music (played by the sound
                                CPU from AICA RAM) keeps its tempo when the game
                                runs below 100%; audio pacing is off, so pair it
                                with speed_limiter=on. Breaks music the main CPU
                                STREAMS to the sound chip (ADX/ADPCM rings):
                                stale pieces replay. From the Initial D 3 Wii
                                port's SOUND CLOCK.
        mute_pcm16=on       <- on/off, silence 16-bit PCM channels (see sgc_if.cpp
                                MUTE_PCM16_FIX()). off (default, legacy) plays all
                                sample formats. on drops any AICA channel whose
                                PCMS==0 (16-bit PCM) at KEY_ON — a workaround for
                                ChuChu Rocket's echoey/slow-motion 16-bit SFX. Note
                                this also mutes 16-bit music/voices, so it is a
                                per-game hack, not a general fix.
        aica_fast=on        <- on/off, cheaper AICA sound mixer (see sgc_if.cpp
                                GenerateAllFast()). Same output samples as off:
                                only playing channels are visited, the empty
                                filter-envelope call is gone, no DSP send while
                                the DSP is off, master volume is cached, silent
                                CD-audio sectors are skipped. off (default, legacy).
        aica_rel_cull=60    <- off/72/60/48 (on = 60), PER GAME speed trade,
                                default off. A sound that has been released and
                                is fading out is cut as soon as its loudest
                                send is below -72/-60/-48 dB, instead of being
                                mixed until it reaches the bottom. Changes the
                                sound slightly (quiet tails stop early). Sega
                                Tetris: 25-58 voices in a full well, ~2/3 of
                                them long fade-outs the game never lets finish.
                                Needs aica_fast on.
        adpcm_loop=on       <- on/off, a looped ADPCM sound keeps the decoder
                                state it had at the loop start and restores it
                                on each lap (Flycast), instead of resetting the
                                decoder every lap (off, legacy). Default on. A loop
                                that starts after sample 0 was decoded from the
                                wrong state on every lap after the first:
                                Sonic Adventure 2's held effects going almost
                                silent after ~1 s. Loops starting at 0 sound
                                the same either way. Covers both mixers.
        bg_poly=on          <- on/off, background polygon rendering (see gxRend.cpp
                                BG_POLY_FIX()). ISP_BACKGND_T's 3 vertices are
                                normally only used for the EFB clear color;
                                on additionally barycentric-extrapolates them
                                into a full-screen textured/Gouraud quad
                                (needed by Who Wants to Be a Millionaire's
                                background), at the cost of an extra texture
                                bind + polygon draw every frame;
                                off (default, legacy) draws nothing extra.
        x_scaler=on         <- on/off, PVR horizontal (X) scaler support (see
                                plugs/drkPvr/SPG.cpp X_SCALER() and regs.cpp
                                SCALER_CTL). A few games (Omicron The Nomad
                                Soul, Wacky Races) set SCALER_CTL.hscale and
                                render the scene 1280 pixels wide; real
                                hardware's video scaler then halves it 2:1
                                on framebuffer write (horizontal SSAA).
                                on widens the projected canvas to 1280 so
                                the whole scene maps to the screen; off
                                (default, legacy) leaves the canvas at 640,
                                showing only the left half in those games.
        y_scaler=on         <- on/off, PVR vertical (Y) scaler support (see
                                gxRend.cpp Y_SCALER()). The other half of the
                                same register x_scaler reads: SCALER_CTL's
                                vscalefactor field (6.10 fixed point, 0x400 =
                                1.0). Above 1.0 the CORE renders the scene
                                that many times TALLER and the video scaler
                                shrinks it back down on framebuffer write
                                (vertical SSAA / flicker filter); below 1.0
                                it renders shorter and the scaler stretches.
                                on scales the projected canvas height by the
                                factor so the whole scene maps to the screen;
                                off (default, legacy) ignores the factor and
                                shows only a slice in those games.
        h_scaler=on         <- on/off, PVR horizontal (H) scaler at video
                                output (see gxRend.cpp H_SCALER()):
                                VO_CONTROL.pixel_double. In the low-res video
                                modes the framebuffer holds a HALF-width (320)
                                image and the video DAC emits every pixel
                                twice to fill the 640-pixel line, so the scene
                                is drawn in a 320-wide screen space. on halves
                                the canvas to match; off (default, legacy)
                                projects it into a 640 canvas, where it fills
                                only the left half. This is the register-
                                driven counterpart of canvas_width below (for
                                games that render narrow WITHOUT setting the
                                bit), so an explicit canvas_width wins.
        exit_fix=1          <- 0/1/2/3, how the in-game exit combo leaves the
                                emulator (see wii/wii_exit.cpp). 0 = OFF, the
                                legacy bare exit(0). 1 = SAFE: stop the USB
                                pads, the ASND voice + DSP and the GX frame
                                ASYNC_RENDER left queued, let the Serial
                                Interface drain, flush the log and drop
                                Bluetooth, THEN exit(0). 2 = SAFE plus a
                                6-second watchdog that jumps straight to the
                                Homebrew Channel return stub if exit() still
                                wedges. 3 = also tests the combo ~once a
                                frame off the emulated scanline counter
                                (SPG.cpp), so a game that has stopped
                                polling Maple can still be exited; costs one
                                extra PAD/WPAD_ScanPads() per frame.
                                Fixes the intermittent "screen goes
                                black, Wii stays on" hang on the way back to
                                the loader: libogc's SYS_ResetSystem unwinds
                                the DSP, the GP, the pads and Bluetooth with
                                several UNBOUNDED waits, and the legacy path
                                handed it a machine still running flat out.
                                Global, not per-game -- set it in [default].
        crazy_taxi_hack=on  <- on/off, Crazy Taxi ONLY: bills its two loading
                               list loops x3 instead of x30 (33 s load)
        dino_crisis_inventory_hack=on <- on/off, forces one hardcoded texture
                                address (0x242000, see gxRend.cpp
                                DINO_CRISIS_INVENTORY_HACK()) to
                                bypass the persistent texture cache and
                                always redecode. Off by default -- this
                                address is meaningless for any game but Dino
                                Crisis, whose inventory preview icon lives
                                there: the game repaints that shared slot in
                                place with whichever item is selected, and
                                the persistent cache only ever checks "has
                                this slot been decoded once", so it never
                                notices and shows a stale (black) snapshot.
        canvas_width=384    <- integer, forced canvas width in 240p modes
                                (see gxRend.cpp CANVAS_WIDTH()). Some low-res
                                games draw their scene narrower than 640 and
                                pad the rest with filler, so no register or
                                measurement reveals the real width. This
                                forces the projected canvas width (320..1280)
                                whenever the video mode is non-interlaced
                                NTSC/PAL (240p); interlaced screens (boot
                                logos) keep the 640 canvas. Street Fighter
                                III / Double Impact: 384 (CPS3 arcade width).
                                0 (default): off, legacy canvas.
        split_screen=on     <- off (default) / on|tile_clip / multipass / both.
                                Split-screen multiplayer; the Dreamcast has two
                                ways to confine a viewport and games pick either
                                (see gxRend.cpp SPLIT_SCREEN()/SPLIT_COMPOSE()).
                                on (=tile_clip): both viewports come in ONE
                                render pass, each player's polygons carrying a
                                PVR User Tile Clip rect; each strip is scissored
                                to it. Without this the two cameras draw
                                fullscreen on top of each other and you mostly
                                see player 1 (Daytona USA, confirmed).
                                multipass: the game issues ONE RENDER_START PER
                                VIEWPORT into the same framebuffer, each
                                restricted to its band of it by FB_X_CLIP /
                                FB_Y_CLIP, the region array or a bumped
                                FB_W_SOF1. Legacy presents every one of those as
                                a whole frame, so the screen alternates player 1
                                / player 2 / player 1 — heavy flicker (Le Mans
                                24 Hours, Demolition Racer, Disney's Magical
                                Racing Tour). This draws each partial pass into
                                its own band of the EFB, leaves the EFB alone
                                between passes and presents ONE assembled frame.
                                both: a game doing per-poly tile clips inside
                                multi-pass renders.
        layout=off          <- off/chuchu/ddr_select/user_cfg/wiimote_analog,
                                the generic spelling of the special
                                controller layout slot the two keys below
                                also write (see main.cpp SPECIAL_LAYOUT_*).
                                wiimote_analog: a Wiimote with no expansion
                                (held sideways) drives the analog stick with
                                its D-Pad instead of the DC D-Pad; off keeps
                                the D-Pad digital. [default] sets
                                layout=off so the slot is reset on every game
                                selection -- every other preset field is reset
                                the same way. Without it a layout set by one
                                game, or picked by hand on the CONTROLS menu,
                                stayed active for every game chosen afterwards
                                in the same session.
        keyboard_layout=fr  <- us/fr/de/it/jp/es/pt/latam/br, the USB
                                keyboard plugged in for controller=keyboard (see main.cpp
                                g_keyboard_layout_preset, usbkbd_layout.h).
                                It describes the player's keyboard, not the
                                game, so [default] leaves it unset: the
                                choice made on the CONTROLS menu then stays
                                for every game of the session.
        slot2=vmu           <- vmu/jump_pack/mic, what sits in the second
                                expansion slot of each standard controller
                                (the first always holds a VMU). jump_pack is
                                the Puru Puru pack: the game's vibration
                                commands rumble that player's Wiimote,
                                GameCube pad or DualShock 3 (see main.cpp
                                g_slot2_preset, drkMapleRumble.cpp). mic is
                                the DC microphone (Seaman) in player 1's
                                slot, fed by a USB microphone or a Wii
                                Speak (drkMapleMic.cpp). vmu (default) is the
                                legacy two-VMU setup.
                                [default] sets slot2=vmu so one game's pack
                                does not stay in the slot for the next.
        layout_chuchu=on    <- on/off, ChuChu Rocket special controller
                                layout (see main.cpp g_special_layout_preset,
                                drkMapleDevices.cpp MapButtons()). All players:
                                Wiimote D-Pad Down/Right/Left/Up -> DC A/B/X/Y
                                (DC D-Pad unassigned in this mode); GameCube
                                A/B/X/Y -> DC A/X/B/Y; Classic Controller
                                keeps its normal by-position mapping (already
                                the same layout). off (default) restores the
                                normal per-button mapping. Shares the same
                                underlying preset slot as layout_ddr_select --
                                only set one of the two per game.
        layout_ddr_select=on<- on/off, DDR Club Mix/2nd Mix special layout
                                (see main.cpp g_special_layout_preset,
                                drkMapleDevices.cpp UpdateInputState()).
                                Holding the GameCube Z button forces the
                                analog stick to read fully down, which these
                                games treat as a "Select" input (change
                                dancer/arrow skin/sequence type, and enter
                                the Left/Right/Shuffle arrow option codes).
                                off (default) leaves the analog stick alone.
        audio_buffers=4     <- 0..8 or default/auto/saved, forces
                                settings.emulator.AudioBuffers, the depth of
                                the audio ring (see nullDC.cpp LoadSettings()
                                and wii/wii_audio.cpp). 0 = free-run: audio
                                never paces emulation and blocks are dropped
                                when the ring is full — for a game that
                                cannot reach 100%, pair 0 with audio_drc=3 and
                                the output is retuned to the rate the game
                                really produces instead of crackling, with no
                                frames given up. 1..8 = the emulation
                                thread blocks only once N blocks are already
                                queued, so it can work ahead into the free
                                slots instead of stopping at every block
                                boundary. 1 reproduces the old single-buffer
                                behaviour (no slack at all); 4 is the
                                recommended starting point. Pacing is a speed
                                limiter by construction — ASND accepts one
                                block per 21.333 ms tick, so sustained speed
                                is capped at audio_block/940.8 of real time.
        audio_block=0       <- 0..2, samples per ASND buffer: 0=1024 (23 ms,
                                caps emulation at 109% of real speed),
                                1=1536 (35 ms, 163%), 2=2048 (46 ms, 218%).
                                Bigger blocks give the ring more slack and
                                raise the pacing ceiling, at the cost of
                                output latency. Never goes below 944 samples:
                                anything shorter cannot keep the ASND voice
                                fed at 44.1 kHz whatever else is set.
        audio_drc=1         <- 0..3, dynamic rate control. Trims the playback
                                pitch to hold the ring near half full, so a
                                game sitting slightly off real speed plays
                                clean instead of crackling. 0=off,
                                1=+-1% (inaudible), 2=+-3%,
                                3=+-15% (follows a game well off 100%,
                                audibly detuned).
        audio_stats=on      <- on/off, one [WiiAudio] line per second to
                                /ndclog.txt: blocks, underruns, drops, pacing
                                waits, ring level and live pitch. Use it to
                                tell an underrun (ring empty, emulation too
                                slow) from a drop (ring full, emulation too
                                fast) before changing anything else.
                                default/auto/saved explicitly resets it to
                                the saved/cfg value (undoing a [default]
                                section override, or a previous game's
                                setting carried over this boot) — leaving
                                the key out entirely does the same thing
                                UNLESS an earlier section already forced it.
        wince=yes           <- yes/no (also on/off/1/0/true/false), flags a
                                game as built on Sega's Windows CE devkit
                                rather than the plain Katana SDK. Nothing here
                                needs HLE: the CE kernel ships on the game
                                disc and runs as ordinary SH4 code. What these
                                games need is the SH4 MMU — they run with
                                MMUCR.AT=1 and refill their own page tables
                                from the TLB-miss exception. NullDC4Wii only
                                implements the store-queue remap (dc/mem/
                                mmu.cpp), (ReadMem* /WriteMem*) never translate,
                                and the dynarec cannot take a mid-block
                                exception, so they are not expected to boot or
                                run correctly. No menu row: purely a cfg flag,
                                consumed once right after the options menu
                                (main.cpp displayWinCEWarning()) — the player
                                sees a warning and can press A to launch
                                anyway or B to go back to the file list.
                                Unlike every field above, NOT sticky across
                                game selections (see the comment in
                                preset_apply_fields): default no.
        boot_message="..."  <- free text shown to the player right after the
                                options menu, just before the controls/launch
                                screen (main.cpp displayBootMessage()). Use it
                                for a game's known problems / which options to
                                try. Example value (all on ONE cfg line, the
                                quotes are optional):
                                "Depth issue in-game, try DEPTH in the option menu"
                                A continues to
                                the controls menu and launch, B goes back to
                                the options menu so the settings can be
                                changed. Quotes around the value are optional
                                and stripped. No menu row (a menu cannot ask
                                for free text) — like wince, cfg-only and NOT
                                sticky across game selections: the message is
                                cleared on every launch. [default] may still
                                set one as a global note; a per-game
                                boot_message replaces it. Word-wrapped on
                                screen at ~70 columns, keep it under
                                BOOT_MESSAGE_MAX (192) characters, and avoid
                                ';' and '#' (both start a cfg comment on that
                                line).

    [default] is a special section, not matched against the filename: its
    fields are applied first, on every launch, before the per-game match
    below runs. Per-game sections only need to list fields that differ
    from [default].

    First matching rule wins.
    Fields left unset by both [default] and the matched section stay at
    whatever the user selected in the UI.

    The file is never kept in RAM: game_presets_apply() streams it back off
    the card/drive (one pass for [default], one for the per-game match),
    parsing into a single scratch slot — the old 4096-entry table cost
    ~2.6 MB of MEM2.

    IMPORTANT: matching is done by lowercasing BOTH the filename and the keyword,
    then using plain strstr() — no strncasecmp needed (avoids devkitPPC/newlib issues).
*/

#include "game_presets.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ctype.h>

// ---------------------------------------------------------------------------
// Global presets declared in main.cpp
// ---------------------------------------------------------------------------
extern int g_accuracy_int_preset;
extern int g_accuracy_fpu_preset;
extern int g_graphism_preset;
extern int g_gx_preset;
extern int g_lod_bias_preset;
extern int g_aniso_preset;
extern int g_ratio_preset;
extern int g_advanced_alpha_preset;
extern int g_frameskip_preset;
extern int g_texture_cache_preset;
extern int g_ppz_write_preset;
extern int g_trans_zwrite_preset;
extern int g_sprite_color_preset;
extern int g_vtx_alpha_preset;
extern int g_tex_alpha_preset;
extern int g_pcw_list_preset;
extern int g_list_order_preset;
extern int g_debug_skip_tex;
extern int g_debug_skip_tex_saved;
#define LAYER_BACK_TEX_MAX 4
extern int g_layer_back_tex[LAYER_BACK_TEX_MAX];
#define LAYER_FRONT_TEX_MAX 4
extern int g_layer_front_tex[LAYER_FRONT_TEX_MAX];
extern int g_x_scaler_preset;
extern int g_y_scaler_preset;
extern int g_h_scaler_preset;
extern int g_dino_crisis_inventory_hack_preset;
extern int g_canvas_width_preset;
extern int g_4bpp_preset;
extern int g_8bpp_preset;
extern int g_jojo_fix_preset;
extern int g_vq_cmpr_preset;
extern int g_decal_alpha_preset;
extern int g_speed_limiter_preset;
extern int g_render_delay_preset;
extern int g_vertex_color_preset;
extern int g_blend_mode_preset;
extern int g_rgb565_opaque_alpha_preset;
extern int g_blend_fps_boost_preset;
extern int g_show_fps_overlay;
extern int g_punch_through_preset;
extern int g_offset_color_preset;
extern int g_trans_sort_preset;
extern int g_autosort_preset;
extern int g_render_to_texture_preset;
extern int g_split_screen_preset;
extern int g_special_layout_preset;
extern int g_slot2_preset;
extern int g_mipmap_preset;
extern int g_seam_fix_preset;
extern int g_fog_preset;
extern int g_fog_index_preset;
extern int g_yuv_twiddle_fix_preset;
extern int g_yuv_stride_preset;
extern int g_fixed_depth_preset;
extern int g_legacy_depth_preset;
extern int g_depth_clip_preset;
extern int g_hud_pass_preset;
extern int g_async_render_preset;
extern int g_tmem_cache_preset;
extern int g_cdda_preset;
extern int g_cdda_clock_preset;
extern int g_sound_clock_preset;
extern int g_cdda_pause_fix_preset;
extern int g_cdda_state_fix_preset;
extern int g_cdi_hdr_fix_preset;
extern int g_mute_pcm16_preset;
extern int g_aica_fast_preset;
extern int g_aica_rel_cull_preset;
extern int g_adpcm_loop_preset;
extern int g_bg_poly_preset;
extern int g_layer_sort_preset;
extern int g_hokuto_hack_preset;
extern int g_puyo_hack_preset;
extern int g_crazy_taxi_hack_preset;
extern int g_exit_fix_preset;
extern int g_wince_preset;
extern int g_isp_depth_func_preset;
extern int g_isp_cull_preset;
extern int g_subpass_zclear_preset;
extern int g_poly_offset_preset;
extern int g_audio_buffers_preset;
extern int g_audio_block_preset;
extern int g_audio_drc_preset;
extern int g_audio_stats_preset;
extern int g_arm7_speed_preset;
extern int g_arm7_jit_preset;
extern int g_arm7_batch_preset;
extern int g_arm7_str_align_preset;
extern int g_arm7_reset_fix_preset;
extern int g_aica_race_preset;
extern int g_aica_dma_read_preset;
extern int g_aica_ca_clamp_preset;
extern int g_sh4_clock_preset;
extern int g_jit_sbp_preset;
extern int g_jit_ici_preset;
extern int g_jit_link_guard_preset;
extern int g_dma_fix_preset;
extern int g_mmucr_fix_preset;
extern int g_fastmem_preset;
extern int g_bcache_preset;
extern int g_dyn_ic_preset;
extern int g_fpu_pin_preset;
extern int g_jit_align_preset;
extern int g_ifb_flush_preset;
extern int g_ifb_probe_preset;
extern int g_jit_newops_preset;
extern int g_hotblocks_preset;
extern int g_jit_tfwd_preset;
extern int g_jit_fmov_preset;
extern int g_jit_carry_preset;
extern int g_jit_mac_preset;
extern int g_jit_fschg_preset;
extern int g_jit_cr0_preset;
extern "C" int g_jit_ccalls_preset;
extern "C" int g_ta_profile_preset;
extern "C" int g_frame_prof_preset;
extern int g_disc_bulk_preset;
extern int g_cable_preset;
extern int g_flash_broadcast_preset;
extern int g_disc_census_preset;
extern int g_scene_log_preset;
extern int g_gdrom_delay;
extern "C" int g_blockcopy_preset;
extern int g_jit_fsqrt_preset;
extern int g_jit_fipr_preset;
extern int g_div32_fix_preset;
extern int g_interp_fix_preset;
extern int g_gdrom_stat_fix_preset;
extern int g_gdrom_hang_fix_preset;
extern int g_toc_fix_preset;
extern int g_spg_fix_preset;
extern int g_ta_guard_preset;
extern int g_gdrom_spinup_preset;
extern int g_rtc_host_preset;
extern int g_idle_kamui_preset;
extern int g_idle_hook_preset;
extern int g_idle_shinobi_preset;
extern int g_idle_x3_preset;
extern int g_idle_skip_preset;
extern int g_cri_idle_preset;
extern int g_jit_cycle_check_preset;
extern int g_ram_sq_direct_preset;
extern int g_jit_nl_loop_preset;
extern int g_jit_nl_loop08_preset;
extern int g_jit_nl_diffuse_preset;
extern int g_mmio64_fix_preset;
extern int g_flash_chip_preset;
extern int g_flash_save_preset;
extern int g_inf_vtx_preset;
extern int g_far_clamp_preset;
extern int g_sched_preset;
extern int g_sys_gate_preset;
extern int g_sys_gate_batch_preset;
extern int g_gdrom_071_status_preset;
extern int g_sq_vram_interleave_preset;
extern int g_tex_wrap_guard_preset;
extern int g_tex_clamp_fix_preset;
extern int g_tlut_fix_preset;
extern int g_pal_stride_fix_preset;
extern int g_decal_fix_preset;
extern int g_float_color_fix_preset;
extern int g_ta_arena_fix_preset;
extern int g_ta_ctx_fix_preset;
extern int g_vbl_fb_fix_preset;
extern int g_vbl_flip_fix_preset;
extern int g_strip_dedup_preset;
extern int g_player_count;
extern int g_controller_type;
extern int g_keyboard_layout_preset;
extern int g_framebuffer_2d;
extern int g_fmv_format_preset;

// Debug logs (all OFF by default, options page 6). Per-game so a diagnostic can
// be armed for one disc without touching the menu — see the note in main.cpp
// about printf going to /ndclog.txt on the card.
extern int g_debug_fb2d;
extern int g_debug_message;
extern int g_debug_loop;
extern int g_debug_gdrom;

// Set once at boot (main.cpp) from WiiDRC_Inited() — true only on real Wii U
// hardware in vWii mode. Consumed below by <angle-bracket> alias groups.
extern bool g_is_wiiu;

// ---------------------------------------------------------------------------
// Internal structures
// ---------------------------------------------------------------------------

#define MAX_KEYWORD_LEN 64

struct GamePreset
{
    // -1 = not set (leave user default untouched)
    int accuracy_int;  // ACCURACY INT (SH4 timing)
    int accuracy_fpu;  // ACCURACY FPU (FIPR/FTRV precision)
    int graphics;
    int gx;
    int lod_bias;
    int aniso;
    int ratio;
    int adv_alpha;
    int frameskip;
    int tex_cache;
    int ppz_write;
    int trans_zwrite;
    int sprite_color;
    int vtx_alpha;
    int tex_alpha;
    int pcw_list;
    int list_order;
    int debug_skip_tex;
    int layer_back_tex[LAYER_BACK_TEX_MAX];
    int layer_back_tex_n; // -1 = key absent, else how many slots were given
    int layer_front_tex[LAYER_FRONT_TEX_MAX];
    int layer_front_tex_n; // -1 = key absent, else how many slots were given
    int x_scaler;
    int y_scaler;
    int h_scaler;
    int dino_crisis_inventory_hack;
    int canvas_width;
    int bpp4;
    int bpp8;
    int jojo_fix;
    int vq_cmpr;
    int decal_alpha;
    int speed_limiter;
    int render_delay;
    int vertex_color;
    int players;
    int controller;
    int keyboard_layout;
    int framebuffer_2d;
    int fmv_format;
    int blend_mode;
    int rgb565_opaque_alpha;
    int blend_fps_boost;
    int punch_through;
    int offset_color;
    int trans_sort;
    int autosort;
    int render_to_texture;
    int split_screen;
    int layout; // -1=not set, 0=SPECIAL_LAYOUT_OFF, 1=SPECIAL_LAYOUT_CHUCHU (see main.cpp)
    int slot2;  // -1=not set, 0=VMU, 1=JUMP PACK, 2=MICROPHONE (see main.cpp g_slot2_preset)
    int mipmap;
    int seam_fix;
    int fog;
    int fog_index;
    int yuv_twiddle_fix;
    int yuv_stride;
    int fixed_depth;
    int legacy_depth;
    int depth_clip;
    int hud_pass;
    int async_render;
    int tmem_cache;
    int show_fps;
    int cdda;
    int cdda_clock;
    int sound_clock;
    int cdda_pause_fix;
    int cdda_state_fix;
    int cdi_hdr_fix;
    int mute_pcm16;
    int aica_fast;
    int aica_rel_cull;
    int adpcm_loop;
    int bg_poly;
    int layer_sort;
    int hokuto_hack;
    int puyo_hack;
    int crazy_taxi_hack;
    int exit_fix;
    int wince;
    int boot_message_set;               // 0 = key absent, 1 = boot_message given
    char boot_message[BOOT_MESSAGE_MAX];
    int isp_depth_func;
    int isp_cull;
    int subpass_zclear;
    int poly_offset;
    int audio_buffers;
    int audio_block;
    int audio_drc;
    int audio_stats;
    int arm7_speed;
    int arm7_jit;
    int arm7_batch;
    int arm7_str_align;
    int arm7_reset_fix;
    int aica_race;
    int aica_dma_read;
    int aica_ca_clamp;
    int sh4_clock;
    int jit_sbp;
    int jit_ici;
    int jit_link_guard;
    int dma_fix;
    int mmucr_fix;
    int fastmem;
    int bcache;
    int dyn_ic;
    int fpu_pin;
    int jit_align;
    int ifb_flush;
    int ifb_probe;
    int jit_newops;
    int hotblocks;
    int jit_tfwd;
    int jit_fmov;
    int jit_carry;
    int jit_mac;
    int jit_fschg;
    int jit_cr0;
    int jit_ccalls;
    int ta_profile;
    int frame_prof;
    int disc_bulk;
    int cable;
    int flash_broadcast;
    int disc_census;
    int scene_log;
    int gdrom_delay;
    int blockcopy;
    int jit_fsqrt;
    int jit_fipr;
    int div32_fix;
    int interp_fix;
    int gdrom_stat_fix;
    int gdrom_hang_fix;
    int toc_fix;
    int spg_fix;
    int ta_guard;
    int gdrom_spinup;
    int rtc_host;
    int idle_kamui;
    int idle_hook;
    int idle_shinobi;
    int idle_x3;
    int idle_skip;
    int cri_idle;
    int jit_cycle_check;
    int ram_sq_direct;
    int jit_nl_loop;
    int jit_nl_loop08;
    int jit_nl_diffuse;
    int mmio64_fix;
    int flash_chip;
    int flash_save;
    int inf_vtx;
    int far_clamp;
    int sched;
    int sys_gate;
    int sys_gate_batch;
    int gdrom_071_status;
    int sq_vram_interleave;
    int tex_wrap_guard;
    int tex_clamp_fix;
    int tlut_fix;
    int pal_stride_fix;
    int decal_fix;
    int float_color_fix;
    int ta_arena_fix;
    int ta_ctx_fix;
    int vbl_fb_fix;
    int vbl_flip_fix;
    int strip_dedup;
    int debug_fb2d;
    int debug_message;
    int debug_loop;
    int debug_gdrom;
};

// Nothing from the .cfg stays in RAM: game_presets_apply() streams the file
// back off the card/drive and parses the one section it needs into this single
// scratch slot, so the whole system costs ~130 bytes of BSS instead of a
// MEM2 table.
static GamePreset s_scratch;

// Path remembered by game_presets_load() for the apply() streaming passes
static char s_cfg_path[256] = "";

// Exported so main.cpp can display the matched preset name in the options menu
char g_matched_preset_name[MAX_KEYWORD_LEN] = "";

// Exported so main.cpp's displayBootMessage() can show the matched section's
// free-text note. Cleared at the start of every apply pass so a message from
// the previous game can never carry over; [default] runs first, so a per-game
// boot_message simply replaces a [default] one.
char g_boot_message[BOOT_MESSAGE_MAX] = "";

// True when the section that matched used <angle> brackets (the Wii U gate),
// so main.cpp shows <name> rather than [name].
bool g_matched_preset_is_wiiu = false;

// ---------------------------------------------------------------------------
// String helpers  (no strncasecmp — not reliable on all devkitPPC newlib builds)
// ---------------------------------------------------------------------------

static void str_tolower_inplace(char* s)
{
    for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

// Trim leading/trailing whitespace in-place, returns pointer into s
static char* str_trim(char* s)
{
    while (*s && isspace((unsigned char)*s)) s++;
    char* end = s + strlen(s);
    while (end > s && isspace((unsigned char)*(end - 1))) end--;
    *end = '\0';
    return s;
}

// Case-insensitive key compare: lowercase both sides then strcmp
// Used for key/value parsing where we control both strings.
static int key_eq(const char* a, const char* b)
{
    char la[64], lb[64];
    strncpy(la, a, sizeof(la) - 1); la[sizeof(la)-1] = '\0';
    strncpy(lb, b, sizeof(lb) - 1); lb[sizeof(lb)-1] = '\0';
    str_tolower_inplace(la);
    str_tolower_inplace(lb);
    return strcmp(la, lb) == 0;
}

// Substring match: both haystack and needle are ALREADY lowercased at call site.
// Plain strstr() is sufficient and avoids any strncasecmp availability issues.
static bool str_contains(const char* haystack, const char* needle)
{
    if (!haystack || !needle || !*needle) return false;
    return strstr(haystack, needle) != NULL;
}

// Strip an inline comment (; or #) from a value string in-place
static void strip_inline_comment(char* s)
{
    // Walk char by char; stop at # or ;
    for (char* p = s; *p; p++)
    {
        if (*p == '#' || *p == ';')
        {
            *p = '\0';
            break;
        }
    }
}

// boot_message is the only STRING field. Store the text as written, minus one
// optional pair of surrounding quotes. strip_inline_comment() has already cut
// it at the first ';' or '#' and the caller trims it, so no further escaping is
// needed (documented: a message cannot contain those two characters).
static void parse_boot_message(GamePreset* p, const char* v)
{
    size_t len = strlen(v);
    if (len >= 2 && ((v[0] == '"'  && v[len - 1] == '"') ||
                     (v[0] == '\'' && v[len - 1] == '\'')))
    {
        v++;
        len -= 2;
    }
    if (len >= BOOT_MESSAGE_MAX) len = BOOT_MESSAGE_MAX - 1;
    memcpy(p->boot_message, v, len);
    p->boot_message[len] = '\0';
    p->boot_message_set = 1;
}

// ---------------------------------------------------------------------------
// Value parsers — return -1 on unknown token
// ---------------------------------------------------------------------------

// Binary fields: "on"/"off" is the documented format; "1"/"0", "true"/"false"
// and "yes"/"no" are also accepted so hand-edited or older config lines keep
// working.
static int parse_bool(const char* v)
{
    if (key_eq(v, "on")  || key_eq(v, "true")  || key_eq(v, "yes") || strcmp(v, "1") == 0) return 1;
    if (key_eq(v, "off") || key_eq(v, "false") || key_eq(v, "no")  || strcmp(v, "0") == 0) return 0;
    printf("[game_presets] Unknown on/off value: '%s'\n", v);
    return -1;
}

// Plain numeric key with an inclusive range. Unlike a bare atoi(), a value
// that is not a number at all is REJECTED rather than silently read as 0 -
// "audio_drc=on" meaning "audio_drc=off" is exactly the trap the older
// atoi() keys fell into.
static int parse_range(const char* v, const char* key, int lo, int hi)
{
    const char* p = v;
    if (*p == '+' || *p == '-') p++;
    if (*p < '0' || *p > '9')
    {
        printf("[game_presets] %s needs a number %d..%d, got '%s'\n", key, lo, hi, v);
        return -1;
    }
    int n = atoi(v);
    if (n < lo || n > hi)
    {
        printf("[game_presets] %s out of range (%d..%d): '%s'\n", key, lo, hi, v);
        return -1;
    }
    return n;
}

// pcw_list is on/off plus a third "no z write" state. Spelled out rather than
// left to atoi(), which would read "on" as 0 and silently disable the preset.
static int parse_pcw_list(const char* v)
{
    if (key_eq(v, "nozwrite") || key_eq(v, "no_zwrite") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "blend")) return 1;
    return parse_bool(v);   // on/off/1/0/true/false/yes/no
}

// mmucr_fix: 0 off, 1 bits, 2 full. Spelled out rather than left to atoi():
// it shipped as atoi() first and cfg lines saying `mmucr_fix=on` -- meaning
// "needed to launch" -- were silently read as 0. on = 1, the level those games
// were set to everywhere else.
static int parse_mmucr_fix(const char* v)
{
    if (key_eq(v, "full") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "bits")) return 1;
    return parse_bool(v);   // on/off/1/0/true/false/yes/no
}

// aica_rel_cull: 0 off, 1 -72 dB, 2 -60 dB, 3 -48 dB. Values are the dB level
// (72/60/48, with or without a minus sign or "db") or the level number 1..3;
// `on` means 60, the middle level. Spelled out so `=on` is not read as 0.
static int parse_aica_rel_cull(const char* v)
{
    const char* p = (*v == '-') ? v + 1 : v;
    if (key_eq(p, "72") || key_eq(p, "72db") || strcmp(v, "1") == 0) return 1;
    if (key_eq(p, "60") || key_eq(p, "60db") || strcmp(v, "2") == 0 || key_eq(v, "on")) return 2;
    if (key_eq(p, "48") || key_eq(p, "48db") || strcmp(v, "3") == 0) return 3;
    if (key_eq(v, "off") || key_eq(v, "no") || key_eq(v, "false") || strcmp(v, "0") == 0) return 0;
    printf("[game_presets] aica_rel_cull needs off/72/60/48, got '%s'\n", v);
    return -1;
}

// cdda_clock / sound_clock: 0 emulated, 1 real time. The documented words are
// realtime/emulated; on/off/1/0 are aliases (on = realtime). Spelled out, never
// atoi(), so `=on` is not silently read as 0.
static int parse_clock(const char* v, const char* key)
{
    if (key_eq(v, "realtime") || key_eq(v, "real_time") || key_eq(v, "real") ||
        key_eq(v, "on") || key_eq(v, "yes") || key_eq(v, "true") || strcmp(v, "1") == 0) return 1;
    if (key_eq(v, "emulated") || key_eq(v, "exact") ||
        key_eq(v, "off") || key_eq(v, "no") || key_eq(v, "false") || strcmp(v, "0") == 0) return 0;
    printf("[game_presets] %s needs realtime/emulated, got '%s'\n", key, v);
    return -1;
}

// render_delay: 0 off, 1 on/hw (hardware-like stagger), 2 flycast (TA-size burst).
static int parse_render_delay(const char* v)
{
    if (key_eq(v, "flycast") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "hw")) return 1;
    return parse_bool(v);   // on/off/1/0/true/false/yes/no
}

// jit_cycle_check: 0 off (legacy), 1 cold exit, 2 loops only. `on` means loops only.
static int parse_cycle_check(const char* v)
{
    if (key_eq(v, "loops") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "cold")  || strcmp(v, "1") == 0) return 1;
    const int b = parse_bool(v);   // on/off/0/true/false/yes/no
    return b > 0 ? 2 : b;
}

// flash_broadcast: 0 off, 1 disc, 2 ntsc. `on` means the hardware-tested disc rule.
static int parse_flash_broadcast(const char* v)
{
    if (key_eq(v, "ntsc") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "disc")) return 1;
    return parse_bool(v);   // on/off/1/0/true/false/yes/no
}

// render_to_texture is on/off plus a third "overlay" state (carry the dropped
// RTT pass into the next display frame and draw it flat on top — see
// RTT_CARRY_OVERLAY() in gxRend.cpp). Every existing on/off line keeps working.
static int parse_rtt(const char* v)
{
    if (key_eq(v, "overlay") || key_eq(v, "carry") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "keep")    || key_eq(v, "keep_list") || strcmp(v, "3") == 0) return 3;
    return parse_bool(v);
}

// split_screen carries two independent split-screen mechanisms (see gxRend.cpp
// SPLIT_SCREEN() / SPLIT_COMPOSE()): 1 confines both viewports drawn in ONE
// render pass with the PVR user tile clip, 2 composes ONE PASS PER VIEWPORT
// into a single frame, 3 does both. "on" stays the tile-clip mode every
// existing config line meant.
// Special controller layout slot, shared by the layout / layout_chuchu /
// layout_ddr_select keys (see main.cpp SPECIAL_LAYOUT_*). "layout" is the
// generic spelling and is what [default] uses to reset the slot between game
// selections -- without that reset a layout set by one game (or picked by
// hand on the CONTROLS menu) leaked into every game chosen afterwards.
static int parse_layout(const char* v)
{
    if (key_eq(v, "chuchu")     || key_eq(v, "chuchu_rocket") || strcmp(v, "1") == 0) return 1;
    if (key_eq(v, "ddr_select") || key_eq(v, "ddr")           || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "user_cfg")   || key_eq(v, "user")          || strcmp(v, "3") == 0) return 3;
    if (key_eq(v, "wiimote_analog") || key_eq(v, "analog")    || strcmp(v, "4") == 0) return 4;
    if (key_eq(v, "off") || key_eq(v, "no") || key_eq(v, "false") || strcmp(v, "0") == 0) return 0;
    return -1;
}

// Expansion slot 2 pack: vmu / jump_pack / mic (see main.cpp SLOT2_*).
static int parse_slot2(const char* v)
{
    if (key_eq(v, "mic")       || key_eq(v, "microphone") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "jump_pack") || key_eq(v, "jumppack") || key_eq(v, "jump") ||
        key_eq(v, "rumble")    || key_eq(v, "purupuru") || strcmp(v, "1") == 0) return 1;
    if (key_eq(v, "vmu")       || key_eq(v, "off")      || key_eq(v, "no") ||
        key_eq(v, "false")     || strcmp(v, "0") == 0) return 0;
    return -1;
}

static int parse_split_screen(const char* v)
{
    if (key_eq(v, "tile_clip") || key_eq(v, "tileclip")) return 1;
    if (key_eq(v, "multipass") || key_eq(v, "multi_pass") ||
        key_eq(v, "compose")   || strcmp(v, "2") == 0)   return 2;
    if (key_eq(v, "both")      || strcmp(v, "3") == 0)   return 3;
    return parse_bool(v);
}

static int parse_accuracy(const char* v)
{
    if (key_eq(v, "fast"))     return 0;
    if (key_eq(v, "balanced")) return 1;
    if (key_eq(v, "accurate")) return 2;
    printf("[game_presets] Unknown accuracy value: '%s'\n", v);
    return -1;
}

// graphics is the texture FILTER only: low=GX_NEAR, normal=GX_LINEAR. The old
// high/extra levels were normal plus a fixed lod_bias/bias-clamp/aniso bundle,
// which are their own keys now — old configs keep loading (mapped to normal)
// with a one-line hint instead of an "unknown value" rejection.
static int parse_graphics(const char* v)
{
    if (key_eq(v, "low"))    return 0;
    if (key_eq(v, "normal")) return 1;
    if (key_eq(v, "high") || key_eq(v, "extra"))
    {
        printf("[game_presets] graphics=%s is gone (filter only now) -> normal;"
               " use gx=/lod_bias=/aniso= for the rest\n", v);
        return 1;
    }
    printf("[game_presets] Unknown graphics value: '%s'\n", v);
    return -1;
}

// gx= is on/off like every other binary field, but the menu labels it with the
// GX constant names it actually sets, so those spellings are accepted too.
static int parse_gx(const char* v)
{
    if (key_eq(v, "gx_enable")  || key_eq(v, "gx_enabled"))  return 1;
    if (key_eq(v, "gx_disable") || key_eq(v, "gx_disabled")) return 0;
    return parse_bool(v);
}

// Texture LOD bias -> index into gxRend.cpp s_lod_bias_steps[]. Written as the
// value itself in the .cfg (lod_bias=-0.5); the menu index is an implementation
// detail. Both "-0.5" and "-.5" spellings are accepted, as is a bare "0".
static int parse_lod_bias(const char* v)
{
    if (key_eq(v, "-1")   || key_eq(v, "-1.0")  || key_eq(v, "-1.00")) return 0;
    if (key_eq(v, "-0.75")|| key_eq(v, "-.75"))                        return 1;
    if (key_eq(v, "-0.5") || key_eq(v, "-.5")   || key_eq(v, "-0.50")) return 2;
    if (key_eq(v, "0")    || key_eq(v, "0.0")   || key_eq(v, "0.00")
                          || key_eq(v, "off")   || key_eq(v, "default")) return 3;
    if (key_eq(v, "0.5")  || key_eq(v, ".5")    || key_eq(v, "0.50")
                          || key_eq(v, "+0.5"))                        return 4;
    printf("[game_presets] Unknown lod_bias value: '%s'"
           " (use -1 | -0.75 | -0.5 | 0.0 | 0.5)\n", v);
    return -1;
}

// Anisotropic filtering -> index into gxRend.cpp s_aniso_steps[]. Hollywood has
// no 8x mode, so the menu stops at 4x; an aniso=8x line still loads, clamped.
static int parse_aniso(const char* v)
{
    if (key_eq(v, "0") || key_eq(v, "0x") || key_eq(v, "off") || key_eq(v, "1x")) return 0;
    if (key_eq(v, "2") || key_eq(v, "2x")) return 1;
    if (key_eq(v, "4") || key_eq(v, "4x")) return 2;
    if (key_eq(v, "8") || key_eq(v, "8x"))
    {
        printf("[game_presets] aniso=8x does not exist on Hollywood -> 4x\n");
        return 2;
    }
    printf("[game_presets] Unknown aniso value: '%s' (use 0x | 2x | 4x)\n", v);
    return -1;
}

static int parse_ratio(const char* v)
{
    if (key_eq(v, "original"))   return 0;
    if (key_eq(v, "fullscreen")) return 1;
    if (key_eq(v, "auto"))       return 2;
    printf("[game_presets] Unknown ratio value: '%s'\n", v);
    return -1;
}

static int parse_frameskip(const char* v)
{
    if (strcmp(v, "0")      == 0) return 0;
    if (strcmp(v, "1")      == 0) return 1;
    if (strcmp(v, "2")      == 0) return 2;
    if (key_eq(v, "auto"))        return 3;
    if (key_eq(v, "auto_max") || key_eq(v, "automax")) return 4;
    printf("[game_presets] Unknown frameskip value: '%s'\n", v);
    return -1;
}

static int parse_tex_cache(const char* v)
{
    if (key_eq(v, "very_fast")) return 0;
    if (key_eq(v, "very_fast_plus")) return 6; // fast + sentinel at the un-mipped address
    if (key_eq(v, "very_fast+"))     return 6; // accepted spelling of the same preset
    if (key_eq(v, "fast"))      return 1;
    if (key_eq(v, "normal"))    return 2;
    if (key_eq(v, "normal_plus")) return 7; // normal + VRAM page write stamps
    if (key_eq(v, "normal+"))     return 7; // accepted spelling of the same preset
    if (key_eq(v, "quality"))   return 3;
    printf("[game_presets] Unknown tex_cache value: '%s'\n", v);
    return -1;
}

static int parse_bpp(const char* v)
{
    if (key_eq(v, "i4_stub"))    return 0;
    if (key_eq(v, "i8_stub"))    return 0;
    if (key_eq(v, "4bpp_optimized")) return 1;
    if (key_eq(v, "8bpp_optimized")) return 1;
    if (key_eq(v, "ci4_fast"))   return 2;
    if (key_eq(v, "ci8_fast"))   return 2;
    if (key_eq(v, "ci4_normal")) return 3;
    if (key_eq(v, "ci8_normal")) return 3;
    if (key_eq(v, "rgb565"))     return 4;
    printf("[game_presets] Unknown bpp value: '%s'\n", v);
    return -1;
}

static int parse_fmv_format(const char* v)
{
    if (key_eq(v, "cmpr"))   return 0;
    if (key_eq(v, "rgba8"))  return 1;
    if (key_eq(v, "rgb565")) return 2;
    if (key_eq(v, "tev"))    return 3;
    printf("[game_presets] Unknown fmv_format value: '%s'\n", v);
    return -1;
}

static int parse_yuv_stride(const char* v)
{
    if (key_eq(v, "off")    || strcmp(v, "0") == 0) return 0;
    if (key_eq(v, "auto")   || strcmp(v, "1") == 0) return 1;
    if (key_eq(v, "always") || strcmp(v, "2") == 0) return 2;
    if (key_eq(v, "texctl") || strcmp(v, "3") == 0) return 3;
    printf("[game_presets] Unknown yuv_stride value: '%s'\n", v);
    return -1;
}

static int parse_mipmap(const char* v)
{
    if (key_eq(v, "off")       || strcmp(v, "0") == 0) return 0;
    if (key_eq(v, "fast")      || strcmp(v, "1") == 0) return 1;
    if (key_eq(v, "trilinear") || strcmp(v, "2") == 0) return 2;
    printf("[game_presets] Unknown mipmap value: '%s'\n", v);
    return -1;
}

// Comma-separated VRAM address list, e.g. "0x118000,0x054000" — one game can
// have more than one backdrop texture (Puyo Puyo 4: the gameplay playfields
// AND a separate plate on the intro/main screen). Each element goes through
// strtol(,,0) so hex and decimal both work, same as the old single-value form,
// which stays valid: a list of one. Zero and unparseable elements are dropped
// rather than stored, so a stray comma cannot turn into a match on address 0
// (every untextured strip would qualify). Returns how many were stored.
static int parse_addr_list(const char* v, int* out, int max)
{
    int n = 0;
    while (*v && n < max)
    {
        while (*v == ',' || isspace((unsigned char)*v)) v++;
        if (!*v) break;
        char* end = 0;
        long a = strtol(v, &end, 0);
        if (end == v) break;             // no digits consumed: stop, don't spin
        if (a > 0) out[n++] = (int)a;
        v = end;
        while (*v && *v != ',') v++;     // skip anything trailing this element
    }
    return n;
}

// -1 is itself a valid, meaningful audio_buffers value (DEFAULT/SAVED — leave
// settings.emulator.AudioBuffers alone), unlike every other field where -1 is
// only ever the "key absent from this section" sentinel. So this field uses
// -2 for absent (see preset_clear / preset_apply_fields) and this parser
// returns -1 for the explicit "default"/"auto"/"saved" keyword.
// cable / cable_type: 0 composite, 1 RGB SCART, 2 VGA — digits or names.
static int parse_cable(const char* v)
{
    if (key_eq(v, "composite") || key_eq(v, "cvbs")) return 0;
    if (key_eq(v, "rgb") || key_eq(v, "scart"))      return 1;
    if (key_eq(v, "vga"))                            return 2;
    if (v[0] >= '0' && v[0] <= '2' && !v[1])         return v[0] - '0';
    printf("[game_presets] Unknown cable value: '%s'\n", v);
    return -1;
}

static int parse_audio_buffers(const char* v)
{
    if (key_eq(v, "default") || key_eq(v, "auto") || key_eq(v, "saved")) return -1;
    int n = atoi(v);
    if (n >= 0 && n <= 8) return n;
    printf("[game_presets] Unknown audio_buffers value: '%s'\n", v);
    return -2;
}

static int parse_players(const char* v)
{
    int n = atoi(v);
    if (n >= 1 && n <= 4) return n;
    printf("[game_presets] Unknown players value: '%s'\n", v);
    return -1;
}

static int parse_controller(const char* v)
{
    if (key_eq(v, "standard"))   return 0;
    if (key_eq(v, "lightgun"))   return 1;
    if (key_eq(v, "maracas"))    return 2;
    if (key_eq(v, "keyboard"))   return 3;
    if (key_eq(v, "fishingrod")) return 4;
    if (key_eq(v, "mouse"))      return 5;
    if (key_eq(v, "racing") || key_eq(v, "wheel")) return 6;
    if (key_eq(v, "arcadestick") || key_eq(v, "asciistick") || key_eq(v, "stick")) return 7;
    printf("[game_presets] Unknown controller value: '%s'\n", v);
    return -1;
}

// keyboard_layout: names only, same numbering as g_keyboard_layout_preset.
static int parse_keyboard_layout(const char* v)
{
    if (key_eq(v, "us") || key_eq(v, "qwerty"))  return 0;
    if (key_eq(v, "fr") || key_eq(v, "azerty"))  return 1;
    if (key_eq(v, "de") || key_eq(v, "qwertz"))  return 2;
    if (key_eq(v, "it"))                         return 3;
    if (key_eq(v, "jp"))                         return 4;
    if (key_eq(v, "es"))                         return 5;
    if (key_eq(v, "pt"))                         return 6;
    if (key_eq(v, "latam"))                      return 7;
    if (key_eq(v, "br") || key_eq(v, "abnt2"))   return 8;
    printf("[game_presets] Unknown keyboard_layout value: '%s'\n", v);
    return -1;
}

// SH4 underclock: effective SH4 clock in MHz. The menu steps 150..200 by 5, but
// the .cfg accepts any integer in [150,200] (clamped). Returns -1 on garbage so
// the field is left at the user/UI value.
static int parse_sh4_clock(const char* v)
{
    int n = atoi(v);
    if (n <= 0)
    {
        printf("[game_presets] Unknown sh4_clock value: '%s'\n", v);
        return -1;
    }
    if (n < 150) n = 150;
    if (n > 200) n = 200;
    return n;
}

// ---------------------------------------------------------------------------
// Apply one key=value pair to a preset slot
// ---------------------------------------------------------------------------

static void apply_kv(GamePreset* p, const char* key, const char* val)
{
    if      (key_eq(key, "accuracy_int")) p->accuracy_int = parse_accuracy(val);
    else if (key_eq(key, "accuracy_fpu")) p->accuracy_fpu = parse_accuracy(val);
    else if (key_eq(key, "graphics"))   p->graphics   = parse_graphics(val);
    else if (key_eq(key, "gx"))         p->gx         = parse_gx(val);
    else if (key_eq(key, "lod_bias"))   p->lod_bias   = parse_lod_bias(val);
    else if (key_eq(key, "aniso"))      p->aniso      = parse_aniso(val);
    else if (key_eq(key, "ratio"))      p->ratio      = parse_ratio(val);
    else if (key_eq(key, "adv_alpha"))  p->adv_alpha  = parse_bool(val);
    else if (key_eq(key, "frameskip"))  p->frameskip  = parse_frameskip(val);
    else if (key_eq(key, "tex_cache"))  p->tex_cache  = parse_tex_cache(val);
    else if (key_eq(key, "ppz_write"))  p->ppz_write  = parse_bool(val);
    else if (key_eq(key, "trans_zwrite")) p->trans_zwrite = parse_bool(val);
    else if (key_eq(key, "sprite_color")) p->sprite_color = parse_bool(val);
    else if (key_eq(key, "vtx_alpha"))    p->vtx_alpha    = parse_bool(val);
    else if (key_eq(key, "tex_alpha"))    p->tex_alpha    = parse_bool(val);
    // 0/1/2, not a bool: "on" means mode 1 (blend only).
    else if (key_eq(key, "pcw_list"))     p->pcw_list     = parse_pcw_list(val);
    else if (key_eq(key, "list_order"))   p->list_order   = parse_bool(val);
    // base 0: takes "0x52C000" straight off a [SCN] census addr= field, and
    // plain decimal too. Diagnostic only — it removes geometry.
    else if (key_eq(key, "debug_skip_tex")) p->debug_skip_tex = (int)strtol(val, 0, 0);
    else if (key_eq(key, "layer_back_tex")) p->layer_back_tex_n = parse_addr_list(val, p->layer_back_tex, LAYER_BACK_TEX_MAX);
    else if (key_eq(key, "layer_front_tex")) p->layer_front_tex_n = parse_addr_list(val, p->layer_front_tex, LAYER_FRONT_TEX_MAX);
    else if (key_eq(key, "x_scaler"))   p->x_scaler   = parse_bool(val);
    else if (key_eq(key, "y_scaler"))   p->y_scaler   = parse_bool(val);
    else if (key_eq(key, "h_scaler"))   p->h_scaler   = parse_bool(val);
    else if (key_eq(key, "dino_crisis_inventory_hack")) p->dino_crisis_inventory_hack = parse_bool(val);
    else if (key_eq(key, "canvas_width")) p->canvas_width = atoi(val);
    else if (key_eq(key, "4bpp"))       p->bpp4       = parse_bpp(val);
    else if (key_eq(key, "8bpp"))       p->bpp8       = parse_bpp(val);
    else if (key_eq(key, "jojo_fix"))   p->jojo_fix   = parse_bool(val);
    else if (key_eq(key, "vq_cmpr"))    p->vq_cmpr    = parse_bool(val);
    else if (key_eq(key, "decal_alpha")) p->decal_alpha = parse_bool(val);
    else if (key_eq(key, "speed_limiter")) p->speed_limiter = parse_bool(val);
    else if (key_eq(key, "render_delay"))  p->render_delay  = parse_render_delay(val);
    else if (key_eq(key, "vertex_color")) p->vertex_color = parse_bool(val);
    else if (key_eq(key, "players"))    p->players    = parse_players(val);
    else if (key_eq(key, "controller")) p->controller = parse_controller(val);
    else if (key_eq(key, "keyboard_layout")) p->keyboard_layout = parse_keyboard_layout(val);
    else if (key_eq(key, "framebuffer_2d")) p->framebuffer_2d = parse_bool(val);
    else if (key_eq(key, "fmv_format"))     p->fmv_format     = parse_fmv_format(val);
    else if (key_eq(key, "blend_mode"))     p->blend_mode     = parse_bool(val);
    else if (key_eq(key, "rgb565_opaque_alpha")) p->rgb565_opaque_alpha = parse_bool(val);
    else if (key_eq(key, "fps_boost"))      p->blend_fps_boost = parse_bool(val);
    else if (key_eq(key, "punch_through"))  p->punch_through  = parse_bool(val);
    else if (key_eq(key, "offset_color"))   p->offset_color   = parse_bool(val);
    else if (key_eq(key, "trans_sort"))     p->trans_sort     = parse_bool(val);
    else if (key_eq(key, "autosort"))       p->autosort       = atoi(val);
    else if (key_eq(key, "render_to_texture")) p->render_to_texture = parse_rtt(val);
    else if (key_eq(key, "split_screen"))   p->split_screen   = parse_split_screen(val);
    else if (key_eq(key, "layout"))         p->layout         = parse_layout(val);
    else if (key_eq(key, "slot2"))          p->slot2          = parse_slot2(val);
    else if (key_eq(key, "layout_chuchu"))  { int b = parse_bool(val); if (b >= 0) p->layout = b ? 1 /* SPECIAL_LAYOUT_CHUCHU */ : 0 /* SPECIAL_LAYOUT_OFF */; }
    else if (key_eq(key, "layout_ddr_select")) { int b = parse_bool(val); if (b >= 0) p->layout = b ? 2 /* SPECIAL_LAYOUT_DDR_SELECT */ : 0 /* SPECIAL_LAYOUT_OFF */; }
    else if (key_eq(key, "mipmap"))         p->mipmap         = parse_mipmap(val);
    else if (key_eq(key, "seam_fix"))       p->seam_fix       = parse_bool(val);
    else if (key_eq(key, "fog"))            p->fog            = parse_bool(val);
    else if (key_eq(key, "fog_index"))      p->fog_index      = parse_bool(val);
    else if (key_eq(key, "yuv_stride"))     p->yuv_stride     = parse_yuv_stride(val);
    else if (key_eq(key, "yuv_twiddle_fix")) p->yuv_twiddle_fix = parse_bool(val);
    else if (key_eq(key, "fixed_depth"))    p->fixed_depth    = atoi(val);
    else if (key_eq(key, "legacy_depth"))   p->legacy_depth   = parse_bool(val);
    else if (key_eq(key, "depth_clip"))     p->depth_clip     = atoi(val);
    else if (key_eq(key, "hud_pass"))       p->hud_pass       = atoi(val);
    else if (key_eq(key, "async_render"))   p->async_render   = parse_bool(val);
    else if (key_eq(key, "tmem_cache"))     p->tmem_cache     = parse_bool(val);
    else if (key_eq(key, "show_fps"))       p->show_fps       = parse_bool(val);
    else if (key_eq(key, "cdda"))           p->cdda           = parse_bool(val);
    else if (key_eq(key, "cdda_clock"))     p->cdda_clock     = parse_clock(val, "cdda_clock");
    else if (key_eq(key, "sound_clock"))    p->sound_clock    = parse_clock(val, "sound_clock");
    else if (key_eq(key, "cdda_pause_fix")) p->cdda_pause_fix = parse_bool(val);
    else if (key_eq(key, "cdda_state_fix")) p->cdda_state_fix = parse_bool(val);
    else if (key_eq(key, "cdi_hdr_fix"))    p->cdi_hdr_fix    = parse_bool(val);
    else if (key_eq(key, "mute_pcm16"))     p->mute_pcm16     = parse_bool(val);
    else if (key_eq(key, "aica_fast"))      p->aica_fast      = parse_bool(val);
    else if (key_eq(key, "aica_rel_cull"))  p->aica_rel_cull  = parse_aica_rel_cull(val);
    else if (key_eq(key, "adpcm_loop"))     p->adpcm_loop     = parse_bool(val);
    else if (key_eq(key, "bg_poly"))        p->bg_poly        = parse_bool(val);
    else if (key_eq(key, "layer_sort"))     p->layer_sort     = parse_bool(val);
    else if (key_eq(key, "hokuto_hack"))    p->hokuto_hack    = parse_bool(val);
    else if (key_eq(key, "puyo_hack"))      p->puyo_hack      = parse_bool(val);
    else if (key_eq(key, "crazy_taxi_hack")) p->crazy_taxi_hack = parse_bool(val);
    else if (key_eq(key, "exit_fix"))       p->exit_fix       = atoi(val);
    else if (key_eq(key, "wince"))          p->wince          = parse_bool(val);
    else if (key_eq(key, "boot_message"))   parse_boot_message(p, val);
    else if (key_eq(key, "isp_depth_func")) p->isp_depth_func = atoi(val);
    else if (key_eq(key, "isp_cull"))       p->isp_cull       = atoi(val);
    else if (key_eq(key, "subpass_zclear")) p->subpass_zclear = parse_bool(val);
    else if (key_eq(key, "poly_offset"))    p->poly_offset    = atoi(val);
    else if (key_eq(key, "audio_buffers"))  p->audio_buffers  = parse_audio_buffers(val);
    else if (key_eq(key, "audio_block"))    p->audio_block    = parse_range(val, "audio_block", 0, 2);
    else if (key_eq(key, "audio_drc"))      p->audio_drc      = parse_range(val, "audio_drc", 0, 3);
    else if (key_eq(key, "audio_stats"))    p->audio_stats    = parse_bool(val);
    else if (key_eq(key, "arm7_speed"))     p->arm7_speed     = atoi(val);
    else if (key_eq(key, "arm7_jit"))       p->arm7_jit       = (val[0] >= '0' && val[0] <= '9') ? atoi(val) : parse_bool(val);
    else if (key_eq(key, "arm7_batch"))     p->arm7_batch     = atoi(val);
    else if (key_eq(key, "arm7_str_align")) p->arm7_str_align = parse_bool(val);
    else if (key_eq(key, "arm7_reset_fix")) p->arm7_reset_fix = parse_bool(val);
    else if (key_eq(key, "aica_race"))      p->aica_race      = parse_bool(val);
    else if (key_eq(key, "aica_dma_read"))  p->aica_dma_read  = parse_bool(val);
    else if (key_eq(key, "aica_ca_clamp"))  p->aica_ca_clamp  = parse_bool(val);
    else if (key_eq(key, "sh4_clock"))      p->sh4_clock      = parse_sh4_clock(val);
    else if (key_eq(key, "jit_sbp"))        p->jit_sbp        = atoi(val);
    else if (key_eq(key, "jit_ici"))        p->jit_ici        = atoi(val);
    else if (key_eq(key, "jit_link_guard")) p->jit_link_guard = parse_bool(val);
    else if (key_eq(key, "dma_fix"))        p->dma_fix        = parse_bool(val);
    else if (key_eq(key, "mmucr_fix"))      p->mmucr_fix      = parse_mmucr_fix(val);
    else if (key_eq(key, "fastmem"))        p->fastmem        = parse_bool(val);
    else if (key_eq(key, "bcache"))         p->bcache         = parse_bool(val);
    else if (key_eq(key, "dyn_ic"))         p->dyn_ic         = atoi(val);
    else if (key_eq(key, "fpu_pin"))        p->fpu_pin        = parse_bool(val);
    else if (key_eq(key, "jit_align"))      p->jit_align      = parse_bool(val);
    else if (key_eq(key, "ifb_flush"))      p->ifb_flush      = parse_bool(val);
    else if (key_eq(key, "ifb_probe"))      p->ifb_probe      = parse_bool(val);
    else if (key_eq(key, "jit_newops"))     p->jit_newops     = parse_bool(val);
    else if (key_eq(key, "jit_hotblocks"))  p->hotblocks      = parse_bool(val);
    else if (key_eq(key, "jit_tfwd"))       p->jit_tfwd       = parse_bool(val);
    else if (key_eq(key, "jit_fmov"))       p->jit_fmov       = parse_bool(val);
    else if (key_eq(key, "jit_carry"))      p->jit_carry      = parse_bool(val);
    else if (key_eq(key, "jit_mac"))        p->jit_mac        = parse_bool(val);
    else if (key_eq(key, "jit_fschg"))      p->jit_fschg      = parse_bool(val);
    else if (key_eq(key, "jit_cr0"))        p->jit_cr0        = parse_bool(val);
    else if (key_eq(key, "jit_ccalls"))     p->jit_ccalls     = parse_bool(val);
    else if (key_eq(key, "ta_profile"))     p->ta_profile     = parse_bool(val);
    // NUMERIC, not on/off: 0 off, 1 summary, 2 summary + per-tail-frame lines.
    // `frame_prof=on` would atoi() to 0 and silently disable it.
    else if (key_eq(key, "frame_prof"))     p->frame_prof     = atoi(val);
    else if (key_eq(key, "disc_bulk"))      p->disc_bulk      = parse_bool(val);
    // 0 composite, 1 RGB SCART, 2 VGA; digits or composite/rgb/vga. Unknown -> -1 (unset).
    else if (key_eq(key, "cable") || key_eq(key, "cable_type")) p->cable = parse_cable(val);
    else if (key_eq(key, "flash_broadcast")) p->flash_broadcast = parse_flash_broadcast(val);
    else if (key_eq(key, "disc_census"))    p->disc_census    = parse_bool(val);
    else if (key_eq(key, "scene_log"))      p->scene_log      = parse_bool(val);
    // NUMERIC: KB/s the GD-ROM DMA may move. 0 = off, 1800 = a real drive.
    else if (key_eq(key, "gdrom_delay"))    p->gdrom_delay    = atoi(val);
    else if (key_eq(key, "blockcopy"))      p->blockcopy      = parse_bool(val);
    else if (key_eq(key, "jit_fsqrt"))      p->jit_fsqrt      = parse_bool(val);
    else if (key_eq(key, "jit_fipr"))       p->jit_fipr       = parse_bool(val);
    else if (key_eq(key, "div32_fix"))      p->div32_fix      = parse_bool(val);
    else if (key_eq(key, "interp_fix"))     p->interp_fix     = parse_bool(val);
    else if (key_eq(key, "gdrom_stat_fix")) p->gdrom_stat_fix = parse_bool(val);
    else if (key_eq(key, "gdrom_hang_fix")) p->gdrom_hang_fix = parse_bool(val);
    else if (key_eq(key, "toc_fix"))        p->toc_fix        = parse_bool(val);
    else if (key_eq(key, "spg_fix"))        p->spg_fix        = parse_bool(val);
    else if (key_eq(key, "ta_guard"))       p->ta_guard       = parse_bool(val);
    else if (key_eq(key, "gdrom_spinup"))   p->gdrom_spinup   = parse_bool(val);
    else if (key_eq(key, "rtc_host"))       p->rtc_host       = parse_bool(val);
    else if (key_eq(key, "idle_kamui"))     p->idle_kamui     = parse_bool(val);
    else if (key_eq(key, "idle_hook"))      p->idle_hook      = parse_bool(val);
    else if (key_eq(key, "idle_shinobi"))   p->idle_shinobi   = parse_bool(val);
    else if (key_eq(key, "idle_x3"))        p->idle_x3        = parse_bool(val);
    else if (key_eq(key, "idle_skip"))      p->idle_skip      = parse_bool(val);
    else if (key_eq(key, "cri_idle"))       p->cri_idle       = parse_bool(val);
    else if (key_eq(key, "jit_cycle_check")) p->jit_cycle_check = parse_cycle_check(val);
    else if (key_eq(key, "ram_sq_direct"))  p->ram_sq_direct  = parse_bool(val);
    else if (key_eq(key, "jit_nl_loop"))    p->jit_nl_loop    = parse_bool(val);
    else if (key_eq(key, "jit_nl_loop08"))  p->jit_nl_loop08  = parse_bool(val);
    else if (key_eq(key, "jit_nl_diffuse")) p->jit_nl_diffuse = parse_bool(val);
    else if (key_eq(key, "mmio64_fix"))     p->mmio64_fix     = parse_bool(val);
    else if (key_eq(key, "flash_chip"))     p->flash_chip     = parse_bool(val);
    else if (key_eq(key, "flash_save"))     p->flash_save     = parse_bool(val);
    else if (key_eq(key, "inf_vtx"))        p->inf_vtx        = parse_bool(val);
    else if (key_eq(key, "far_clamp"))      p->far_clamp      = parse_bool(val);
    else if (key_eq(key, "sched"))          p->sched          = parse_bool(val);
    else if (key_eq(key, "sys_gate"))       p->sys_gate       = parse_bool(val);
    else if (key_eq(key, "sys_gate_batch")) p->sys_gate_batch = parse_bool(val);
    else if (key_eq(key, "gdrom_071_status")) p->gdrom_071_status = parse_bool(val);
    else if (key_eq(key, "sq_vram_interleave")) p->sq_vram_interleave = parse_bool(val);
    else if (key_eq(key, "tex_wrap_guard")) p->tex_wrap_guard = parse_bool(val);
    else if (key_eq(key, "tex_clamp_fix"))  p->tex_clamp_fix  = parse_bool(val);
    else if (key_eq(key, "tlut_fix"))       p->tlut_fix       = parse_bool(val);
    else if (key_eq(key, "pal_stride_fix")) p->pal_stride_fix = parse_bool(val);
    else if (key_eq(key, "decal_fix"))      p->decal_fix      = parse_bool(val);
    else if (key_eq(key, "float_color_fix")) p->float_color_fix = parse_bool(val);
    else if (key_eq(key, "ta_arena_fix"))   p->ta_arena_fix   = parse_bool(val);
    else if (key_eq(key, "ta_ctx_fix"))     p->ta_ctx_fix     = parse_bool(val);
    else if (key_eq(key, "vbl_fb_fix"))     p->vbl_fb_fix     = parse_bool(val);
    else if (key_eq(key, "vbl_flip_fix"))   p->vbl_flip_fix   = parse_bool(val);
    else if (key_eq(key, "strip_dedup"))    p->strip_dedup    = atoi(val);
    else if (key_eq(key, "debug_log_framebuffer2d")) p->debug_fb2d = parse_bool(val);
    else if (key_eq(key, "debug_message"))  p->debug_message  = parse_bool(val);
    else if (key_eq(key, "debug_loop"))     p->debug_loop     = parse_bool(val);
    else if (key_eq(key, "debug_gdrom"))    p->debug_gdrom    = parse_bool(val);
    else printf("[game_presets] Unknown key: '%s'\n", key);
}

// Mark every field of a preset slot as "not set"
static void preset_clear(GamePreset* cur)
{
    memset(cur, 0, sizeof(*cur));
    cur->accuracy_int = cur->accuracy_fpu = -1;
    cur->graphics = cur->ratio = cur->adv_alpha = -1;
    cur->frameskip= cur->tex_cache = cur->bpp4     = cur->bpp8      = -1;
    cur->gx = cur->lod_bias = cur->aniso = -1;
    cur->jojo_fix = -1;
    cur->vq_cmpr = -1;
    cur->decal_alpha = -1;
    cur->speed_limiter = -1;
    cur->render_delay = -1;
    cur->vertex_color = -1;
    cur->players  = cur->controller                                  = -1;
    cur->keyboard_layout = -1;
    cur->ppz_write = -1;
    cur->trans_zwrite = -1;
    cur->sprite_color = -1;
    cur->vtx_alpha = -1;
    cur->tex_alpha = -1;
    cur->pcw_list = -1;
    cur->list_order = -1;
    cur->debug_skip_tex = -1;
    cur->layer_back_tex_n = -1;
    for (int i = 0; i < LAYER_BACK_TEX_MAX; i++) cur->layer_back_tex[i] = 0;
    cur->layer_front_tex_n = -1;
    for (int i = 0; i < LAYER_FRONT_TEX_MAX; i++) cur->layer_front_tex[i] = 0;
    cur->x_scaler = -1;
    cur->y_scaler = -1;
    cur->h_scaler = -1;
    cur->dino_crisis_inventory_hack = -1;
    cur->canvas_width = -1;
    cur->framebuffer_2d = -1;
    cur->fmv_format = -1;
    cur->blend_mode = -1;
    cur->rgb565_opaque_alpha = -1;
    cur->blend_fps_boost = -1;
    cur->punch_through = -1;
    cur->offset_color = -1;
    cur->trans_sort = -1;
    cur->autosort = -1;
    cur->render_to_texture = -1;
    cur->split_screen = -1;
    cur->layout = -1;
    cur->slot2 = -1;
    cur->mipmap = -1;
    cur->seam_fix = -1;
    cur->fog = -1;
    cur->fog_index = -1;
    cur->yuv_twiddle_fix = -1;
    cur->yuv_stride = -1;
    cur->fixed_depth = -1;
    cur->legacy_depth = -1;
    cur->depth_clip = -1;
    cur->hud_pass = -1;
    cur->async_render = -1;
    cur->tmem_cache = -1;
    cur->show_fps = -1;
    cur->cdda = -1;
    cur->cdda_clock = -1;
    cur->sound_clock = -1;
    cur->cdda_pause_fix = -1;
    cur->cdda_state_fix = -1;
    cur->cdi_hdr_fix = -1;
    cur->mute_pcm16 = -1;
    cur->aica_fast = -1;
    cur->aica_rel_cull = -1;
    cur->adpcm_loop = -1;
    cur->bg_poly = -1;
    cur->layer_sort = -1;
    cur->hokuto_hack = -1;
    cur->puyo_hack = -1;
    cur->crazy_taxi_hack = -1;
    cur->exit_fix = -1;
    cur->wince = -1;
    cur->boot_message_set = 0;
    cur->boot_message[0] = '\0';
    cur->isp_depth_func = -1;
    cur->isp_cull = -1;
    cur->subpass_zclear = -1;
    cur->poly_offset = -1;
    cur->audio_buffers = -2; // -2 = absent (leave live state alone); -1 is a real value here (see parse_audio_buffers)
    cur->audio_block = -1;
    cur->audio_drc = -1;
    cur->audio_stats = -1;
    cur->arm7_speed = -1;
    cur->arm7_jit = -1;
    cur->arm7_batch = -1;
    cur->arm7_str_align = -1;
    cur->arm7_reset_fix = -1;
    cur->aica_race = -1;
    cur->aica_dma_read = -1;
    cur->aica_ca_clamp = -1;
    cur->sh4_clock = -1;
    cur->jit_sbp = -1;
    cur->jit_ici = -1;
    cur->jit_link_guard = -1;
    cur->dma_fix = -1;
    cur->mmucr_fix = -1;
    cur->fastmem = -1;
    cur->bcache = -1;
    cur->dyn_ic = -1;
    cur->fpu_pin = -1;
    cur->jit_align = -1;
    cur->ifb_flush = -1;
    cur->ifb_probe = -1;
    cur->jit_newops = -1;
    cur->hotblocks = -1;
    cur->jit_tfwd = -1;
    cur->jit_fmov = -1;
    cur->jit_carry = -1;
    cur->jit_mac = -1;
    cur->jit_fschg = -1;
    cur->jit_cr0 = -1;
    cur->jit_ccalls = -1;
    cur->ta_profile = -1;
    cur->frame_prof = -1;
    cur->disc_bulk  = -1;
    cur->cable      = -1;
    cur->flash_broadcast = -1;
    cur->disc_census = -1;
    cur->scene_log = -1;
    cur->gdrom_delay = -1;
    cur->blockcopy    = -1;
    cur->jit_fsqrt    = -1;
    cur->jit_fipr     = -1;
    cur->div32_fix    = -1;
    cur->interp_fix   = -1;
    cur->gdrom_stat_fix = -1;
    cur->gdrom_hang_fix = -1;
    cur->toc_fix = -1;
    cur->spg_fix = -1;
    cur->ta_guard = -1;
    cur->gdrom_spinup = -1;
    cur->rtc_host = -1;
    cur->idle_kamui = -1;
    cur->idle_hook = -1;
    cur->idle_shinobi = -1;
    cur->idle_x3 = -1;
    cur->idle_skip = -1;
    cur->cri_idle = -1;
    cur->jit_cycle_check = -1;
    cur->ram_sq_direct = -1;
    cur->jit_nl_loop = -1;
    cur->jit_nl_loop08 = -1;
    cur->jit_nl_diffuse = -1;
    cur->mmio64_fix = -1;
    cur->flash_chip = -1;
    cur->flash_save = -1;
    cur->inf_vtx = -1;
    cur->far_clamp = -1;
    cur->sched = -1;
    cur->sys_gate = -1;
    cur->sys_gate_batch = -1;
    cur->gdrom_071_status = -1;
    cur->sq_vram_interleave = -1;
    cur->tex_wrap_guard = -1;
    cur->tex_clamp_fix  = -1;
    cur->tlut_fix       = -1;
    cur->pal_stride_fix = -1;
    cur->decal_fix      = -1;
    cur->float_color_fix = -1;
    cur->ta_arena_fix   = -1;
    cur->ta_ctx_fix     = -1;
    cur->vbl_fb_fix     = -1;
    cur->vbl_flip_fix   = -1;
    cur->strip_dedup    = -1;
    cur->debug_fb2d = -1;
    cur->debug_message = -1;
    cur->debug_loop = -1;
    cur->debug_gdrom = -1;
}

// Apply every set field of a preset slot onto the live g_*_preset globals
static void preset_apply_fields(const GamePreset* p)
{
    if (p->accuracy_int >= 0) { g_accuracy_int_preset = p->accuracy_int; printf("  accuracy_int -> %d\n", p->accuracy_int); }
    if (p->accuracy_fpu >= 0) { g_accuracy_fpu_preset = p->accuracy_fpu; printf("  accuracy_fpu -> %d\n", p->accuracy_fpu); }
    if (p->graphics   >= 0) { g_graphism_preset       = p->graphics;   printf("  graphics   -> %d\n", p->graphics);   }
    if (p->gx         >= 0) { g_gx_preset             = p->gx;         printf("  gx         -> %d\n", p->gx);         }
    if (p->lod_bias   >= 0) { g_lod_bias_preset       = p->lod_bias;   printf("  lod_bias   -> %d\n", p->lod_bias);   }
    if (p->aniso      >= 0) { g_aniso_preset          = p->aniso;      printf("  aniso      -> %d\n", p->aniso);      }
    if (p->ratio      >= 0) { g_ratio_preset          = p->ratio;      printf("  ratio      -> %d\n", p->ratio);      }
    if (p->adv_alpha  >= 0) { g_advanced_alpha_preset = p->adv_alpha;  printf("  adv_alpha  -> %d\n", p->adv_alpha);  }
    if (p->frameskip  >= 0) { g_frameskip_preset      = p->frameskip;  printf("  frameskip  -> %d\n", p->frameskip);  }
    if (p->tex_cache  >= 0) { g_texture_cache_preset  = p->tex_cache;  printf("  tex_cache  -> %d\n", p->tex_cache);  }
    if (p->ppz_write  >= 0) { g_ppz_write_preset      = p->ppz_write;  printf("  ppz_write  -> %d\n", p->ppz_write);  }
    if (p->trans_zwrite >= 0) { g_trans_zwrite_preset = p->trans_zwrite; printf("  trans_zwrite -> %d\n", p->trans_zwrite); }
    if (p->sprite_color >= 0) { g_sprite_color_preset = p->sprite_color; printf("  sprite_color -> %d\n", p->sprite_color); }
    if (p->vtx_alpha    >= 0) { g_vtx_alpha_preset    = p->vtx_alpha;    printf("  vtx_alpha    -> %d\n", p->vtx_alpha); }
    if (p->tex_alpha    >= 0) { g_tex_alpha_preset    = p->tex_alpha;    printf("  tex_alpha    -> %d\n", p->tex_alpha); }
    if (p->pcw_list     >= 0) { g_pcw_list_preset     = p->pcw_list;     printf("  pcw_list     -> %d\n", p->pcw_list); }
    if (p->list_order   >= 0) { g_list_order_preset   = p->list_order;   printf("  list_order   -> %d\n", p->list_order); }
    if (p->debug_skip_tex > 0) { g_debug_skip_tex = p->debug_skip_tex; g_debug_skip_tex_saved = p->debug_skip_tex;
                                 printf("  debug_skip_tex -> %06X (DIAGNOSTIC: strips hidden)\n", (unsigned)p->debug_skip_tex); }
    if (p->layer_back_tex_n >= 0) {
        for (int i = 0; i < LAYER_BACK_TEX_MAX; i++)
            g_layer_back_tex[i] = (i < p->layer_back_tex_n) ? p->layer_back_tex[i] : 0;
        printf("  layer_back_tex ->");
        if (p->layer_back_tex_n == 0) printf(" off");
        for (int i = 0; i < p->layer_back_tex_n; i++) printf(" %06X", (unsigned)p->layer_back_tex[i]);
        printf("\n");
    }
    if (p->layer_front_tex_n >= 0) {
        for (int i = 0; i < LAYER_FRONT_TEX_MAX; i++)
            g_layer_front_tex[i] = (i < p->layer_front_tex_n) ? p->layer_front_tex[i] : 0;
        printf("  layer_front_tex ->");
        if (p->layer_front_tex_n == 0) printf(" off");
        for (int i = 0; i < p->layer_front_tex_n; i++) printf(" %06X", (unsigned)p->layer_front_tex[i]);
        printf("\n");
    }
    if (p->x_scaler   >= 0) { g_x_scaler_preset       = p->x_scaler;   printf("  x_scaler   -> %d\n", p->x_scaler);   }
    if (p->y_scaler   >= 0) { g_y_scaler_preset       = p->y_scaler;   printf("  y_scaler   -> %d\n", p->y_scaler);   }
    if (p->h_scaler   >= 0) { g_h_scaler_preset       = p->h_scaler;   printf("  h_scaler   -> %d\n", p->h_scaler);   }
    if (p->dino_crisis_inventory_hack >= 0) { g_dino_crisis_inventory_hack_preset = p->dino_crisis_inventory_hack; printf("  dino_crisis_inventory_hack -> %d\n", p->dino_crisis_inventory_hack); }
    if (p->canvas_width >= 0) { g_canvas_width_preset  = p->canvas_width; printf("  canvas_width -> %d\n", p->canvas_width); }
    if (p->bpp4       >= 0) { g_4bpp_preset           = p->bpp4;       printf("  4bpp       -> %d\n", p->bpp4);       }
    if (p->bpp8       >= 0) { g_8bpp_preset           = p->bpp8;       printf("  8bpp       -> %d\n", p->bpp8);       }
    if (p->jojo_fix   >= 0) { g_jojo_fix_preset       = p->jojo_fix;   printf("  jojo_fix   -> %d\n", p->jojo_fix);   }
    if (p->vq_cmpr    >= 0) { g_vq_cmpr_preset        = p->vq_cmpr;    printf("  vq_cmpr    -> %d\n", p->vq_cmpr);    }
    if (p->decal_alpha >= 0) { g_decal_alpha_preset   = p->decal_alpha; printf("  decal_alpha -> %d\n", p->decal_alpha); }
    if (p->speed_limiter >= 0) { g_speed_limiter_preset = p->speed_limiter; printf("  speed_limiter -> %d\n", p->speed_limiter); }
    if (p->render_delay  >= 0) { g_render_delay_preset  = p->render_delay;  printf("  render_delay  -> %d\n", p->render_delay);  }
    if (p->vertex_color >= 0) { g_vertex_color_preset = p->vertex_color; printf("  vertex_color -> %d\n", p->vertex_color); }
    if (p->players    >= 0) { g_player_count          = p->players;    printf("  players    -> %d\n", p->players);    }
    if (p->controller >= 0) { g_controller_type       = p->controller; printf("  controller -> %d\n", p->controller); }
    if (p->keyboard_layout >= 0) { g_keyboard_layout_preset = p->keyboard_layout; printf("  keyboard_layout -> %d\n", p->keyboard_layout); }
    if (p->framebuffer_2d >= 0) { g_framebuffer_2d    = p->framebuffer_2d; printf("  framebuffer_2d -> %d\n", p->framebuffer_2d); }
    if (p->fmv_format     >= 0) { g_fmv_format_preset = p->fmv_format;     printf("  fmv_format     -> %d\n", p->fmv_format);     }
    if (p->blend_mode     >= 0) { g_blend_mode_preset = p->blend_mode;     printf("  blend_mode     -> %d\n", p->blend_mode);     }
    if (p->rgb565_opaque_alpha >= 0) { g_rgb565_opaque_alpha_preset = p->rgb565_opaque_alpha; printf("  rgb565_opaque_alpha -> %d\n", p->rgb565_opaque_alpha); }
    if (p->blend_fps_boost >= 0) { g_blend_fps_boost_preset = p->blend_fps_boost; printf("  blend_fps_boost -> %d\n", p->blend_fps_boost); }
    if (p->punch_through  >= 0) { g_punch_through_preset = p->punch_through;   printf("  punch_through  -> %d\n", p->punch_through);  }
    if (p->offset_color   >= 0) { g_offset_color_preset  = p->offset_color;    printf("  offset_color   -> %d\n", p->offset_color);   }
    if (p->trans_sort     >= 0) { g_trans_sort_preset    = p->trans_sort;      printf("  trans_sort     -> %d\n", p->trans_sort);     }
    if (p->autosort       >= 0) { g_autosort_preset      = p->autosort;        printf("  autosort       -> %d\n", p->autosort);       }
    if (p->render_to_texture >= 0) { g_render_to_texture_preset = p->render_to_texture; printf("  render_to_texture -> %d\n", p->render_to_texture); }
    if (p->split_screen   >= 0) { g_split_screen_preset  = p->split_screen;    printf("  split_screen   -> %d\n", p->split_screen);   }
    if (p->layout         >= 0) { g_special_layout_preset = p->layout;         printf("  layout         -> %d\n", p->layout);         }
    if (p->slot2          >= 0) { g_slot2_preset         = p->slot2;           printf("  slot2          -> %d\n", p->slot2);          }
    if (p->mipmap         >= 0) { g_mipmap_preset        = p->mipmap;          printf("  mipmap         -> %d\n", p->mipmap);         }
    if (p->seam_fix       >= 0) { g_seam_fix_preset      = p->seam_fix;        printf("  seam_fix       -> %d\n", p->seam_fix);       }
    if (p->fog            >= 0) { g_fog_preset           = p->fog;             printf("  fog            -> %d\n", p->fog);            }
    if (p->fog_index      >= 0) { g_fog_index_preset     = p->fog_index;       printf("  fog_index      -> %d\n", p->fog_index);      }
    if (p->yuv_stride     >= 0) { g_yuv_stride_preset   = p->yuv_stride;      printf("  yuv_stride     -> %d\n", p->yuv_stride);     }
    if (p->yuv_twiddle_fix >= 0) { g_yuv_twiddle_fix_preset = p->yuv_twiddle_fix; printf("  yuv_twiddle_fix -> %d\n", p->yuv_twiddle_fix); }
    if (p->fixed_depth    >= 0) { g_fixed_depth_preset   = p->fixed_depth;     printf("  fixed_depth    -> %d\n", p->fixed_depth);    }
    if (p->legacy_depth    >= 0) { g_legacy_depth_preset  = p->legacy_depth;     printf("  legacy_depth   -> %d\n", p->legacy_depth);    }
    if (p->depth_clip     >= 0) { g_depth_clip_preset    = p->depth_clip;      printf("  depth_clip     -> %d\n", p->depth_clip);     }
    if (p->hud_pass       >= 0) { g_hud_pass_preset      = p->hud_pass;        printf("  hud_pass       -> %d\n", p->hud_pass);       }
    if (p->async_render   >= 0) { g_async_render_preset  = p->async_render;    printf("  async_render   -> %d\n", p->async_render);   }
    if (p->tmem_cache     >= 0) { g_tmem_cache_preset    = p->tmem_cache;      printf("  tmem_cache     -> %d\n", p->tmem_cache);     }
    if (p->show_fps       >= 0) { g_show_fps_overlay     = p->show_fps;        printf("  show_fps       -> %d\n", p->show_fps);       }
    if (p->cdda           >= 0) { g_cdda_preset          = p->cdda;            printf("  cdda           -> %d\n", p->cdda);           }
    if (p->cdda_clock     >= 0) { g_cdda_clock_preset    = p->cdda_clock;      printf("  cdda_clock     -> %d\n", p->cdda_clock);     }
    if (p->sound_clock    >= 0) { g_sound_clock_preset   = p->sound_clock;     printf("  sound_clock    -> %d\n", p->sound_clock);    }
    if (p->cdda_pause_fix >= 0) { g_cdda_pause_fix_preset = p->cdda_pause_fix; printf("  cdda_pause_fix -> %d\n", p->cdda_pause_fix); }
    if (p->cdda_state_fix >= 0) { g_cdda_state_fix_preset = p->cdda_state_fix; printf("  cdda_state_fix -> %d\n", p->cdda_state_fix); }
    if (p->cdi_hdr_fix    >= 0) { g_cdi_hdr_fix_preset    = p->cdi_hdr_fix;    printf("  cdi_hdr_fix    -> %d\n", p->cdi_hdr_fix);    }
    if (p->mute_pcm16     >= 0) { g_mute_pcm16_preset    = p->mute_pcm16;      printf("  mute_pcm16     -> %d\n", p->mute_pcm16);     }
    if (p->aica_fast      >= 0) { g_aica_fast_preset     = p->aica_fast;       printf("  aica_fast      -> %d\n", p->aica_fast);      }
    if (p->aica_rel_cull  >= 0) { g_aica_rel_cull_preset = p->aica_rel_cull;   printf("  aica_rel_cull  -> %d\n", p->aica_rel_cull);  }
    if (p->adpcm_loop     >= 0) { g_adpcm_loop_preset    = p->adpcm_loop;      printf("  adpcm_loop     -> %d\n", p->adpcm_loop);     }
    if (p->bg_poly        >= 0) { g_bg_poly_preset       = p->bg_poly;         printf("  bg_poly        -> %d\n", p->bg_poly);        }
    if (p->layer_sort     >= 0) { g_layer_sort_preset    = p->layer_sort;      printf("  layer_sort     -> %d\n", p->layer_sort);     }
    if (p->hokuto_hack    >= 0) { g_hokuto_hack_preset   = p->hokuto_hack;     printf("  hokuto_hack    -> %d\n", p->hokuto_hack);    }
    if (p->crazy_taxi_hack >= 0) { g_crazy_taxi_hack_preset = p->crazy_taxi_hack; printf("  crazy_taxi_hack -> %d\n", p->crazy_taxi_hack); }
    if (p->puyo_hack      >= 0) { g_puyo_hack_preset     = p->puyo_hack;       printf("  puyo_hack      -> %d\n", p->puyo_hack);      }
    if (p->exit_fix       >= 0) { g_exit_fix_preset      = p->exit_fix;        printf("  exit_fix       -> %d\n", p->exit_fix);       }
    // wince is deliberately NOT sticky, unlike every field above: it has no
    // menu row for the user to notice and flip back off, so an unconditional
    // assign here (instead of the usual "only touch it if this pass set it")
    // stops a WinCE game's flag from leaking onto the next game selected that
    // doesn't mention wince at all. Both the [default] pass and the matched
    // section's pass run this, so the flag always ends up reflecting only the
    // just-selected game.
    g_wince_preset = (p->wince > 0) ? 1 : 0;
    if (p->wince >= 0) printf("  wince          -> %d\n", p->wince);
    // boot_message, unlike wince, is only overwritten when this pass actually
    // sets one: [default] runs first, so a global note survives a per-game
    // section that does not mention the key. game_presets_apply() clears it
    // before [default] so a previous game's note cannot leak.
    if (p->boot_message_set)
    {
        strncpy(g_boot_message, p->boot_message, BOOT_MESSAGE_MAX - 1);
        g_boot_message[BOOT_MESSAGE_MAX - 1] = '\0';
        printf("  boot_message   -> \"%s\"\n", g_boot_message);
    }
    if (p->isp_depth_func >= 0) { g_isp_depth_func_preset = p->isp_depth_func; printf("  isp_depth_func -> %d\n", p->isp_depth_func); }
    if (p->isp_cull       >= 0) { g_isp_cull_preset      = p->isp_cull;        printf("  isp_cull       -> %d\n", p->isp_cull);       }
    if (p->subpass_zclear >= 0) { g_subpass_zclear_preset = p->subpass_zclear; printf("  subpass_zclear -> %d\n", p->subpass_zclear); }
    if (p->poly_offset    >= 0) { g_poly_offset_preset   = p->poly_offset;     printf("  poly_offset    -> %d\n", p->poly_offset);    }
    if (p->audio_buffers  != -2) { g_audio_buffers_preset = p->audio_buffers;  printf("  audio_buffers  -> %d\n", p->audio_buffers);  }
    if (p->audio_block    >= 0) { g_audio_block_preset   = p->audio_block;    printf("  audio_block    -> %d\n", p->audio_block);    }
    if (p->audio_drc      >= 0) { g_audio_drc_preset     = p->audio_drc;      printf("  audio_drc      -> %d\n", p->audio_drc);      }
    if (p->audio_stats    >= 0) { g_audio_stats_preset   = p->audio_stats;    printf("  audio_stats    -> %d\n", p->audio_stats);    }
    if (p->arm7_speed     >= 0) { g_arm7_speed_preset     = p->arm7_speed;     printf("  arm7_speed     -> %d\n", p->arm7_speed);     }
    if (p->arm7_jit       >= 0) { g_arm7_jit_preset       = p->arm7_jit;       printf("  arm7_jit       -> %d\n", p->arm7_jit);       }
    if (p->arm7_batch     >= 1) { g_arm7_batch_preset     = p->arm7_batch >= 16 ? 16 : p->arm7_batch >= 8 ? 8 : p->arm7_batch >= 4 ? 4 : p->arm7_batch >= 2 ? 2 : 1;
                                  printf("  arm7_batch     -> %d\n", g_arm7_batch_preset); }
    if (p->arm7_str_align >= 0) { g_arm7_str_align_preset = p->arm7_str_align; printf("  arm7_str_align -> %d\n", p->arm7_str_align); }
    if (p->arm7_reset_fix >= 0) { g_arm7_reset_fix_preset = p->arm7_reset_fix; printf("  arm7_reset_fix -> %d\n", p->arm7_reset_fix); }
    if (p->aica_race      >= 0) { g_aica_race_preset      = p->aica_race;      printf("  aica_race      -> %d\n", p->aica_race);      }
    if (p->aica_dma_read  >= 0) { g_aica_dma_read_preset  = p->aica_dma_read;  printf("  aica_dma_read  -> %d\n", p->aica_dma_read);  }
    if (p->aica_ca_clamp  >= 0) { g_aica_ca_clamp_preset  = p->aica_ca_clamp;  printf("  aica_ca_clamp  -> %d\n", p->aica_ca_clamp);  }
    if (p->sh4_clock      >= 0) { g_sh4_clock_preset      = p->sh4_clock;      printf("  sh4_clock      -> %d\n", p->sh4_clock);      }
    if (p->jit_sbp        >= 0) { g_jit_sbp_preset        = p->jit_sbp;        printf("  jit_sbp        -> %d\n", p->jit_sbp);        }
    if (p->jit_ici        >= 0) { g_jit_ici_preset        = p->jit_ici;        printf("  jit_ici        -> %d\n", p->jit_ici);        }
    if (p->jit_link_guard >= 0) { g_jit_link_guard_preset = p->jit_link_guard; printf("  jit_link_guard -> %d\n", p->jit_link_guard); }
    if (p->dma_fix        >= 0) { g_dma_fix_preset        = p->dma_fix;        printf("  dma_fix        -> %d\n", p->dma_fix);        }
    if (p->mmucr_fix      >= 0) { g_mmucr_fix_preset      = p->mmucr_fix;      printf("  mmucr_fix      -> %d\n", p->mmucr_fix);      }
    if (p->fastmem        >= 0) { g_fastmem_preset        = p->fastmem;        printf("  fastmem        -> %d\n", p->fastmem);        }
    if (p->bcache         >= 0) { g_bcache_preset         = p->bcache;         printf("  bcache         -> %d\n", p->bcache);         }
    if (p->dyn_ic         >= 0) { g_dyn_ic_preset         = p->dyn_ic;         printf("  dyn_ic         -> %d\n", p->dyn_ic);         }
    if (p->fpu_pin        >= 0) { g_fpu_pin_preset        = p->fpu_pin;        printf("  fpu_pin        -> %d\n", p->fpu_pin);        }
    if (p->jit_align      >= 0) { g_jit_align_preset      = p->jit_align;      printf("  jit_align      -> %d\n", p->jit_align);      }
    if (p->ifb_flush      >= 0) { g_ifb_flush_preset      = p->ifb_flush;      printf("  ifb_flush      -> %d\n", p->ifb_flush);      }
    if (p->ifb_probe      >= 0) { g_ifb_probe_preset      = p->ifb_probe;      printf("  ifb_probe      -> %d\n", p->ifb_probe);      }
    if (p->jit_newops     >= 0) { g_jit_newops_preset     = p->jit_newops;     printf("  jit_newops     -> %d\n", p->jit_newops);     }
    if (p->hotblocks      >= 0) { g_hotblocks_preset      = p->hotblocks;      printf("  jit_hotblocks  -> %d\n", p->hotblocks);      }
    if (p->jit_tfwd       >= 0) { g_jit_tfwd_preset       = p->jit_tfwd;       printf("  jit_tfwd       -> %d\n", p->jit_tfwd);       }
    if (p->jit_fmov       >= 0) { g_jit_fmov_preset       = p->jit_fmov;       printf("  jit_fmov       -> %d\n", p->jit_fmov);       }
    if (p->jit_carry      >= 0) { g_jit_carry_preset      = p->jit_carry;      printf("  jit_carry      -> %d\n", p->jit_carry);      }
    if (p->jit_mac        >= 0) { g_jit_mac_preset        = p->jit_mac;        printf("  jit_mac        -> %d\n", p->jit_mac);        }
    if (p->jit_fschg      >= 0) { g_jit_fschg_preset      = p->jit_fschg;      printf("  jit_fschg      -> %d\n", p->jit_fschg);      }
    if (p->jit_cr0        >= 0) { g_jit_cr0_preset        = p->jit_cr0;        printf("  jit_cr0        -> %d\n", p->jit_cr0);        }
    if (p->jit_ccalls     >= 0) { g_jit_ccalls_preset     = p->jit_ccalls;     printf("  jit_ccalls     -> %d\n", p->jit_ccalls);     }
    if (p->ta_profile     >= 0) { g_ta_profile_preset     = p->ta_profile;     printf("  ta_profile     -> %d\n", p->ta_profile);     }
    if (p->frame_prof     >= 0) { g_frame_prof_preset     = p->frame_prof;     printf("  frame_prof     -> %d\n", p->frame_prof);     }
    if (p->disc_bulk      >= 0) { g_disc_bulk_preset      = p->disc_bulk;      printf("  disc_bulk      -> %d\n", p->disc_bulk);      }
    if (p->cable          >= 0) { g_cable_preset          = p->cable;          printf("  cable          -> %d\n", p->cable);          }
    if (p->flash_broadcast >= 0) { g_flash_broadcast_preset = p->flash_broadcast; printf("  flash_broadcast -> %d\n", p->flash_broadcast); }
    if (p->disc_census    >= 0) { g_disc_census_preset    = p->disc_census;    printf("  disc_census    -> %d\n", p->disc_census);    }
    if (p->scene_log      >= 0) { g_scene_log_preset      = p->scene_log;      printf("  scene_log      -> %d\n", p->scene_log);      }
    if (p->gdrom_delay    >= 0) { g_gdrom_delay           = p->gdrom_delay;    printf("  gdrom_delay    -> %d\n", p->gdrom_delay);    }
    if (p->blockcopy      >= 0) { g_blockcopy_preset      = p->blockcopy;      printf("  blockcopy      -> %d\n", p->blockcopy);      }
    if (p->jit_fsqrt      >= 0) { g_jit_fsqrt_preset      = p->jit_fsqrt;      printf("  jit_fsqrt      -> %d\n", p->jit_fsqrt);      }
    if (p->jit_fipr       >= 0) { g_jit_fipr_preset       = p->jit_fipr;       printf("  jit_fipr       -> %d\n", p->jit_fipr);       }
    if (p->div32_fix      >= 0) { g_div32_fix_preset      = p->div32_fix;      printf("  div32_fix      -> %d\n", p->div32_fix);      }
    if (p->interp_fix     >= 0) { g_interp_fix_preset     = p->interp_fix;     printf("  interp_fix     -> %d\n", p->interp_fix);     }
    if (p->gdrom_stat_fix >= 0) { g_gdrom_stat_fix_preset = p->gdrom_stat_fix; printf("  gdrom_stat_fix -> %d\n", p->gdrom_stat_fix); }
    if (p->gdrom_hang_fix >= 0) { g_gdrom_hang_fix_preset = p->gdrom_hang_fix; printf("  gdrom_hang_fix -> %d\n", p->gdrom_hang_fix); }
    if (p->toc_fix        >= 0) { g_toc_fix_preset        = p->toc_fix;        printf("  toc_fix        -> %d\n", p->toc_fix);        }
    if (p->spg_fix        >= 0) { g_spg_fix_preset        = p->spg_fix;        printf("  spg_fix        -> %d\n", p->spg_fix);        }
    if (p->ta_guard       >= 0) { g_ta_guard_preset       = p->ta_guard;       printf("  ta_guard       -> %d\n", p->ta_guard);       }
    if (p->gdrom_spinup   >= 0) { g_gdrom_spinup_preset   = p->gdrom_spinup;   printf("  gdrom_spinup   -> %d\n", p->gdrom_spinup);   }
    if (p->rtc_host       >= 0) { g_rtc_host_preset       = p->rtc_host;       printf("  rtc_host       -> %d\n", p->rtc_host);       }
    if (p->idle_kamui     >= 0) { g_idle_kamui_preset     = p->idle_kamui;     printf("  idle_kamui     -> %d\n", p->idle_kamui);     }
    if (p->idle_hook      >= 0) { g_idle_hook_preset      = p->idle_hook;      printf("  idle_hook      -> %d\n", p->idle_hook);      }
    if (p->idle_shinobi   >= 0) { g_idle_shinobi_preset   = p->idle_shinobi;   printf("  idle_shinobi   -> %d\n", p->idle_shinobi);   }
    if (p->idle_x3        >= 0) { g_idle_x3_preset        = p->idle_x3;        printf("  idle_x3        -> %d\n", p->idle_x3);        }
    if (p->idle_skip      >= 0) { g_idle_skip_preset      = p->idle_skip;      printf("  idle_skip      -> %d\n", p->idle_skip);      }
    if (p->cri_idle       >= 0) { g_cri_idle_preset       = p->cri_idle;       printf("  cri_idle       -> %d\n", p->cri_idle);       }
    if (p->jit_cycle_check >= 0) { g_jit_cycle_check_preset = p->jit_cycle_check; printf("  jit_cycle_check -> %d\n", p->jit_cycle_check); }
    if (p->ram_sq_direct  >= 0) { g_ram_sq_direct_preset  = p->ram_sq_direct;  printf("  ram_sq_direct  -> %d\n", p->ram_sq_direct);  }
    if (p->jit_nl_loop    >= 0) { g_jit_nl_loop_preset    = p->jit_nl_loop;    printf("  jit_nl_loop    -> %d\n", p->jit_nl_loop);    }
    if (p->jit_nl_loop08  >= 0) { g_jit_nl_loop08_preset  = p->jit_nl_loop08;  printf("  jit_nl_loop08  -> %d\n", p->jit_nl_loop08);  }
    if (p->jit_nl_diffuse >= 0) { g_jit_nl_diffuse_preset = p->jit_nl_diffuse; printf("  jit_nl_diffuse -> %d\n", p->jit_nl_diffuse); }
    if (p->mmio64_fix     >= 0) { g_mmio64_fix_preset     = p->mmio64_fix;     printf("  mmio64_fix     -> %d\n", p->mmio64_fix);     }
    if (p->flash_chip     >= 0) { g_flash_chip_preset     = p->flash_chip;     printf("  flash_chip     -> %d\n", p->flash_chip);     }
    if (p->flash_save     >= 0) { g_flash_save_preset     = p->flash_save;     printf("  flash_save     -> %d\n", p->flash_save);     }
    if (p->inf_vtx        >= 0) { g_inf_vtx_preset        = p->inf_vtx;        printf("  inf_vtx        -> %d\n", p->inf_vtx);        }
    if (p->far_clamp      >= 0) { g_far_clamp_preset      = p->far_clamp;      printf("  far_clamp      -> %d\n", p->far_clamp);      }
    if (p->sched          >= 0) { g_sched_preset          = p->sched;          printf("  sched          -> %d\n", p->sched);          }
    if (p->sys_gate       >= 0) { g_sys_gate_preset       = p->sys_gate;       printf("  sys_gate       -> %d\n", p->sys_gate);       }
    if (p->sys_gate_batch >= 0) { g_sys_gate_batch_preset = p->sys_gate_batch; printf("  sys_gate_batch -> %d\n", p->sys_gate_batch); }
    if (p->gdrom_071_status >= 0) { g_gdrom_071_status_preset = p->gdrom_071_status; printf("  gdrom_071_status -> %d\n", p->gdrom_071_status); }
    if (p->sq_vram_interleave >= 0) { g_sq_vram_interleave_preset = p->sq_vram_interleave; printf("  sq_vram_interleave -> %d\n", p->sq_vram_interleave); }
    if (p->tex_wrap_guard >= 0) { g_tex_wrap_guard_preset = p->tex_wrap_guard; printf("  tex_wrap_guard -> %d\n", p->tex_wrap_guard); }
    if (p->tex_clamp_fix  >= 0) { g_tex_clamp_fix_preset  = p->tex_clamp_fix;  printf("  tex_clamp_fix  -> %d\n", p->tex_clamp_fix);  }
    if (p->tlut_fix       >= 0) { g_tlut_fix_preset       = p->tlut_fix;       printf("  tlut_fix       -> %d\n", p->tlut_fix);       }
    if (p->pal_stride_fix >= 0) { g_pal_stride_fix_preset = p->pal_stride_fix; printf("  pal_stride_fix -> %d\n", p->pal_stride_fix); }
    if (p->decal_fix      >= 0) { g_decal_fix_preset      = p->decal_fix;      printf("  decal_fix      -> %d\n", p->decal_fix);      }
    if (p->float_color_fix >= 0) { g_float_color_fix_preset = p->float_color_fix; printf("  float_color_fix -> %d\n", p->float_color_fix); }
    if (p->ta_arena_fix   >= 0) { g_ta_arena_fix_preset   = p->ta_arena_fix;   printf("  ta_arena_fix   -> %d\n", p->ta_arena_fix);   }
    if (p->ta_ctx_fix     >= 0) { g_ta_ctx_fix_preset     = p->ta_ctx_fix;     printf("  ta_ctx_fix     -> %d\n", p->ta_ctx_fix);     }
    if (p->vbl_fb_fix     >= 0) { g_vbl_fb_fix_preset     = p->vbl_fb_fix;     printf("  vbl_fb_fix     -> %d\n", p->vbl_fb_fix);     }
    if (p->vbl_flip_fix   >= 0) { g_vbl_flip_fix_preset   = p->vbl_flip_fix;   printf("  vbl_flip_fix   -> %d\n", p->vbl_flip_fix);   }
    if (p->strip_dedup    >= 0) { g_strip_dedup_preset    = p->strip_dedup;    printf("  strip_dedup    -> %d\n", p->strip_dedup);    }
    if (p->debug_fb2d     >= 0) { g_debug_fb2d            = p->debug_fb2d;     printf("  debug_log_framebuffer2d -> %d\n", p->debug_fb2d); }
    if (p->debug_message  >= 0) { g_debug_message         = p->debug_message;  printf("  debug_message  -> %d\n", p->debug_message);  }
    if (p->debug_loop     >= 0) { g_debug_loop            = p->debug_loop;     printf("  debug_loop     -> %d\n", p->debug_loop);     }
    if (p->debug_gdrom    >= 0) { g_debug_gdrom           = p->debug_gdrom;    printf("  debug_gdrom    -> %d\n", p->debug_gdrom);    }
}

// ---------------------------------------------------------------------------
// Section header matching
// ---------------------------------------------------------------------------

// Parse a section header line (s points at the first '[' or '<') and decide
// whether the section applies. Two kinds of bracket group can appear, in any
// order, any number of times, and both are filename OR-matched the same way:
//   [alias]   matches on any hardware (Wii or Wii U).
//   <alias>   matches ONLY on real Wii U hardware running vWii — the angle
//             brackets themselves are the Wii U gate, no separate condition
//             tag needed. If ANY group on the line uses <angle> brackets,
//             the whole section requires g_is_wiiu.
// The FIRST group on the line (whichever bracket style) is the canonical
// name shown in the options menu.
// want_default selects the special [default]/<default> section, which the
// Wii-U gate can still apply to (e.g. <default> for Wii-U-wide overrides)
// but which is never matched against a filename. On a filename match,
// canonical and hit (both MAX_KEYWORD_LEN) receive the first alias and the
// alias that matched.
static bool section_matches(char* s, const char* lower_name, bool want_default,
                            char* canonical, char* hit, bool* is_wiiu)
{
    bool matched    = false;
    bool have_alias = false;
    bool wiiu_only  = false;
    bool is_default = false;
    bool first      = true;
    *is_wiiu = false;
    canonical[0] = hit[0] = '\0';

    // Walk every [alias]/<alias> group on the line; stop at the first
    // thing that isn't another group (e.g. a trailing ; comment).
    char* pos = s;
    while (*pos == '[' || *pos == '<')
    {
        char close = (*pos == '[') ? ']' : '>';
        bool is_wiiu_group = (*pos == '<');
        char* end_bracket = strchr(pos, close);
        if (!end_bracket) break;
        *end_bracket = '\0';             // terminate this group
        char* kw = str_trim(pos + 1);    // content between the brackets

        if (*kw)
        {
            char alias[MAX_KEYWORD_LEN];
            strncpy(alias, kw, MAX_KEYWORD_LEN - 1);
            alias[MAX_KEYWORD_LEN - 1] = '\0';
            str_tolower_inplace(alias);

            have_alias = true;
            if (is_wiiu_group) wiiu_only = true;

            if (first)
            {
                strcpy(canonical, alias);
                first = false;
                is_default = key_eq(canonical, "default");
            }

            if (!matched && str_contains(lower_name, alias))
            {
                matched = true;
                strcpy(hit, alias);
            }
        }
        pos = end_bracket + 1;
        while (*pos && isspace((unsigned char)*pos)) pos++;
    }

    if (!have_alias) return false;

    // Reported regardless of the outcome, so the caller can label the
    // section even when the Wii U gate rejects it.
    *is_wiiu = wiiu_only;

    bool conditions_ok = !wiiu_only || g_is_wiiu;

    // [default]/<default> is special: only ever picked by the want_default
    // pass, never matched against a filename — but the Wii U gate still
    // applies to it.
    if (is_default) return want_default && conditions_ok;
    if (want_default) return false;

    return conditions_ok && matched;
}

// ---------------------------------------------------------------------------
// Streaming pass — parse and apply the first section that matches
// ---------------------------------------------------------------------------

// Re-reads the .cfg off the card/drive and applies the first [default] section
// (want_default) or the first section with an alias matching lower_name.
// Only the matched section's key=value lines are parsed, into s_scratch.
// Returns true if a section was found and applied.
static bool stream_apply(const char* lower_name, bool want_default)
{
    FILE* f = fopen(s_cfg_path, "r");
    if (!f) return false;

    bool collecting = false;
    char line[256];

    while (fgets(line, sizeof(line), f))
    {
        char* s = str_trim(line);

        // Blank or full-line comment (;; or # or ;)
        if (!*s || *s == '#' || *s == ';') continue;

        // Section header: [keyword] or several aliases [name1][name2][name3].
        // A <angle> group is a section header too — the brackets themselves
        // are the Wii U gate — so '<' must be accepted here as well, or the
        // whole Wii U section is skipped and its key=value lines are either
        // dropped or (with no [wiiu] guard above them) absorbed by whatever
        // section was still collecting.
        if (*s == '[' || *s == '<')
        {
            if (collecting) break;   // next section starts — first match wins

            char canonical[MAX_KEYWORD_LEN], hit[MAX_KEYWORD_LEN];
            bool sec_is_wiiu = false;
            if (section_matches(s, lower_name, want_default, canonical, hit, &sec_is_wiiu))
            {
                collecting = true;
                preset_clear(&s_scratch);

                if (want_default)
                    printf("[game_presets] Applying [default]\n");
                else
                {
                    printf("[game_presets] Matched %c%s%c (via '%s')\n",
                           sec_is_wiiu ? '<' : '[', canonical,
                           sec_is_wiiu ? '>' : ']', hit);

                    // Save canonical name (first alias) for the options menu
                    strncpy(g_matched_preset_name, canonical, MAX_KEYWORD_LEN - 1);
                    g_matched_preset_name[MAX_KEYWORD_LEN - 1] = '\0';
                    g_matched_preset_is_wiiu = sec_is_wiiu;
                }
            }
            continue;
        }

        // key=value pair (only inside the matched section)
        if (!collecting) continue;

        char* eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';

        char* key = str_trim(s);
        char* val = str_trim(eq + 1);

        // Strip trailing inline comment from value
        strip_inline_comment(val);
        val = str_trim(val);   // re-trim after comment removal

        if (*key && *val)
            apply_kv(&s_scratch, key, val);
    }

    fclose(f);

    if (collecting)
        preset_apply_fields(&s_scratch);
    return collecting;
}

// ---------------------------------------------------------------------------
// Public: load
// ---------------------------------------------------------------------------

void game_presets_load(const char* cfg_path)
{
    g_matched_preset_name[0] = '\0';
    g_matched_preset_is_wiiu = false;

    strncpy(s_cfg_path, cfg_path, sizeof(s_cfg_path) - 1);
    s_cfg_path[sizeof(s_cfg_path) - 1] = '\0';

    // Nothing is parsed or stored here — apply() streams the file straight
    // back off the card/drive each launch. Just count the sections so the boot
    // log shows whether the file was found and how many presets it holds.
    FILE* f = fopen(s_cfg_path, "r");
    if (!f)
    {
        printf("[game_presets] No preset file at %s — using UI defaults\n", cfg_path);
        return;
    }

    int  sections = 0;
    char line[256];
    while (fgets(line, sizeof(line), f))
    {
        char c = *str_trim(line);
        if (c == '[' || c == '<')
            sections++;
    }
    fclose(f);

    printf("[game_presets] Done — %d section(s) found\n", sections);
}

// ---------------------------------------------------------------------------
// Public: apply a standalone key=value file (in-game CONFIG page)
// ---------------------------------------------------------------------------

// SAVE CONFIG writes nothing but key=value lines, and LOAD CUSTOM replays them
// through the same parser game_presets.cfg uses. Section headers are allowed
// but ignored, so a saved file can be hand-edited into a normal section later.
// s_cfg_path and g_matched_preset_name are deliberately left alone: this is a
// mid-game reload of the live presets, not a re-selection of the game's preset.
void game_presets_apply_custom(const char* cfg_path)
{
    FILE* f = fopen(cfg_path, "r");
    if (!f)
    {
        printf("[game_presets] No custom config at %s\n", cfg_path);
        return;
    }

    preset_clear(&s_scratch);

    int  applied = 0;
    char line[256];
    while (fgets(line, sizeof(line), f))
    {
        char* s = str_trim(line);

        if (!*s || *s == '#' || *s == ';') continue;
        if (*s == '[' || *s == '<') continue;   // section header: ignored

        char* eq = strchr(s, '=');
        if (!eq) continue;
        *eq = '\0';

        char* key = str_trim(s);
        char* val = str_trim(eq + 1);
        strip_inline_comment(val);
        val = str_trim(val);

        if (*key && *val)
        {
            apply_kv(&s_scratch, key, val);
            applied++;
        }
    }
    fclose(f);

    preset_apply_fields(&s_scratch);
    printf("[game_presets] Custom config: %d key(s) from %s\n", applied, cfg_path);
}

// ---------------------------------------------------------------------------
// Public: apply
// ---------------------------------------------------------------------------

void game_presets_apply(const char* filepath)
{
    g_matched_preset_name[0] = '\0';   // clear previous match
    g_matched_preset_is_wiiu = false;
    g_boot_message[0] = '\0';          // no stale note from the previous game

    if (!s_cfg_path[0])
        return;

    // Pass 1: apply [default] first — wherever it sits in the file — so
    // every launch starts from the same baseline and a per-game match
    // below only needs to override what differs.
    stream_apply(NULL, true);

    if (!filepath || !*filepath)
        return;

    // Work on filename only (strip directory part)
    const char* filename = strrchr(filepath, '/');
    filename = filename ? filename + 1 : filepath;

    // Lowercase copy for matching — aliases are lowercased as they're parsed
    char lower[512];
    strncpy(lower, filename, sizeof(lower) - 1);
    lower[sizeof(lower) - 1] = '\0';
    str_tolower_inplace(lower);

    printf("[game_presets] Trying to match: '%s'\n", lower);

    // Pass 2: first per-game section with an alias contained in the filename
    if (!stream_apply(lower, false))
        printf("[game_presets] No preset matched for: %s\n", filename);
}

// ---------------------------------------------------------------------------
// Public: apply, preset chosen by name (command-line "-preset <name>")
// ---------------------------------------------------------------------------

void game_presets_apply_named(const char* filepath, const char* preset)
{
    // "auto" / nothing = the normal filename match.
    if (!preset || !*preset || key_eq(preset, "auto"))
    {
        game_presets_apply(filepath);
        return;
    }

    g_matched_preset_name[0] = '\0';
    g_matched_preset_is_wiiu = false;
    g_boot_message[0] = '\0';          // no stale note from the previous game

    if (!s_cfg_path[0])
        return;

    // Same two passes as game_presets_apply(): [default] first, then the first
    // section with a matching alias. Only the haystack differs -- the name the
    // launcher gave us instead of the disc filename -- so "powerstone" lands on
    // [powerstone] and "shenmue2" on [shenmue2] ahead of [shenmue], exactly as
    // a file called that would.
    char lower[MAX_KEYWORD_LEN];
    strncpy(lower, preset, sizeof(lower) - 1);
    lower[sizeof(lower) - 1] = '\0';
    str_tolower_inplace(lower);

    printf("[game_presets] Forced preset from command line: '%s'\n", lower);

    stream_apply(NULL, true);

    if (stream_apply(lower, false))
        return;

    // Unknown name: better to boot with the preset the filename would have
    // picked than with bare defaults.
    printf("[game_presets] No section named '%s' -- falling back to the filename\n", lower);
    game_presets_apply(filepath);
}
