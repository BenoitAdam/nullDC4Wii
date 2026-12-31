// Host test for dc/maple/pad_variants.h (no Wii toolchain needed):
//   c++ -std=c++11 -Wall -Wextra -Idc/maple tests/pad_variants_test.cpp -o /tmp/padv_test && /tmp/padv_test
#include "pad_variants.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

#define BIT(n) (1u << (n))
#define PRESSED(v, bit) (!((v) & BIT(bit)))

int main()
{
    // ---- Racing Controller ----
    // At rest everything reads released.
    CHECK(padv_racing_buttons(0xFFFF, 0x80) == 0xFFFF);
    // Wheel: Left below 0x40, Right above 0xBE, nothing at the thresholds themselves.
    CHECK(PRESSED(padv_racing_buttons(0xFFFF, 0x3F), 6));
    CHECK(!PRESSED(padv_racing_buttons(0xFFFF, 0x3F), 7));
    CHECK(!PRESSED(padv_racing_buttons(0xFFFF, 0x40), 6));
    CHECK(PRESSED(padv_racing_buttons(0xFFFF, 0xBF), 7));
    CHECK(!PRESSED(padv_racing_buttons(0xFFFF, 0xBE), 7));
    CHECK(!PRESSED(padv_racing_buttons(0xFFFF, 0xBF), 6));
    // Buttons it does have pass through (A, B, Start, Up, Down)...
    CHECK(PRESSED(padv_racing_buttons(0xFFFF & ~BIT(2), 0x80), 2));
    CHECK(PRESSED(padv_racing_buttons(0xFFFF & ~BIT(1), 0x80), 1));
    CHECK(PRESSED(padv_racing_buttons(0xFFFF & ~BIT(3), 0x80), 3));
    CHECK(PRESSED(padv_racing_buttons(0xFFFF & ~BIT(4), 0x80), 4));
    // ...and the ones it lacks (C, D, X, Y, Z, DPad2) never read pressed.
    CHECK(padv_racing_buttons(0, 0x80) & 0xff01);
    CHECK((padv_racing_buttons(0, 0x80) & 0xff01) == 0xff01);
    // Left and Right together cancel (the d-pad's too); Up and Down likewise.
    CHECK(padv_racing_buttons(0xFFFF & ~(BIT(6) | BIT(7)), 0x80) == 0xFFFF);
    CHECK(!PRESSED(padv_racing_buttons(0xFFFF & ~BIT(7), 0x10), 6));   // pad Right + wheel left
    CHECK(padv_racing_buttons(0xFFFF & ~(BIT(4) | BIT(5)), 0x80) == 0xFFFF);

    // ---- ASCII stick ----
    CHECK(padv_ascii_buttons(0xFFFF, 0x80, 0x80) == 0xFFFF);
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF, 0x10, 0x80), 6));         // stick left
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF, 0xF0, 0x80), 7));         // stick right
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF, 0x80, 0x10), 4));         // stick up (0 is up)
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF, 0x80, 0xF0), 5));         // stick down
    CHECK(!PRESSED(padv_ascii_buttons(0xFFFF, 0x40, 0xBE), 6));        // thresholds are not enough
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF & ~BIT(6), 0x80, 0x80), 6));   // the d-pad still works
    // C, X, Y, Z, A, B, Start pass through; D and DPad2 never read pressed.
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF & ~BIT(0), 0x80, 0x80), 0));
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF & ~BIT(10), 0x80, 0x80), 10));
    CHECK(PRESSED(padv_ascii_buttons(0xFFFF & ~BIT(8), 0x80, 0x80), 8));
    CHECK((padv_ascii_buttons(0, 0x80, 0x80) & 0xf800) == 0xf800);
    // Opposite directions cancel.
    CHECK(padv_ascii_buttons(0xFFFF & ~(BIT(6) | BIT(7)), 0x80, 0x80) == 0xFFFF);
    CHECK(padv_ascii_buttons(0xFFFF & ~BIT(5), 0x80, 0x10) == 0xFFFF);  // pad Down + stick up

    // capability words as Flycast has them
    CHECK(PADV_RACING_CAPS == 0xfe000700u && PADV_ASCII_CAPS == 0xff070000u);

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("pad_variants: all checks passed\n");
    return 0;
}
