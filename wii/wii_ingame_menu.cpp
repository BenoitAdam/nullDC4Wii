// wii/wii_ingame_menu.cpp
//
// State machine for the overlay menu that replaced the old "exit immediately"
// combo. It deliberately does not pause the emulator: it is an overlay in the
// same sense as the FPS/SPEED text, and the game keeps running behind it.
// Controller input is suppressed while the menu is open (MapleConfigMap::
// GetInput), so navigating the menu never leaks D-Pad/A/B presses into the
// game.
//
// The submenus write the SAME g_*_preset globals the boot options menu writes,
// so gxRend.cpp picks the new value up on the next frame (most presets are
// re-read per frame / per texture bind). Only renderer presets whose behaviour
// is already frame-live live here: no boot-time allocations, no re-init.

#include "wii/wii_ingame_menu.h"
#include "wii/wii_exit.h"
#include <stdio.h>   // snprintf for the numeric CANVAS WIDTH value
#include <string.h>  // strcmp for the INFO/STATUS row selector
#include "plugs/drkMapleDevices/dc_pad_bits.h" // key_CONT_* for the soft-reset combo
#include "plugs/drkMapleDevices/osk_core.h"    // on-screen keyboard grid and typing queue

extern "C" int get_controller_type();                 // 3 = KEYBOARD
extern "C" int OskTyper_PushText(const char *text);   // drkMapleKeyboard.cpp

// Presets owned by wii/main.cpp. These have external C++ linkage there (the
// boot options menu cycles them directly), so the overlay can write them too.
extern int g_show_fps_overlay;
extern int g_frameskip_preset;
extern int g_speed_limiter_preset;
extern int g_ratio_preset;
extern int g_texture_cache_preset;
extern int g_vq_cmpr_preset;

extern int g_fog_preset;
extern int g_vertex_color_preset;
extern int g_float_color_fix_preset;
extern int g_sprite_color_preset;
extern int g_punch_through_preset;
extern int g_trans_sort_preset;
extern int g_blend_mode_preset;
extern int g_render_to_texture_preset;
extern int g_split_screen_preset;

extern int g_legacy_depth_preset;
extern int g_depth_clip_preset;
extern int g_fixed_depth_preset;
extern int g_far_clamp_preset;
extern int g_hud_pass_preset;

// Visual-fix / draw-order presets, same globals the boot options menu writes.
// gxRend.cpp re-reads them once per frame (or per texture bind), so they are
// frame-live. GRAPHICS (the texture filter) is the one exception: the filter is
// baked into each texture object at decode time, so gxRend.cpp re-applies it and
// drops the texture cache when this global changes (see tex_frame_reset()).
extern int g_graphism_preset;
extern int g_ppz_write_preset;
extern int g_offset_color_preset;
extern int g_seam_fix_preset;
extern int g_layer_sort_preset;
extern int g_list_order_preset;
extern int g_blend_fps_boost_preset;

extern int g_x_scaler_preset;
extern int g_y_scaler_preset;
extern int g_h_scaler_preset;
extern int g_canvas_width_preset;

// CORE GPU / DISC / FIXES / LOGS / HACKS / CPU TIMING presets. Same globals the
// boot options pages cycle; every one is re-read while the frame is built or
// per texture bind / per GD-ROM tick, so they are frame-live.
extern int g_async_render_preset;
extern int g_render_delay_preset;
extern int g_tmem_cache_preset;
extern int g_disc_bulk_preset;
extern int g_gdrom_delay;
extern int g_gdrom_spinup_preset;
extern int g_tex_clamp_fix_preset;

// These live in wii/main.cpp as plain ints.
extern int g_debug_message;
extern int g_debug_loop;
extern int g_debug_gdrom;
extern int g_scene_log_preset;
extern int g_strip_dedup_preset;
extern int g_disc_census_preset;
extern int g_hokuto_hack_preset;
extern int g_puyo_hack_preset;
extern int g_dino_crisis_inventory_hack_preset;
extern int g_sh4_clock_preset;
extern int g_accuracy_int_preset;
extern int g_accuracy_fpu_preset;

// Defined in plugs/drkPvr/frame_prof.cpp and Renderer_if.cpp with C linkage.
extern "C" int g_frame_prof_preset;
extern "C" int g_ta_profile_preset;

// INFO/STATUS read-only data sources. SPG.cpp publishes the once-a-second FPS
// and speed figures, gxRend.cpp the texture-cache hit percentage, and the
// block manager the JIT hit rate. None of these are presets.
extern "C" float get_spg_fps(void);
extern "C" float get_spg_speed(void);
extern "C" int   get_texc_cached_pct(void);
extern "C" int   get_jit_hit_pct(void);

// CONFIG page actions, implemented in wii/main.cpp where the preset globals,
// the app folder and selectedFilePath all live. They return 0 on success and
// -1 on failure so the menu can show a one-line confirmation in its title
// (the paths and the filesystem errors go to /ndclog.txt).
extern "C" int wii_custom_config_save(void);
extern "C" int wii_custom_config_load(void);
extern "C" int wii_custom_config_delete(void);

// Audio presets, same globals the boot AUDIO page (main.cpp, page 4) cycles.
// All of these are re-read per AICA sample / per ARM7 slice, so they are
// frame-live; AUDIO BLOCK and ARM7 JIT are deliberately absent because they
// are latched at boot / arm_Reset() and would need a relaunch.
extern int g_audio_drc_preset;
extern int g_sound_clock_preset;
extern int g_cdda_clock_preset;
extern int g_cdda_preset;
extern int g_arm7_speed_preset;
extern int g_arm7_batch_preset;
extern int g_arm7_str_align_preset;
extern int g_adpcm_loop_preset;
extern int g_audio_stats_preset;
extern int g_aica_ca_clamp_preset;
extern int g_aica_dma_read_preset;
extern int g_aica_fast_preset;
extern int g_aica_race_preset;
extern int g_aica_rel_cull_preset;

// Live ring-depth accessors (wii/wii_audio.cpp). The g_audio_buffers_preset is
// only applied at boot, so AUDIO BUFFERS reads/writes settings directly.
extern "C" int  wii_audio_get_buffers(void);
extern "C" void wii_audio_set_buffers(int value);

// ── Value labels ────────────────────────────────────────────────────────────
// The software XFB font only knows A-Z, 0-9, space and : . - / % ( ) = >, so
// keep every label inside that alphabet (notably: no '+' — "very_fast+" is
// written VFAST PLUS here).
static const char *const kOffOn[]       = { "OFF", "ON" };
static const char *const kFrameskip[]   = { "0", "1", "2", "AUTO", "AUTO MAX" };
static const char *const kRatio[]       = { "ORIGINAL", "FULLSCREEN", "AUTO" };
static const char *const kRenderToTex[] = { "OFF", "ON", "OVERLAY", "KEEP LIST" };
static const char *const kSplitScreen[] = { "OFF", "TILE CLIP", "MULTI", "BOTH" };
static const char *const kFixedDepth[]  = { "DYNAMIC (0)", "WIDE (1)", "TIGHT (2)" };
static const char *const kDepthClip[]   = { "LEGACY (OFF)", "MARGIN (WII)", "NOCLIP (DOLPHIN)" };
static const char *const kHudPass[]     = { "OFF", "OVERLAY", "PROTECT" };
static const char *const kGraphicsFilter[] = { "LOW", "NORMAL" };

// CORE GPU / DISC / LOGS / CPU TIMING values.
static const char *const kRenderDelay[] = { "OFF", "HW-LIKE", "FLYCAST" };
static const char *const kFrameProf[]   = { "OFF", "SUMMARY", "TAIL FRAMES" };
static const char *const kStripDedup[]  = { "OFF", "CENSUS", "SKIP REPEAT" };
static const char *const kAccuracy[]    = { "FAST", "BALANCED", "ACCURATE" };

// Audio value labels (boot AUDIO page wording, shortened to fit one row).
static const char *const kDrc[]         = { "OFF", "GENTLE", "NORMAL", "WIDE" };
static const char *const kSoundClock[]  = { "EMULATED", "REAL TIME" };
static const char *const kCddaClock[]   = { "EMULATED", "REAL TIME" };
static const char *const kArm7Speed[]   = { "10MHZ", "5MHZ", "2.5MHZ" };
static const char *const kRelCull[]     = { "OFF", "-72DB", "-60DB", "-48DB" };

// ARM7 BATCH stores the actual batch size (1/2/4/8/16), not an index.
static const int         kBatchOrder[]  = { 1, 2, 4, 8, 16 };
static const char *const kBatchNames[]  = { "1", "2", "4", "8", "16" };
#define BATCH_ORDER_N ((int)(sizeof(kBatchOrder) / sizeof(kBatchOrder[0])))

// AUDIO BUFFERS writes the live ring depth (settings.emulator.AudioBuffers)
// directly: the preset is only copied into settings at boot. The boot menu can
// leave any depth 0..8 there, so offer the whole range (0 = free run).
static const int         kBufOrder[]    = { 0, 1, 2, 3, 4, 5, 6, 7, 8 };
static const char *const kBufNames[]    = {
    "FREE RUN", "1", "2", "3", "4", "5", "6", "7", "8"
};
#define BUF_ORDER_N ((int)(sizeof(kBufOrder) / sizeof(kBufOrder[0])))

// One switchable preset. `names` maps the preset value directly to a label.
// `count` is the number of named values, or one of these sentinels:
//   0  = texture-cache: its menu order is not 0..N-1 (see kTexCacheOrder)
//  -1  = numeric CANVAS WIDTH: stepped with its own 0/320..1280 cycle
//  -2  = AUDIO BUFFERS: read/written from settings.emulator.AudioBuffers,
//        cycled through kBufOrder (the preset is only applied at boot)
//  -3  = ARM7 BATCH: preset value is the batch size, cycled through kBatchOrder
//  -4  = submenu marker (AICA row): not a value, shows ">"
//  -5  = action row (CONFIG): A triggers it, there is no value
//  -6  = read-only INFO/STATUS row: value is computed, never adjusted
//  -7  = numeric GDROM DELAY (KB/s), cycled through kGdromDelayOrder
//  -8  = numeric SH4 CLOCK (MHz), stepped 150..200 by 5
struct InGameOptionRow
{
    const char *label;
    int        *value;
    int         count;
    const char *const *names;
    const char *desc;   // short explanation shown at bottom of overlay (or "")
};

// ── Submenu contents ────────────────────────────────────────────────────────
// Page 1 (GENERAL) tier-1 performance/visibility switches.
static const InGameOptionRow kGeneralRows[] =
{
    { "SHOW FPS",      &g_show_fps_overlay,      2, kOffOn,    "GAMEPLAY FPS AND SPEED OVERLAY" },
    { "FRAMESKIP",     &g_frameskip_preset,      5, kFrameskip,"AUTO = LOWER FPS BUT 100% SPEED" },
    { "SPEED LIMIT",   &g_speed_limiter_preset,  2, kOffOn,    "STOPS SPEED EXCEEDING 100%" },
    { "RATIO",         &g_ratio_preset,          3, kRatio,    "SCREEN ASPECT RATIO" },
};

// Page 2 (GRAPHICS) tier-2 visual fixes. GRAPHICS (the LOW/NORMAL texture
// filter) leads, then TEXTURE CACHE and VQ CMPR, which interact: VQ CMPR only
// pays off with the address-sized VERY FAST PLUS cache.
static const InGameOptionRow kGraphicsRows[] =
{
    { "GRAPHICS",       &g_graphism_preset,          2, kGraphicsFilter,"TEXTURE FILTER. LOW=POINT NORMAL=LINEAR" },
    { "TEXTURE CACHE",  &g_texture_cache_preset,     0, NULL,        "HUGE FPS IMPACT. FULL AFTER CACHE/LEVEL RELOAD" },
    { "VQ CMPR",        &g_vq_cmpr_preset,           2, kOffOn,      "FIX VQ GLITCHES. FULL AFTER CACHE/LEVEL RELOAD" },
    { "TEX CLAMP FIX",  &g_tex_clamp_fix_preset,     2, kOffOn,      "MIRROR/CLAMP OUTSIDE 0..1 UV" },
    { "BLEND MODE",     &g_blend_mode_preset,        2, kOffOn,      "ON FOR RESIDENT EVIL 3" },
    { "FPS BOOST",      &g_blend_fps_boost_preset,   2, kOffOn,      "FASTER W/ BLEND MODE, WRONG ALPHA" },
    { "PUNCH THROUGH",  &g_punch_through_preset,     2, kOffOn,      "PT LIST ALPHA TEST" },
    { "TRANS SORT",     &g_trans_sort_preset,        2, kOffOn,      "TRANSLUCENT POLYS / NO FLICKERS" },
    { "LAYER SORT",     &g_layer_sort_preset,        2, kOffOn,      "2D SCENES DRAWN AT ONE DEPTH" },
    { "LIST ORDER",     &g_list_order_preset,        2, kOffOn,      "OPAQUE LIST FIRST (PUYO PUYO)" },
    { "RENDER TO TEX",  &g_render_to_texture_preset, 4, kRenderToTex,"MIRRORS/TV SCREENS/SCOPE" },
    { "SPLIT SCREEN",   &g_split_screen_preset,      4, kSplitScreen,"FOR 2P/3P/4P. OFF IF JUST 1P" },
    { "VERTEX COLOR",   &g_vertex_color_preset,      2, kOffOn,      "CRAZY TAXI ARROW OR JSR LOGO" },
    { "FLOAT COL FIX",  &g_float_color_fix_preset,   2, kOffOn,      "NEGATIVE LIGHT = BLACK, NOT WHITE" },
    { "SPRITE COLOR",   &g_sprite_color_preset,      2, kOffOn,      "SPRITE BASECOL. OFF = ALWAYS WHITE" },
    { "OFFSET COLOR",   &g_offset_color_preset,      2, kOffOn,      "SPECULAR. OFF FIXES WHITE TEXTURES" },
    { "FOG",            &g_fog_preset,               2, kOffOn,      "DISTANCE HAZE (RACERS/OUTDOORS)" },
    { "SEAM FIX",       &g_seam_fix_preset,          2, kOffOn,      "HALF-TEXEL INSET, KILLS 2D SEAMS" },
};

// Page 3 (DEPTH) tier-2 visual fixes. AUTOSORT is deliberately absent: its
// MEM2 buffers are only allocated at InitRenderer() when it was already on at
// boot, so enabling it from here would silently do nothing.
static const InGameOptionRow kDepthRows[] =
{
    { "LEGACY DEPTH",  &g_legacy_depth_preset,  2, kOffOn,    "OVERRIDES FIXED DEPTH" },
    { "DEPTH CLIP",    &g_depth_clip_preset,    3, kDepthClip,"2D/MENUS INVISIBLE ON REAL WII" },
    { "FIXED DEPTH",   &g_fixed_depth_preset,   3, kFixedDepth,"FIXED NEAR/FAR PLANES. Z-FIGHTING" },
    { "FAR CLAMP",     &g_far_clamp_preset,     2, kOffOn,    "FAR SCENERY DEPTH ORDER" },
    { "HUD PASS",      &g_hud_pass_preset,      3, kHudPass,  "HUD BACK W/ FIXED DEPTH=TIGHT" },
    { "PPZ WRITE",     &g_ppz_write_preset,     2, kOffOn,    "OFF FIXES BLACK REMANENCE" },
};

// Page 4 (WIDTH/SCALE) framing controls. All are re-read while the video mode
// is calculated (X_SCALER on the next SPG sync, the others per frame), so they
// are live. CANVAS WIDTH is numeric: 0 = OFF (legacy 640), else 320..1280 in
// steps of 16, matching the boot menu's cycle exactly.
static const InGameOptionRow kWidthScaleRows[] =
{
    { "X SCALER",     &g_x_scaler_preset,     2, kOffOn, "ON FOR OMICRON/WACKY RACES" },
    { "Y SCALER",     &g_y_scaler_preset,     2, kOffOn, "VERTICAL SSAA / FLICKER FILTER" },
    { "H SCALER",     &g_h_scaler_preset,     2, kOffOn, "320-WIDE (PIXEL-DOUBLED) MODES" },
    { "CANVAS WIDTH", &g_canvas_width_preset, -1, NULL,  "SF3 DOUBLE IMPACT=384" },
};

// Page 5 (AUDIO) live-safe audio switches. AUDIO BUFFERS is the one row that
// writes settings.emulator.AudioBuffers directly rather than a g_*_preset: the
// preset is copied into settings only by LoadSettings() at boot, so writing it
// here would do nothing. The ring depth itself is read live per block.
// ARM7 BATCH stores the batch size (1/2/4/8/16), hence its own order array.
// The AICA row is a submenu marker (count -4), handled before the option rows.
static const InGameOptionRow kAudioRows[] =
{
    { "AUDIO DRC",      &g_audio_drc_preset,      4, kDrc,       "RETUNES OUTPUT TO KILL CRACKLE" },
    { "AUDIO BUFFERS",  NULL,                    -2, NULL,       "RING DEPTH - 0 NEVER PACES EMU" },
    { "SOUND CLOCK",    &g_sound_clock_preset,    2, kSoundClock,"MUSIC TEMPO IF SLOW (PER GAME)" },
    { "CD CLOCK",       &g_cdda_clock_preset,     2, kCddaClock, "CD MUSIC KEEPS TEMPO IF SLOW" },
    { "CD MUSIC",       &g_cdda_preset,           2, kOffOn,     "GD-ROM CD AUDIO TRACKS" },
    { "ARM7 SPEED",     &g_arm7_speed_preset,     3, kArm7Speed, "LOWER = LESS CPU (SOUND CPU)" },
    { "ARM7 BATCH",     &g_arm7_batch_preset,    -3, NULL,       "FEWER ARM7 CALLS, SAME AUDIO" },
    { "ARM7 STR ALIGN", &g_arm7_str_align_preset, 2, kOffOn,     "ARMV3-STRICT UNALIGNED STR" },
    { "AICA",           NULL,                    -4, NULL,       "AICA MIXER / DMA OPTIONS" },
    { "ADPCM LOOP",     &g_adpcm_loop_preset,     2, kOffOn,     "STREAMED ADPCM CONTEXT RESET" },
    { "AUDIO STATS",    &g_audio_stats_preset,    2, kOffOn,     "1 LINE/SEC AUDIO STATS TO LOG" },
};

// AUDIO > AICA: the AICA mixer / DMA switches, all re-read per sample.
static const InGameOptionRow kAicaRows[] =
{
    { "AICA CA CLAMP", &g_aica_ca_clamp_preset, 2, kOffOn,  "STOP DECODING AT LOOP END" },
    { "AICA DMA READ", &g_aica_dma_read_preset, 2, kOffOn,  "DMA WRITE ALSO COPIES AICA TO RAM" },
    { "AICA FAST",     &g_aica_fast_preset,     2, kOffOn,  "SIMPLER MIXER (FASTER)" },
    { "AICA RACE",     &g_aica_race_preset,     2, kOffOn,  "SYNC G2 DMA WITH AICA" },
    { "AICA REL CULL", &g_aica_rel_cull_preset, 4, kRelCull,"SKIP VERY QUIET RELEASE VOICES" },
};

// Page 6 (CORE GPU) frame-live renderer scheduling/cache switches.
static const InGameOptionRow kCoreGpuRows[] =
{
    { "ASYNC RENDER", &g_async_render_preset, 2, kOffOn,      "OVERLAP GPU DRAWDONE WITH SH4" },
    { "RENDER DELAY", &g_render_delay_preset, 3, kRenderDelay,"EXTRA RENDER-TIMING HEADROOM" },
    { "TMEM CACHE",   &g_tmem_cache_preset,   2, kOffOn,      "SKIP UNCHANGED GX TEX LOADS" },
};

// Page 7 (DISC/GD-ROM) I/O pacing. GDROM DELAY is numeric KB/s, not an index.
static const InGameOptionRow kDiscRows[] =
{
    { "DISC BULK",    &g_disc_bulk_preset,   2, kOffOn, "LOAD WHOLE DISC IMAGE TO RAM" },
    { "GDROM DELAY",  &g_gdrom_delay,       -7, NULL,   "CAP GD-ROM READ SPEED (KB/S)" },
    { "GDROM SPINUP", &g_gdrom_spinup_preset, 2, kOffOn, "SPINUP DELAY FOR SLOW LOADS" },
};

// Page 9 (LOGS) debug/profiling output. These do not change emulation, they
// only turn instrumented logging on in /ndclog.txt.
static const InGameOptionRow kLogsRows[] =
{
    { "DEBUG MESSAGE", &g_debug_message,       2, kOffOn,     "LOGS TO /NDCLOG.TXT ON SD" },
    { "DEBUG LOOP",    &g_debug_loop,          2, kOffOn,     "LOGS TO /NDCLOG.TXT ON SD" },
    { "DEBUG GDROM",   &g_debug_gdrom,         2, kOffOn,     "LOGS TO /NDCLOG.TXT ON SD" },
    { "FRAME PROF",    &g_frame_prof_preset,   3, kFrameProf, "PER-FRAME TIMING TO LOG" },
    { "TA PROFILE",    &g_ta_profile_preset,   2, kOffOn,     "TA STRIP/TILE CENSUS TO LOG" },
    { "SCENE LOG",     &g_scene_log_preset,    2, kOffOn,     "PER-SCENE POLY COUNT TO LOG" },
    { "AUDIO STATS",   &g_audio_stats_preset,  2, kOffOn,     "1 LINE/SEC AUDIO STATS TO LOG" },
    { "STRIP DEDUP",   &g_strip_dedup_preset,  3, kStripDedup,"LOG/DEDUPE REPEATED STRIPS" },
    { "DISC CENSUS",   &g_disc_census_preset,  2, kOffOn,     "LOG DISC READ STATS" },
};

// Page 10 (HACKS) the named per-game hacks, one switch each.
static const InGameOptionRow kHacksRows[] =
{
    { "HOKUTO HACK",      &g_hokuto_hack_preset,               2, kOffOn, "HOKUTO NO KEN SPECIFIC FIX" },
    { "PUYO HACK",        &g_puyo_hack_preset,                 2, kOffOn, "PUYO PUYO SPECIFIC FIX" },
    { "DINO CRISIS HACK", &g_dino_crisis_inventory_hack_preset, 2, kOffOn, "DINO CRISIS INVENTORY FIX" },
};

// Page 11 (CPU TIMING) SH4 clock/accuracy. All live: the interpreter and the
// scheduler read these every slice.
static const InGameOptionRow kCpuTimingRows[] =
{
    { "SH4 CLOCK",    &g_sh4_clock_preset,    -8, NULL,     "LOWER = LESS CPU LOAD" },
    { "ACCURACY INT", &g_accuracy_int_preset,  3, kAccuracy, "INT TIMING ACCURACY" },
    { "ACCURACY FPU", &g_accuracy_fpu_preset,  3, kAccuracy, "FPU TIMING ACCURACY" },
};

// Page 12 (CONFIG) custom-settings file actions.
static const InGameOptionRow kConfigRows[] =
{
    { "SAVE CONFIG",   NULL, -5, NULL, "SAVE CURRENT PRESETS TO FILE" },
    { "LOAD CUSTOM",   NULL, -5, NULL, "LOAD SAVED CUSTOM PRESETS" },
    { "DELETE CUSTOM", NULL, -5, NULL, "DELETE SAVED CUSTOM PRESETS" },
};


// Page 13 (INFO/STATUS) read-only. Values are computed in option_label().
static const InGameOptionRow kInfoRows[] =
{
    { "FPS",           NULL, -6, NULL, "CURRENT FRAMES PER SECOND" },
    { "SPEED",         NULL, -6, NULL, "CURRENT EMULATION SPEED" },
    { "TEXTURE CACHE", NULL, -6, NULL, "CACHE MODE AND HIT RATE" },
    { "JIT HIT RATE",  NULL, -6, NULL, "SH4 JIT BLOCK HIT RATE" },
    { "AUDIO RING",    NULL, -6, NULL, "AUDIO RING BUFFER LEVEL" },
};

// ── View / top-level model ──────────────────────────────────────────────────
#define IG_VIEW_TOP        0
#define IG_VIEW_GENERAL    1
#define IG_VIEW_GRAPHICS   2
#define IG_VIEW_DEPTH      3
#define IG_VIEW_WIDTHSCALE 4
#define IG_VIEW_AUDIO      5
#define IG_VIEW_AICA       6
#define IG_VIEW_COREGPU    7
#define IG_VIEW_DISC       8
#define IG_VIEW_LOGS       9
#define IG_VIEW_HACKS      10
#define IG_VIEW_CPUTIMING  11
#define IG_VIEW_CONFIG     12
#define IG_VIEW_INFO       13

#define IG_TOP_CONTINUE   0
#define IG_TOP_GENERAL    1
#define IG_TOP_GRAPHICS   2
#define IG_TOP_DEPTH      3
#define IG_TOP_WIDTHSCALE 4
#define IG_TOP_AUDIO      5
#define IG_TOP_COREGPU    6
#define IG_TOP_DISC       7
#define IG_TOP_LOGS       8
#define IG_TOP_HACKS      9
#define IG_TOP_CPUTIMING  10
#define IG_TOP_CONFIG     11
#define IG_TOP_INFO       12
#define IG_TOP_KEYBOARD   13
#define IG_TOP_TITLE      14
#define IG_TOP_BIOS       15
#define IG_TOP_EXIT       16
#define IG_TOP_COUNT      17

static const char *const kTopLabels[IG_TOP_COUNT] =
{
    "CONTINUE", "GENERAL", "GRAPHICS", "DEPTH", "WIDTH/SCALE", "AUDIO",
    "CORE GPU", "DISC/GD-ROM", "LOGS", "HACKS", "CPU TIMING",
    "CONFIG", "INFO/STATUS", "ON-SCREEN KEYBOARD", "RETURN TO GAME TITLE (SOFT RESET)", "EXIT TO BIOS", "EXIT"
};
static const int kTopKinds[IG_TOP_COUNT] =
{
    INGAME_MENU_ROW_ACTION,  INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_ACTION,
    INGAME_MENU_ROW_ACTION,  INGAME_MENU_ROW_ACTION,
    INGAME_MENU_ROW_ACTION
};

static const InGameOptionRow *view_rows(int view)
{
    switch (view)
    {
        case IG_VIEW_GENERAL:    return kGeneralRows;
        case IG_VIEW_GRAPHICS:   return kGraphicsRows;
        case IG_VIEW_DEPTH:      return kDepthRows;
        case IG_VIEW_WIDTHSCALE: return kWidthScaleRows;
        case IG_VIEW_AUDIO:      return kAudioRows;
        case IG_VIEW_AICA:       return kAicaRows;
        case IG_VIEW_COREGPU:    return kCoreGpuRows;
        case IG_VIEW_DISC:       return kDiscRows;
        case IG_VIEW_LOGS:       return kLogsRows;
        case IG_VIEW_HACKS:      return kHacksRows;
        case IG_VIEW_CPUTIMING:  return kCpuTimingRows;
        case IG_VIEW_CONFIG:     return kConfigRows;
        case IG_VIEW_INFO:       return kInfoRows;
        default:                 return NULL;
    }
}

static int view_row_count(int view)
{
    switch (view)
    {
        case IG_VIEW_GENERAL:
            return (int)(sizeof(kGeneralRows) / sizeof(kGeneralRows[0]));
        case IG_VIEW_GRAPHICS:
            return (int)(sizeof(kGraphicsRows) / sizeof(kGraphicsRows[0]));
        case IG_VIEW_DEPTH:
            return (int)(sizeof(kDepthRows) / sizeof(kDepthRows[0]));
        case IG_VIEW_WIDTHSCALE:
            return (int)(sizeof(kWidthScaleRows) / sizeof(kWidthScaleRows[0]));
        case IG_VIEW_AUDIO:
            return (int)(sizeof(kAudioRows) / sizeof(kAudioRows[0]));
        case IG_VIEW_AICA:
            return (int)(sizeof(kAicaRows) / sizeof(kAicaRows[0]));
        case IG_VIEW_COREGPU:
            return (int)(sizeof(kCoreGpuRows) / sizeof(kCoreGpuRows[0]));
        case IG_VIEW_DISC:
            return (int)(sizeof(kDiscRows) / sizeof(kDiscRows[0]));
        case IG_VIEW_LOGS:
            return (int)(sizeof(kLogsRows) / sizeof(kLogsRows[0]));
        case IG_VIEW_HACKS:
            return (int)(sizeof(kHacksRows) / sizeof(kHacksRows[0]));
        case IG_VIEW_CPUTIMING:
            return (int)(sizeof(kCpuTimingRows) / sizeof(kCpuTimingRows[0]));
        case IG_VIEW_CONFIG:
            return (int)(sizeof(kConfigRows) / sizeof(kConfigRows[0]));
        case IG_VIEW_INFO:
            return (int)(sizeof(kInfoRows) / sizeof(kInfoRows[0]));
        default:
            return IG_TOP_COUNT;
    }
}

// Texture-cache menu order (mirrors kTexCacheCycle in main.cpp): VERY FAST+ is
// preset value 6 and NORMAL+ is 7, but both sit between the legacy modes in
// the UI. Values 4/5 are debug-only EXTRA modes and are not offered here.
//
// Caveat: VFAST PLUS' extra 4 MB texture arena is carved at boot only when the
// game preset already selected it (dc/mem/_vmem.cpp). If it was not, gxRend's
// s_plus_arena_ok falls back to plain VERY FAST - a graceful quality loss, not
// corruption. Every other mode in this list is fully live.
static const int kTexCacheOrder[] = { 0, 6, 1, 2, 7, 3 };
#define TEX_CACHE_ORDER_N ((int)(sizeof(kTexCacheOrder) / sizeof(kTexCacheOrder[0])))

// GDROM DELAY menu order, matching the boot menu's 0/1800/3600/7200/14400 cycle.
static const int kGdromDelayOrder[] = { 0, 1800, 3600, 7200, 14400 };
#define GDROM_DELAY_ORDER_N ((int)(sizeof(kGdromDelayOrder) / sizeof(kGdromDelayOrder[0])))

static const char *tex_cache_label(int value)
{
    switch (value)
    {
        case 0:  return "VERY FAST";
        case 6:  return "VFAST PLUS";
        case 1:  return "FAST";
        case 2:  return "NORMAL";
        case 7:  return "NORMAL PLUS";
        case 3:  return "QUALITY";
        default: return "EXTRA";
    }
}

// Index of `value` in a small ordered value list (0 if absent).
static int order_index(const int *order, int n, int value)
{
    for (int i = 0; i < n; i++)
        if (order[i] == value)
            return i;
    return 0;
}

static const char *option_label(const InGameOptionRow *row)
{
    switch (row->count)
    {
        case -4: // submenu marker
            return ">";

        case -5: // action row (CONFIG): no value
            return "";

        case -6: // read-only INFO/STATUS row
        {
            // One static buffer: the renderer asks for one row at a time.
            static char info[32];
            const char *label = row->label;

            if (strcmp(label, "FPS") == 0)
            {
                snprintf(info, sizeof(info), "%.1f", get_spg_fps());
                return info;
            }
            if (strcmp(label, "SPEED") == 0)
            {
                snprintf(info, sizeof(info), "%.1f%%", get_spg_speed());
                return info;
            }
            if (strcmp(label, "TEXTURE CACHE") == 0)
            {
                snprintf(info, sizeof(info), "%s %d%%",
                         tex_cache_label(g_texture_cache_preset),
                         get_texc_cached_pct());
                return info;
            }
            if (strcmp(label, "JIT HIT RATE") == 0)
            {
                snprintf(info, sizeof(info), "%d%%", get_jit_hit_pct());
                return info;
            }
            if (strcmp(label, "AUDIO RING") == 0)
            {
                return kBufNames[order_index(kBufOrder, BUF_ORDER_N,
                                             wii_audio_get_buffers())];
            }
            return "";
        }

        case -7: // GDROM DELAY: numeric KB/s
        {
            static char gdrom[16];
            const int v = *row->value;
            if (v <= 0)
                return "OFF";
            snprintf(gdrom, sizeof(gdrom), "%d KB/S", v);
            return gdrom;
        }

        case -8: // SH4 CLOCK: numeric MHz
        {
            static char clock[16];
            const int v = *row->value;
            if (v >= 200)
                return "200MHZ";
            snprintf(clock, sizeof(clock), "%dMHZ", v);
            return clock;
        }

        case -3: // ARM7 BATCH: value is the batch size
            return kBatchNames[order_index(kBatchOrder, BATCH_ORDER_N, *row->value)];

        case -2: // AUDIO BUFFERS: read straight from the live ring depth
            return kBufNames[order_index(kBufOrder, BUF_ORDER_N,
                                         wii_audio_get_buffers())];

        case -1: // CANVAS WIDTH: forced 240p width, or the legacy 640 fallback
        {
            // One row only, so a single static buffer is safe. Size leaves room
            // for a full 32-bit %d so -Wformat-truncation is satisfied even
            // though the value is always 320..1280 here.
            static char canvas[16];
            const int v = *row->value;
            if (v <= 0)
                return "OFF (640)";
            snprintf(canvas, sizeof(canvas), "%d", v);
            return canvas;
        }

        case 0: // texture cache: its menu order is not 0..N-1
            return tex_cache_label(*row->value);

        default:
            break;
    }

    const int v = *row->value;
    if (v < 0 || v >= row->count)
        return "ODD";
    return row->names[v];
}

static void adjust_option(const InGameOptionRow *row, int dir)
{
    switch (row->count)
    {
        case -4: // submenu rows are entered with A, never cycled
            return;

        case -5: // action rows fire on A, never cycle
        case -6: // read-only INFO/STATUS rows
            return;

        case -7: // GDROM DELAY: numeric cycle 0/1800/3600/7200/14400
        {
            int index = order_index(kGdromDelayOrder, GDROM_DELAY_ORDER_N,
                                    *row->value);
            index = (index + dir + GDROM_DELAY_ORDER_N) % GDROM_DELAY_ORDER_N;
            *row->value = kGdromDelayOrder[index];
            return;
        }

        case -8: // SH4 CLOCK: 150..200 MHz in steps of 5, wrapping at the ends
        {
            int v = *row->value;
            if (v < 150) v = 150;
            if (v > 200) v = 200;
            if (dir < 0)
                v = (v <= 150) ? 200 : v - 5;
            else
                v = (v >= 200) ? 150 : v + 5;
            *row->value = v;
            return;
        }

        case -3:
        {
            int index = order_index(kBatchOrder, BATCH_ORDER_N, *row->value);
            index = (index + dir + BATCH_ORDER_N) % BATCH_ORDER_N;
            *row->value = kBatchOrder[index];
            return;
        }

        case -2:
        {
            int index = order_index(kBufOrder, BUF_ORDER_N,
                                    wii_audio_get_buffers());
            index = (index + dir + BUF_ORDER_N) % BUF_ORDER_N;
            wii_audio_set_buffers(kBufOrder[index]);
            return;
        }

        case -1:
        {
            // CANVAS WIDTH: mirror the boot menu's asymmetric cycle. OFF sits
            // between the ends, so it is not a plain modulo: stepping down
            // from OFF lands on 1280, stepping up lands on 320.
            int v = *row->value;
            if (dir < 0)
            {
                if (v <= 0)        v = 1280;
                else if (v <= 320) v = 0;
                else               v -= 16;
            }
            else
            {
                if (v <= 0)         v = 320;
                else if (v >= 1280) v = 0;
                else                v += 16;
            }
            *row->value = v;
            return;
        }

        case 0:
        {
            int index = 0;
            for (int k = 0; k < TEX_CACHE_ORDER_N; k++)
                if (kTexCacheOrder[k] == *row->value) { index = k; break; }

            index = (index + dir + TEX_CACHE_ORDER_N) % TEX_CACHE_ORDER_N;
            *row->value = kTexCacheOrder[index];
            return;
        }

        default:
            break;
    }

    int v = *row->value + dir;
    if (v < 0)             v = row->count - 1;
    else if (v >= row->count) v = 0;
    *row->value = v;
}

// CONFIG page: rows are actions, not values. Called once on an A press, and
// the outcome is echoed in the panel title so it is visible on real hardware
// (the file path and any filesystem error only go to /ndclog.txt).
static char s_config_status[16] = "";

static void run_config_action(int row)
{
    int ok = -1;

    switch (row)
    {
        case 0: ok = wii_custom_config_save();   break;
        case 1: ok = wii_custom_config_load();   break;
        case 2: ok = wii_custom_config_delete(); break;
        default: return;
    }

    if (row == 0)
        snprintf(s_config_status, sizeof(s_config_status),
                 ok == 0 ? "CONFIG SAVED" : "SAVE FAILED");
    else if (row == 1)
        snprintf(s_config_status, sizeof(s_config_status),
                 ok == 0 ? "CONFIG LOADED" : "NO CUSTOM FILE");
    else
        snprintf(s_config_status, sizeof(s_config_status),
                 ok == 0 ? "CUSTOM DELETED" : "NO CUSTOM FILE");
}

// ── State ───────────────────────────────────────────────────────────────────
static bool s_open = false;
static bool s_open_combo_latched = false;
static bool s_skip_edges = false;

// Set when the menu closes on an A/B press. Input stays suppressed until that
// press is released, otherwise the same button would be handed to the game on
// the very next Maple poll (A is often jump/attack, B often cancel/boost).
static bool s_release_holdoff = false;

static int s_view = IG_VIEW_TOP;
static int s_sel  = IG_TOP_CONTINUE;

// Submenu return stack: entering a submenu pushes the current (view, sel), so
// B always returns exactly where it came from. This is what lets AUDIO > AICA
// back out to AUDIO (and not straight to the top level).
#define IG_STACK_MAX 4
static int s_stack_view[IG_STACK_MAX];
static int s_stack_sel[IG_STACK_MAX];
static int s_stack_top = 0;

static bool s_prev_up = false;
static bool s_prev_down = false;
static bool s_prev_left = false;
static bool s_prev_right = false;
static bool s_prev_confirm = false;
static bool s_prev_cancel = false;
// Classic Controller HOME and GameCube Z are open/close toggles, so each needs
// its own edge latch (separate from the open combo's hold-latch below).
static bool s_prev_home = false;
static bool s_prev_gc_z = false;

static void reset_edges(bool up, bool down, bool left, bool right,
                        bool confirm, bool cancel)
{
    s_prev_up = up;
    s_prev_down = down;
    s_prev_left = left;
    s_prev_right = right;
    s_prev_confirm = confirm;
    s_prev_cancel = cancel;
}

// On-screen keyboard: a key grid drawn over the game (wii/ drkPvr/gxRend.cpp) and
// moved with the D-pad. The text is typed into the game, as key presses of the
// Dreamcast keyboard, when OK is chosen and the overlay closes. Only offered for
// CONTROLLER = KEYBOARD, the only type that has keys to press.
static OskState s_osk;
static bool     s_osk_active = false;

static void reset_to_top(void)
{
    s_view = IG_VIEW_TOP;
    s_sel = IG_TOP_CONTINUE;
    s_stack_top = 0;
}

static void open_menu(void)
{
    s_open = true;
    reset_to_top();
    s_open_combo_latched = true;
    s_skip_edges = true;     // buttons already held must be released first
}

static void close_menu(void)
{
    s_open = false;
    s_osk_active = false;
    reset_to_top();
    s_release_holdoff = true;
}

// ── Dreamcast soft-reset combo injection ────────────────────────────────────
// "RETURN TO TITLE" / "EXIT TO BIOS" synthesise the real pad combination
// A+B+X+Y+Start on player 1 rather than calling a host reset. The combo is
// driven from MapleConfigMap::GetInput() (dc/maple/maple_cfg.cpp), which calls
// InGameMenu_GetInjectedKcode() once per main-controller poll and applies the
// returned active-low mask on top of the neutral/real pad. Timing is measured
// in controller polls, not host frames, so it follows exactly the rate at which
// the game samples the pad.
//
// One "press" is HOLD polls with the buttons down followed by GAP polls with
// everything released, so two presses are separated by a real release. The
// release gap is also forced (all buttons up), which keeps a held real button
// from bleeding into the combo. Roughly 0.25 s each way at 60 samples/s.
#define SR_HOLD_POLLS 16
#define SR_GAP_POLLS  12

static int s_sr_presses = 0;  // presses still to emit (0 = idle)
static int s_sr_elapsed = 0;  // polls elapsed in the current hold+gap cycle

void InGameMenu_RequestSoftReset(int presses)
{
    if (presses < 1)
        presses = 1;

    s_sr_presses = presses;
    s_sr_elapsed = 0;
}

int InGameMenu_GetInjectedKcode(int port, u16 *kc)
{
    if (port != 0 || s_sr_presses <= 0 || kc == NULL)
        return 0;

    // HOLD polls pressed, GAP polls released; the whole cycle is one press.
    const bool pressed = (s_sr_elapsed < SR_HOLD_POLLS);

    if (pressed)
        *kc = (u16)~(key_CONT_A | key_CONT_B | key_CONT_X | key_CONT_Y | key_CONT_START);
    else
        *kc = 0xFFFF; // all released between the two presses

    if (++s_sr_elapsed >= SR_HOLD_POLLS + SR_GAP_POLLS)
    {
        s_sr_elapsed = 0;
        s_sr_presses--;
    }

    return 1;
}


// Enter a submenu from the current one, remembering where to return on B.
static void enter_view(int view)
{
    if (s_stack_top < IG_STACK_MAX)
    {
        s_stack_view[s_stack_top] = s_view;
        s_stack_sel[s_stack_top]  = s_sel;
        s_stack_top++;
    }
    s_view = view;
    s_sel  = 0;
    if (view == IG_VIEW_CONFIG)
        s_config_status[0] = '\0';   // no stale "SAVED" from the previous visit
}

// Back out of the current submenu (or close the overlay at the top level).
static void leave_view(void)
{
    if (s_stack_top > 0)
    {
        s_stack_top--;
        s_view = s_stack_view[s_stack_top];
        s_sel  = s_stack_sel[s_stack_top];
    }
    else
    {
        close_menu();
    }
}

void InGameMenu_RequestOpen(void)
{
    if (!s_open && !s_open_combo_latched && !s_release_holdoff)
        open_menu();
}

void InGameMenu_Update(u32 wiiHeld, u32 gcHeld, u32 classicHeld)
{
    const bool open_combo =
        ((wiiHeld & WPAD_BUTTON_MINUS) && (wiiHeld & WPAD_BUTTON_PLUS)) ||
        ((classicHeld & WPAD_CLASSIC_BUTTON_MINUS) && (classicHeld & WPAD_CLASSIC_BUTTON_PLUS)) ||
        (classicHeld & WPAD_CLASSIC_BUTTON_HOME) ||
        (gcHeld & PAD_TRIGGER_Z);

    // Classic Controller HOME: opens the overlay when it is closed and closes
    // it when it is open. The edge is tracked here because this runs once per
    // host poll with every pad merged into one word, so holding HOME cannot
    // flap the menu open and shut. (The opening press is also swallowed by
    // s_skip_edges below, the same as any other open combo.) WPAD_CLASSIC_
    // BUTTON_HOME is only set when a Classic Controller (or a pad mapped onto
    // the classic set, e.g. a Sixaxis PS button) is attached.
    const bool home_held = (classicHeld & WPAD_CLASSIC_BUTTON_HOME) != 0;
    const bool home_edge = home_held && !s_prev_home;
    s_prev_home = home_held;

    // GameCube Z toggles the overlay the same way: opens when closed and closes
    // when open. L+R+Z is the direct exit combo and is checked earlier, in
    // CheckExitCombination(), so it never reaches this edge.
    const bool gc_z_held = (gcHeld & PAD_TRIGGER_Z) != 0;
    const bool gc_z_edge = gc_z_held && !s_prev_gc_z;
    s_prev_gc_z = gc_z_held;

    if (!open_combo)
        s_open_combo_latched = false;

    const bool up =
        (wiiHeld & WPAD_BUTTON_UP) ||
        (classicHeld & WPAD_CLASSIC_BUTTON_UP) ||
        (gcHeld & PAD_BUTTON_UP);

    const bool down =
        (wiiHeld & WPAD_BUTTON_DOWN) ||
        (classicHeld & WPAD_CLASSIC_BUTTON_DOWN) ||
        (gcHeld & PAD_BUTTON_DOWN);

    const bool left =
        (wiiHeld & WPAD_BUTTON_LEFT) ||
        (classicHeld & WPAD_CLASSIC_BUTTON_LEFT) ||
        (gcHeld & PAD_BUTTON_LEFT);

    const bool right =
        (wiiHeld & WPAD_BUTTON_RIGHT) ||
        (classicHeld & WPAD_CLASSIC_BUTTON_RIGHT) ||
        (gcHeld & PAD_BUTTON_RIGHT);

    const bool confirm =
        (wiiHeld & WPAD_BUTTON_A) ||
        (classicHeld & WPAD_CLASSIC_BUTTON_A) ||
        (gcHeld & PAD_BUTTON_A);

    const bool cancel =
        (wiiHeld & WPAD_BUTTON_B) ||
        (classicHeld & WPAD_CLASSIC_BUTTON_B) ||
        (gcHeld & PAD_BUTTON_B);

    if (!s_open)
    {
        // Keep the pad neutral until every menu button is let go after closing.
        if (s_release_holdoff)
        {
            if (!open_combo && !up && !down && !left && !right && !confirm && !cancel)
                s_release_holdoff = false;

            reset_edges(up, down, left, right, confirm, cancel);
            return;
        }

        if (open_combo && !s_open_combo_latched)
            open_menu();

        reset_edges(up, down, left, right, confirm, cancel);
        return;
    }

    // Opening from a held combo (or a backend's RequestOpen) must not let an
    // already-down A/D-Pad immediately activate something.
    if (s_skip_edges)
    {
        reset_edges(up, down, left, right, confirm, cancel);
        s_skip_edges = false;
        return;
    }

    // Classic Controller HOME / GameCube Z, second press: close the overlay.
    // The press that opened it was consumed by s_skip_edges above, so any edge
    // reaching here is a fresh press rather than the tail of the opening one.
    if (home_edge || gc_z_edge)
    {
        close_menu();
        reset_edges(up, down, left, right, confirm, cancel);
        return;
    }

    // The on-screen keyboard has the pad: D-pad moves, A presses the key, B is
    // backspace (CANCEL on the keyboard leaves it, as does HOME / Z above).
    if (s_osk_active)
    {
        if (up    && !s_prev_up)      osk_move(&s_osk, 0, -1);
        if (down  && !s_prev_down)    osk_move(&s_osk, 0, +1);
        if (left  && !s_prev_left)    osk_move(&s_osk, -1, 0);
        if (right && !s_prev_right)   osk_move(&s_osk, +1, 0);
        if (confirm && !s_prev_confirm) osk_press(&s_osk);
        if (cancel  && !s_prev_cancel)  osk_backspace(&s_osk);

        if (s_osk.status == OSK_DONE)
        {
            OskTyper_PushText(s_osk.text);
            close_menu();                  // back to the game, which now gets the keys
        }
        else if (s_osk.status == OSK_CANCELLED)
        {
            s_osk_active = false;
        }
        reset_edges(up, down, left, right, confirm, cancel);
        return;
    }

    const int row_count = view_row_count(s_view);
    if (s_sel < 0) s_sel = 0;
    if (s_sel >= row_count) s_sel = row_count - 1;

    if (up && !s_prev_up)
        s_sel = (s_sel + row_count - 1) % row_count;

    if (down && !s_prev_down)
        s_sel = (s_sel + 1) % row_count;

    if (s_view != IG_VIEW_TOP)
    {
        const InGameOptionRow *row = &view_rows(s_view)[s_sel];

        if (left && !s_prev_left)
            adjust_option(row, -1);

        if (right && !s_prev_right)
            adjust_option(row, +1);
    }

    if (confirm && !s_prev_confirm)
    {
        if (s_view == IG_VIEW_TOP)
        {
            switch (s_sel)
            {
                case IG_TOP_CONTINUE:
                    close_menu();
                    break;

                case IG_TOP_GENERAL:
                    enter_view(IG_VIEW_GENERAL);
                    break;

                case IG_TOP_GRAPHICS:
                    enter_view(IG_VIEW_GRAPHICS);
                    break;

                case IG_TOP_DEPTH:
                    enter_view(IG_VIEW_DEPTH);
                    break;

                case IG_TOP_WIDTHSCALE:
                    enter_view(IG_VIEW_WIDTHSCALE);
                    break;

                case IG_TOP_AUDIO:
                    enter_view(IG_VIEW_AUDIO);
                    break;

                case IG_TOP_COREGPU:
                    enter_view(IG_VIEW_COREGPU);
                    break;

                case IG_TOP_DISC:
                    enter_view(IG_VIEW_DISC);
                    break;

                case IG_TOP_LOGS:
                    enter_view(IG_VIEW_LOGS);
                    break;

                case IG_TOP_HACKS:
                    enter_view(IG_VIEW_HACKS);
                    break;

                case IG_TOP_CPUTIMING:
                    enter_view(IG_VIEW_CPUTIMING);
                    break;

                case IG_TOP_CONFIG:
                    enter_view(IG_VIEW_CONFIG);
                    break;

                case IG_TOP_INFO:
                    enter_view(IG_VIEW_INFO);
                    break;

                case IG_TOP_KEYBOARD:
                    if (get_controller_type() == 3)
                    {
                        osk_init(&s_osk);
                        s_osk_active = true;
                    }
                    break;

                case IG_TOP_TITLE:
                    InGameMenu_RequestSoftReset(1);
                    close_menu();
                    break;

                case IG_TOP_BIOS:
                    InGameMenu_RequestSoftReset(2);
                    close_menu();
                    break;

                case IG_TOP_EXIT:
                default:
                    s_open = false;
                    reset_to_top();
                    WiiExitToLoader(); // never returns
                    break;
            }
        }
        else
        {
            const InGameOptionRow *row = &view_rows(s_view)[s_sel];

            if (row->count == -4) // "AICA >" row: open the nested submenu
                enter_view(IG_VIEW_AICA);
            else if (row->count == -5) // action row (CONFIG)
                run_config_action(s_sel);
            else if (row->count == -6) // read-only INFO/STATUS row: nothing to do
                ;
            else
                // A doubles as "cycle this value forward", so a player who never
                // reaches for Left/Right can still change the highlighted row.
                adjust_option(row, +1);
        }
    }
    else if (cancel && !s_prev_cancel)
    {
        if (s_view != IG_VIEW_TOP)
        {
            leave_view();
        }
        else
        {
            close_menu();
        }
    }

    reset_edges(up, down, left, right, confirm, cancel);
}

int InGameMenu_IsOpen(void)
{
    return s_open ? 1 : 0;
}

int InGameMenu_GetSelection(void)
{
    if (s_open && s_view == IG_VIEW_TOP && s_sel == IG_TOP_EXIT)
        return INGAME_MENU_EXIT;
    return INGAME_MENU_CONTINUE;
}

int InGameMenu_SuppressInput(void)
{
    return (s_open || s_release_holdoff) ? 1 : 0;
}

int InGameMenu_NeedsHostPoll(void)
{
    return (s_open || s_open_combo_latched || s_release_holdoff) ? 1 : 0;
}

// ── Renderer view ───────────────────────────────────────────────────────────
int InGameMenu_IsTopLevel(void)
{
    return (s_view == IG_VIEW_TOP) ? 1 : 0;
}

const char *InGameMenu_Title(void)
{
    switch (s_view)
    {
        case IG_VIEW_GENERAL:    return "GENERAL";
        case IG_VIEW_GRAPHICS:   return "GRAPHICS";
        case IG_VIEW_DEPTH:      return "DEPTH";
        case IG_VIEW_WIDTHSCALE: return "WIDTH/SCALE";
        case IG_VIEW_AUDIO:      return "AUDIO";
        case IG_VIEW_AICA:       return "AICA";
        case IG_VIEW_COREGPU:    return "CORE GPU";
        case IG_VIEW_DISC:       return "DISC/GD-ROM";
        case IG_VIEW_LOGS:       return "LOGS (DEBUG)";
        case IG_VIEW_HACKS:      return "HACKS";
        case IG_VIEW_CPUTIMING:  return "CPU TIMING";
        case IG_VIEW_CONFIG:     return s_config_status[0] ? s_config_status : "CONFIG";
        case IG_VIEW_INFO:       return "INFO/STATUS";
        default:                 return "GAME MENU (alpha 0.810)";
    }
}

int InGameMenu_OskActive(void)
{
    return (s_open && s_osk_active) ? 1 : 0;
}

// Text lines of the on-screen keyboard for the software renderer: title, the
// text being composed, the key rows, a hint. Returns the line's length, or -1
// past the last line.
int InGameMenu_OskLine(int index, char *out, int cap)
{
    if (!out || cap < 2)
        return -1;
    out[0] = '\0';
    const int rows = osk_row_count(&s_osk);

    if (index == 0)
        return snprintf(out, cap, "ON-SCREEN KEYBOARD");
    if (index == 1)
    {
        // the last 36 characters of the text, with a caret; line breaks shown as |
        char tail[40];
        int from = s_osk.len > 36 ? s_osk.len - 36 : 0, n = 0;
        for (int i = from; i < s_osk.len && n < 38; i++)
            tail[n++] = (s_osk.text[i] == '\n') ? '|' : s_osk.text[i];
        tail[n] = '\0';
        return snprintf(out, cap, "> %s_", tail);
    }
    if (index >= 2 && index < 2 + rows)
        return osk_render_row(&s_osk, index - 2, out, cap);
    if (index == 2 + rows)
        return snprintf(out, cap, "A: key  B: backspace  HOME: close");
    return -1;
}

int InGameMenu_GetRowCount(void)
{
    return view_row_count(s_view);
}

int InGameMenu_GetSelectedRow(void)
{
    return s_sel;
}

int InGameMenu_GetRowKind(int row)
{
    if (s_view == IG_VIEW_TOP)
    {
        if (row < 0 || row >= IG_TOP_COUNT)
            return INGAME_MENU_ROW_ACTION;
        return kTopKinds[row];
    }

    const int count = view_row_count(s_view);
    if (row < 0 || row >= count)
        return INGAME_MENU_ROW_ACTION;
    if (view_rows(s_view)[row].count == -4) // nested submenu (AICA)
        return INGAME_MENU_ROW_SUBMENU;
    if (view_rows(s_view)[row].count == -5) // action row (CONFIG)
        return INGAME_MENU_ROW_ACTION;
    if (view_rows(s_view)[row].count == -6) // read-only INFO/STATUS row
        return INGAME_MENU_ROW_INFO;
    return INGAME_MENU_ROW_OPTION;
}

const char *InGameMenu_GetRowLabel(int row)
{
    if (s_view == IG_VIEW_TOP)
    {
        if (row < 0 || row >= IG_TOP_COUNT)
            return "";
        if (row == IG_TOP_KEYBOARD && get_controller_type() != 3)
            return "ON-SCREEN KEYBOARD (N/A)";   // needs CONTROLLER = KEYBOARD
        return kTopLabels[row];
    }

    const int count = view_row_count(s_view);
    if (row < 0 || row >= count)
        return "";
    return view_rows(s_view)[row].label;
}

const char *InGameMenu_GetRowValue(int row)
{
    if (s_view == IG_VIEW_TOP)
    {
        const int kind = InGameMenu_GetRowKind(row);
        return (kind == INGAME_MENU_ROW_SUBMENU) ? ">" : "";
    }

    const int count = view_row_count(s_view);
    if (row < 0 || row >= count)
        return "";
    return option_label(&view_rows(s_view)[row]);
}

const char *InGameMenu_GetRowDescription(int row)
{
    if (s_view == IG_VIEW_TOP)
        return "";

    const int count = view_row_count(s_view);
    if (row < 0 || row >= count)
        return "";

    const char *desc = view_rows(s_view)[row].desc;
    return desc ? desc : "";
}

const char *InGameMenu_GetMaxDescription(void)
{
    if (s_view == IG_VIEW_TOP)
        return "";

    const InGameOptionRow *rows = view_rows(s_view);
    const int count = view_row_count(s_view);
    const char *best = "";
    int best_len = 0;

    for (int i = 0; i < count; i++)
    {
        const char *desc = rows[i].desc;
        if (desc == NULL || desc[0] == '\0')
            continue;

        int len = 0;
        while (desc[len] != '\0')
            len++;

        if (len > best_len)
        {
            best = desc;
            best_len = len;
        }
    }

    return best;
}
