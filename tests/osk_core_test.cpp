// Host test for plugs/drkMapleDevices/osk_core.h (no Wii toolchain needed):
//   c++ -std=c++11 -Wall -Wextra -Iplugs/drkMapleDevices tests/osk_core_test.cpp -o /tmp/osk_test && /tmp/osk_test
#include "osk_core.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static void press_at(OskState *s, int row, int col)
{
    s->row = row; s->col = col;
    osk_press(s);
}

int main()
{
    OskState s;
    osk_init(&s);

    // ---- grid ----
    CHECK(s.page == OSK_PAGE_LOWER && s.row == 1 && s.col == 0 && s.status == OSK_EDITING);
    osk_press(&s);                                   // q
    osk_move(&s, 1, 0); osk_press(&s);               // w
    CHECK(strcmp(s.text, "qw") == 0);
    osk_move(&s, -1, 0); osk_move(&s, -1, 0);        // wraps to the last key of the row
    CHECK(s.col == 9);
    osk_move(&s, 0, 1); osk_move(&s, 0, 1);          // down to row 3 ("zxcvbnm,.-")
    CHECK(s.row == 3);
    osk_move(&s, 0, 1);                              // function row
    CHECK(s.row == osk_func_row(&s) && s.row == 4);
    CHECK(s.col == 6);                               // 9 does not fit 7 keys: clamped to the last
    osk_move(&s, 0, 1);                              // wraps to the top row
    CHECK(s.row == 0);
    osk_move(&s, 0, -1);
    CHECK(s.row == 4);

    // function keys
    press_at(&s, 4, OSK_KEY_SPACE);
    press_at(&s, 4, OSK_KEY_ENTER);
    CHECK(strcmp(s.text, "qw \n") == 0);
    press_at(&s, 4, OSK_KEY_BKSP);
    CHECK(strcmp(s.text, "qw ") == 0);
    press_at(&s, 4, OSK_KEY_SHIFT);                  // upper page
    CHECK(s.page == OSK_PAGE_UPPER && s.row == 4);
    press_at(&s, 1, 0);                              // Q
    CHECK(strcmp(s.text, "qw Q") == 0);
    press_at(&s, 0, 0);                              // upper digits row: !
    CHECK(s.text[4] == '!');
    press_at(&s, 4, OSK_KEY_SYM);                    // symbols page: 2 character rows, function row is row 2
    CHECK(s.page == OSK_PAGE_SYMBOLS && s.row == 2 && osk_row_count(&s) == 3);
    press_at(&s, 1, 3);                              // ~
    CHECK(s.text[5] == '~');
    press_at(&s, 2, OSK_KEY_SYM);                    // back to lower
    CHECK(s.page == OSK_PAGE_LOWER && s.row == 4);
    press_at(&s, 4, OSK_KEY_SHIFT);
    press_at(&s, 4, OSK_KEY_SHIFT);
    CHECK(s.page == OSK_PAGE_LOWER);

    // a row that is shorter than the column the cursor came from
    osk_init(&s);
    s.page = OSK_PAGE_SYMBOLS; s.row = 0; s.col = 9;
    osk_move(&s, 0, 1);
    CHECK(s.row == 1 && s.col == 3);                 // "/?`~" has four keys

    // length limit
    osk_init(&s);
    for (int i = 0; i < OSK_TEXT_MAX + 10; i++) osk_press(&s);
    CHECK(s.len == OSK_TEXT_MAX && (int)strlen(s.text) == OSK_TEXT_MAX);
    for (int i = 0; i < OSK_TEXT_MAX + 5; i++) osk_backspace(&s);
    CHECK(s.len == 0 && s.text[0] == '\0');

    // OK and CANCEL
    osk_init(&s); press_at(&s, 4, OSK_KEY_OK);       CHECK(s.status == OSK_DONE);
    osk_init(&s); press_at(&s, 4, OSK_KEY_CANCEL);   CHECK(s.status == OSK_CANCELLED);

    // rendering
    osk_init(&s);
    char line[OSK_LINE_MAX];
    osk_render_row(&s, 1, line, sizeof(line));
    CHECK(strncmp(line, "[q] w  e ", 9) == 0);
    CHECK(strlen(line) == 30);
    osk_render_row(&s, 4, line, sizeof(line));
    CHECK(strncmp(line, " SHIFT  SYM  SPACE ", 19) == 0);
    s.row = 4; s.col = OSK_KEY_OK;
    osk_render_row(&s, 4, line, sizeof(line));
    CHECK(strstr(line, "[OK]") != NULL && strstr(line, "[SHIFT]") == NULL);

    // ---- HID mapping ----
    uint8_t u; bool sh;
    CHECK(osk_hid_for_char('a', &u, &sh) && u == 0x04 && !sh);
    CHECK(osk_hid_for_char('Z', &u, &sh) && u == 0x1D && sh);
    CHECK(osk_hid_for_char('1', &u, &sh) && u == 0x1E && !sh);
    CHECK(osk_hid_for_char('0', &u, &sh) && u == 0x27 && !sh);
    CHECK(osk_hid_for_char('!', &u, &sh) && u == 0x1E && sh);
    CHECK(osk_hid_for_char(')', &u, &sh) && u == 0x27 && sh);
    CHECK(osk_hid_for_char('(', &u, &sh) && u == 0x26 && sh);
    CHECK(osk_hid_for_char('\n', &u, &sh) && u == 0x28);
    CHECK(osk_hid_for_char(' ', &u, &sh) && u == 0x2C);
    CHECK(osk_hid_for_char('_', &u, &sh) && u == 0x2D && sh);
    CHECK(osk_hid_for_char('?', &u, &sh) && u == 0x38 && sh);
    CHECK(!osk_hid_for_char('\x01', &u, &sh));
    // every key on every page can be typed, and no two characters share usage + shift
    for (int p = 0; p < OSK_PAGES; p++)
        for (int r = 0; r < kOskCharRows[p]; r++)
            for (const char *c = kOskRows[p][r]; *c; c++)
                CHECK(osk_hid_for_char(*c, &u, &sh));
    for (int a = 32; a < 127; a++)
        for (int b = a + 1; b < 127; b++)
        {
            uint8_t ua, ub; bool sa, sb;
            if (osk_hid_for_char((char)a, &ua, &sa) && osk_hid_for_char((char)b, &ub, &sb))
                CHECK(!(ua == ub && sa == sb));
        }
    // printable ASCII: all of it except nothing is missing
    int missing = 0;
    for (int a = 32; a < 127; a++)
        if (!osk_hid_for_char((char)a, &u, &sh)) missing++;
    CHECK(missing == 0);

    // ---- typer ----
    OskTyper t;
    osk_typer_init(&t);
    uint8_t mods, keys[6];
    mods = 0; memset(keys, 0, 6);
    CHECK(!osk_typer_busy(&t) && !osk_typer_poll(&t, &mods, keys) && mods == 0 && keys[0] == 0);

    CHECK(osk_typer_push(&t, "aA\x01") == 2);        // the control character is skipped
    CHECK(osk_typer_busy(&t) && osk_typer_pending(&t) == 2);
    // 'a': HOLD polls down (no shift), GAP polls up, then 'A' with shift
    for (int i = 0; i < OSK_HOLD_POLLS; i++)
    {
        mods = 0; memset(keys, 0, 6);
        CHECK(osk_typer_poll(&t, &mods, keys));
        CHECK(keys[0] == 0x04 && mods == 0);
    }
    for (int i = 0; i < OSK_GAP_POLLS; i++)
    {
        mods = 0; memset(keys, 0, 6);
        CHECK(!osk_typer_poll(&t, &mods, keys));
        CHECK(keys[0] == 0 && mods == 0);
    }
    for (int i = 0; i < OSK_HOLD_POLLS; i++)
    {
        mods = 0; memset(keys, 0, 6);
        CHECK(osk_typer_poll(&t, &mods, keys));
        CHECK(keys[0] == 0x04 && (mods & OSK_HID_SHIFT_MOD));
    }
    for (int i = 0; i < OSK_GAP_POLLS; i++)
    {
        mods = 0; memset(keys, 0, 6);
        osk_typer_poll(&t, &mods, keys);
    }
    CHECK(!osk_typer_busy(&t));

    // a repeated letter is released in between
    osk_typer_push(&t, "ll");
    int down = 0, up_between = 0, started = 0;
    for (int i = 0; i < 4 * (OSK_HOLD_POLLS + OSK_GAP_POLLS); i++)
    {
        mods = 0; memset(keys, 0, 6);
        bool p = osk_typer_poll(&t, &mods, keys);
        if (p) { down++; started = 1; }
        else if (started && down > 0 && down < 2 * OSK_HOLD_POLLS) up_between++;
    }
    CHECK(down == 2 * OSK_HOLD_POLLS);
    CHECK(up_between >= OSK_GAP_POLLS);

    // the typer adds to keys that are already down and uses a free slot
    osk_typer_init(&t); osk_typer_push(&t, "b");
    mods = 0; memset(keys, 0, 6); keys[0] = 0x28; keys[1] = 0x2C;
    CHECK(osk_typer_poll(&t, &mods, keys) && keys[0] == 0x28 && keys[1] == 0x2C && keys[2] == 0x05);

    // the queue holds what fits and drops the rest
    osk_typer_init(&t);
    char big[OSK_QUEUE_MAX * 2 + 1];
    memset(big, 'x', sizeof(big) - 1); big[sizeof(big) - 1] = '\0';
    int queued = osk_typer_push(&t, big);
    CHECK(queued == OSK_QUEUE_MAX - 1 && osk_typer_pending(&t) == OSK_QUEUE_MAX - 1);

    if (fails) { printf("%d check(s) failed\n", fails); return 1; }
    printf("osk_core: all checks passed\n");
    return 0;
}
