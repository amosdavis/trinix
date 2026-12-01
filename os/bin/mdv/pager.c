/* pager.c - mdv FILE...: read documentation written in Markdown, laid
 * out for the terminal (render.c), with more's keys: Space/f/PgDn a
 * page, b/PgUp back, Enter/j/Down and k/Up a line, g/Home and G/End,
 * /text and n to search, :n and :p the next and previous file, h help,
 * q quit. Not on a terminal it prints the laid-out text (80 columns,
 * or -w N) and ends. deco opens *.md files with it. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>
#include <signal.h>
#include <sys/ioctl.h>
#include "mdv.h"

#define MAXW 100                    /* text wider than this is hard to read */

static struct termios saved;
static int tty, rows = 24, cols = 80;
static long top;
static char *text;
static long textn;
static char pat[128], msg[160];

/* one code point out: the machine's own character on trivm, UTF-8 elsewhere */
void putcp(int c)
{
#ifdef __trivm__
    putchar(c);
#else
    if (c < 0x80) putchar(c);
    else if (c < 0x800) { putchar(0xC0 | (c >> 6)); putchar(0x80 | (c & 0x3F)); }
    else if (c < 0x10000) { putchar(0xE0 | (c >> 12)); putchar(0x80 | ((c >> 6) & 0x3F)); putchar(0x80 | (c & 0x3F)); }
    else { putchar(0xF0 | (c >> 18)); putchar(0x80 | ((c >> 12) & 0x3F)); putchar(0x80 | ((c >> 6) & 0x3F)); putchar(0x80 | (c & 0x3F)); }
#endif
}

static void style(int a)
{
    printf("\033[0");
    if (a & (A_BOLD | A_HEAD)) printf(";1");
    if (a & (A_DIM | A_BORDER)) printf(";2");
    if (a & (A_UNDER | A_LINK)) printf(";4");
    if (a & A_HEAD) printf(";33");
    else if (a & A_CODE) printf(";36");
    else if (a & A_LINK) printf(";34");
    printf("m");
}

static void putline(struct line *l, int width)
{
    int a = 0;
    for (int k = 0; k < l->n && k < width; k++) {
        if (l->v[k].a != a) { style(l->v[k].a); a = l->v[k].a; }
        putcp(l->v[k].c);
    }
    printf("\033[0m\033[K");
}

static int readfile(char *name)
{
    int fd = strcmp(name, "-") ? open(name, O_RDONLY) : 0;
    long cap = 65536, n;
    if (fd < 0) { perror(name); return -1; }
    free(text);
    text = malloc(cap);
    textn = 0;
    while ((n = read(fd, text + textn, cap - textn)) > 0) {
        textn += n;
        if (textn == cap) text = realloc(text, cap *= 2);
    }
    if (fd) close(fd);
    return 0;
}

static void size(void)
{
    struct winsize ws;
    if (ioctl(1, TIOCGWINSZ, &ws) == 0 && ws.ws_row > 1 && ws.ws_col > 0) { rows = ws.ws_row; cols = ws.ws_col; }
}

static void restore(void)
{
    if (!tty) return;
    printf("\033[0m\033[?1049l");
    fflush(stdout);
    tcsetattr(0, TCSANOW, &saved);
}

/* ^C, a kill: the terminal back as it was, then die of the signal */
static void on_signal(int sig)
{
    static char back[] = "\033[0m\033[?1049l";
    write(1, back, sizeof back - 1);
    tcsetattr(0, TCSANOW, &saved);
    signal(sig, SIG_DFL);
    kill(getpid(), sig);
}

static int key(void)
{
    char c;
    if (read(0, &c, 1) != 1) return 'q';
    if (c != 27) return c;
    char s[4] = { 0 };
    if (read(0, s, 1) != 1 || (s[0] != '[' && s[0] != 'O')) return 27;
    if (read(0, s + 1, 1) != 1) return 27;
    if (s[1] == 'A') return 'k';
    if (s[1] == 'B') return 'j';
    if (s[1] == 'H') return 'g';
    if (s[1] == 'F') return 'G';
    if (s[1] >= '1' && s[1] <= '6') {
        read(0, s + 2, 1);
        if (s[1] == '5') return 'b';
        if (s[1] == '6') return 'f';
        if (s[1] == '1') return 'g';
        if (s[1] == '4') return 'G';
    }
    return 0;
}

/* does line l hold pat? */
static int holds(struct line *l)
{
    int n = (int)strlen(pat);
    for (int k = 0; k + n <= l->n; k++) {
        int j = 0;
        while (j < n && l->v[k + j].c == (unsigned char)pat[j]) j++;
        if (j == n) return 1;
    }
    return 0;
}

static void prompt(char *p, char *buf, int max)
{
    int n = 0;
    printf("\033[%d;1H\033[0m\033[K%s", rows, p);
    fflush(stdout);
    for (;;) {
        char c;
        if (read(0, &c, 1) != 1 || c == '\r' || c == '\n') break;
        if ((c == 127 || c == 8) && n > 0) { n--; printf("\b \b"); }
        else if (c == 27) { n = 0; break; }
        else if (c >= ' ' && n < max - 1) { buf[n++] = c; putchar(c); }
        fflush(stdout);
    }
    buf[n] = 0;
}

static void draw(char *name, int help)
{
    int body = rows - 1;
    printf("\033[0m\033[H\033[2J");     /* the default colors first: deco leaves its own */
    if (help) {
        char *h[] = { "Space/f/PgDn  next page      b/PgUp     page back",
                      "Enter/j/Down  next line      k/Up       line back",
                      "g/Home        start          G/End      end",
                      "/text         search         n          next match",
                      ":n  :p        next, previous file        q  quit", 0 };
        for (int i = 0; h[i] && i < body; i++) printf("\033[%d;1H%s", i + 1, h[i]);
    } else
        for (int r = 0; r < body && top + r < nout; r++) {
            printf("\033[%d;1H", r + 1);
            putline(&out[top + r], cols);
        }
    long pct = nout ? (top + body >= nout ? 100 : (top + body) * 100 / nout) : 100;
    printf("\033[%d;1H\033[7m %s  %ld%%%s%s \033[0m\033[K", rows, name, pct, *msg ? "  " : "", msg);
    fflush(stdout);
    msg[0] = 0;
}

/* show one file: returns 'n' or 'p' for the next or previous, 'q' to quit */
static int show(char *name)
{
    int width = 0, help = 0;
    top = 0;
    for (;;) {
        size();
        if (cols != width) {
            long frac = nout ? top * 1000 / nout : 0;
            render(text, textn, cols < MAXW ? cols : MAXW);
            width = cols;
            top = frac * nout / 1000;
        }
        int body = rows - 1;
        long last = nout > body ? nout - body : 0;
        if (top > last) top = last;
        if (top < 0) top = 0;
        draw(name, help);
        int c = key();
        if (help) { help = 0; continue; }
        if (c == 'q' || c == 'Q') return 'q';
        else if (c == ' ' || c == 'f' || c == 6) top += body - 1;
        else if (c == 'b' || c == 2) top -= body - 1;
        else if (c == 'j' || c == '\r' || c == '\n' || c == 14) top++;
        else if (c == 'k' || c == 16) top--;
        else if (c == 'g' || c == '<') top = 0;
        else if (c == 'G' || c == '>') top = last;
        else if (c == 'h' || c == '?') help = 1;
        else if (c == ':') {
            char b[8];
            prompt(":", b, sizeof b);
            if (b[0] == 'n' || b[0] == 'p' || b[0] == 'q') return b[0];
        } else if (c == '/' || c == 'n') {
            if (c == '/') prompt("/", pat, sizeof pat);
            if (!pat[0]) continue;
            long l = top + 1;
            while (l < nout && !holds(&out[l])) l++;
            if (l < nout) top = l;
            else snprintf(msg, sizeof msg, "not found: %s", pat);
        }
    }
}

int main(int argc, char **argv)
{
    int i = 1, width = 80;
    if (i + 1 < argc && !strcmp(argv[i], "-w")) { width = atoi(argv[i + 1]); i += 2; }
    if (i >= argc) { fprintf(stderr, "usage: mdv [-w N] FILE.md...\n"); return 2; }
    tty = isatty(0) && isatty(1);
    if (!tty) {                                        /* laid out, printed */
        for (; i < argc; i++) {
            if (readfile(argv[i]) < 0) return 1;
            render(text, textn, width);
            for (long l = 0; l < nout; l++) {
                for (int k = 0; k < out[l].n; k++) putcp(out[l].v[k].c);
                putchar('\n');
            }
        }
        return 0;
    }
    struct termios raw;
    tcgetattr(0, &saved);
    raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGQUIT, on_signal);
    signal(SIGHUP, on_signal);
    tcsetattr(0, TCSANOW, &raw);
    printf("\033[?1049h\033[0m");
    int first = i, f = i;
    while (f >= first && f < argc) {
        if (readfile(argv[f]) < 0) { f++; continue; }
        int r = show(argv[f]);
        if (r == 'q') break;
        f += r == 'p' ? (f > first ? -1 : 0) : 1;
    }
    restore();
    return 0;
}
