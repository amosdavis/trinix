#include <string.h>
#include <unistd.h>
#include "deco.h"
#include "rec.h"
#include "scr.h"

#ifdef __trivm__
/* trinix: tryte codes in base 27 (see prhline) */
static char b27[] = "0123456789ABCDEFGHIJKLMNOPQ";
#define CODEW 4                    /* columns per code */
#define TEXTW 1                    /* columns per character */
#else
#define CODEW 3
#define TEXTW 2
#endif
#define HGROUP 8                            /* codes per group */
#define GETHEX(x) ((x) >= 'A' ? ((x) & 15) + 9 : (x) & 15)

static int hcols; /* codes per line: as many groups as COLS allows */

extern int viewfd;
extern int viewraw;             /* raw mode */
extern int viewhlen;            /* number of hex lines */
extern char viewsrch[SEARCHSZ]; /* search string */
extern char viewsbuf[SEARCHSZ]; /* search string buffer */
extern int viewsbsz;            /* search string size */
extern long viewseek;
extern REC *viewrec;

static void viewhhead(char *filename, int line);
static void viewhline(int line, int i);
static void viewhpage(int line);
static void prhline(char *p, int len);
#ifdef __trivm__
static void hexchar(int c);
#endif
static int hsearch(int l, int c, int *pline, int *pcol);
static int cvtsrch(char *from, char *to);

/* trinix: as many groups of codes as the screen's width allows, the
 * text column staying right after the code columns */
int hexcols(void)
{
    int n = COLS / (HGROUP * (CODEW + TEXTW)) * HGROUP;

    return (n > 0 ? n : HGROUP);
}

int hexview(char *filename) /* hexadecimal viewer */
{
    register int baseline;
    register char *p;
    int stepud;         /* step up-down */
    int sline, soff;    /* search position */
    int hexcursor;      /* hex cursor mode */

    hcols     = hexcols();
    baseline  = (viewseek + hcols - 1) / hcols;
    hexcursor = 0;
    sline = soff = -1;
    for (;;) {
        drawkeys("Help||Raw|Hex|Top|Bottom|Search|||Quit|", 1);
        stepud = LINES - 3;
        if (baseline > viewhlen - (LINES - 2)) /* trinix: after a resize */
            baseline = viewhlen - (LINES - 2);
        if (baseline < 0)
            baseline = 0;
        viewhpage(baseline);
        for (;;) {
            viewhhead(filename, baseline);
            if (sline >= baseline && sline < baseline + LINES - 2)
                VMove(sline - baseline + 1,
                      hexcursor ? soff * CODEW : soff * TEXTW + hcols * CODEW);
            else {
                hidecursor();
                sline = -1;
            }
            VSync();
            switch (KeyGet()) {
            case meta('A'): /* f1 */
                runhelp("hexview");
                continue;
            default:
                VBeep();
                continue;
            case cntrl('I'): /* hex/text cursor */
                hexcursor ^= 1;
                continue;
            case cntrl(']'): /* redraw screen */
                VRedraw();
                continue;
            case KEY_RESIZE: { /* trinix: terminal resized */
                long pos = baseline * (long)hcols;

                hcols    = hexcols();
                viewhlen = (viewrec->size + hcols - 1) / hcols;
                baseline = (int)(pos / hcols);
                break;
            }
            case meta('C'): /* f3 - raw */
                viewraw ^= 1;
                break;
            case meta('D'): /* f4 - hex */
                viewseek = baseline * (long)hcols;
                return (1);
            case cntrl('C'):
            case cntrl('['):
            case meta('J'): /* f0 - quit */
                return (0);
            case meta('u'): /* up */
                if (baseline <= 0)
                    continue;
                --baseline;
                VDelLine(LINES - 2);
                VInsLine(1);
                viewhline(baseline, 1);
                continue;
            case cntrl('M'): /* down */
            case cntrl('J'): /* down */
            case meta('d'):  /* down */
                if (baseline >= viewhlen - (LINES - 2))
                    continue;
                VDelLine(1);
                VInsLine(LINES - 2);
                viewhline(++baseline + LINES - 3, LINES - 2);
                continue;
            case meta('n'): /* next page */
                if (baseline >= viewhlen - (LINES - 2))
                    continue;
                baseline += stepud;
                if (baseline > viewhlen - (LINES - 2))
                    baseline = viewhlen - (LINES - 2);
                break;
            case meta('p'): /* prev page */
                if (baseline <= 0)
                    continue;
                baseline -= stepud;
                if (baseline < 0)
                    baseline = 0;
                break;
            case meta('E'): /* top */
            case meta('h'): /* home */
                if (baseline == 0)
                    continue;
                baseline = 0;
                break;
            case meta('F'): /* bottom */
            case meta('e'): /* end */
                if (baseline >= viewhlen - (LINES - 2))
                    continue;
                baseline = viewhlen - (LINES - 2);
                break;
            case meta('G'): /* f7 - search */
                if (!(p = getstring(SEARCHSZ - 1, viewsrch, " Search ", "Search for the string")))
                    continue;
                strcpy(viewsrch, p);
                viewsbsz = cvtsrch(viewsrch, viewsbuf);
                if (sline < 0) {
                    sline = baseline;
                    soff  = -1;
                }
                if (hsearch(sline, soff + 1, &sline, &soff)) {
                    if (baseline > sline || baseline + LINES - 2 <= sline)
                        baseline = sline;
                    if (baseline > viewhlen - (LINES - 2))
                        baseline = viewhlen - (LINES - 2);
                    if (baseline < 0)
                        baseline = 0;
                    break;
                }
                sline = -1;
                continue;
            }
            break;
        }
    }
}

static void viewhhead(char *filename, int line)
{
    register int i;

    VSetDim();
    VStandOut();
    VMove(0, 0);
    for (i = COLS; --i >= 0; VPutChar(' '))
        ;
    VMPutString(0, 1, "File ");
    VPutString(filename);
    VMove(0, 22);
    VPrint("Lines %-5d " UNITC "s %ld", viewrec->len, viewrec->size);
    VMove(0, COLS - 13);
    VPrint(UNITC " %ld", line * (long)hcols);
    VSetNormal();
    VStandEnd();
}

static void viewhline(int line, int i)
{
    char buf[256], *p;
    int n;

    lseek(viewfd, line * (long)hcols, 0);
    n = read(viewfd, buf, hcols);
    p = buf;
    VMove(i, 0); /* move to line */
    if (n > 0)
        prhline(p, n);
    VClearLine(); /* clear it */
}

static void viewhpage(int line)
{
    char buf[8192], *p;
    register int i;
    int n, want;

    lseek(viewfd, line * (long)hcols, 0);
    want = (unsigned)LINES * hcols;
    if (want > (int)sizeof(buf))
        want = sizeof(buf);
    n = read(viewfd, buf, want);
    p = buf;
    for (i = 1; i < LINES - 1; ++i, n -= hcols, p += hcols) {
        VMove(i, 0); /* move to line */
        if (n > 0)
            prhline(p, n);
        VClearLine(); /* clear rest of line */
    }
}

#ifdef __trivm__
/* trinix: a tryte is 9 trits, three digits in base 27 (0-9, A-Q):
 * hcols trytes as codes, then the hcols characters */

static void prhline(char *p, int len)
{
    register int i, c;

    if (len > hcols)
        len = hcols;
    for (i = 0; i < hcols; ++i)
        if (i < len) {
            c = p[i];
            if (c < 0)
                c += 19683;        /* the tryte unsigned: 0..19682 */
            VPutChar(b27[c / 729]);
            VPutChar(b27[c / 27 % 27]);
            VPutChar(b27[c % 27]);
            VPutChar(' ');
        } else {
            VPutChar(' ');
            VPutChar(' ');
            VPutChar(' ');
            VPutChar(' ');
        }
    for (i = 0; i < len; ++i)
        hexchar(*p++);
}

/* trinix: the text column shows printable ASCII only, as hexdump -C
 * does; any other tryte is a dim dot. Printing it as a code point (as
 * viewchar does) lets bidi controls, U+2028/2029, zero-width and wide
 * characters from a binary file break the terminal and the columns. */
static void hexchar(int c)
{
    c = CH(c);
    if (c >= ' ' && c < 0177)
        VPutChar(c);
    else {
        VSetDim();
        VPutChar('.');
        VSetNormal();
    }
}
#else

static void prhline(char *p, int len)
{
    register int i, c;

    if (len > hcols)
        len = hcols;
    for (i = 0; i < hcols; ++i)
        if (i < len) {
            c = p[i];
            VPutChar("0123456789abcdef"[c >> 4 & 0xf]);
            VPutChar("0123456789abcdef"[c & 0xf]);
            VPutChar(' ');
        } else {
            VPutChar(' ');
            VPutChar(' ');
            VPutChar(' ');
        }
    for (i = 0; i < len; ++i) {
        viewchar(*p++);
        if (i < len - 1)
            VPutChar(' ');
    }
}
#endif

static int hsearch(int l, int c, int *pline, int *pcol)
{
    char buf[2 * SEARCHSZ], *p;
    register char *s, *e;
    int n;

    for (;;) {
        lseek(viewfd, l * (long)hcols, 0);
        n = read(viewfd, buf, sizeof(buf));
        if (n <= 0)
            break;
        p = buf;
        e = buf + SEARCHSZ;
        for (s = p + c; s < e; ++s)
            if (!memcmp(s, viewsbuf, n < viewsbsz ? n : viewsbsz)) {
                *pline = l + (s - p) / hcols;
                *pcol  = (s - p) % hcols;
                return (1);
            }
        if (n < sizeof(buf))
            break;
        l += SEARCHSZ / hcols > 0 ? SEARCHSZ / hcols : 1;
        c = 0;
    }
    error("String not found");
    return (0);
}

static int cvtsrch(char *from, char *to)
{
    register int c, x, count;

    count = 0;
#ifdef __trivm__
    /* \xxx: a tryte code, three base-27 digits */
    for (count = 0; (c = *from++); *to++ = c, ++count)
        if (c == '\\' && *from && *from != '\\') {
            int k, v = 0;
            for (k = 0; k < 3 && *from; ++k, ++from) {
                char *d = strchr(b27, *from >= 'a' && *from <= 'q' ? *from - 32 : *from);
                if (!d)
                    break;
                v = v * 27 + (int)(d - b27);
            }
            c = v;
        } else if (c == '\\' && *from == '\\')
            ++from;
    return (count);
#endif
    for (count = 0; (c = *from++); *to++ = c, ++count)
        if (c == '\\' && (x = *from)) {
            ++from;
            if (x != '\\') {
                c = GETHEX(x);
                if ((x = *from) && x != '\\') {
                    ++from;
                    c = c << 4 | GETHEX(x);
                }
            }
        }
    return (count);
}
