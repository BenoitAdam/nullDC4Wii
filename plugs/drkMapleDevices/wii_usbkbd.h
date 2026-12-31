// wii_usbkbd.h - USB keyboard for the Dreamcast keyboard device.
//
// A small thread runs libwiikeyboard's USBKeyboard_Scan() and keeps the
// current report (see usbkbd_core.h) up to date; the emulator reads it with
// UsbKbd_Snapshot() whenever the game polls the Maple keyboard. The keyboard
// can be plugged in or out at any time.
#ifndef WII_USBKBD_H
#define WII_USBKBD_H

#ifdef __cplusplus
extern "C" {
#endif

// Brings up the USB keyboard stack and starts the scan thread.
// Returns 0 on success (also when already running), <0 on failure.
int  UsbKbd_Init(void);

// Stops the thread and closes the device. Safe to call when never started.
void UsbKbd_Shutdown(void);

// 1 while a keyboard is attached and answering.
int  UsbKbd_Connected(void);

// Copies the current report: DC modifier bitmask and six key slots in press
// order (0 = empty). Everything reads as released while no keyboard is there.
void UsbKbd_Snapshot(unsigned char* modifiers, unsigned char keys[6]);

#ifdef __cplusplus
}
#endif

#endif // WII_USBKBD_H
