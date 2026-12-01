/* screen.c - the frame of more/less: size, drawing, help, status.
 *
 * draw() repaints the whole alternate screen: rows from the index
 * (numbered with -N, chopped and scrolled sideways with -S), search
 * matches in reverse video (less), <U+XXXX> escapes dim, and a
 * reverse-video status line with the name, percentage and messages.
 */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/ioctl.h>
#include "pager.h"

static void dimensions(void)
{
    struct winsize ws;
    int previous = cols;
    long pos = count && top < count ? starts[top] : 0;
    if (ioctl(1, TIOCGWINSZ, &ws) == 0) {
        rows = ws.ws_row > 1 ? ws.ws_row : 2;
        cols = ws.ws_col > 0 ? ws.ws_col : 80;
    }
    if (cols != previous) index_rows(1);
    top = 0;
    while (top + 1 < count && starts[top + 1] <= pos) top++;
}

void safe(char *s, int limit)
{
    int used = 0;
    for (; *s && used < limit; s++) {
        int c = *s;
        if (control(c)) {
            putchar('^');
            used++;
            if (used == limit) break;
            putchar(c < 0 || c == 127 ? '?' : c >= 128 ? c - 128 + 64 : c + 64);
        } else putchar(c);
        used++;
    }
}

static void row(long s, long e, int vc)
{
    long p = s + (chop ? hscroll : 0);
    long ms = -1, me = -1;
    if (searched && lessmode) {
        long lo = s - patlen + 1;
        if (lo < 0) lo = 0;
        ms = nextin(lo, e);
        if (ms >= 0) me = ms + patlen;
    }
    int inv = 0, dim = 0, printed = 0;
    if (ms >= 0 && ms < p && p < me) { printf("\033[7m"); inv = 1; }
    for (; printed < vc && p < e; p++) {
        if (inv && p == me) {
            printf("\033[27m");
            inv = 0;
            ms = nextin(p, e);
            me = ms < 0 ? -1 : ms + patlen;
        }
        if (!inv && p == ms) { printf("\033[7m"); inv = 1; }
        int d = attr[p];
        if (d != dim) { printf(dim ? "\033[22m" : "\033[2m"); dim = d; }
        putchar(text[p]);
        printed++;
    }
    if (inv) printf("\033[27m");
    if (dim) printf("\033[22m");
}

void draw(char *name)
{
    dimensions();
    fill(top + rows - 1);
    int vc = cols - (nums ? 6 : 0);
    if (vc < 1) vc = 1;
    printf("\033[H\033[2J");
    shown = top;
    for (int r = 0; r < rows - 1 && shown < count; r++, shown++) {
        long s = starts[shown], e = s;
        while (e < length && text[e] != '\n') e++;
        printf("\033[%d;1H", r + 1);
        if (nums) {
            if (s == 0 || text[s - 1] == '\n') printf("%5ld ", rowln[shown]);
            else printf("      ");
        }
        row(s, e, vc);
    }
    if (help) {
        char *more_keys[] = { "Space/f next page, Enter/j line", "b/k back page, g/G start/end",
                              "/text search, n next match", ":n next file, :p previous file", "q quit, h help" };
        char *less_keys[] = { "Space/f/PgDn page, Enter/j/Down line, k/Up back",
                              "b/PgUp page back, g/Home start, G/End end",
                              "/text forward, ?text back, n/N repeat, F follow",
                              "-N numbers, -S chop + Left/Right, -i ignore case",
                              ":n next file, :p previous file, q quit, h help" };
        char **keys = lessmode ? less_keys : more_keys;
        printf("\033[H\033[2J");
        for (int i = 0; i < 5 && i < rows - 1; i++) {
            printf("\033[%d;1H", i + 1);
            safe(keys[i], cols);
        }
    }
    char status[512], percent[32] = "";
    if (size >= 0) {
        long end = shown < count ? offsets[starts[shown]] : consumed;
        long pct = size ? end * 100 / size : 100;
        if (pct > 100) pct = 100;
        snprintf(percent, sizeof percent, " %ld%%", pct);
    }
    snprintf(status, sizeof status, "%s%s%s%s", percent,
             ended && shown >= count ? " (END)" : "", *message ? " - " : "", message);
    printf("\033[%d;1H\033[7m", rows);
    int room = cols - 1 - (int)strlen(status);
    if (room > 0) safe(name, room);
    safe(status, cols - 1);
    printf("\033[0m\033[K");
    fflush(stdout);
}
