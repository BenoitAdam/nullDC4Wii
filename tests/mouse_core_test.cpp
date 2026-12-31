// Host test for plugs/drkMapleDevices/mouse_core.h (no Wii toolchain needed):
//   c++ -std=c++11 -Iplugs/drkMapleDevices tests/mouse_core_test.cpp -o /tmp/mouse_test && /tmp/mouse_test
#include "mouse_core.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main()
{
    // axes: centred on 0x200, kept inside 10 bits
    CHECK(mouse_axis(0) == 0x200);
    CHECK(mouse_axis(1) == 0x201);
    CHECK(mouse_axis(-1) == 0x1FF);
    CHECK(mouse_axis(511) == 0x3FF);
    CHECK(mouse_axis(100000) == 0x3FF);
    CHECK(mouse_axis(-512) == 0x000);
    CHECK(mouse_axis(-100000) == 0x000);

    // buttons: active low, bit 1 right, bit 2 left, bit 3 middle (Flycast Mouse::setButton)
    CHECK(mouse_buttons(0) == 0xFF);
    CHECK(mouse_buttons(MOUSE_USB_RIGHT) == 0xFD);
    CHECK(mouse_buttons(MOUSE_USB_LEFT) == 0xFB);
    CHECK(mouse_buttons(MOUSE_USB_MIDDLE) == 0xF7);
    CHECK(mouse_buttons(MOUSE_USB_LEFT | MOUSE_USB_RIGHT | MOUSE_USB_MIDDLE) == 0xF1);

    // accumulate at 100%: sums events, take hands over and clears
    MouseAcc a; mouse_acc_reset(&a);
    int x, y, w;
    mouse_acc_add(&a, 3, -2, 1, 100);
    mouse_acc_add(&a, 4, 5, 0, 100);
    mouse_acc_take(&a, &x, &y, &w);
    CHECK(x == 7 && y == 3 && w == 1);
    mouse_acc_take(&a, &x, &y, &w);
    CHECK(x == 0 && y == 0 && w == 0);

    // 50%: single counts are not lost, the remainder is carried
    mouse_acc_reset(&a);
    int total = 0;
    for (int i = 0; i < 10; i++) { mouse_acc_add(&a, 1, 0, 0, 50); mouse_acc_take(&a, &x, &y, &w); total += x; }
    CHECK(total == 5);

    // 250%: 4 counts become 10
    mouse_acc_reset(&a);
    mouse_acc_add(&a, 4, 0, 0, 250);
    mouse_acc_take(&a, &x, &y, &w);
    CHECK(x == 10);

    // negative movement scales and carries symmetrically
    mouse_acc_reset(&a);
    total = 0;
    for (int i = 0; i < 10; i++) { mouse_acc_add(&a, -1, 0, 0, 50); mouse_acc_take(&a, &x, &y, &w); total += x; }
    CHECK(total == -5);

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("mouse_core: all checks passed\n");
    return 0;
}
