/* input.c - the input buffer of more/less: expansion, rows, loading.
 *
 * Source text is expanded into the display buffer `text` (tabs to
 * spaces, control characters to caret notation, code points that can
 * break a terminal to a dim <U+XXXX>) while `offsets` maps each display
 * character back to its source position for the percentage. `starts`
 * and `rowln` index the screen rows and their logical line numbers.
 * Files are loaded lazily by fill() so backward movement works on
 * streams that cannot be rewound.
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "pager.h"

void *grow(void *p, long n)
{
    void *q = realloc(p, n);
    if (!q) {
        restore();
        fprintf(stderr, "more: out of memory\n");
        exit(1);
    }
    return q;
}

static void appendc(int c, int a)
{
    if (length + 1 >= capacity) {
        capacity = capacity ? capacity * 2 : 8192;
        text = grow(text, capacity);
        attr = grow(attr, capacity);
        offsets = grow(offsets, capacity * sizeof(long));
    }
    offsets[length] = consumed - 1;
    attr[length] = a;
    text[length++] = c;
    text[length] = 0;
}

int control(int c)
{
    return c < 32 || (c >= 127 && c <= 159);
}

/* code points that may move the cursor, re-order text or mark a binary
 * file; shown as a dim <U+XXXX> instead of reaching the terminal */
static int dangerous(int c)
{
    if (c < 0) return 1;
    return (c >= 0x200B && c <= 0x200F) || c == 0x2028 || c == 0x2029
        || (c >= 0x202A && c <= 0x202E) || (c >= 0x2060 && c <= 0x2069)
        || c == 0xFEFF;
}

static void expand(int c)
{
    if (c == '\n') { appendc(c, 0); column = 0; }
    else if (c == '\t') {
        do { appendc(' ', 0); column++; } while (column % 8);
    } else if (dangerous(c)) {
        char esc[9] = { '<', 'U', c < 0 ? '-' : '+' };
        unsigned v = c < 0 ? -c : c;
        for (int i = 6; i >= 3; i--) { esc[i] = "0123456789ABCDEF"[v % 16]; v /= 16; }
        esc[7] = '>';
        for (int i = 0; i < 8; i++) { appendc(esc[i], 1); column++; }
    } else if (control(c)) {
        appendc('^', 0);
        appendc(c == 127 ? '?' : c >= 128 ? c - 128 + 64 : c + 64, 0);
        column += 2;
    } else { appendc(c, 0); column++; }
}

static void addrow(long pos, long ln)
{
    if (count == rowcap) {
        rowcap = rowcap ? rowcap * 2 : 1024;
        starts = grow(starts, rowcap * sizeof(long));
        rowln = grow(rowln, rowcap * sizeof(long));
    }
    starts[count] = pos;
    rowln[count] = ln;
    count++;
}

/* index screen rows; -S makes rows whole logical lines instead of
 * wrapping at the content width (-N takes six columns for numbers) */
void index_rows(int full)
{
    long begin = 0, ln = 1;
    int col = 0;
    int vc = cols - (nums ? 6 : 0);
    if (vc < 1) vc = 1;
    if (full) count = 0;
    else if (count) { begin = starts[--count]; ln = rowln[count]; }
    for (long i = begin; i < length; i++) {
        if (text[i] == '\n') {
            addrow(begin, ln++);
            begin = i + 1;
            col = 0;
        } else if (!chop && ++col == vc) {
            addrow(begin, ln);
            begin = i + 1;
            if (begin < length && text[begin] == '\n') { i++; begin++; ln++; }
            col = 0;
        }
    }
    if (begin < length) addrow(begin, ln);
}

void load(void)
{
    char buf[2048];
    long n = read(input, buf, sizeof buf);
    if (n <= 0) {
        ended = 1;
        if (n < 0) { message = "read error"; ioerr = 1; }
    } else {
        for (long i = 0; i < n; i++) { consumed++; expand(buf[i]); }
    }
    index_rows(0);
}

void fill(long want)
{
    while (!ended && count <= want) load();
}
