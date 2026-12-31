// mouse_core.h - what the Dreamcast mouse reports, from USB mouse events.
//
// Pure logic, no libogc. Follows Flycast's maple_mouse / Mouse::setButton
// (core/hw/maple/maple_devs.cpp, core/input/mouse.cpp):
//   - buttons are one active-low byte, all released = 0xFF: bit 1 = right,
//     bit 2 = left, bit 3 = middle (the "S" wheel button)
//   - each axis is a 10 bit value centred on 0x200 (0x000..0x3FF), and the
//     movement since the game's last poll goes into it, then starts again at 0
//   - X and Y grow to the right and down, like USB; the wheel is passed as the
//     USB mouse reports it
//
// Host-testable: tests/mouse_core_test.cpp.
#ifndef MOUSE_CORE_H
#define MOUSE_CORE_H

#include <stdint.h>

// libogc's mouse_event.button bits
#define MOUSE_USB_LEFT    (1 << 0)
#define MOUSE_USB_RIGHT   (1 << 1)
#define MOUSE_USB_MIDDLE  (1 << 2)

struct MouseAcc
{
    int32_t x, y, wheel;      // movement since the last take, already scaled
    int32_t rem_x, rem_y;     // the part of a scaled move not yet worth a count
};

static inline void mouse_acc_reset(MouseAcc* a)
{
    a->x = a->y = a->wheel = 0;
    a->rem_x = a->rem_y = 0;
}

// Adds one USB event. percent scales X and Y (100 = 1:1); what the scaling
// rounds away is carried over, so a slow, small movement is not lost at 50%.
static inline void mouse_acc_add(MouseAcc* a, int dx, int dy, int dz, int percent)
{
    int32_t tx = a->rem_x + dx * percent;
    int32_t ty = a->rem_y + dy * percent;
    a->x += tx / 100;  a->rem_x = tx % 100;
    a->y += ty / 100;  a->rem_y = ty % 100;
    a->wheel += dz;
}

// Hands over what has built up and starts again.
static inline void mouse_acc_take(MouseAcc* a, int* x, int* y, int* wheel)
{
    *x = a->x;  *y = a->y;  *wheel = a->wheel;
    a->x = a->y = a->wheel = 0;
}

// One axis as the Maple mouse reports it: 0x200 + movement, kept inside 10 bits.
static inline uint16_t mouse_axis(int delta)
{
    int v = delta + 0x200;
    if (v < 0)     v = 0;
    if (v > 0x3FF) v = 0x3FF;
    return (uint16_t)v;
}

// USB button bits -> the Maple active-low byte.
static inline uint8_t mouse_buttons(uint8_t usb)
{
    uint8_t b = 0xFF;
    if (usb & MOUSE_USB_RIGHT)  b &= (uint8_t)~(1 << 1);
    if (usb & MOUSE_USB_LEFT)   b &= (uint8_t)~(1 << 2);
    if (usb & MOUSE_USB_MIDDLE) b &= (uint8_t)~(1 << 3);
    return b;
}

#endif // MOUSE_CORE_H
