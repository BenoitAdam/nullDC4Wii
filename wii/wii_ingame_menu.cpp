// wii/wii_ingame_menu.cpp
//
// State machine for the overlay menu that replaced the old "exit immediately"
// combo. It deliberately does not pause the emulator: it is an overlay in the
// same sense as the FPS/SPEED text, and the game keeps running behind it.
// Controller input is suppressed while the menu is open (MapleConfigMap::
// GetInput), so navigating the menu never leaks D-Pad/A/B presses into the
// game.

#include "wii/wii_ingame_menu.h"
#include "wii/wii_exit.h"

static bool s_open = false;
static bool s_exit_selected = false;
static bool s_open_combo_latched = false;
static bool s_skip_edges = false;

// Set when the menu closes on an A/B press. Input stays suppressed until that
// press is released, otherwise the same button would be handed to the game on
// the very next Maple poll (A is often jump/attack, B often cancel/boost).
static bool s_release_holdoff = false;

static bool s_prev_up = false;
static bool s_prev_down = false;
static bool s_prev_confirm = false;
static bool s_prev_cancel = false;

static void reset_edges(bool up, bool down, bool confirm, bool cancel)
{
    s_prev_up = up;
    s_prev_down = down;
    s_prev_confirm = confirm;
    s_prev_cancel = cancel;
}

static void open_menu(void)
{
    s_open = true;
    s_exit_selected = false; // always start on CONTINUE
    s_open_combo_latched = true;
    s_skip_edges = true;     // buttons already held must be released first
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
            if (!open_combo && !up && !down && !confirm && !cancel)
                s_release_holdoff = false;

            reset_edges(up, down, confirm, cancel);
            return;
        }

        if (open_combo && !s_open_combo_latched)
            open_menu();

        reset_edges(up, down, confirm, cancel);
        return;
    }

    // Opening from a held combo (or a backend's RequestOpen) must not let an
    // already-down A/D-Pad immediately activate something.
    if (s_skip_edges)
    {
        reset_edges(up, down, confirm, cancel);
        s_skip_edges = false;
        return;
    }

    if (up && !s_prev_up)
        s_exit_selected = false;

    if (down && !s_prev_down)
        s_exit_selected = true;

    if (confirm && !s_prev_confirm)
    {
        if (s_exit_selected)
        {
            s_open = false;
            s_exit_selected = false;
            WiiExitToLoader(); // never returns
        }

        s_open = false;
        s_exit_selected = false;
        s_release_holdoff = true;
    }
    else if (cancel && !s_prev_cancel)
    {
        s_open = false;
        s_exit_selected = false;
        s_release_holdoff = true;
    }

    reset_edges(up, down, confirm, cancel);
}

int InGameMenu_IsOpen(void)
{
    return s_open ? 1 : 0;
}

int InGameMenu_GetSelection(void)
{
    return s_exit_selected ? INGAME_MENU_EXIT : INGAME_MENU_CONTINUE;
}

int InGameMenu_SuppressInput(void)
{
    return (s_open || s_release_holdoff) ? 1 : 0;
}

int InGameMenu_NeedsHostPoll(void)
{
    return (s_open || s_open_combo_latched || s_release_holdoff) ? 1 : 0;
}
