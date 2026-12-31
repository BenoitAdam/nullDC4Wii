// osk_core.h - an on-screen keyboard for the Dreamcast keyboard.
//
// Two small pieces with no libogc and no drawing in them:
//   OskState  a grid of keys moved with the D-pad: cursor, three pages (lower
//             case, upper case and shifted digits, other symbols), the text
//             being composed, and the text of each row for a software renderer
//   OskTyper  turns finished text into key presses a Dreamcast keyboard can
//             report: USB HID usage codes (what the Dreamcast keyboard sends,
//             US layout) plus the shift modifier, each key held for several
//             polls and released for several more so that a game polling at 60
//             or 30 Hz sees every key, even a repeated letter
// The overlay menu (wii_ingame_menu.cpp) drives the first and hands the text to
// the second, which drkMapleKeyboard.cpp merges into player 1's keyboard report.
//
// Host-testable: tests/osk_core_test.cpp.
#ifndef OSK_CORE_H
#define OSK_CORE_H

#include <stdint.h>
#include <string.h>

#define OSK_TEXT_MAX   48       // characters that can be composed at once
#define OSK_FUNC_KEYS  7        // SHIFT SYM SPACE BKSP ENTER OK CANCEL
#define OSK_MAX_ROWS   5        // 4 character rows + the function row at most
#define OSK_LINE_MAX   64

#define OSK_HID_SHIFT_MOD  0x02 // left shift in the HID modifier byte

enum { OSK_PAGE_LOWER = 0, OSK_PAGE_UPPER = 1, OSK_PAGE_SYMBOLS = 2, OSK_PAGES };
enum { OSK_EDITING = 0, OSK_DONE = 1, OSK_CANCELLED = 2 };
enum { OSK_KEY_SHIFT = 0, OSK_KEY_SYM, OSK_KEY_SPACE, OSK_KEY_BKSP, OSK_KEY_ENTER, OSK_KEY_OK, OSK_KEY_CANCEL };

// Character rows of each page (US layout: the upper page is what shift gives).
static const char *const kOskRows[OSK_PAGES][4] =
{
    { "1234567890", "qwertyuiop", "asdfghjkl'", "zxcvbnm,.-" },
    { "!@#$%^&*()", "QWERTYUIOP", "ASDFGHJKL\"", "ZXCVBNM<>_" },
    { "=+[]{}\\|;:", "/?`~", "", "" },
};
static const int kOskCharRows[OSK_PAGES] = { 4, 4, 2 };
static const char *const kOskFuncLabels[OSK_FUNC_KEYS] =
    { "SHIFT", "SYM", "SPACE", "BKSP", "ENTER", "OK", "CANCEL" };

struct OskState
{
    int  page;
    int  row, col;
    int  status;                 // OSK_EDITING / OSK_DONE / OSK_CANCELLED
    int  len;
    char text[OSK_TEXT_MAX + 1];
};

static inline void osk_init(OskState *s)
{
    memset(s, 0, sizeof(*s));
    s->page = OSK_PAGE_LOWER;
    s->row  = 1;                 // start on the letters
    s->status = OSK_EDITING;
}

static inline int osk_row_count(const OskState *s)      { return kOskCharRows[s->page] + 1; }
static inline int osk_func_row(const OskState *s)       { return kOskCharRows[s->page]; }
static inline int osk_row_len(const OskState *s, int r)
{
    return r == osk_func_row(s) ? OSK_FUNC_KEYS : (int)strlen(kOskRows[s->page][r]);
}

static inline void osk_clamp(OskState *s)
{
    int rows = osk_row_count(s);
    if (s->row < 0) s->row = 0;
    if (s->row >= rows) s->row = rows - 1;
    int len = osk_row_len(s, s->row);
    if (s->col >= len) s->col = len - 1;
    if (s->col < 0) s->col = 0;
}

// Moves the cursor; both directions wrap. Going up or down onto a shorter row
// keeps the column as far as the row reaches.
static inline void osk_move(OskState *s, int dx, int dy)
{
    int rows = osk_row_count(s);
    if (dy) s->row = (s->row + dy + rows) % rows;
    if (dx)
    {
        int len = osk_row_len(s, s->row);
        s->col = (s->col + dx + len) % len;
    }
    osk_clamp(s);
}

static inline void osk_add(OskState *s, char c)
{
    if (s->len < OSK_TEXT_MAX)
    {
        s->text[s->len++] = c;
        s->text[s->len] = '\0';
    }
}

static inline void osk_backspace(OskState *s)
{
    if (s->len > 0)
        s->text[--s->len] = '\0';
}

// A on the highlighted key.
static inline void osk_press(OskState *s)
{
    osk_clamp(s);
    if (s->row != osk_func_row(s))
    {
        osk_add(s, kOskRows[s->page][s->row][s->col]);
        return;
    }
    switch (s->col)
    {
    case OSK_KEY_SHIFT:
        s->page = (s->page == OSK_PAGE_LOWER) ? OSK_PAGE_UPPER : OSK_PAGE_LOWER;
        s->row  = osk_func_row(s);          // the function row is another index on another page
        break;
    case OSK_KEY_SYM:
        s->page = (s->page == OSK_PAGE_SYMBOLS) ? OSK_PAGE_LOWER : OSK_PAGE_SYMBOLS;
        s->row  = osk_func_row(s);
        break;
    case OSK_KEY_SPACE:  osk_add(s, ' ');  break;
    case OSK_KEY_BKSP:   osk_backspace(s); break;
    case OSK_KEY_ENTER:  osk_add(s, '\n'); break;
    case OSK_KEY_OK:     s->status = OSK_DONE;      break;
    case OSK_KEY_CANCEL: s->status = OSK_CANCELLED; break;
    }
    osk_clamp(s);
}

// Text of row `r` for a software renderer: every key three characters wide,
// the highlighted one in brackets. Returns the length.
static inline int osk_render_row(const OskState *s, int r, char *out, int cap)
{
    int n = 0;
    int len = osk_row_len(s, r);
    for (int c = 0; c < len; c++)
    {
        const bool sel = (r == s->row && c == s->col);
        char key[16];
        if (r == osk_func_row(s))
        {
            const char *l = kOskFuncLabels[c];
            int ll = (int)strlen(l);
            key[0] = sel ? '[' : ' ';
            memcpy(key + 1, l, ll);
            key[1 + ll] = sel ? ']' : ' ';
            key[2 + ll] = '\0';
        }
        else
        {
            key[0] = sel ? '[' : ' ';
            key[1] = kOskRows[s->page][r][c];
            key[2] = sel ? ']' : ' ';
            key[3] = '\0';
        }
        int kl = (int)strlen(key);
        if (n + kl + 1 >= cap)
            break;
        memcpy(out + n, key, kl);
        n += kl;
    }
    out[n] = '\0';
    return n;
}

// ---------------------------------------------------------------------------
// Typing
// ---------------------------------------------------------------------------

// ASCII character -> HID usage code and whether shift is needed (US layout).
// Returns false for characters with no key.
static inline bool osk_hid_for_char(char c, uint8_t *usage, bool *shift)
{
    static const char kShiftDigits[] = ")!@#$%^&*(";   // index = digit
    *shift = false;
    if (c >= 'a' && c <= 'z') { *usage = (uint8_t)(0x04 + (c - 'a')); return true; }
    if (c >= 'A' && c <= 'Z') { *usage = (uint8_t)(0x04 + (c - 'A')); *shift = true; return true; }
    if (c >= '1' && c <= '9') { *usage = (uint8_t)(0x1E + (c - '1')); return true; }
    if (c == '0')             { *usage = 0x27; return true; }
    for (int d = 0; d < 10; d++)
        if (c == kShiftDigits[d] && c != '\0')
        {
            *usage = (d == 0) ? 0x27 : (uint8_t)(0x1E + d - 1);
            *shift = true;
            return true;
        }
    switch (c)
    {
    case '\n': *usage = 0x28; return true;
    case '\t': *usage = 0x2B; return true;
    case ' ':  *usage = 0x2C; return true;
    case '-':  *usage = 0x2D; return true;
    case '_':  *usage = 0x2D; *shift = true; return true;
    case '=':  *usage = 0x2E; return true;
    case '+':  *usage = 0x2E; *shift = true; return true;
    case '[':  *usage = 0x2F; return true;
    case '{':  *usage = 0x2F; *shift = true; return true;
    case ']':  *usage = 0x30; return true;
    case '}':  *usage = 0x30; *shift = true; return true;
    case '\\': *usage = 0x31; return true;
    case '|':  *usage = 0x31; *shift = true; return true;
    case ';':  *usage = 0x33; return true;
    case ':':  *usage = 0x33; *shift = true; return true;
    case '\'': *usage = 0x34; return true;
    case '"':  *usage = 0x34; *shift = true; return true;
    case '`':  *usage = 0x35; return true;
    case '~':  *usage = 0x35; *shift = true; return true;
    case ',':  *usage = 0x36; return true;
    case '<':  *usage = 0x36; *shift = true; return true;
    case '.':  *usage = 0x37; return true;
    case '>':  *usage = 0x37; *shift = true; return true;
    case '/':  *usage = 0x38; return true;
    case '?':  *usage = 0x38; *shift = true; return true;
    }
    return false;
}

#define OSK_QUEUE_MAX   256
#define OSK_HOLD_POLLS  5       // polls a key is down
#define OSK_GAP_POLLS   5       // polls everything is up before the next key

struct OskTyper
{
    char     q[OSK_QUEUE_MAX];
    int      head, tail;        // ring, head = next to type
    int      phase;             // 0 idle, 1 key down, 2 gap
    int      left;              // polls left in this phase
    uint8_t  usage;
    bool     shift;
};

static inline void osk_typer_init(OskTyper *t) { memset(t, 0, sizeof(*t)); }

static inline int osk_typer_pending(const OskTyper *t)
{
    return (t->tail - t->head + OSK_QUEUE_MAX) % OSK_QUEUE_MAX;
}

static inline bool osk_typer_busy(const OskTyper *t)
{
    return t->phase != 0 || t->head != t->tail;
}

// Queues text to be typed. Characters with no key are skipped; what does not
// fit in the queue is dropped. Returns how many characters were queued.
static inline int osk_typer_push(OskTyper *t, const char *text)
{
    int n = 0;
    uint8_t u; bool sh;
    for (; text && *text; text++)
    {
        if (!osk_hid_for_char(*text, &u, &sh))
            continue;
        int next = (t->tail + 1) % OSK_QUEUE_MAX;
        if (next == t->head)
            break;
        t->q[t->tail] = *text;
        t->tail = next;
        n++;
    }
    return n;
}

// One keyboard poll. Adds the key being typed to `modifiers` / `keys` (the
// first free of the six slots) and advances the timing; leaves them alone
// between keys and when there is nothing to type. Returns true while it is
// pressing a key.
static inline bool osk_typer_poll(OskTyper *t, uint8_t *modifiers, uint8_t keys[6])
{
    if (t->phase == 0)
    {
        if (t->head == t->tail)
            return false;
        char c = t->q[t->head];
        t->head = (t->head + 1) % OSK_QUEUE_MAX;
        if (!osk_hid_for_char(c, &t->usage, &t->shift))
            return false;
        t->phase = 1;
        t->left  = OSK_HOLD_POLLS;
    }

    bool pressing = false;
    if (t->phase == 1)
    {
        for (int i = 0; i < 6; i++)
            if (keys[i] == 0) { keys[i] = t->usage; pressing = true; break; }
        if (t->shift)
            *modifiers |= OSK_HID_SHIFT_MOD;
        if (--t->left <= 0)
        {
            t->phase = 2;
            t->left  = OSK_GAP_POLLS;
        }
    }
    else if (--t->left <= 0)
    {
        t->phase = 0;
    }
    return pressing;
}

#endif
