/* more/less - page files or standard input in a terminal.
 *
 * Installed as /bin/more and /bin/less; argv[0] picks the behaviour.
 * more is the simple pager: Space/f a page, Enter/j a line, b/k back,
 * g/G start/end, /text and n search, :n/:p switch files, h keys, q
 * quits. less adds option parsing (-N line numbers, -S chop long
 * lines, -i ignore case, +/text and +N starts), arrow/PgUp/PgDn/
 * Home/End keys, ?text and N backward search with matches in reverse
 * video, Left/Right sideways scrolling under -S, and F following a
 * growing file like tail -f. Neither quits by itself; q quits.
 *
 * Keys come from /dev/tty so piped input still pages; with output
 * redirected the input is copied through unchanged. See docs/OS.md.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <signal.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <poll.h>
#include "pager.h"

struct termios saved;
int tty = -1, active, rows = 24, cols = 80, input = -1, ended, help, ioerr, isreg;
int lessmode, nums, chop, icase, searched, lastdir = 1;
long hscroll, length, capacity, column, count, rowcap, top, shown;
long consumed, size, matchpos = -1, patlen;
char *text, *attr, *message = "", pattern[256];
long *offsets, *starts, *rowln;

void restore(void)
{
    if (!active) return;
    tcsetattr(tty, TCSANOW, &saved);
    write(1, "\033[0m\033[?25h\033[?1049l", sizeof "\033[0m\033[?25h\033[?1049l" - 1);
    active = 0;
}

static void interrupted(int sig)
{
    restore();
    _exit(128 + sig);
}

int key(void)
{
    char c;
    if (read(tty, &c, 1) != 1) return -1;
    if (!lessmode || c != 27) return c;
    struct pollfd pf = { tty, POLLIN, 0 };
    char s[2];
    for (int n = 0; n < 2; n++)
        if (poll(&pf, 1, 50) <= 0 || read(tty, s + n, 1) != 1) return 27;
    if (s[0] == 'O') return s[1] == 'H' ? K_HOME : s[1] == 'F' ? K_END : 27;
    if (s[0] != '[') return 27;
    switch (s[1]) {
    case 'A': return K_UP;
    case 'B': return K_DOWN;
    case 'C': return K_RIGHT;
    case 'D': return K_LEFT;
    case 'H': return K_HOME;
    case 'F': return K_END;
    }
    if (s[1] >= '1' && s[1] <= '8') {
        char t;
        if (poll(&pf, 1, 50) <= 0 || read(tty, &t, 1) != 1 || t != '~') return 27;
        switch (s[1]) {
        case '1': case '7': return K_HOME;
        case '4': case '8': return K_END;
        case '5': return K_PGUP;
        case '6': return K_PGDN;
        }
    }
    return 27;
}

int open_input(char *name)
{
    struct stat st;
    int fd = name && strcmp(name, "-") ? open(name, O_RDONLY) : 0;   /* "-" is standard input */
    if (fd < 0) { perror(name); return -1; }
    if (fstat(fd, &st) == 0 && S_ISDIR(st.st_mode)) {
        fprintf(stderr, "more: %s: is a directory\n", name ? name : "stdin");
        if (fd) close(fd);
        return -1;
    }
    isreg = fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
    size = isreg ? st.st_size : -1;
    return fd;
}

int copy(int fd)
{
    char buf[4096];
    long n;
    while ((n = read(fd, buf, sizeof buf)) > 0) {
        long off = 0;
        while (off < n) {
            long k = write(1, buf + off, n - off);
            if (k <= 0) return 1;
            off += k;
        }
    }
    return n < 0;
}

/* F: keep the last page on screen while the file grows (tail -f).
 * Any key but q leaves follow mode; q and ^C leave the program. */
int follow(char *name)
{
    while (!ended) load();
    top = count > rows - 1 ? count - rows + 1 : 0;
    draw(name);
    struct pollfd pf[2];
    for (;;) {
        int nfd = 1;
        pf[0].fd = tty;
        pf[0].events = POLLIN;
        pf[0].revents = 0;
        if (!isreg) {
            pf[1].fd = input;
            pf[1].events = POLLIN;
            pf[1].revents = 0;
            nfd = 2;
        }
        if (poll(pf, nfd, 500) < 0) return 0;
        if (pf[0].revents & POLLIN) {
            int c = key();
            return c == 'q' || c == 3;
        }
        if (isreg || (pf[1].revents & POLLIN)) {
            long was = length;
            load();
            if (ioerr) return 0;
            if (length > was) {
                top = count > rows - 1 ? count - rows + 1 : 0;
                draw(name);
            }
        }
        ended = 0;
    }
}

/* the top row showing logical line n (for +N) */
static void startat(long n)
{
    while (!ended && (!count || rowln[count - 1] < n)) load();
    top = 0;
    while (top < count && rowln[top] < n) top++;
    if (top >= count && count) top = count - 1;
}

static void usage(char *name)
{
    if (strstr(name, "less"))
        fprintf(stderr, "usage: less [-NSi] [+N | +/text] [file ...]\n"
                        "  -N line numbers, -S chop long lines, -i ignore case in searches;\n"
                        "  keys: h inside less\n");
    else
        fprintf(stderr, "usage: more [file ...]   (a file named - is standard input; h inside more for keys)\n");
}

int main(int argc, char **argv)
{
    char *base = strrchr(argv[0], '/');
    base = base ? base + 1 : argv[0];
    lessmode = strstr(base, "less") != NULL;
    char **args = grow(0, argc * sizeof(char *));
    int nf = 0;
    long startline = 0;
    int dosearch = 0;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (!strcmp(a, "--help")) { usage(base); return 0; }
        if (a[0] == '-' && a[1]) {
            for (int k = 1; a[k]; k++) {
                if (lessmode && a[k] == 'N') nums = 1;
                else if (lessmode && a[k] == 'S') chop = 1;
                else if (lessmode && a[k] == 'i') icase = 1;
                else {
                    fprintf(stderr, "%s: unknown option -%c\n", base, a[k]);
                    usage(base);
                    return 2;
                }
            }
        } else if (lessmode && a[0] == '+') {
            if (a[1] == '/') {
                strncpy(pattern, a + 2, sizeof pattern - 1);
                dosearch = 1;
            } else startline = atol(a + 1);
        } else args[nf++] = a;
    }
    /* no file and the terminal on standard input: there is nothing to
     * page, and reading it would take the keys meant for the pager */
    if (!nf && isatty(0)) {
        if (lessmode) fprintf(stderr, "Missing filename (\"less --help\" for help)\n");
        else usage(base);
        return 1;
    }
    int files = nf ? nf : 1, current = 0, rc = 0;
    if (!isatty(1)) {
        for (int i = 0; i < files; i++) {
            int fd = open_input(nf ? args[i] : NULL);
            if (fd < 0) { rc = 1; continue; }
            if (copy(fd)) rc = 1;
            if (fd) close(fd);
        }
        return rc;
    }
    tty = open("/dev/tty", O_RDONLY);
    if (tty < 0 || tcgetattr(tty, &saved) < 0) { perror("more: /dev/tty"); return 1; }
    signal(SIGINT, interrupted);
    signal(SIGTERM, interrupted);
    signal(SIGHUP, interrupted);
    struct termios raw = saved;
    raw.c_lflag &= ~(ICANON | ECHO);
    raw.c_cc[VMIN] = 1;
    raw.c_cc[VTIME] = 0;
    active = 1;
    if (tcsetattr(tty, TCSANOW, &raw) < 0) { restore(); return 1; }
    printf("\033[?1049h\033[?25l");
    fflush(stdout);
    for (;;) {
        char *name = nf ? args[current] : NULL;
        input = open_input(name);
        if (input < 0) { rc = 1; if (++current < files) continue; break; }
        length = column = count = top = consumed = ended = 0;
        hscroll = ioerr = 0;
        matchpos = -1;
        searched = 0;
        if (text) text[0] = 0;
        message = "";
        if (startline) { startat(startline); startline = 0; }
        if (dosearch) { dosearch = 0; top = 0; runsearch(0, 1); }
        int change = 0, quit = 0;
        while (!change && !quit) {
            draw(name ? name : "stdin");
            message = "";
            int c = key();
            help = 0;
            if (c != 'n' && c != 'N' && c != '/' && c != '?') matchpos = -1;
            if (c < 0 || c == 'q' || c == 3) quit = 1;
            else if (c == ' ' || c == 'f' || c == K_PGDN) { if (shown < count) top += rows - 1; }
            else if (c == '\r' || c == '\n' || c == 'j' || c == K_DOWN) { if (shown < count) top++; }
            else if (c == 'b' || c == K_PGUP || (!lessmode && c == 'k')) {
                top -= rows - 1;
                if (top < 0) top = 0;
            }
            else if (c == 'k' || c == K_UP) { if (top > 0) top--; }
            else if (c == 'g' || c == K_HOME) top = 0;
            else if (c == 'G' || c == K_END) {
                while (!ended) load();
                top = count > rows - 1 ? count - rows + 1 : 0;
            }
            else if (lessmode && chop && c == K_RIGHT) hscroll += 8;
            else if (lessmode && chop && c == K_LEFT) { hscroll -= 8; if (hscroll < 0) hscroll = 0; }
            else if (c == '/') search(1, 1);
            else if (lessmode && c == '?') search(1, -1);
            else if (c == 'n') search(0, lastdir);
            else if (lessmode && c == 'N') search(0, -lastdir);
            else if (lessmode && c == 'F') { if (follow(name ? name : "stdin")) quit = 1; }
            else if (c == 'h') help = 1;
            else if (c == ':') {
                c = key();
                if (c == 'n' && current + 1 < files) change = 1;
                if (c == 'p' && current > 0) change = -1;
            }
        }
        if (input) close(input);
        if (quit) break;
        current += change;
    }
    restore();
    close(tty);
    free(text);
    free(attr);
    free(offsets);
    free(starts);
    free(rowln);
    free(args);
    return rc;
}
