// Host test for plugs/drkMapleDevices/usbkbd_core.h (no Wii toolchain needed):
//   c++ -std=c++11 -Iplugs/drkMapleDevices tests/usbkbd_core_test.cpp -o /tmp/usbkbd_test && /tmp/usbkbd_test
#include "usbkbd_core.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void keys_are(const UsbKbdState& s, uint8_t a, uint8_t b, uint8_t c, uint8_t d, uint8_t e, uint8_t f)
{
    CHECK(s.keys[0] == a); CHECK(s.keys[1] == b); CHECK(s.keys[2] == c);
    CHECK(s.keys[3] == d); CHECK(s.keys[4] == e); CHECK(s.keys[5] == f);
}

int main()
{
    UsbKbdState s;
    usbkbd_reset(&s);

    // keys fill the slots in press order
    usbkbd_event(&s, 0x04, 1);   // A
    usbkbd_event(&s, 0x05, 1);   // B
    usbkbd_event(&s, 0x06, 1);   // C
    keys_are(s, 0x04, 0x05, 0x06, 0, 0, 0);
    CHECK(s.used == 3);

    // a repeated down for a held key changes nothing
    usbkbd_event(&s, 0x05, 1);
    keys_are(s, 0x04, 0x05, 0x06, 0, 0, 0);

    // releasing the middle key closes the gap
    usbkbd_event(&s, 0x05, 0);
    keys_are(s, 0x04, 0x06, 0, 0, 0, 0);
    CHECK(s.used == 2);

    // releasing a key that is not held changes nothing
    usbkbd_event(&s, 0x1D, 0);
    keys_are(s, 0x04, 0x06, 0, 0, 0, 0);

    // a seventh key is ignored while all six slots are taken
    usbkbd_reset(&s);
    for (uint8_t k = 0x04; k < 0x0A; k++) usbkbd_event(&s, k, 1);   // six keys
    usbkbd_event(&s, 0x0A, 1);
    keys_are(s, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09);
    CHECK(s.used == 6);
    usbkbd_event(&s, 0x04, 0);   // frees a slot
    usbkbd_event(&s, 0x0A, 1);   // now it fits, at the end
    keys_are(s, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0A);

    // modifiers: bit N is usage 0xE0+N
    usbkbd_reset(&s);
    usbkbd_event(&s, 0xE1, 1);   // L-Shift
    CHECK(s.modifiers == 0x02);
    usbkbd_event(&s, 0xE0, 1);   // L-Ctrl
    usbkbd_event(&s, 0xE7, 1);   // R-GUI (S2)
    CHECK(s.modifiers == 0x83);
    usbkbd_event(&s, 0xE1, 0);
    CHECK(s.modifiers == 0x81);
    CHECK(s.used == 0);          // modifiers never take a key slot

    // error roll-over / no-event codes and codes above the modifiers are not keys
    usbkbd_reset(&s);
    usbkbd_event(&s, 0x00, 1);
    usbkbd_event(&s, 0x01, 1);
    usbkbd_event(&s, 0x03, 1);
    usbkbd_event(&s, 0xE8, 1);
    usbkbd_event(&s, 0xFF, 1);
    CHECK(s.used == 0);
    CHECK(s.modifiers == 0);

    // reset releases everything (a pulled keyboard)
    usbkbd_event(&s, 0x04, 1);
    usbkbd_event(&s, 0xE2, 1);
    usbkbd_reset(&s);
    CHECK(s.used == 0 && s.modifiers == 0);
    keys_are(s, 0, 0, 0, 0, 0, 0);

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("usbkbd_core: all checks passed\n");
    return 0;
}
