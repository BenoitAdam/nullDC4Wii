// usbkbd_core.h - key tracking for the Dreamcast keyboard.
//
// Pure logic, no libogc: it turns a stream of USB HID key down / key up events
// into the report a Dreamcast keyboard sends over the Maple bus (one modifier
// byte plus up to six keys, in the order they were pressed). The Dreamcast
// keyboard uses USB HID usage codes, so no translation table is needed.
//
// The rules follow Flycast's keyboard (core/input/keyboard_device.h):
//   - usage codes 0xE0..0xE7 are the modifiers; bit N of the modifier byte is
//     usage 0xE0+N (L-Ctrl 01, L-Shift 02, L-Alt 04, L-GUI 08, R-Ctrl 10,
//     R-Shift 20, R-Alt 40, R-GUI/S2 80)
//   - any other usage below 0xE0 is a normal key and takes the next free slot
//   - a seventh key is ignored until a slot frees up
//   - releasing a key closes the gap, so the slots stay in press order
//
// Host-testable: tests/usbkbd_core_test.cpp.
#ifndef USBKBD_CORE_H
#define USBKBD_CORE_H

#include <stdint.h>
#include <string.h>

#define USBKBD_SLOTS 6

struct UsbKbdState
{
    uint8_t modifiers;            // DC modifier bitmask
    uint8_t keys[USBKBD_SLOTS];   // usage codes in press order, 0 = empty
    uint8_t used;                 // how many of keys[] are filled
};

static inline void usbkbd_reset(UsbKbdState* s)
{
    memset(s, 0, sizeof(*s));
}

// One key event. code is a USB HID usage code, pressed is 1 for down, 0 for up.
static inline void usbkbd_event(UsbKbdState* s, uint8_t code, int pressed)
{
    if (code >= 0xE0 && code <= 0xE7)
    {
        uint8_t bit = (uint8_t)(1u << (code - 0xE0));
        if (pressed)
            s->modifiers |= bit;
        else
            s->modifiers &= (uint8_t)~bit;
        return;
    }

    // 0x00..0x03 are "no event" / error roll-over codes, not keys.
    if (code < 0x04 || code >= 0xE0)
        return;

    if (pressed)
    {
        if (s->used >= USBKBD_SLOTS)
            return;
        for (uint8_t i = 0; i < s->used; i++)
            if (s->keys[i] == code)
                return;
        s->keys[s->used++] = code;
    }
    else
    {
        for (uint8_t i = 0; i < s->used; i++)
        {
            if (s->keys[i] != code)
                continue;
            for (uint8_t j = i; j + 1 < USBKBD_SLOTS; j++)
                s->keys[j] = s->keys[j + 1];
            s->keys[USBKBD_SLOTS - 1] = 0;
            s->used--;
            break;
        }
    }
}

#endif // USBKBD_CORE_H
