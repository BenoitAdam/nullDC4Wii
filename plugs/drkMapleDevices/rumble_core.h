// rumble_core.h - turns a Dreamcast Jump Pack (Puru Puru) vibration command into
// motor on/off steps for a Wii motor.
//
// Pure logic, no libogc. The command the game sends is a power, an inclination
// and a duration. It follows Flycast's SDL backend (core/sdl/sdl_gamepad.cpp,
// rumble() and update_rumble()):
//   - inclination 0: the pad runs at `power` for `duration_ms`, then stops
//   - inclination > 0: it starts at `power`, then the strength follows
//     (inclination * power) per millisecond left, so it fades out, and stops
//     when the time is up
//
// The Wii Remote and GameCube pad motors only go on or off, so a strength below
// 1 is made by switching the motor on for that share of the steps (the same
// trick the Wii's own games use); the motor's inertia smooths it out.
//
// Host-testable: tests/rumble_core_test.cpp.
#ifndef RUMBLE_CORE_H
#define RUMBLE_CORE_H

#include <stdint.h>

struct RumbleFx
{
    float    power;      // 0..1 as sent by the game
    float    slope;      // strength gained per millisecond left (inclination * power)
    uint32_t stop_ms;    // time the effect ends
    float    acc;        // on/off accumulator for strengths below 1
    int      active;
    int      fresh;      // first level after a start is the plain `power`
};

static inline void rumble_reset(RumbleFx* fx)
{
    fx->power = fx->slope = fx->acc = 0.0f;
    fx->stop_ms = 0;
    fx->active = fx->fresh = 0;
}

static inline float rumble_clamp01(float v)
{
    return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v);
}

// A new command replaces the running one.
static inline void rumble_start(RumbleFx* fx, float power, float inclination,
                                uint32_t duration_ms, uint32_t now_ms)
{
    fx->power   = rumble_clamp01(power);
    fx->slope   = inclination > 0.0f ? inclination * fx->power : 0.0f;
    fx->stop_ms = now_ms + duration_ms;
    fx->acc     = 0.0f;
    fx->active  = (fx->power > 0.0f && duration_ms > 0);
    fx->fresh   = 1;
}

// Strength 0..1 right now; ends the effect when its time is up.
static inline float rumble_level(RumbleFx* fx, uint32_t now_ms)
{
    if (!fx->active)
        return 0.0f;

    int32_t rem = (int32_t)(fx->stop_ms - now_ms);
    if (rem <= 0)
    {
        fx->active = 0;
        fx->acc = 0.0f;
        return 0.0f;
    }
    if (fx->fresh || fx->slope <= 0.0f)
    {
        fx->fresh = 0;
        return fx->power;
    }
    return rumble_clamp01(fx->slope * (float)rem);
}

// One step of the on/off split: 1 = motor on for this step.
static inline int rumble_pwm(RumbleFx* fx, float level)
{
    if (level <= 0.0f)
    {
        fx->acc = 0.0f;
        return 0;
    }
    fx->acc += level;
    if (fx->acc >= 1.0f)
    {
        fx->acc -= 1.0f;
        return 1;
    }
    return 0;
}

#endif // RUMBLE_CORE_H
