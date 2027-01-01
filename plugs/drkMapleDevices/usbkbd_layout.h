// usbkbd_layout.h - national USB keyboards for the Dreamcast keyboard.
//
// A USB keyboard reports key POSITIONS, named after the US key that sits there:
// the key a French keyboard labels A is reported as Q. The Dreamcast keyboard
// does the same and leaves the letters to the game, which usually only knows
// the US (or Japanese) arrangement. So for every other layout each key is turned here
// into the US key, with the US shift state, that types the same character, and
// the game is told it has a US keyboard (maple_devs.cpp keyboard_layout()).
//
//   - US and JP: nothing is translated (JP only changes what the game is told)
//   - keys that are not in a table (Enter, arrows, F keys, keypad, letters that
//     do not move) pass through
//   - characters a US keyboard cannot type (accented letters, section sign,
//     pound...) are dropped: the key does nothing
//   - a key is translated once, when it goes down, and keeps that translation
//     until it goes up. Without that, letting go of Shift a moment before the
//     French "1" key would type a stray "&".
//   - the report has one shift state for all keys, so the newest key decides it
//
// Pure logic, no libogc. Host-testable: tests/usbkbd_layout_test.cpp.
#ifndef USBKBD_LAYOUT_H
#define USBKBD_LAYOUT_H

#include <stdint.h>
#include <string.h>
#include "usbkbd_core.h"
#include "osk_core.h"   // osk_hid_for_char(): character -> US key + shift

// Same numbering as g_keyboard_layout_preset (wii/main.cpp).
enum { KBL_US = 0, KBL_FR, KBL_DE, KBL_IT, KBL_JP,
       KBL_ES, KBL_PT, KBL_LATAM, KBL_BR, KBL_COUNT };

#define KBL_MOD_SHIFTS 0x22     // L-Shift | R-Shift
#define KBL_MOD_LSHIFT 0x02
#define KBL_MOD_ALTGR  0x40     // R-Alt

// What one key types: alone, with Shift, with AltGr, with AltGr+Shift.
// 0 = nothing a US keyboard can type.
struct KblKey { uint8_t code; char plain, shift, altgr, altgr_shift; };

// 0x31 and 0x32 are the same key (left of Enter): which one is sent depends on
// the keyboard. 0x64 is the extra key between left Shift and the bottom row.
static const KblKey kKblFR[] =
{
    { 0x14, 'a',  'A',  0,    0 }, { 0x1A, 'z',  'Z',  0,    0 },
    { 0x04, 'q',  'Q',  0,    0 }, { 0x1D, 'w',  'W',  0,    0 },
    { 0x33, 'm',  'M',  0,    0 },
    { 0x1E, '&',  '1',  0,    0 }, { 0x1F, 0,    '2',  '~',  0 },
    { 0x20, '"',  '3',  '#',  0 }, { 0x21, '\'', '4',  '{',  0 },
    { 0x22, '(',  '5',  '[',  0 }, { 0x23, '-',  '6',  '|',  0 },
    { 0x24, 0,    '7',  '`',  0 }, { 0x25, '_',  '8',  '\\', 0 },
    { 0x26, 0,    '9',  '^',  0 }, { 0x27, 0,    '0',  '@',  0 },
    { 0x2D, ')',  0,    ']',  0 }, { 0x2E, '=',  '+',  '}',  0 },
    { 0x2F, '^',  0,    0,    0 }, { 0x30, '$',  0,    0,    0 },
    { 0x31, '*',  0,    0,    0 }, { 0x32, '*',  0,    0,    0 },
    { 0x34, 0,    '%',  0,    0 }, { 0x35, 0,    0,    0,    0 },
    { 0x10, ',',  '?',  0,    0 }, { 0x36, ';',  '.',  0,    0 },
    { 0x37, ':',  '/',  0,    0 }, { 0x38, '!',  0,    0,    0 },
    { 0x64, '<',  '>',  0,    0 },
};
static const KblKey kKblDE[] =
{
    { 0x1C, 'z',  'Z',  0,    0 }, { 0x1D, 'y',  'Y',  0,    0 },
    { 0x14, 'q',  'Q',  '@',  0 },
    { 0x1E, '1',  '!',  0,    0 }, { 0x1F, '2',  '"',  0,    0 },
    { 0x20, '3',  0,    0,    0 }, { 0x21, '4',  '$',  0,    0 },
    { 0x22, '5',  '%',  0,    0 }, { 0x23, '6',  '&',  0,    0 },
    { 0x24, '7',  '/',  '{',  0 }, { 0x25, '8',  '(',  '[',  0 },
    { 0x26, '9',  ')',  ']',  0 }, { 0x27, '0',  '=',  '}',  0 },
    { 0x2D, 0,    '?',  '\\', 0 }, { 0x2E, 0,    '`',  0,    0 },
    { 0x2F, 0,    0,    0,    0 }, { 0x30, '+',  '*',  '~',  0 },
    { 0x31, '#',  '\'', 0,    0 }, { 0x32, '#',  '\'', 0,    0 },
    { 0x33, 0,    0,    0,    0 }, { 0x34, 0,    0,    0,    0 },
    { 0x35, '^',  0,    0,    0 }, { 0x36, ',',  ';',  0,    0 },
    { 0x37, '.',  ':',  0,    0 }, { 0x38, '-',  '_',  0,    0 },
    { 0x64, '<',  '>',  '|',  0 },
};
static const KblKey kKblIT[] =
{
    { 0x1E, '1',  '!',  0,    0 }, { 0x1F, '2',  '"',  0,    0 },
    { 0x20, '3',  0,    0,    0 }, { 0x21, '4',  '$',  0,    0 },
    { 0x22, '5',  '%',  0,    0 }, { 0x23, '6',  '&',  0,    0 },
    { 0x24, '7',  '/',  0,    0 }, { 0x25, '8',  '(',  0,    0 },
    { 0x26, '9',  ')',  0,    0 }, { 0x27, '0',  '=',  0,    0 },
    { 0x2D, '\'', '?',  0,    0 }, { 0x2E, 0,    '^',  0,    0 },
    { 0x2F, 0,    0,    '[',  '{' }, { 0x30, '+', '*', ']',  '}' },
    { 0x31, 0,    0,    0,    0 }, { 0x32, 0,    0,    0,    0 },
    { 0x33, 0,    0,    '@',  0 }, { 0x34, 0,    0,    '#',  0 },
    { 0x35, '\\', '|',  0,    0 }, { 0x36, ',',  ';',  0,    0 },
    { 0x37, '.',  ':',  0,    0 }, { 0x38, '-',  '_',  0,    0 },
    { 0x64, '<',  '>',  0,    0 },
};
static const KblKey kKblES[] =
{
    { 0x1E, '1', '!', '|', 0 },
    { 0x1F, '2', '"', '@', 0 },
    { 0x20, '3', 0, '#', 0 },
    { 0x21, '4', '$', '~', 0 },
    { 0x22, '5', '%', 0, 0 },
    { 0x23, '6', '&', 0, 0 },
    { 0x24, '7', '/', 0, 0 },
    { 0x25, '8', '(', 0, 0 },
    { 0x26, '9', ')', 0, 0 },
    { 0x27, '0', '=', 0, 0 },
    { 0x2D, '\'', '?', 0, 0 },
    { 0x2E, 0, 0, 0, 0 },
    { 0x2F, '`', '^', '[', 0 },
    { 0x30, '+', '*', ']', 0 },
    { 0x31, 0, 0, '}', 0 },
    { 0x32, 0, 0, '}', 0 },
    { 0x33, 0, 0, 0, 0 },
    { 0x34, 0, 0, '{', 0 },
    { 0x35, 0, 0, '\\', 0 },
    { 0x36, ',', ';', 0, 0 },
    { 0x37, '.', ':', 0, 0 },
    { 0x38, '-', '_', 0, 0 },
    { 0x64, '<', '>', 0, 0 },
};
static const KblKey kKblPT[] =
{
    { 0x1E, '1', '!', 0, 0 },
    { 0x1F, '2', '"', '@', 0 },
    { 0x20, '3', '#', 0, 0 },
    { 0x21, '4', '$', 0, 0 },
    { 0x22, '5', '%', 0, 0 },
    { 0x23, '6', '&', 0, 0 },
    { 0x24, '7', '/', '{', 0 },
    { 0x25, '8', '(', '[', 0 },
    { 0x26, '9', ')', ']', 0 },
    { 0x27, '0', '=', '}', 0 },
    { 0x2D, '\'', '?', 0, 0 },
    { 0x2E, 0, 0, 0, 0 },
    { 0x2F, '+', '*', 0, 0 },
    { 0x30, 0, '`', 0, 0 },
    { 0x31, '~', '^', 0, 0 },
    { 0x32, '~', '^', 0, 0 },
    { 0x33, 0, 0, 0, 0 },
    { 0x34, 0, 0, 0, 0 },
    { 0x35, '\\', '|', 0, 0 },
    { 0x36, ',', ';', 0, 0 },
    { 0x37, '.', ':', 0, 0 },
    { 0x38, '-', '_', 0, 0 },
    { 0x64, '<', '>', 0, 0 },
};
// Latin American Spanish: one layout for Mexico, Argentina, Colombia, Chile...
static const KblKey kKblLA[] =
{
    { 0x14, 'q', 'Q', '@', 0 },
    { 0x1E, '1', '!', 0, 0 },
    { 0x1F, '2', '"', 0, 0 },
    { 0x20, '3', '#', 0, 0 },
    { 0x21, '4', '$', 0, 0 },
    { 0x22, '5', '%', 0, 0 },
    { 0x23, '6', '&', 0, 0 },
    { 0x24, '7', '/', 0, 0 },
    { 0x25, '8', '(', 0, 0 },
    { 0x26, '9', ')', 0, 0 },
    { 0x27, '0', '=', 0, 0 },
    { 0x2D, '\'', '?', '\\', 0 },
    { 0x2E, 0, 0, 0, 0 },
    { 0x2F, 0, 0, 0, 0 },
    { 0x30, '+', '*', '~', 0 },
    { 0x31, '}', ']', '`', 0 },
    { 0x32, '}', ']', '`', 0 },
    { 0x33, 0, 0, 0, 0 },
    { 0x34, '{', '[', '^', 0 },
    { 0x35, '|', 0, 0, 0 },
    { 0x36, ',', ';', 0, 0 },
    { 0x37, '.', ':', 0, 0 },
    { 0x38, '-', '_', 0, 0 },
    { 0x64, '<', '>', 0, 0 },
};
// Brazilian ABNT2. 0x87 is its extra key left of right Shift, 0x85 the extra
// keypad dot.
static const KblKey kKblBR[] =
{
    { 0x14, 'q', 'Q', '/', 0 },
    { 0x1A, 'w', 'W', '?', 0 },
    { 0x1E, '1', '!', 0, 0 },
    { 0x1F, '2', '@', 0, 0 },
    { 0x20, '3', '#', 0, 0 },
    { 0x21, '4', '$', 0, 0 },
    { 0x22, '5', '%', 0, 0 },
    { 0x23, '6', 0, 0, 0 },
    { 0x24, '7', '&', 0, 0 },
    { 0x25, '8', '*', 0, 0 },
    { 0x26, '9', '(', 0, 0 },
    { 0x27, '0', ')', 0, 0 },
    { 0x2D, '-', '_', 0, 0 },
    { 0x2E, '=', '+', 0, 0 },
    { 0x2F, 0, '`', 0, 0 },
    { 0x30, '[', '{', 0, 0 },
    { 0x31, ']', '}', 0, 0 },
    { 0x32, ']', '}', 0, 0 },
    { 0x33, 0, 0, 0, 0 },
    { 0x34, '~', '^', 0, 0 },
    { 0x35, '\'', '"', 0, 0 },
    { 0x36, ',', '<', 0, 0 },
    { 0x37, '.', '>', 0, 0 },
    { 0x38, ';', ':', 0, 0 },
    { 0x64, '\\', '|', 0, 0 },
    { 0x87, '/', '?', 0, 0 },
    { 0x85, '.', '.', 0, 0 },
};

// Shift state a translated key needs. LIVE = whatever is really held (letters
// and keys that pass through).
enum { KBL_SHIFT_LIVE = 0, KBL_SHIFT_OFF, KBL_SHIFT_ON };

struct KblHeld { uint8_t raw, out, shift; };    // out 0 = dropped

struct KblState
{
    KblHeld held[USBKBD_SLOTS];     // press order, like the report
    int     count;
};

static inline void kbl_reset(KblState *s) { memset(s, 0, sizeof(*s)); }

// The layout's table and its size, or 0 for US and JP (nothing to translate).
static inline const KblKey *kbl_table(int layout, unsigned *n)
{
#define KBL_TABLE(t) *n = sizeof(t) / sizeof(t[0]); return t
    switch (layout)
    {
    case KBL_FR:    KBL_TABLE(kKblFR);
    case KBL_DE:    KBL_TABLE(kKblDE);
    case KBL_IT:    KBL_TABLE(kKblIT);
    case KBL_ES:    KBL_TABLE(kKblES);
    case KBL_PT:    KBL_TABLE(kKblPT);
    case KBL_LATAM: KBL_TABLE(kKblLA);
    case KBL_BR:    KBL_TABLE(kKblBR);
    default:        *n = 0; return 0;
    }
#undef KBL_TABLE
}

static inline KblHeld kbl_translate(int layout, uint8_t code, uint8_t mods)
{
    KblHeld h = { code, code, KBL_SHIFT_LIVE };
    unsigned n;
    const KblKey *table = kbl_table(layout, &n);

    for (unsigned i = 0; i < n; i++)
    {
        const KblKey &k = table[i];
        if (k.code != code)
            continue;

        bool shifted = (mods & KBL_MOD_SHIFTS) != 0;
        char c;
        if (mods & KBL_MOD_ALTGR)
            c = shifted ? k.altgr_shift : k.altgr;
        else
            c = shifted ? k.shift : k.plain;

        uint8_t usage = 0;
        bool us_shift = false;
        if (c == 0 || !osk_hid_for_char(c, &usage, &us_shift))
        {
            h.out = 0;
            return h;
        }
        h.out = usage;
        bool letter = usage >= 0x04 && usage <= 0x1D;
        h.shift = letter ? KBL_SHIFT_LIVE : (us_shift ? KBL_SHIFT_ON : KBL_SHIFT_OFF);
        return h;
    }
    return h;
}

// Translates one report in place. Call it once per poll with the keyboard's own
// modifiers and keys (press order, 0 = empty).
static inline void kbl_apply(KblState *s, int layout, uint8_t *mods, uint8_t keys[USBKBD_SLOTS])
{
    unsigned n;
    if (!kbl_table(layout, &n))
    {
        s->count = 0;
        return;
    }

    KblState now;
    kbl_reset(&now);
    for (int i = 0; i < USBKBD_SLOTS; i++)
    {
        if (keys[i] == 0)
            continue;
        int j = 0;
        while (j < s->count && s->held[j].raw != keys[i])
            j++;
        now.held[now.count++] = (j < s->count) ? s->held[j]
                                               : kbl_translate(layout, keys[i], *mods);
    }
    *s = now;

    memset(keys, 0, USBKBD_SLOTS);
    int out = 0;
    int shift = KBL_SHIFT_LIVE;
    for (int i = 0; i < now.count; i++)
    {
        uint8_t u = now.held[i].out;
        if (u == 0)
            continue;
        shift = now.held[i].shift;
        // Two keys can type on the same US key (French ; and : do): report it once.
        bool dup = false;
        for (int j = 0; j < out; j++)
            dup = dup || keys[j] == u;
        if (!dup)
            keys[out++] = u;
    }

    if (shift != KBL_SHIFT_LIVE)
    {
        *mods &= (uint8_t)~(KBL_MOD_SHIFTS | KBL_MOD_ALTGR);
        if (shift == KBL_SHIFT_ON)
            *mods |= KBL_MOD_LSHIFT;
    }
}

#endif // USBKBD_LAYOUT_H
