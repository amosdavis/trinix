/* search.c - pattern input and searching in more/less.
 *
 * The pattern is typed on the status line after / (forward) or ?
 * (backward, less only); n repeats in the same direction, N reverses
 * it. Matches are looked up in the display buffer (what you see is
 * what matches), -i folds case, and runsearch() loads more input until
 * the match or EOF.
 */
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "pager.h"

static int letter(int c)
{
    return icase ? tolower(c) : c;
}

static int at(long p, long to)
{
    if (p + patlen > to) return 0;
    for (long i = 0; i < patlen; i++)
        if (letter(text[p + i]) != letter(pattern[i])) return 0;
    return 1;
}

/* first match in [from, to), or -1 */
long nextin(long from, long to)
{
    for (long i = from; i < to; i++)
        if (at(i, to)) return i;
    return -1;
}

/* last match starting before `before`, or -1 */
static long previn(long before)
{
    long last = -1;
    if (before > length) before = length;
    for (long i = 0; i < before; i++)
        if (at(i, length)) last = i;
    return last;
}

void runsearch(long begin, int dir)
{
    if (!pattern[0]) { message = "no search pattern"; return; }
    patlen = strlen(pattern);
    long hit = -1;
    if (dir > 0) {
        while ((hit = nextin(begin, length)) < 0 && !ended) load();
    } else {
        while (!ended) load();
        hit = previn(begin);
    }
    if (hit < 0) { message = "pattern not found"; return; }
    matchpos = hit;
    searched = 1;
    lastdir = dir;
    top = 0;
    while (top + 1 < count && starts[top + 1] <= hit) top++;
}

void search(int prompt, int dir)
{
    if (prompt) {
        char next[256];
        int n = 0;
        for (;;) {
            next[n] = 0;
            printf("\033[%d;1H\033[K%c", rows, dir > 0 ? '/' : '?');
            safe(next, cols - 2);
            fflush(stdout);
            int c = key();
            if (c < 0 || c == 27) return;
            if (c == '\n' || c == '\r') break;
            if (c == 8 || c == 127) { if (n) n--; }
            else if (!control(c) && n < (int)sizeof next - 1) next[n++] = c;
        }
        if (n) strcpy(pattern, next);
    }
    if (!pattern[0]) { message = "no search pattern"; return; }
    long begin;
    if (dir > 0)
        begin = !prompt && matchpos >= 0 ? matchpos + 1
              : top < count ? starts[top] + 1 : length;
    else
        begin = !prompt && matchpos >= 0 ? matchpos
              : top < count ? starts[top] : 0;
    runsearch(begin, dir);
}
