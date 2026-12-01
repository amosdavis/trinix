#include <stdlib.h>
#include <string.h>

#include "deco.h"
#include "rec.h"
#include "scr.h"

static int editmodflg;

extern char viewsrch[SEARCHSZ]; /* search string */
extern int viewraw;             /* raw mode */
extern int viewtabs;            /* visible spaces mode */
extern int viewfd;              /* file descriptor */
extern REC *viewrec;

static void clearline(REC *r, int line);
static void joinlines(REC *r, int line);
static void breakline(REC *r, int line, int off);
static void cleartoeoln(REC *r, int line, int off);
static int wordend(LINE *p, int off);
static int wordbeg(LINE *p, int off);
static int ischar(int c);

static int charcode(int l, int n)
{
    LINE *p;

    p = RecGet(viewrec, l);
    if (!p)
        return (0);
    if (n >= p->len)
        return ('\n');
    return (CH(p->ptr[n]));
}

static void edithead(char *filename, int line, int col, int off)
{
    register int i;

    VSetDim();
    VStandOut();
    VMove(0, 0);
    for (i = COLS; --i >= 0; VPutChar(' '))
        ;
    VMPutString(0, 1, "File ");
    VPutString(filename);
    VPrint("  Lines %d", viewrec->len);
    VMove(0, COLS - 30);
    VPrint("Line %-5d Col %d", line + 1, col);
    i = charcode(line, off);
    VMove(0, COLS - 10);
    if (i)
        VPrint("Char 0%-3o", i);
    else
        VPrint("Char 0");
    VSetNormal();
    VStandEnd();
}

static int lastpos(int n)
{
    register LINE *p;

    p = RecGet(viewrec, n);
    if (!p)
        return (0);
    return (p->len);
}

void editfile(int d, char *filename, char *basename)
{
    register int baseline, basecol;
    int stepud, hstep;  /* steps up-down and sideways, from the size */
    int sline, soff;    /* search position */
    int ccol, lastccol, c;

    viewfd  = d;
    viewrec = RecOpen(d, 1);
    if (!viewrec)
        return;
    editmodflg = 0;
    if (viewrec->broken) {
        if (0 != getchoice(1, " Edit ", "File contains too long lines.", 0, " Break lines ",
                           " Cancel editing ", 0))
            return;
        RecBreak(viewrec);
        editmodflg = 1;
    }
    baseline = basecol = 0;
    sline = ccol = 0;
    VClearBox(1, 0, LINES - 2, COLS);
    for (;;) {
        drawkeys("Help|Save|Raw||Top|Bottom|Search|Home|Spaces|Quit|", 1);
        stepud = LINES - 3; /* step up-down */
        hstep  = COLS / 2;
        if (baseline > viewrec->len - (LINES - 2)) /* trinix: after a resize */
            baseline = viewrec->len - (LINES - 2);
        if (baseline < 0)
            baseline = 0;
        viewpage(baseline, basecol);
        for (;;) {
            soff = offset(sline, ccol);
            if (soff > lastpos(sline))
                --soff;
            lastccol = column(sline, soff);
            if (lastccol < basecol || lastccol >= basecol + COLS) {
                basecol = lastccol / hstep * hstep - hstep;
                if (basecol < 0)
                    basecol = 0;
                break;
            }
            edithead(basename, sline, lastccol, soff);
            VMove(sline - baseline + 1, lastccol - basecol);
            VSync();
            switch (c = KeyGet()) {
            case meta('A'): /* f1 */
                runhelp("edit");
                continue;
            case cntrl(']'): /* redraw screen */
                VRedraw();
                continue;
            case KEY_RESIZE: /* trinix: terminal resized */
                break;
            case cntrl('Q'):
            case cntrl('V'): /* quote next char */
                VPutString("\3\16#\2\17");
                ccol = column(sline, soff);
                VMove(sline - baseline + 1, ccol - basecol);
                VSync();
                c = KeyGetChar();
                goto inschar;
            case meta('b'): /* back space */
                if (soff) {
                    ccol       = column(sline, --soff);
                    editmodflg = 1;
                    RecDelChar(viewrec, sline, soff);
                    viewline(sline, basecol, sline - baseline + 1);
                    continue;
                }
                if (!sline)
                    continue;
                --sline;
                soff = lastpos(sline);
                ccol = column(sline, soff);
            join:
                editmodflg = 1;
                joinlines(viewrec, sline);
                RecDelLine(viewrec, sline + 1);
                if (ccol < basecol || ccol >= basecol + COLS) {
                    basecol = ccol < hstep ? 0 : ((ccol - hstep) / hstep * hstep);
                    break;
                }
                if (sline < baseline) {
                    --baseline;
                    viewline(baseline, basecol, 1);
                    continue;
                }
                if (sline < baseline + LINES - 4) {
                    if (soff)
                        VDelLine(2 + sline - baseline);
                    else
                        VDelLine(1 + sline - baseline);
                    VInsLine(LINES - 2);
                    viewline(sline, basecol, sline - baseline + 1);
                    viewline(baseline + LINES - 3, basecol, LINES - 2);
                    continue;
                }
                if (sline == baseline + LINES - 4) {
                    viewline(sline, basecol, LINES - 3);
                    viewline(sline + 1, basecol, LINES - 2);
                    continue;
                }
                /* now sline equals to baseline+LINES-3 */
                viewline(sline, basecol, LINES - 2);
                continue;
            case cntrl('G'): /* delete char */
                if (soff == lastpos(sline)) {
                    if (sline == viewrec->len - 1)
                        continue;
                    goto join;
                }
                editmodflg = 1;
                RecDelChar(viewrec, sline, soff);
                viewline(sline, basecol, sline - baseline + 1);
                continue;
            case cntrl('K'): /* clear to end of line */
                if (soff == lastpos(sline))
                    continue;
                editmodflg = 1;
                cleartoeoln(viewrec, sline, soff);
                viewline(sline, basecol, sline - baseline + 1);
                continue;
            case cntrl('Y'): /* delete line */
                editmodflg = 1;
                ccol       = 0;
                if (sline == viewrec->len - 1) {
                    clearline(viewrec, sline);
                    viewline(sline, basecol, sline - baseline + 1);
                    continue;
                }
                RecDelLine(viewrec, sline);
                if (sline < baseline + LINES - 3) {
                    VDelLine(1 + sline - baseline);
                    VInsLine(LINES - 2);
                }
                viewline(baseline + LINES - 3, basecol, LINES - 2);
                continue;
            case cntrl('J'):
            case cntrl('M'): /* insert new line */
                editmodflg = 1;
                if (viewrec->len <= 0)
                    RecInsLine(viewrec, 0);
                breakline(viewrec, sline, soff);
                ccol = 0;
                ++sline;
                if (sline < baseline + LINES - 2) {
                    VDelLine(LINES - 2);
                    if (soff)
                        VInsLine(1 + sline - baseline);
                    else
                        VInsLine(sline - baseline);
                    viewline(sline - 1, basecol, sline - baseline);
                    viewline(sline, basecol, 1 + sline - baseline);
                    continue;
                }
                ++baseline;
                VDelLine(1);
                VInsLine(LINES - 2);
                viewline(sline - 1, basecol, LINES - 3);
                viewline(sline, basecol, LINES - 2);
                continue;
            default: /* insert char */
                if ((c < ' ' && c != '\t') || c > CHMAX) {
                    VBeep();
                    continue;
                }
            inschar:
                if (viewrec->len <= 0)
                    RecInsLine(viewrec, 0);
                RecInsChar(viewrec, sline, soff, c);
                editmodflg = 1;
                viewline(sline, basecol, sline - baseline + 1);
                ccol = column(sline, soff + 1);
                continue;
            case meta('B'): /* f2 - save */
                message(" Save ", "Saving file '%s'...", basename);
                RecSave(viewrec, filename);
                editmodflg = 0;
                endmesg();
                continue;
            case meta('C'): /* f3 - raw */
                viewraw ^= 1;
                break;
            case meta('I'): /* f9 - spaces */
                viewtabs ^= 1;
                break;
            case meta('H'): /* f8 - home */
                if (sline == baseline && ccol == 0)
                    continue;
                sline = baseline;
                ccol  = 0;
                break;
            case meta('E'): /* f5 - top */
                if (sline == 0 && baseline == 0 && ccol == 0)
                    continue;
                sline = baseline = 0;
                ccol             = 0;
                break;
            case meta('F'): /* f6 - bottom */
                if (soff == lastpos(sline) && sline >= viewrec->len - 1)
                    continue;
                baseline = viewrec->len - (LINES - 2);
                if (baseline < 0)
                    baseline = 0;
                sline = viewrec->len - 1;
                if (sline < 0)
                    sline = 0;
                soff = lastpos(sline);
                ccol = column(sline, soff);
                if (ccol < basecol || ccol >= basecol + COLS)
                    basecol = ccol < hstep ? 0 : ((ccol - hstep) / hstep * hstep);
                break;
            case cntrl('C'):
            case cntrl('['):
            case meta('J'): /* f0 - quit */
                if (editmodflg)
                    switch (getchoice(1, " Edit ", "You've made changes since the last save.", 0,
                                      " Save ", " Don't save ", " Continue editing ")) {
                    case 0:
                        if (RecSave(viewrec, filename) < 0)
                            continue;
                    case 1:
                        break;
                    default:
                        continue;
                    }
                VClearBox(1, 0, LINES - 2, COLS);
                RecClose(viewrec);
                return;
            case meta('G'): { /* f7 - search */
                register char *p;

                if (!(p = getstring(SEARCHSZ - 1, viewsrch, " Search ", "Search for the string")))
                    continue;
                strcpy(viewsrch, p);
                if (!search(p, sline, soff + 1, &sline, &soff))
                    continue;
                if (baseline > sline || baseline + LINES - 2 <= sline)
                    baseline = sline;
                if (baseline > viewrec->len - (LINES - 2))
                    baseline = viewrec->len - (LINES - 2);
                if (baseline < 0)
                    baseline = 0;
                ccol    = column(sline, soff);
                basecol =
                    ccol < hstep ? 0 : ((ccol + strlen(p) - 1) / hstep * hstep - hstep);
                break;
            }
            case cntrl('E'): /* up */
            case meta('u'):  /* up */
                if (sline <= 0)
                    continue;
                --sline;
                if (baseline <= sline)
                    continue;
                --baseline;
                VDelLine(LINES - 2);
                VInsLine(1);
                viewline(baseline, basecol, 1);
                continue;
            case cntrl('X'): /* down */
            case meta('d'):  /* down */
                if (sline >= viewrec->len - 1)
                    continue;
                ++sline;
                if (baseline + (LINES - 2) > sline)
                    continue;
                ++baseline;
                VDelLine(1);
                VInsLine(LINES - 2);
                viewline(baseline + LINES - 3, basecol, LINES - 2);
                continue;
            case cntrl('F'): /* word right */
                soff = wordend(RecGet(viewrec, sline), soff);
                ccol = column(sline, soff);
                continue;
            case cntrl('W'): /* word left */
                soff = wordbeg(RecGet(viewrec, sline), soff);
                ccol = column(sline, soff);
                continue;
            case cntrl('D'):
            case meta('r'): /* right */
                if (soff == lastpos(sline)) {
                    if (sline == viewrec->len - 1)
                        continue;
                    ++sline;
                    ccol = 0;
                    if (baseline + LINES - 2 <= sline) {
                        ++baseline;
                        VDelLine(1);
                        VInsLine(LINES - 2);
                        viewline(baseline + LINES - 3, basecol, LINES - 2);
                    }
                    continue;
                }
                ccol = column(sline, ++soff);
                continue;
            case cntrl('A'):
            case cntrl('S'):
            case meta('l'): /* left */
                if (soff <= 0) {
                    if (sline <= 0)
                        continue;
                    --sline;
                    soff = lastpos(sline);
                    ccol = column(sline, soff);
                    if (ccol < basecol || ccol >= basecol + COLS) {
                        basecol = ccol < hstep ? 0 : ((ccol - hstep) / hstep * hstep);
                        if (baseline > sline)
                            baseline = sline;
                        break;
                    }
                    if (baseline > sline) {
                        baseline = sline;
                        VDelLine(LINES - 2);
                        VInsLine(1);
                        viewline(baseline, basecol, 1);
                    }
                    continue;
                }
                ccol = column(sline, --soff);
                continue;
            case cntrl('B'):
            case meta('n'): /* next page */
                if (baseline >= viewrec->len - (LINES - 2))
                    continue;
                baseline += stepud;
                sline += stepud;
                if (baseline > viewrec->len - (LINES - 2)) {
                    sline -= baseline - (viewrec->len - (LINES - 2));
                    baseline = viewrec->len - (LINES - 2);
                }
                break;
            case cntrl('R'):
            case meta('p'): /* prev page */
                if (baseline <= 0)
                    continue;
                baseline -= stepud;
                sline -= stepud;
                if (baseline < 0) {
                    sline -= baseline;
                    baseline = 0;
                }
                break;
            case meta('h'): /* home */
                if (!ccol)
                    continue;
                ccol = basecol = 0;
                break;
            case meta('e'): /* end */
                c = lastpos(sline);
                if (soff == c)
                    continue;
                soff = c;
                ccol = column(sline, soff);
                if (ccol < basecol || ccol >= basecol + COLS)
                    basecol = ccol < hstep ? 0 : ((ccol - hstep) / hstep * hstep);
                break;
            }
            break;
        }
    }
}

static void clearline(REC *r, int line)
{
    register LINE *p;

    if (!(p = RecGet(r, line)))
        return;
    if (p->len <= 0)
        return;
    free(p->ptr);
    p->ptr = "";
    RecPut(p, 0);
}

static void joinlines(REC *r, int line)
{
    register LINE *p, *q;
    char *s;

    if (!(q = RecGet(r, line + 1)) || !q->len)
        return;
    if (!(p = RecGet(r, line)))
        return;
    if (!p->len) {
        p->ptr = q->ptr;
        q->ptr = "";
        RecPut(p, q->len);
        RecPut(q, 0);
        return;
    }
    s = malloc(p->len + q->len);
    memcpy(s, p->ptr, p->len);
    memcpy(s + p->len, q->ptr, q->len);
    free(p->ptr);
    free(q->ptr);
    p->ptr = s;
    q->ptr = "";
    RecPut(p, p->len + q->len);
    RecPut(q, 0);
}

static void breakline(REC *r, int line, int off)
{
    register LINE *p, *q;
    char *s;

    if (off <= 0) {
        RecInsLine(r, line);
        return;
    }
    if (!(p = RecGet(r, line)))
        return;
    RecInsLine(r, line + 1);
    if (off >= p->len)
        return;
    if (!(q = RecGet(r, line + 1)))
        return;
    q->ptr = malloc(p->len - off);
    memcpy(q->ptr, p->ptr + off, p->len - off);
    RecPut(q, p->len - off);
    s = malloc(off);
    memcpy(s, p->ptr, off);
    free(p->ptr);
    p->ptr = s;
    RecPut(p, off);
}

static void cleartoeoln(REC *r, int line, int off)
{
    register LINE *p;
    char *s;

    if (!(p = RecGet(r, line)))
        return;
    if (off >= p->len)
        return;
    if (off <= 0) {
        p->ptr = "";
        RecPut(p, 0);
        return;
    }
    s = malloc(off);
    memcpy(s, p->ptr, off);
    free(p->ptr);
    p->ptr = s;
    RecPut(p, off);
}

static int wordend(LINE *p, int off)
{
    register char *s;

    if (off >= p->len)
        return (p->len);
    s = p->ptr + off;
    while (off < p->len && !ischar(*s))
        ++s, ++off;
    if (off >= p->len)
        return (p->len);
    while (off < p->len && ischar(*s))
        ++s, ++off;
    return (off);
}

static int wordbeg(LINE *p, int off)
{
    register char *s;

    if (off <= 0)
        return (0);
    --off;
    s = p->ptr + off;
    while (off > 0 && !ischar(*s))
        --s, --off;
    if (off <= 0)
        return (0);
    while (off >= 0 && ischar(*s))
        --s, --off;
    if (off < 0)
        return (0);
    return (off + 1);
}

static int ischar(int c)
{
    c = CH(c);
    if (c >= 'A' && c <= 'Z')
        return (1);
    if (c >= 'a' && c <= 'z')
        return (1);
    if (c >= '0' && c <= '9')
        return (1);
    if (c >= 0200 && c <= CHMAX)
        return (1);
    if (c == '_' || c == '$')
        return (1);
    return (0);
}
