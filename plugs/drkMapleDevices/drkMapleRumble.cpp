// drkMapleRumble.cpp
// Jump Pack (Puru Puru) rumble for the pads connected to the Wii.
//
// maple_sega_purupuru (dc/maple/maple_devs.cpp) hands the game's vibration
// command to Rumble_Set(). rumble_core.h shapes it over time; Rumble_Tick(),
// called from maple_Update(), steps it every RUMBLE_STEP_MS and switches the
// motors of whatever is connected for that player: the Wiimote, the GameCube
// pad and the DualShock 3 (when SIXAXIS/DS3 support was enabled at boot). A
// motor command is only sent when its state changes, so the Bluetooth link is
// not flooded.
//
// Time is the Wii's own clock, not emulated time: a vibration lasts as long as
// the game asked for even when the game runs below full speed.

#include "plugins/plugin_header.h"
#include <gccore.h>
#include <ogc/lwp_watchdog.h>   // gettime, ticks_to_millisecs
#include <wiiuse/wpad.h>
#include "wii/wii_ingame_menu.h"
#include "rumble_core.h"

#define RUMBLE_PORTS    4
#define RUMBLE_STEP_MS  50      // 20 steps per second: gentle on the Bluetooth link, the motor smooths it

extern "C" void SS_SetRumble(int port, int on);   // drkMapleDevices.cpp

static RumbleFx s_fx[RUMBLE_PORTS];
static bool     s_motor[RUMBLE_PORTS];   // what was last sent to the pads
static u32      s_lastStep = 0;
static bool     s_any      = false;      // some effect running or motor on

static inline u32 now_ms(void)
{
    return (u32)ticks_to_millisecs(gettime());
}

static void drive_motor(int port, bool on)
{
    WPAD_Rumble(port, on ? 1 : 0);
    PAD_ControlMotor(port, on ? PAD_MOTOR_RUMBLE : PAD_MOTOR_STOP);
    SS_SetRumble(port, on ? 1 : 0);
    s_motor[port] = on;
}

// A vibration command from a Jump Pack on this player's port.
extern "C" void Rumble_Set(int port, float power, float inclination, unsigned int duration_ms)
{
    if (port < 0 || port >= RUMBLE_PORTS)
        return;
    rumble_start(&s_fx[port], power, inclination, duration_ms, now_ms());
    s_any = true;
}

// Called often (maple_Update); does its work every RUMBLE_STEP_MS.
extern "C" void Rumble_Tick(void)
{
    if (!s_any)
        return;

    u32 now = now_ms();
    if ((u32)(now - s_lastStep) < RUMBLE_STEP_MS)
        return;
    s_lastStep = now;

    // The in-game menu is open: the game is not being played, so no rumble.
    bool menu = InGameMenu_IsOpen() != 0;

    bool busy = false;
    for (int p = 0; p < RUMBLE_PORTS; p++)
    {
        if (menu)
            rumble_reset(&s_fx[p]);

        float level = rumble_level(&s_fx[p], now);
        bool  on    = s_fx[p].active ? (rumble_pwm(&s_fx[p], level) != 0) : false;

        if (on != s_motor[p])
            drive_motor(p, on);

        busy = busy || s_fx[p].active || s_motor[p];
    }
    s_any = busy;
}

// Every motor off (exit, reset).
extern "C" void Rumble_StopAll(void)
{
    for (int p = 0; p < RUMBLE_PORTS; p++)
    {
        rumble_reset(&s_fx[p]);
        if (s_motor[p])
            drive_motor(p, false);
    }
    s_any = false;
}
