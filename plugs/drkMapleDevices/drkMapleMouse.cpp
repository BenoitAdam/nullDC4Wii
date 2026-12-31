// drkMapleMouse.cpp
// Dreamcast mouse emulation from a USB mouse plugged into the Wii.
//
// Select CONTROLLER = MOUSE in the CONTROLS menu. libogc's own mouse driver
// (ogc/usbmouse.h) runs the USB side: it finds a mouse by itself, also one
// plugged in later, and queues its events. Each time the game polls the mouse,
// the queue is drained here into mouse_core.h's accumulator and handed over as
// the movement since the last poll.
//
// The mouse belongs to player 1 (libogc drives one USB mouse). The Wiimote -
// and + combo still opens the in-game overlay, as in the other controller types.
//
// nullDC.cfg, [nullDC] Mouse.Sensitivity = percent, default 100 (1 mouse count
// = 1 Dreamcast count).

#include "plugins/plugin_header.h"
#include <string.h>
#include <stdio.h>
#include <wiiuse/wpad.h>
#include <ogc/usbmouse.h>
#include "dc/dc.h"
#include "config/config.h"
#include "wii/wii_ingame_menu.h" // overlay menu opened by the exit combo
#include "mouse_core.h"

extern "C" int get_player_count(void);

static MouseAcc s_acc;
static u8       s_usbButtons = 0;   // libogc button bits, as last reported
static u8       s_latch      = 0;   // buttons seen down since the last report
static int      s_percent    = 100;
static bool     s_started    = false;

// What the Maple mouse polls: buttons + movement since the previous poll.
extern "C" void GetMouseReport(int port, u8* buttons, int* x, int* y, int* wheel)
{
    if (port != 0)
    {
        *buttons = 0xFF;
        *x = *y = *wheel = 0;
        return;
    }
    // A click shorter than the game's poll interval would otherwise vanish:
    // anything that went down since the last report counts as held once.
    *buttons = mouse_buttons(s_usbButtons | s_latch);
    s_latch = s_usbButtons;
    mouse_acc_take(&s_acc, x, y, wheel);
}

// Wiimote - and + together open the in-game overlay (which has the way out).
static void PollOverlayCombo(u32 port)
{
    WPAD_ScanPads();
    u32 held = WPAD_ButtonsHeld(port);
    if ((held & WPAD_BUTTON_MINUS) && (held & WPAD_BUTTON_PLUS))
        InGameMenu_RequestOpen();
}

void UpdateMouseState(u32 port)
{
    if (port != 0 || port >= (u32)get_player_count())
        return;

    PollOverlayCombo(port);

    if (!s_started)
        return;

    // Drain everything queued since the last poll, also while the overlay is
    // open, so a movement made over the menu is not delivered to the game later.
    bool suppress = InGameMenu_SuppressInput() != 0;
    mouse_event ev;
    int guard = 0;
    while (guard++ < 256 && MOUSE_GetEvent(&ev) > 0)
    {
        s_usbButtons = ev.button & 7;
        if (!suppress)
        {
            s_latch |= s_usbButtons;
            mouse_acc_add(&s_acc, ev.rx, ev.ry, ev.rz, s_percent);
        }
    }

    if (suppress || !MOUSE_IsConnected())
    {
        // Overlay open or mouse pulled: nothing held, nothing moving.
        s_usbButtons = 0;
        s_latch = 0;
        if (suppress)
            mouse_acc_reset(&s_acc);
    }
}

void InitMouse(void)
{
    mouse_acc_reset(&s_acc);
    s_usbButtons = 0;
    s_latch = 0;

    s_percent = cfgLoadInt("nullDC", "Mouse.Sensitivity", 100);
    if (s_percent < 10)  s_percent = 10;
    if (s_percent > 400) s_percent = 400;

    // Not fatal when nothing is plugged in yet: libogc picks a mouse up when
    // it is plugged in later.
    s32 ret = MOUSE_Init();
    s_started = (ret >= 0);
    printf("[Mouse] MOUSE_Init -> %d, sensitivity %d%%\n", (int)ret, s_percent);
}

extern "C" void MouseShutdown(void)
{
    if (!s_started)
        return;
    MOUSE_Deinit();
    s_started = false;
}
