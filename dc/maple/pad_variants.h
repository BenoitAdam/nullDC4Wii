// pad_variants.h - what the Racing Controller and the ASCII arcade stick report.
//
// Both are Dreamcast pads that Flycast describes as variants of its standard
// controller (core/hw/maple/maple_devs.cpp: maple_racing_controller and
// maple_ascii_stick). They read the same input as the standard pad; only the
// device description and which bits and axes are filled differ:
//   Racing Controller  steering only: A3 is the wheel (0x80 at rest), A1/A2 the
//                      pedals; Left/Right are *derived* from the wheel passing
//                      0x40 / 0xBE; no C, D, X, Y, Z
//   ASCII stick        no analog axes at all; X Y Z A B C Start and the d-pad
//
// Pure functions, active-low like PlainJoystickState::kcode (0 = pressed).
// Host-testable: tests/pad_variants_test.cpp.
#ifndef PAD_VARIANTS_H
#define PAD_VARIANTS_H

#include <stdint.h>

#define PADV_DPAD_UP     (1u << 4)
#define PADV_DPAD_DOWN   (1u << 5)
#define PADV_DPAD_LEFT   (1u << 6)
#define PADV_DPAD_RIGHT  (1u << 7)

#define PADV_RACING_CAPS 0xfe000700u   // Ra La Da Ua A B Start, axes A1 A2 A3
#define PADV_ASCII_CAPS  0xff070000u   // X Y Z A B C Start U D L R, no axes

// The wheel/stick thresholds Flycast uses (centre 0x80).
#define PADV_LOW  0x40
#define PADV_HIGH 0xBE

// Both directions held at once release both (a d-pad cannot do that, a pad's
// buttons can).
static inline uint32_t padv_exclusive(uint32_t kcode, uint32_t mask)
{
    return ((kcode & mask) == 0) ? (kcode | mask) : kcode;
}

// Racing Controller buttons: Ra/La come from the wheel passing the thresholds;
// the bits it does not have (DPad2, C, D, X, Y, Z) read released.
static inline uint16_t padv_racing_buttons(uint32_t kcode, uint8_t wheel)
{
    if (wheel < PADV_LOW)
        kcode &= ~PADV_DPAD_LEFT;
    else if (wheel > PADV_HIGH)
        kcode &= ~PADV_DPAD_RIGHT;
    kcode = padv_exclusive(kcode, PADV_DPAD_UP | PADV_DPAD_DOWN);
    kcode = padv_exclusive(kcode, PADV_DPAD_LEFT | PADV_DPAD_RIGHT);
    return (uint16_t)(kcode | 0xff01u);
}

// ASCII stick buttons: the stick is digital, so a pad's analog stick past the
// thresholds counts as the d-pad (the d-pad itself still works); DPad2 reads
// released.
static inline uint16_t padv_ascii_buttons(uint32_t kcode, uint8_t x, uint8_t y)
{
    if (x < PADV_LOW)       kcode &= ~PADV_DPAD_LEFT;
    else if (x > PADV_HIGH) kcode &= ~PADV_DPAD_RIGHT;
    if (y < PADV_LOW)       kcode &= ~PADV_DPAD_UP;      // 0 is up on a Dreamcast stick
    else if (y > PADV_HIGH) kcode &= ~PADV_DPAD_DOWN;
    kcode = padv_exclusive(kcode, PADV_DPAD_UP | PADV_DPAD_DOWN);
    kcode = padv_exclusive(kcode, PADV_DPAD_LEFT | PADV_DPAD_RIGHT);
    return (uint16_t)(kcode | 0xf800u);
}

#endif
