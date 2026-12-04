// wii_ingame_menu.h
// Small in-game overlay menu opened with the old exit combo.
//
// The combo no longer leaves the emulator immediately: it opens an overlay
// (drawn by the software XFB text renderer in drkPvr/gxRend.cpp) with
// CONTINUE / EXIT. A second press on EXIT is what finally calls
// WiiExitToLoader(), so the ordered shutdown path in wii_exit.cpp is unchanged.

#ifndef WII_INGAME_MENU_H
#define WII_INGAME_MENU_H

#include <gccore.h>
#include <wiiuse/wpad.h>

#ifdef __cplusplus
extern "C" {
#endif

#define INGAME_MENU_CONTINUE 0
#define INGAME_MENU_EXIT     1

// Polls the menu with the already-merged raw held-button masks. This is the
// only place menu navigation/open-combo edges are consumed. It must be called
// once per displayed frame, including when the game has stopped polling Maple
// (SPG.cpp drives it from the scanline counter).
void InGameMenu_Update(u32 wiiHeld, u32 gcHeld, u32 classicHeld);

// Fallback for controller backends that detect a (possibly user-remapped)
// exit combo themselves. Opens the menu if it is closed; idempotent while it
// is already open. The held combo is latched until released, so picking
// CONTINUE cannot instantly reopen the menu.
void InGameMenu_RequestOpen(void);

// True only while the panel is actually drawn. Used by the renderer.
int InGameMenu_IsOpen(void);
int InGameMenu_GetSelection(void); // INGAME_MENU_CONTINUE or INGAME_MENU_EXIT

// True while the pad must be held neutral: the menu is open, or it was just
// closed on an A/B press that has not been released yet. Used by the Maple
// input path so menu navigation can never leak into the game.
int InGameMenu_SuppressInput(void);

// True while the overlay is open, an opening combo is still latched, or a
// closing press is still held. SPG.cpp keeps calling ExitCombo_HostPoll() in
// that state so navigation/hold-off keeps working even when the guest has
// stopped polling Maple.
int InGameMenu_NeedsHostPoll(void);

#ifdef __cplusplus
}
#endif

#endif // WII_INGAME_MENU_H
