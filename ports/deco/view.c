#include <string.h>
#include <unistd.h>

#include "deco.h"
#include "rec.h"
#include "scr.h"

int viewfd;
int viewraw, viewhex, viewtabs; /* modes */
long viewseek;                  /* current seek for hex/text switches */
int viewhlen;                   /* number of bytes */
char viewsrch[SEARCHSZ];        /* search string */
char viewsbuf[SEARCHSZ];        /* search string buffer */
int viewsbsz;                   /* search string size */
REC *viewrec;

static int textview(char *filename);
static void viewhead(char *filename, int line, int col);
static int isbinary(int fd);

void viewfile(int d, char *filename)
{
    viewfd  = d;
    viewrec = RecOpen(viewfd, 0);
    if (!viewrec)
        return;
    viewseek = 0;
#ifdef __trinix__
    /* a binary file starts in the hex view; the setting (viewhex, the
     * "hex" option) stays as it was for the next file */
    int hexpref = viewhex;
    viewhex     = hexpref || isbinary(viewfd);
#endif
    viewhlen = (viewrec->size + hexcols() - 1) / hexcols();
    for (;;) {
        VClearBox(1, 0, LINES - 2, COLS);
        if (viewhex) {
            if (!hexview(filename))
                break;
            viewhex = 0;
        } else {
            if (!textview(filename))
                break;
            viewhex = 1;
        }
    }
    VClearBox(1, 0, LINES - 2, COLS);
    RecClose(viewrec);
#ifdef __trinix__
    viewhex = hexpref;
#endif
}

/* trinix: a file is binary when its first chunk holds a NUL, a
 * negative tryte or a control character other than tab, newline,
 * carriage return, form feed or escape */
static int isbinary(int fd)
{
    char buf[4096];
    int n, i, c;

    lseek(fd, 0L, 0);
    n = read(fd, buf, sizeof(buf));
    lseek(fd, 0L, 0);
    for (i = 0; i < n; ++i) {
        c = buf[i];
        if (c <= 0 || c == 0177)
            return (1);
        if (c < ' ' && c != '\t' && c != '\n' && c != '\r' && c != '\f' && c != '\033')
            return (1);
    }
    return (0);
}

static int textview(char *filename)
{
    register int baseline, basecol;
    int steplr, stepud; /* steps left-right and up-down, from the size */
    int hstep;          /* horizontal scroll step */
    int ccol;           /* cursor position */
    int sline, soff;    /* search position */

    baseline = basecol = 0;
    while (viewrec->lindex[baseline + 1].seek < viewseek)
        ++baseline;
    while (viewrec->lindex[baseline].seek + offset(baseline, basecol) + COLS / 2 < viewseek)
        basecol += COLS / 2;
    ccol  = 0;
    sline = soff = -1;
    for (;;) {
        drawkeys("Help||Raw|Hex|Top|Bottom|Search||Spaces|Quit|", 1);
        steplr = 8 + (COLS - 1) / 16 * 8; /* step left-right */
        stepud = LINES - 3;               /* step up-down */
        hstep  = COLS / 2;
        if (baseline > viewrec->len - (LINES - 2)) /* trinix: after a resize */
            baseline = viewrec->len - (LINES - 2);
        if (baseline < 0)
            baseline = 0;
        viewpage(baseline, basecol);
        for (;;) {
            viewhead(filename, baseline, basecol);
            if (sline >= baseline && sline < baseline + LINES - 2 && ccol >= basecol &&
                ccol < basecol + COLS)
                VMove(sline - baseline + 1, ccol - basecol);
            else {
                hidecursor();
                sline = soff = -1;
            }
            VSync();
            switch (KeyGet()) {
            case meta('A'): /* f1 */
                runhelp("view");
                continue;
            default:
                VBeep();
                continue;
            case cntrl(']'): /* redraw screen */
                VRedraw();
                continue;
            case KEY_RESIZE: /* trinix: terminal resized */
                break;
            case meta('C'): /* f3 - raw */
                viewraw ^= 1;
                break;
            case meta('D'): /* f4 - hex */
                viewseek = viewrec->lindex[baseline].seek + offset(baseline, basecol);
                return (1);
            case cntrl('C'):
            case cntrl('['):
            case meta('J'): /* f0 - quit */
                return (0);
            case meta('I'): /* f9 - spaces */
                viewtabs ^= 1;
                break;
            case meta('G'): { /* f7 - search */
                register char *p;

                if (!(p = getstring(SEARCHSZ - 1, viewsrch, " Search ", "Search for the string")))
                    continue;
                strcpy(viewsrch, p);
                if (sline < 0) {
                    sline = baseline;
                    soff  = offset(baseline, basecol) - 1;
                }
                if (search(p, sline, soff + 1, &sline, &soff)) {
                    if (baseline > sline || baseline + LINES - 2 <= sline)
                        baseline = sline;
                    if (baseline > viewrec->len - (LINES - 2))
                        baseline = viewrec->len - (LINES - 2);
                    if (baseline < 0)
                        baseline = 0;
                    ccol = column(sline, soff);
                    if (ccol >= hstep)
                        basecol = (ccol + strlen(p) - 1) / hstep * hstep - hstep;
                    else
                        basecol = 0;
                    break;
                } else
                    sline = soff = -1;
                continue;
            }
            case cntrl('E'):
            case meta('u'): /* up */
                if (baseline <= 0)
                    continue;
                --baseline;
                VDelLine(LINES - 2);
                VInsLine(1);
                viewline(baseline, basecol, 1);
                continue;
            case cntrl('M'):
            case cntrl('J'): /* down */
                if (basecol) {
                    basecol = 0;
                    break;
                }
                /* fall through */
            case cntrl('X'):
            case meta('d'): /* down */
                if (baseline >= viewrec->len - (LINES - 2))
                    continue;
                VDelLine(1);
                VInsLine(LINES - 2);
                viewline(++baseline + LINES - 3, basecol, LINES - 2);
                continue;
            case cntrl('F'):
            case cntrl('D'):
            case meta('r'): /* right */
                basecol += steplr;
                break;
            case cntrl('S'):
            case cntrl('A'):
            case cntrl('W'):
            case meta('l'): /* left */
                if ((basecol -= steplr) < 0)
                    basecol = 0;
                break;
            case cntrl('B'):
            case meta('n'): /* next page */
                if (baseline >= viewrec->len - (LINES - 2))
                    continue;
                baseline += stepud;
                if (baseline > viewrec->len - (LINES - 2))
                    baseline = viewrec->len - (LINES - 2);
                break;
            case cntrl('R'):
            case meta('p'): /* prev page */
                if (baseline <= 0)
                    continue;
                baseline -= stepud;
                if (baseline < 0)
                    baseline = 0;
                break;
            case meta('E'): /* top */
            case meta('h'): /* home */
                if (baseline == 0 && basecol == 0)
                    continue;
                baseline = basecol = 0;
                break;
            case meta('F'): /* bottom */
            case meta('e'): /* end */
                if (baseline >= viewrec->len - (LINES - 2) && basecol == 0)
                    continue;
                baseline = viewrec->len - (LINES - 2);
                basecol  = 0;
                break;
            }
            break;
        }
    }
}

static void viewhead(char *filename, int line, int col)
{
    register int i;

    VSetDim();
    VStandOut();
    VMove(0, 0);
    for (i = COLS; --i >= 0; VPutChar(' '))
        ;
    VMPutString(0, 1, "File ");
    VPutString(filename);
    VPrint("  Lines %-5d " UNITC "s %ld", viewrec->len, viewrec->size);
    VMove(0, COLS - 23);
    VPrint("Line %-5d Col %d", line + 1, col);
    VSetNormal();
    VStandEnd();
}

void viewpage(int line, int col)
{
    register int i;
    int len;

    len = viewrec->len - line;
    if (len > LINES - 2)
        len = LINES - 2;
    for (i = 0; i < len; ++i)
        viewline(i + line, col, i + 1);
}

void viewline(int line, int col, int scrline)
{
    register LINE *l;
    register char *p;
    char *e;
    register int len;

    VMove(scrline, 0); /* move to line */
    VClearLine();      /* clear it */
    l = RecGet(viewrec, line);
    if (!l || !l->len) /* get line */
        return;        /* check if empty */
    p   = l->ptr;      /* set ptr to line */
    e   = p + l->len;  /* set ptr to end */
    len = COLS;        /* width of print */
    if (col)
        p += offset(line, col);
    if (p >= e)
        return;
    while (--len >= 0 && p < e) /* print char loop */
        if (*p == '\t') {       /* print tab */
            if (viewtabs) {
                VSetDim();
                VPutChar('_');
                VSetNormal();
            }
            len = len / 8 * 8;
            VMove(scrline, COLS - len);
            ++p;
        } else if (*p == '\b' && !viewtabs && len < COLS - 1 && p < e - 1 && p[-1] != '\b' &&
                   p[1] != '\b') {
            VPutChar('\b'); /* backspace */
            ++len;
            ++p;
            VSetBold();
            viewchar(*p++);
            VSetNormal();
        } else
            viewchar(*p++); /* else print char */
    if (p < e) {            /* put tag */
        if (len < 0)
            VMove(scrline, COLS - 1);
        VSetBold();
        VPutChar('>'); /* "continued" */
        VSetNormal();
    } else if (l->noeoln) {
        VSetBold();
        VPutChar('\\'); /* "broken" */
        VSetNormal();
    }
}

void viewchar(int c)
{
    register int hibit;

    if (c == ' ') {
        if (viewhex || viewtabs) {
            VSetDim();
            VPutChar('.');
            VSetNormal();
        } else
            VPutChar(' ');
#ifdef __trivm__
    } else if (CH(c) >= ' ' && CH(c) != 0177 && !ISC1(CH(c))) {
        VPutChar(CH(c));               /* trinix: any codepoint is text */
#endif
    } else if (viewraw) {
        c = CH(c);
        if (c >= ' ')
            VPutChar(c);
        else {
            VSetDim();
            VPutChar((c + 0100) & 0177);
            VSetNormal();
        }
    } else {
        hibit = (c & 0200);
        if (hibit)
            VStandOut();
        c &= 0177;
        if (c >= ' ' && c <= '~')
            VPutChar(c);
        else {
            VSetDim();
            VPutChar((c + 0100) & 0177);
            VSetNormal();
        }
        if (hibit)
            VStandEnd();
    }
}

static int strequal(char *a, char *b, int n)
{
    for (;;) {
        if (--n < 0)
            return (1);
        if (*a++ != *b++)
            return (0);
    }
}

int search(char *str, int l, int c, int *pline, int *pcol)
{
    LINE *p;
    register char *s, *e;
    int len = strlen(str);

    for (; l < viewrec->len && (p = RecGet(viewrec, l)); ++l) {
        s = p->ptr;
        e = p->ptr + p->len - len + 1;
        if (c) {
            s += c;
            c = 0;
        }
        for (; s < e; ++s)
            if (strequal(s, str, len)) {
                *pline = l;
                *pcol  = s - p->ptr;
                return (1);
            }
    }
    error("String not found");
    return (0);
}

/*
 * Line L is to be printed on screen, shifted by N colunms.
 * Compute the line offset to start with.
 */
int offset(int l, int n)
{
    LINE *p;
    register char *s, *e;
    register int len;

    if (!(p = RecGet(viewrec, l)))
        return (0);
    s = p->ptr;
    e = s + p->len;
    for (len = 0; len < n && s < e; ++s) {
        if (*s == '\t') { /* handle tabs correctly */
            len = (len + 8) / 8 * 8;
            continue;
        }
        if (*s == '\b' && !viewtabs && len > 0 && s < e - 1 && s[-1] != '\b' && s[1] != '\b') {
            --len;
            continue;
        }
        ++len;
        if (len > n)
            break;
    }
    return (s - p->ptr);
}

/*
 * N bytes of line L are printed on screen.
 * Compute the number of columns it will take.
 */
int column(int l, int n)
{
    LINE *p;
    register char *s, *e;
    register int len;

    if (!(p = RecGet(viewrec, l)))
        return (0);
    if (n > p->len)
        n = p->len;
    s = p->ptr;
    e = s + n;
    /* count length of string as it appears on screen */
    for (len = 0; s < e; ++s)
        if (*s == '\t') /* handle tabs correctly */
            len = (len + 8) / 8 * 8;
        else if (*s == '\b' && !viewtabs && len > 0 && s < e - 1 && s[-1] != '\b' && s[1] != '\b')
            --len;
        else
            ++len;
    return (len);
}
