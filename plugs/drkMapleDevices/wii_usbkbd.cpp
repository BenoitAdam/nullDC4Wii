// wii_usbkbd.cpp - USB keyboard through libwiikeyboard's USBKeyboard_* calls.
//
// USBKeyboard_Scan() blocks in IOS until the keyboard sends its next report,
// so it runs on its own thread; the emulator thread only copies a snapshot of
// the key state under a mutex. The thread also looks for a keyboard a few times
// a second, so plugging one in (or swapping it) while a game runs works.
#include <gccore.h>
#include <ogc/lwp.h>
#include <ogc/mutex.h>
#include <wiikeyboard/usbkeyboard.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>

#include "wii_usbkbd.h"
#include "usbkbd_core.h"

// The thread spends its life blocked in IOS and does almost no work per report,
// so it runs above the emulator's own thread: it can never be starved by a
// game that does not yield, and it never holds the emulator up for long.
#define KBD_THREAD_PRIO   100
#define KBD_THREAD_STACK  0x4000
#define KBD_SEARCH_STEPS  25      // 25 * 10 ms between looks for a keyboard

static mutex_t           s_lock   = LWP_MUTEX_NULL;
static lwp_t             s_thread = LWP_THREAD_NULL;
static volatile bool     s_run    = false;
static volatile bool     s_lost   = false;   // disconnect seen, thread releases keys
static bool              s_inited = false;
static UsbKbdState       s_state;

// Called from inside USBKeyboard_Scan(), on the scan thread.
static void kbd_event(USBKeyboard_event ev)
{
    // The disconnect event arrives from an IPC callback, where a mutex must
    // not be taken; the scan thread clears the keys on its next turn.
    if (ev.type == USBKEYBOARD_DISCONNECTED)
    {
        s_lost = true;
        return;
    }

    LWP_MutexLock(s_lock);
    usbkbd_event(&s_state, ev.keyCode, ev.type == USBKEYBOARD_PRESSED);
    LWP_MutexUnlock(s_lock);
}

static void* kbd_thread(void*)
{
    while (s_run)
    {
        if (s_lost)
        {
            s_lost = false;
            LWP_MutexLock(s_lock);
            usbkbd_reset(&s_state);   // a pulled keyboard must not leave keys held
            LWP_MutexUnlock(s_lock);
        }

        if (!USBKeyboard_IsConnected())
        {
            // Looking for a keyboard walks the USB device list through IOS, so
            // only do it a few times a second, in small steps so shutdown is
            // never kept waiting.
            if (USBKeyboard_Open(kbd_event) <= 0)
            {
                for (int t = 0; t < KBD_SEARCH_STEPS && s_run; t++)
                    usleep(10000);
                continue;
            }
            printf("[keyboard] USB keyboard connected\n");
        }

        if (USBKeyboard_Scan() < 0)
            usleep(10000);
        else
            usleep(400);
    }
    return NULL;
}

extern "C" int UsbKbd_Init(void)
{
    if (s_inited)
        return 0;

    s32 ret = USBKeyboard_Initialize();
    if (ret < 0)
    {
        printf("[keyboard] USBKeyboard_Initialize failed (%d)\n", (int)ret);
        return ret;
    }

    if (LWP_MutexInit(&s_lock, false) < 0)
    {
        USBKeyboard_Deinitialize();
        return -1;
    }

    usbkbd_reset(&s_state);
    s_lost = false;
    s_run  = true;

    ret = LWP_CreateThread(&s_thread, kbd_thread, NULL, NULL, KBD_THREAD_STACK, KBD_THREAD_PRIO);
    if (ret < 0)
    {
        s_run = false;
        LWP_MutexDestroy(s_lock);
        s_lock = LWP_MUTEX_NULL;
        USBKeyboard_Deinitialize();
        printf("[keyboard] could not start the scan thread (%d)\n", (int)ret);
        return ret;
    }

    s_inited = true;
    printf("[keyboard] scanning for a USB keyboard\n");
    return 0;
}

extern "C" void UsbKbd_Shutdown(void)
{
    if (!s_inited)
        return;

    s_run = false;
    // Scan() is blocked in IOS until the next report, so closing the device
    // first is what wakes the thread; joining first would hang until a key
    // was pressed.
    USBKeyboard_Close();
    if (s_thread != LWP_THREAD_NULL)
        LWP_JoinThread(s_thread, NULL);
    s_thread = LWP_THREAD_NULL;

    USBKeyboard_Deinitialize();
    LWP_MutexDestroy(s_lock);
    s_lock   = LWP_MUTEX_NULL;
    s_inited = false;
}

extern "C" int UsbKbd_Connected(void)
{
    return s_inited && USBKeyboard_IsConnected();
}

extern "C" void UsbKbd_Snapshot(unsigned char* modifiers, unsigned char keys[6])
{
    if (!s_inited)
    {
        *modifiers = 0;
        memset(keys, 0, USBKBD_SLOTS);
        return;
    }

    LWP_MutexLock(s_lock);
    *modifiers = s_state.modifiers;
    memcpy(keys, s_state.keys, USBKBD_SLOTS);
    LWP_MutexUnlock(s_lock);
}
