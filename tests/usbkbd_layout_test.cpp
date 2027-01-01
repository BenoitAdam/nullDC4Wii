// Host test for plugs/drkMapleDevices/usbkbd_layout.h (no Wii toolchain needed):
//   c++ -std=c++11 -Iplugs/drkMapleDevices tests/usbkbd_layout_test.cpp -o /tmp/usbkbd_layout_test && /tmp/usbkbd_layout_test
#include "usbkbd_layout.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

// What a US keyboard types for a report holding one key. 0 = nothing.
static char us_char(uint8_t mods, const uint8_t keys[6])
{
    if (keys[0] == 0) return 0;
    for (int c = 32; c < 127; c++)
    {
        uint8_t u; bool sh;
        if (osk_hid_for_char((char)c, &u, &sh) && u == keys[0] && sh == ((mods & 0x22) != 0))
            return (char)c;
    }
    return 0;
}

// Presses one key on a national keyboard, returns what the game reads.
static char type(int layout, uint8_t code, uint8_t mods)
{
    KblState s; kbl_reset(&s);
    uint8_t k[6] = { code, 0, 0, 0, 0, 0 };
    kbl_apply(&s, layout, &mods, k);
    return us_char(mods, k);
}

// Types a row of physical keys; '.' in `want` for a dropped key is written '\1'.
static void row(int line, int layout, uint8_t mods, const uint8_t *codes, const char *want)
{
    for (int i = 0; want[i]; i++)
    {
        char w = want[i] == '\1' ? 0 : want[i];
        char got = type(layout, codes[i], mods);
        if (got != w)
        {
            printf("FAIL line %d: layout %d key %02X mods %02X: got '%c' want '%c'\n",
                   line, layout, codes[i], mods, got ? got : '0', w ? w : '0');
            fails++;
        }
    }
}
#define ROW(l, m, c, w) row(__LINE__, l, m, c, w)

int main()
{
    // Physical rows, left to right as printed on the keyboard.
    static const uint8_t digits[] = { 0x1E,0x1F,0x20,0x21,0x22,0x23,0x24,0x25,0x26,0x27,0x2D,0x2E };
    static const uint8_t top[]    = { 0x14,0x1A,0x08,0x15,0x17,0x1C,0x18,0x0C,0x12,0x13,0x2F,0x30 };
    static const uint8_t home[]   = { 0x04,0x16,0x07,0x09,0x0A,0x0B,0x0D,0x0E,0x0F,0x33,0x34,0x32 };
    static const uint8_t bottom[] = { 0x64,0x1D,0x1B,0x06,0x19,0x05,0x11,0x10,0x36,0x37,0x38 };
    const uint8_t SH = 0x02, RSH = 0x20, AG = 0x40;

    ROW(KBL_FR, 0,  digits, "&\1\"'(-\1_\1\1)=");
    ROW(KBL_FR, SH, digits, "1234567890\1+");
    ROW(KBL_FR, RSH, digits, "1234567890\1+");
    ROW(KBL_FR, AG, digits, "\1~#{[|`\\^@]}");
    ROW(KBL_FR, 0,  top,    "azertyuiop^$");
    ROW(KBL_FR, SH, top,    "AZERTYUIOP\1\1");
    ROW(KBL_FR, 0,  home,   "qsdfghjklm\1*");
    ROW(KBL_FR, SH, home,   "QSDFGHJKLM%\1");
    ROW(KBL_FR, 0,  bottom, "<wxcvbn,;:!");
    ROW(KBL_FR, SH, bottom, ">WXCVBN?./\1");

    ROW(KBL_DE, 0,  digits, "1234567890\1\1");
    ROW(KBL_DE, SH, digits, "!\"\1$%&/()=?`");
    ROW(KBL_DE, AG, digits + 6, "{[]}\\");
    ROW(KBL_DE, 0,  top,    "qwertzuiop\1+");
    ROW(KBL_DE, SH, top,    "QWERTZUIOP\1*");
    ROW(KBL_DE, AG, top,    "@");
    ROW(KBL_DE, 0,  home,   "asdfghjkl\1\1#");
    ROW(KBL_DE, SH, home,   "ASDFGHJKL\1\1'");
    ROW(KBL_DE, 0,  bottom, "<yxcvbnm,.-");
    ROW(KBL_DE, SH, bottom, ">YXCVBNM;:_");

    ROW(KBL_IT, 0,  digits, "1234567890'\1");
    ROW(KBL_IT, SH, digits, "!\"\1$%&/()=?^");
    ROW(KBL_IT, 0,  top,    "qwertyuiop\1+");
    ROW(KBL_IT, SH, top,    "QWERTYUIOP\1*");
    ROW(KBL_IT, AG, top + 10, "[]");
    ROW(KBL_IT, AG | SH, top + 10, "{}");
    ROW(KBL_IT, 0,  home,   "asdfghjkl\1\1\1");
    ROW(KBL_IT, AG, home + 9, "@#");
    ROW(KBL_IT, 0,  bottom, "<zxcvbnm,.-");
    ROW(KBL_IT, SH, bottom, ">ZXCVBNM;:_");

    ROW(KBL_ES, 0,  digits, "1234567890'\1");
    ROW(KBL_ES, SH, digits, "!\"\1$%&/()=?\1");
    ROW(KBL_ES, AG, digits, "|@#~\1\1");
    ROW(KBL_ES, 0,  top,    "qwertyuiop`+");
    ROW(KBL_ES, SH, top,    "QWERTYUIOP^*");
    ROW(KBL_ES, AG, top + 10, "[]");
    ROW(KBL_ES, 0,  home,   "asdfghjkl\1\1\1");
    ROW(KBL_ES, AG, home + 10, "{}");
    ROW(KBL_ES, 0,  bottom, "<zxcvbnm,.-");
    ROW(KBL_ES, SH, bottom, ">ZXCVBNM;:_");

    ROW(KBL_PT, 0,  digits, "1234567890'\1");
    ROW(KBL_PT, SH, digits, "!\"#$%&/()=?\1");
    ROW(KBL_PT, AG, digits + 1, "@\1\1\1\1{[]}");
    ROW(KBL_PT, 0,  top,    "qwertyuiop+\1");
    ROW(KBL_PT, SH, top,    "QWERTYUIOP*`");
    ROW(KBL_PT, 0,  home,   "asdfghjkl\1\1~");
    ROW(KBL_PT, SH, home,   "ASDFGHJKL\1\1^");
    ROW(KBL_PT, 0,  bottom, "<zxcvbnm,.-");
    ROW(KBL_PT, SH, bottom, ">ZXCVBNM;:_");

    ROW(KBL_LATAM, 0,  digits, "1234567890'\1");
    ROW(KBL_LATAM, SH, digits, "!\"#$%&/()=?\1");
    ROW(KBL_LATAM, AG, digits + 10, "\\");
    ROW(KBL_LATAM, 0,  top,    "qwertyuiop\1+");
    ROW(KBL_LATAM, SH, top,    "QWERTYUIOP\1*");
    ROW(KBL_LATAM, AG, top,    "@");
    ROW(KBL_LATAM, AG, top + 11, "~");
    ROW(KBL_LATAM, 0,  home,   "asdfghjkl\1{}");
    ROW(KBL_LATAM, SH, home,   "ASDFGHJKL\1[]");
    ROW(KBL_LATAM, AG, home + 10, "^`");
    ROW(KBL_LATAM, 0,  bottom, "<zxcvbnm,.-");
    ROW(KBL_LATAM, SH, bottom, ">ZXCVBNM;:_");

    static const uint8_t abnt_slash[] = { 0x87 };
    ROW(KBL_BR, 0,  digits, "1234567890-=");
    ROW(KBL_BR, SH, digits, "!@#$%\1&*()_+");
    ROW(KBL_BR, 0,  top,    "qwertyuiop\1[");
    ROW(KBL_BR, SH, top,    "QWERTYUIOP`{");
    ROW(KBL_BR, AG, top,    "/?");
    ROW(KBL_BR, 0,  home,   "asdfghjkl\1~]");
    ROW(KBL_BR, SH, home,   "ASDFGHJKL\1^}");
    ROW(KBL_BR, 0,  bottom, "\\zxcvbnm,.;");
    ROW(KBL_BR, SH, bottom, "|ZXCVBNM<>:");
    ROW(KBL_BR, 0,  abnt_slash, "/");
    ROW(KBL_BR, SH, abnt_slash, "?");

    // the key left of 1
    static const uint8_t corner[] = { 0x35 };
    ROW(KBL_ES, AG, corner, "\\");
    ROW(KBL_PT, 0,  corner, "\\");  ROW(KBL_PT, SH, corner, "|");
    ROW(KBL_LATAM, 0, corner, "|");
    ROW(KBL_BR, 0,  corner, "'");   ROW(KBL_BR, SH, corner, "\"");

    // US and JP leave every report alone
    for (int l = 0; l < 2; l++)
    {
        KblState s; kbl_reset(&s);
        uint8_t m = 0x42, k[6] = { 0x14, 0x33, 0x64, 0x87, 0, 0 };
        kbl_apply(&s, l ? KBL_JP : KBL_US, &m, k);
        CHECK(m == 0x42 && k[0] == 0x14 && k[1] == 0x33 && k[2] == 0x64 && k[3] == 0x87);
    }

    // Enter, Escape, Backspace, Space, arrows, F1, keypad pass through with their modifiers
    static const uint8_t pass[] = { 0x28,0x29,0x2A,0x2C,0x4F,0x50,0x51,0x52,0x3A,0x59 };
    for (int l = KBL_FR; l < KBL_COUNT; l++)
        for (unsigned i = 0; i < sizeof(pass); i++)
        {
            KblState s; kbl_reset(&s);
            uint8_t m = 0x03, k[6] = { pass[i], 0, 0, 0, 0, 0 };
            kbl_apply(&s, l, &m, k);
            CHECK(k[0] == pass[i] && m == 0x03);
        }

    // Shift released before the key: French "1" stays "1"
    {
        KblState s; kbl_reset(&s);
        uint8_t m = SH, k[6] = { 0x1E, 0, 0, 0, 0, 0 };
        kbl_apply(&s, KBL_FR, &m, k);
        CHECK(us_char(m, k) == '1');
        uint8_t m2 = 0, k2[6] = { 0x1E, 0, 0, 0, 0, 0 };
        kbl_apply(&s, KBL_FR, &m2, k2);
        CHECK(us_char(m2, k2) == '1');
        // all up, pressed again without Shift: now it is "&"
        uint8_t m3 = 0, k3[6] = { 0 };
        kbl_apply(&s, KBL_FR, &m3, k3);
        CHECK(m3 == 0 && k3[0] == 0 && s.count == 0);
        uint8_t m4 = 0, k4[6] = { 0x1E, 0, 0, 0, 0, 0 };
        kbl_apply(&s, KBL_FR, &m4, k4);
        CHECK(us_char(m4, k4) == '&');
    }

    // Rolling from a letter to a digit-row key: order kept, newest decides shift,
    // and a dropped key leaves no hole
    {
        KblState s; kbl_reset(&s);
        uint8_t m = 0, k[6] = { 0x14, 0x1F, 0x1E, 0, 0, 0 };   // a, e-acute, &
        kbl_apply(&s, KBL_FR, &m, k);
        CHECK(k[0] == 0x04 && k[1] == 0x24 && k[2] == 0 && m == 0x02);
    }

    // Two keys that share a US key are reported once
    {
        KblState s; kbl_reset(&s);
        uint8_t m = 0, k[6] = { 0x36, 0x37, 0, 0, 0, 0 };      // ; then :
        kbl_apply(&s, KBL_FR, &m, k);
        CHECK(k[0] == 0x33 && k[1] == 0 && m == 0x02);
    }

    // Shift on its own is still reported
    {
        KblState s; kbl_reset(&s);
        uint8_t m = SH, k[6] = { 0 };
        kbl_apply(&s, KBL_FR, &m, k);
        CHECK(m == SH);
    }

    if (fails == 0) printf("usbkbd_layout: all tests passed\n");
    return fails != 0;
}
