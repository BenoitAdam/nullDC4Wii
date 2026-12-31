// wii_ingame_menu.h
// In-game overlay menu opened with the old exit combo.
//
// The combo no longer leaves the emulator immediately: it opens an overlay
// (drawn by the software XFB text renderer in drkPvr/gxRend.cpp) with a
// CONTINUE / submenu / EXIT list. A second press on EXIT is what finally calls
// WiiExitToLoader(), so the ordered shutdown path in wii_exit.cpp is unchanged.
//
// The submenus hold a small, curated set of renderer and audio presets that are
// safe to change while the game is running (gxRend.cpp re-reads them every
// frame, or every texture bind; the AICA/ARM7 presets are re-read per sample or
// per slice). They are the same g_*_preset globals the boot options menu writes,
// so a change is picked up on the next frame and is never persisted to the cfg.
// Two deliberate exceptions:
//   - AUDIO BUFFERS writes the live ring depth (settings.emulator.AudioBuffers)
//     through wii_audio.cpp accessors because the boot preset is only applied
//     once in LoadSettings().
//   - The CONFIG page's SAVE/LOAD/DELETE actions write and replay a separate
//     per-game "<disc image name>.cfg" (wii/main.cpp) holding only the
//     frame-live presets, so nothing boot-latched can be restored mid-game.

#ifndef WII_INGAME_MENU_H
#define WII_INGAME_MENU_H

#include <gccore.h>
#include <wiiuse/wpad.h>

#ifdef __cplusplus
extern "C" {
#endif

#define INGAME_MENU_CONTINUE 0
#define INGAME_MENU_EXIT     1

// Row classification for the renderer. An action row (CONTINUE / EXIT) has no
// value, a submenu row shows a ">" arrow, an option row shows its value.
#define INGAME_MENU_ROW_ACTION  0
#define INGAME_MENU_ROW_SUBMENU 1
#define INGAME_MENU_ROW_OPTION  2
#define INGAME_MENU_ROW_INFO    3 // read-only value row (INFO/STATUS page, logs)

// Polls the menu with the already-merged raw held-button masks. This is the
// only place menu navigation/open-combo edges are consumed. It must be called
// once per displayed frame, including when the game has stopped polling Maple
// (SPG.cpp drives it from the scanline counter).
//
// Up/Down moves the selection, Left/Right changes the highlighted value (in a
// submenu), A selects / cycles forward, B backs out of a submenu or closes.
void InGameMenu_Update(u32 wiiHeld, u32 gcHeld, u32 classicHeld);

// Fallback for controller backends that detect a (possibly user-remapped)
// exit combo themselves. Opens the menu if it is closed; idempotent while it
// is already open. The held combo is latched until released, so picking
// CONTINUE cannot instantly reopen the menu.
void InGameMenu_RequestOpen(void);

// SYSTEM page: synthesise the Dreamcast A+B+X+Y+Start pad combination on
// player 1 `presses` times (1 = soft reset to the game title, 2 = reset back to
// the BIOS). The combo is emitted from the Maple input path; see
// InGameMenu_GetInjectedKcode(). Safe to call with the overlay open.
void InGameMenu_RequestSoftReset(int presses);

// Called from MapleConfigMap::GetInput() once per main-controller poll. While a
// soft-reset combo is being emitted it writes the full active-low kcode mask to
// *kc and returns 1 (the caller must use it verbatim, overriding real input, so
// the release gap is a true release); returns 0 otherwise. Only port 0 (player
// 1) is driven.
int InGameMenu_GetInjectedKcode(int port, u16 *kc);

// True only while the panel is actually drawn. Used by the renderer.
int InGameMenu_IsOpen(void);
int InGameMenu_GetSelection(void); // legacy top-level CONTINUE/EXIT

// True while the pad must be held neutral: the menu is open, or it was just
// closed on an A/B press that has not been released yet. Used by the Maple
// input path so menu navigation can never leak into the game.
int InGameMenu_SuppressInput(void);

// True while the overlay is open, an opening combo is still latched, or a
// closing press is still held. SPG.cpp keeps calling ExitCombo_HostPoll() in
// that state so navigation/hold-off keeps working even when the guest has
// stopped polling Maple.
int InGameMenu_NeedsHostPoll(void);

// On-screen keyboard (opened from the top level for CONTROLLER = KEYBOARD). While
// it is active the renderer draws InGameMenu_OskLine(0..) instead of the rows.
int InGameMenu_OskActive(void);
int InGameMenu_OskLine(int index, char *out, int cap); // length, or -1 past the end

// Dynamic row view for the software XFB renderer. All strings are static and
// must not be freed. GetRowValue() returns "" for an action row and ">" for a
// submenu row; for an option row it returns the formatted value.
// GetRowDescription() returns a short explanation for the selected preset
// (copied from the main options menu), or "" when none applies.
int         InGameMenu_IsTopLevel(void);
const char *InGameMenu_Title(void);
int         InGameMenu_GetRowCount(void);
int         InGameMenu_GetSelectedRow(void);
int         InGameMenu_GetRowKind(int row);
const char *InGameMenu_GetRowLabel(int row);
const char *InGameMenu_GetRowValue(int row);
const char *InGameMenu_GetRowDescription(int row);
const char *InGameMenu_GetMaxDescription(void);

#ifdef __cplusplus
}
#endif

#endif // WII_INGAME_MENU_H
