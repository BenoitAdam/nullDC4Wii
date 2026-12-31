// Host test for plugs/drkMapleDevices/rumble_core.h (no Wii toolchain needed):
//   c++ -std=c++11 -Iplugs/drkMapleDevices tests/rumble_core_test.cpp -o /tmp/rumble_test && /tmp/rumble_test
#include "rumble_core.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static bool near(float a, float b) { return a - b < 0.001f && b - a < 0.001f; }

int main()
{
    RumbleFx fx; rumble_reset(&fx);
    CHECK(rumble_level(&fx, 0) == 0.0f);                 // idle

    // no inclination: constant power until the time is up
    rumble_start(&fx, 0.5f, 0.0f, 1000, 100);
    CHECK(near(rumble_level(&fx, 100), 0.5f));
    CHECK(near(rumble_level(&fx, 600), 0.5f));
    CHECK(near(rumble_level(&fx, 1099), 0.5f));
    CHECK(rumble_level(&fx, 1100) == 0.0f);               // time is up
    CHECK(!fx.active);
    CHECK(rumble_level(&fx, 1200) == 0.0f);

    // power is clamped to 0..1; zero power or zero duration never starts
    rumble_start(&fx, 3.0f, 0.0f, 100, 0);
    CHECK(near(rumble_level(&fx, 10), 1.0f));
    rumble_start(&fx, 0.0f, 0.0f, 100, 0);
    CHECK(!fx.active);
    rumble_start(&fx, 1.0f, 0.0f, 0, 0);
    CHECK(!fx.active);

    // inclination: starts at power, then follows slope * ms left, so it fades out
    rumble_start(&fx, 1.0f, 0.001f, 800, 0);              // slope 0.001 per ms
    CHECK(near(rumble_level(&fx, 0), 1.0f));              // the first level is the plain power
    CHECK(near(rumble_level(&fx, 400), 0.4f));            // 400 ms left
    CHECK(near(rumble_level(&fx, 700), 0.1f));            // 100 ms left
    CHECK(rumble_level(&fx, 800) == 0.0f);
    CHECK(!fx.active);

    // a new command replaces the running one
    rumble_start(&fx, 1.0f, 0.0f, 5000, 0);
    rumble_start(&fx, 0.25f, 0.0f, 200, 50);
    CHECK(near(rumble_level(&fx, 60), 0.25f));
    CHECK(rumble_level(&fx, 250) == 0.0f);

    // the clock wrapping round at 2^32 ms does not end an effect early
    rumble_start(&fx, 1.0f, 0.0f, 1000, 0xFFFFFF00u);
    CHECK(near(rumble_level(&fx, 0xFFFFFF80u), 1.0f));
    CHECK(near(rumble_level(&fx, 0x00000100u), 1.0f));    // 0x200 ms in
    CHECK(rumble_level(&fx, 0x00000300u) == 0.0f);

    // on/off split: the share of "on" steps matches the level
    RumbleFx p; rumble_reset(&p);
    int on = 0;
    for (int i = 0; i < 100; i++) on += rumble_pwm(&p, 1.0f);
    CHECK(on == 100);
    rumble_reset(&p); on = 0;
    for (int i = 0; i < 100; i++) on += rumble_pwm(&p, 0.5f);
    CHECK(on == 50);
    rumble_reset(&p); on = 0;
    for (int i = 0; i < 100; i++) on += rumble_pwm(&p, 0.25f);
    CHECK(on == 25);
    rumble_reset(&p); on = 0;
    for (int i = 0; i < 100; i++) on += rumble_pwm(&p, 0.0f);
    CHECK(on == 0);

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("rumble_core: all checks passed\n");
    return 0;
}
