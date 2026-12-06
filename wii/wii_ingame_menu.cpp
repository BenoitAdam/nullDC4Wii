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

// Presets owned by wii/main.cpp. These have external C++ linkage there (the
// boot options menu cycles them directly), so the overlay can write them too.
extern int g_show_fps_overlay;
extern int g_frameskip_preset;
extern int g_speed_limiter_preset;
extern int g_ratio_preset;
extern int g_texture_cache_preset;

extern int g_fog_preset;
extern int g_vertex_color_preset;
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

extern int g_x_scaler_preset;
extern int g_y_scaler_preset;
extern int g_h_scaler_preset;
extern int g_canvas_width_preset;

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
static const char *const kFixedDepth[]  = { "DYNAMIC", "WIDE", "TIGHT" };
static const char *const kDepthClip[]   = { "LEGACY", "MARGIN", "NOCLIP" };
static const char *const kHudPass[]     = { "OFF", "OVERLAY", "PROTECT" };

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
struct InGameOptionRow
{
    const char *label;
    int        *value;
    int         count;
    const char *const *names;
};

// ── Submenu contents ────────────────────────────────────────────────────────
// Page 1 (GENERAL) tier-1 performance/visibility switches.
static const InGameOptionRow kGeneralRows[] =
{
    { "SHOW FPS",      &g_show_fps_overlay,      2, kOffOn },
    { "FRAMESKIP",     &g_frameskip_preset,      5, kFrameskip },
    { "SPEED LIMIT",   &g_speed_limiter_preset,  2, kOffOn },
    { "RATIO",         &g_ratio_preset,          3, kRatio },
    { "TEXTURE CACHE", &g_texture_cache_preset,  0, NULL },
};

// Page 2 (GRAPHICS) tier-2 visual fixes.
static const InGameOptionRow kGraphicsRows[] =
{
    { "BLEND MODE",     &g_blend_mode_preset,        2, kOffOn },
    { "PUNCH THROUGH",  &g_punch_through_preset,     2, kOffOn },
    { "TRANS SORT",     &g_trans_sort_preset,        2, kOffOn },
    { "RENDER TO TEX",  &g_render_to_texture_preset, 4, kRenderToTex },
    { "SPLIT SCREEN",   &g_split_screen_preset,      4, kSplitScreen },
    { "VERTEX COLOR",   &g_vertex_color_preset,      2, kOffOn },
    { "SPRITE COLOR",   &g_sprite_color_preset,      2, kOffOn },
    { "FOG",            &g_fog_preset,               2, kOffOn },
};

// Page 3 (DEPTH) tier-2 visual fixes. AUTOSORT is deliberately absent: its
// MEM2 buffers are only allocated at InitRenderer() when it was already on at
// boot, so enabling it from here would silently do nothing.
static const InGameOptionRow kDepthRows[] =
{
    { "LEGACY DEPTH",  &g_legacy_depth_preset,  2, kOffOn },
    { "DEPTH CLIP",    &g_depth_clip_preset,    3, kDepthClip },
    { "FIXED DEPTH",   &g_fixed_depth_preset,   3, kFixedDepth },
    { "FAR CLAMP",     &g_far_clamp_preset,     2, kOffOn },
    { "HUD PASS",      &g_hud_pass_preset,      3, kHudPass },
};

// Page 4 (WIDTH/SCALE) framing controls. All are re-read while the video mode
// is calculated (X_SCALER on the next SPG sync, the others per frame), so they
// are live. CANVAS WIDTH is numeric: 0 = OFF (legacy 640), else 320..1280 in
// steps of 16, matching the boot menu's cycle exactly.
static const InGameOptionRow kWidthScaleRows[] =
{
    { "X SCALER",     &g_x_scaler_preset,     2, kOffOn },
    { "Y SCALER",     &g_y_scaler_preset,     2, kOffOn },
    { "H SCALER",     &g_h_scaler_preset,     2, kOffOn },
    { "CANVAS WIDTH", &g_canvas_width_preset, -1, NULL },
};

// Page 5 (AUDIO) live-safe audio switches. AUDIO BUFFERS is the one row that
// writes settings.emulator.AudioBuffers directly rather than a g_*_preset: the
// preset is copied into settings only by LoadSettings() at boot, so writing it
// here would do nothing. The ring depth itself is read live per block.
// ARM7 BATCH stores the batch size (1/2/4/8/16), hence its own order array.
// The AICA row is a submenu marker (count -4), handled before the option rows.
static const InGameOptionRow kAudioRows[] =
{
    { "AUDIO DRC",      &g_audio_drc_preset,      4, kDrc },
    { "AUDIO BUFFERS",  NULL,                    -2, NULL },
    { "SOUND CLOCK",    &g_sound_clock_preset,    2, kSoundClock },
    { "CD CLOCK",       &g_cdda_clock_preset,     2, kCddaClock },
    { "CD MUSIC",       &g_cdda_preset,           2, kOffOn },
    { "ARM7 SPEED",     &g_arm7_speed_preset,     3, kArm7Speed },
    { "ARM7 BATCH",     &g_arm7_batch_preset,    -3, NULL },
    { "ARM7 STR ALIGN", &g_arm7_str_align_preset, 2, kOffOn },
    { "AICA",           NULL,                    -4, NULL },
    { "ADPCM LOOP",     &g_adpcm_loop_preset,     2, kOffOn },
    { "AUDIO STATS",    &g_audio_stats_preset,    2, kOffOn },
};

// AUDIO > AICA: the AICA mixer / DMA switches, all re-read per sample.
static const InGameOptionRow kAicaRows[] =
{
    { "AICA CA CLAMP", &g_aica_ca_clamp_preset, 2, kOffOn },
    { "AICA DMA READ", &g_aica_dma_read_preset, 2, kOffOn },
    { "AICA FAST",     &g_aica_fast_preset,     2, kOffOn },
    { "AICA RACE",     &g_aica_race_preset,     2, kOffOn },
    { "AICA REL CULL", &g_aica_rel_cull_preset, 4, kRelCull },
};

// ── View / top-level model ──────────────────────────────────────────────────
#define IG_VIEW_TOP        0
#define IG_VIEW_GENERAL    1
#define IG_VIEW_GRAPHICS   2
#define IG_VIEW_DEPTH      3
#define IG_VIEW_WIDTHSCALE 4
#define IG_VIEW_AUDIO      5
#define IG_VIEW_AICA       6

#define IG_TOP_CONTINUE   0
#define IG_TOP_GENERAL    1
#define IG_TOP_GRAPHICS   2
#define IG_TOP_DEPTH      3
#define IG_TOP_WIDTHSCALE 4
#define IG_TOP_AUDIO      5
#define IG_TOP_EXIT       6
#define IG_TOP_COUNT      7

static const char *const kTopLabels[IG_TOP_COUNT] =
{
    "CONTINUE", "GENERAL", "GRAPHICS", "DEPTH", "WIDTH/SCALE", "AUDIO", "EXIT"
};
static const int kTopKinds[IG_TOP_COUNT] =
{
    INGAME_MENU_ROW_ACTION,  INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_SUBMENU,
    INGAME_MENU_ROW_SUBMENU, INGAME_MENU_ROW_SUBMENU,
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
    reset_to_top();
    s_release_holdoff = true;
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
        ((gcHeld & PAD_TRIGGER_L) && (gcHeld & PAD_TRIGGER_R) && (gcHeld & PAD_TRIGGER_Z));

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
        default:                 return "GAME MENU";
    }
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
    return INGAME_MENU_ROW_OPTION;
}

const char *InGameMenu_GetRowLabel(int row)
{
    if (s_view == IG_VIEW_TOP)
    {
        if (row < 0 || row >= IG_TOP_COUNT)
            return "";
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
