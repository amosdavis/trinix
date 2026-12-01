#include <stdio.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include "deco.h"
#include "dir.h"
#include "scr.h"

#define DECOVERSION "Version 3.10"

static BOX *cbox;        /* box under cursor */
static struct dir *cdir; /* drawed directory */

static void draw1dir(struct dir *c);
static void drawframe(int c, int view, int stawin);
static void drawcwd(int col, char *wd);
static void drawpat(int col, char *pat, int width);
static void drawsdir(struct dir *c);
static void drawstatus(int col, struct file *f, int view);
static void drawpage(int col, struct file *c, int n, struct dir *d);
static void drawfull(struct file *f, int tail);
static void drawmode(char *m, int u, int g);
static void drawtime(struct file *f);
static void drawlong(struct file *f);
static char *filnam(const char *p, int tail);
static char *filnam_wide(const char *p);

/* trinix: the screen's width (layout() in main.c) sets the panels';
 * a panel holds ncols() columns of colw() each, and names grow with
 * the columns: nlen is the width of a name in the column being drawn
 * (14 at 80 columns, as upstream) */
static int nlen = 14, wlen = 33;
#ifdef __trinix__
static const char *statusdir; /* the panel the status box is about */
#endif

int ncols(int view)
{
    if (view == VIEW_COLS)
        return (1);
    if (!widewin)
        return (view == VIEW_BRIEF ? 2 : 1);
    switch (view) {
    case VIEW_BRIEF:
        return (4);
    case VIEW_LONG:
    case VIEW_WIDE:
        return (2);
    default:
        return (1);
    }
}

int colw(int view)
{
    int n = ncols(view);

    return ((PAGEWID - 1 - n) / n);
}

/* the name widths for a view: what the column has beyond upstream's */
static void setnlen(int view)
{
    int w = colw(view);

    switch (view) {
    case VIEW_BRIEF:
        nlen = w - 3;
        break;
    case VIEW_WIDE:
        wlen = w - 3;
        break;
    case VIEW_LONG:
        nlen = w - 23;
        break;
    case VIEW_COLS:
        nlen = w - 24; /* margin, type, name | size 8 | time 12 */
        break;
    default:
        nlen = widewin ? w - 61 : w - 23;
        break;
    }
    if (nlen < 14 && view != VIEW_COLS)
        nlen = 14;
    if (nlen < 4)
        nlen = 4;
    if (nlen > 120)
        nlen = 120;
    if (wlen < 33)
        wlen = 33;
    if (wlen > 200)
        wlen = 200;
}

/* trinix: the Columns view: where its two separators are, and its
 * short time (as ls -l: the hour this year, else the year) */
static int colsep(struct dir *c, int k)
{
    int nw = colw(VIEW_COLS) - 24;

    return (BASECOL(c) + 2 + nw + (k ? 9 : 0) + 1);
}

static char *shorttime(long t)
{
    static char buf[16];
    static char *mon = "JanFebMarAprMayJunJulAugSepOctNovDec";
    struct tm tm = *localtime(&t);
    long now     = time((long *)0);
    int year     = tm.tm_year;

    if (year == localtime(&now)->tm_year)
        sprintf(buf, "%.3s %2d %02d:%02d", mon + tm.tm_mon * 3, tm.tm_mday, tm.tm_hour, tm.tm_min);
    else
        sprintf(buf, "%.3s %2d  %4d", mon + tm.tm_mon * 3, tm.tm_mday, tm.tm_year + 1900);
    return (buf);
}

/* the header row and the separators of the Columns view */
static void drawcolhead(struct dir *c)
{
    int x = BASECOL(c) + 1, s1 = colsep(c, 0), s2 = colsep(c, 1);

    VClearBox(2, x, 1, PAGEWID - 2);
    VSetBold();
    VMPutString(2, x + (s1 - x - 4) / 2, "Name");
    VMPutString(2, s1 + 1 + (8 - 4) / 2, "Size");
    VMPutString(2, s2 + 1, "Modify time");
    VSetNormal();
    VSetDim();
    VVertLine(s1, 2, H);
    VVertLine(s2, 2, H);
    VCorner(1, s1, 2);
    VCorner(1, s2, 2);
    VCorner(H + 2, s1, 8);
    VCorner(H + 2, s2, 8);
    VSetNormal();
}

/* the function key bar on the last line: ten slots across the width;
 * keys holds ten labels, each ended by '|' */
void drawkeys(char *keys, int dim)
{
    char buf[600], *b = buf, *p = keys;
    int sw = COLS / 10, k, n, w;

    if (dim)
        *b++ = '\1';
    for (k = 1; k <= 10; ++k) {
        w = k < 10 ? sw : COLS - 9 * sw;
        n = sprintf(b, "%d", k);
        b += n;
        w -= n;
        *b++ = '\16';
        while (*p && *p != '|' && w > (k < 10 ? 1 : 0)) {
            *b++ = *p++;
            --w;
        }
        while (*p && *p != '|')
            ++p;
        if (*p)
            ++p;
        while (w > (k < 10 ? 1 : 0)) {
            *b++ = ' ';
            --w;
        }
        *b++ = '\17';
        if (k < 10)
            *b++ = ' ';
    }
    *b++ = '\2';
    *b   = 0;
    VMPutString(LINES - 1, 0, buf);
}

void draw()
{
    if (visualwin) {
        drawbanners();
        draw1dir(&left);
        draw1dir(&right);
    } else {
        VClearBox(1, 0, LINES - 2, COLS);
        drawbanners();
    }
}

void drawdir(struct dir *c, int statusflag) /* redraw window */
{
    draw1dir(c);
    if (statusflag) {
        c = (c == &left ? &right : &left);
        if (c->status)
            draw1dir(c);
    }
}

void drawbanners()
{
    register int i;
    register char *curtime;

    if (visualwin) {
        if (widewin) {
            drawframe(BASECOL(cur), cur->view, cur->status);
        } else {
            drawframe(left.basecol, left.view, left.status);
            drawframe(right.basecol, right.view, right.status);
        }
    }
    VSetDim();
    VStandOut();
    VMove(0, 0);
    for (i = COLS; --i >= 0; VPutChar(' '))
        ;
    VMove(0, 1);
    if (machine) {
        VPutString(machine);
        VPutChar(':');
    }
    if (tty)
        VPutString(tty);
    if (user)
        VMPutString(0, COLS / 2 - 1 - strlen(user), user);
    VPutChar('.');
    if (group)
        VPutString(group);
    if ((curtime = timestr(time((long *)0))))
        VMPutString(0, COLS - 1 - strlen(curtime), curtime);
    VStandEnd();
    drawkeys(cmdreg ? "Help|User|||||||Menu|Quit|" : "Help|User|View|Edit|Copy|RenMov|Mkdir|Delete|Menu|Quit|", 0);
    VSetNormal();
}

static void draw1dir(struct dir *c) /* redraw window */
{
    register int len = c->num - c->topfile;

    /* check visibility in full window mode */
    if (!visualwin || (widewin && c != cur))
        return;
    cdir = c;

    /* if it is status window - draw status of another one */
    if (c->status) {
        drawsdir(c);
        return;
    }

    /* reprint dir name */
    VSetDim();
    VHorLine(1, BASECOL(c) + 1, PAGEWID - 2);
    VHorLine(H + 2, BASECOL(c) + 1, PAGEWID - 2);
    VHorLine(H + 4, BASECOL(c) + 1, PAGEWID - 2);
    {
        int k, n = ncols(c->view), w = colw(c->view);

        for (k = 1; k < n; ++k) {
            if (widewin)
                VCorner(1, BASECOL(c) + k * (w + 1), 2);
            VCorner(H + 2, BASECOL(c) + k * (w + 1), 8);
        }
    }
    drawcwd(c->basecol, c->shortcwd);
    if (c->pattern[0])
        drawpat(BASECOL(c), c->pattern, PAGEWID);
    else {
        char buf[80];

        sprintf(buf, " %s " UNIT "%s in %d file%s ", ltoac(c->nbytes), c->nbytes == 1 ? "" : "s",
                c->nfiles, c->nfiles == 1 ? "" : "s");
        mvcaddstr(H + 4, BASECOL(c) + PAGEWID / 2 + 1, buf);
        if (c->tfiles) {
            sprintf(buf, " %s " UNIT "%s in %d file%s ", ltoac(c->tbytes), c->tbytes == 1 ? "" : "s",
                    c->tfiles, c->tfiles == 1 ? "" : "s");
            VSetBold();
            mvcaddstr(H + 2, BASECOL(c) + PAGEWID / 2 + 1, buf);
        }
    }
    VSetNormal();

    {
        int k, n = ncols(c->view), w = colw(c->view), left = len;

        setnlen(c->view);
        for (k = 0; k < n; ++k, left -= HV(c)) {
            VClearBox(2, BASECOL(c) + 1 + k * (w + 1), H, w);
            if (left > 0)
                drawpage(BASECOL(c) + 1 + k * (w + 1), &c->cat[c->topfile + k * HV(c)], left, c);
        }
        if (c->view == VIEW_COLS)
            drawcolhead(c);
    }
#ifdef __trinix__
    statusdir = c->cwd;
#endif
    drawstatus(BASECOL(c), &c->cat[c->curfile], c->view);
}

void drawcursor()
{
    register int col, line, w;

    cdir = cur;
    if (cur->status) {
        VStandOut();
        drawcwd(cur->basecol, " Status ");
        VStandEnd();
        return;
    }
    w    = colw(cur->view);
    line = cur->curfile - cur->topfile;
    if (line < HV(cur))
        col = BASECOL(cur) + 1;
    else {
        col = BASECOL(cur) + line / HV(cur) * (w + 1) + 1;
        line %= HV(cur);
    }
    line += 2 + (cur->view == VIEW_COLS);
    if (cbox)
        VFreeBox(cbox);
    cbox = VGetBox(line, col, 1, w);
    if (VStandOut())
        if (cur->cat[cur->curfile].tag) {
            VSetBold();
            VPrintBox(cbox);
            VSetNormal();
        } else
            VPrintBox(cbox);
    else {
        VMPutChar(line, col, '[');
        VMPutChar(line, col + w - 1, ']');
    }
    drawcwd(cur->basecol, cur->shortcwd);
    VStandEnd();
#ifdef __trinix__
    statusdir = cur->cwd;
#endif
    drawstatus(BASECOL(cur), &cur->cat[cur->curfile], cur->view);
}

void undrawcursor()
{
    if (cbox) {
        VUngetBox(cbox);
        cbox = 0;
    }
    VSetDim();
    drawcwd(cur->basecol, cur->status ? " Status " : cur->shortcwd);
    VSetNormal();
}

/*
 * Draw frame of (one) window
 */
static void drawframe(int c, int view, int stawin)
{
    VSetDim();
    if (stawin) {
        VHorLine(4, c + 1, PAGEWID - 2);
        VHorLine(11, c + 1, PAGEWID - 2);
        VVertLine(c, 2, H + 2);
        VVertLine(c + PAGEWID - 1, 2, H + 2);
        VCorner(1, c, 1);
        VCorner(1, c + PAGEWID - 1, 3);
        VCorner(4, c, 4);
        VCorner(4, c + PAGEWID - 1, 6);
        VCorner(11, c, 4);
        VCorner(11, c + PAGEWID - 1, 6);
        VCorner(H + 4, c, 7);
        VCorner(H + 4, c + PAGEWID - 1, 9);
    } else {
        int k, n = ncols(view), w = colw(view);

        VHorLine(H + 2, c + 1, PAGEWID - 2);
        VVertLine(c, 2, H + 2);
        VVertLine(c + PAGEWID - 1, 2, H + 2);
        for (k = 1; k < n; ++k) {
            VVertLine(c + k * (w + 1), 2, H);
            VCorner(H + 2, c + k * (w + 1), 8);
        }
        VCorner(1, c, 1);
        VCorner(1, c + PAGEWID - 1, 3);
        VCorner(H + 2, c, 4);
        VCorner(H + 2, c + PAGEWID - 1, 6);
        VCorner(H + 4, c, 7);
        VCorner(H + 4, c + PAGEWID - 1, 9);
    }
    VSetNormal();
}

static void drawcwd(int col, char *wd)
{
    register int len;

    if (!visualwin)
        return;
    len = strlen(wd);
    {
        /* trinix: in the Columns view the name sits at the left, as
         * mc's, clear of the separators */
        struct dir *d = widewin ? cur : col ? &right : &left;

        if (d->view == VIEW_COLS && !d->status) {
            VMPutString(1, BASECOL(d) + 2, wd);
            return;
        }
    }
    if (widewin)
        VMPutString(1, (COLS - len) / 2, wd); /* trinix: over the whole window */
    else
        VMPutString(1, col + (panelw - len) / 2, wd);
}

static void drawpat(int col, char *pat, int width)
{
    col += width - strlen(pat) - 1;
    VMove(H + 4, col);
    VPutString(pat);
}

static void drawsdir(struct dir *c) /* draw status window */
{
    struct dir *d = c == &left ? &right : &left;
    char buf[80];

    /* print window name " Status " */
    VSetDim();
    VHorLine(1, BASECOL(c) + 1, PAGEWID - 2);
    drawcwd(c->basecol, " Status ");
    VHorLine(H + 4, BASECOL(c) + 1, PAGEWID - 2);
    VSetNormal();
    VClearBox(2, BASECOL(c) + 1, 2, PAGEWID - 2);
    VClearBox(5, BASECOL(c) + 1, 6, PAGEWID - 2);
    VClearBox(12, BASECOL(c) + 1, H - 8, PAGEWID - 2);
    sprintf(buf, "The Demos Commander, %s", DECOVERSION);
    mvcaddstr(2, BASECOL(c) + PAGEWID / 2 + 1, buf);
    mvcaddstr(3, BASECOL(c) + PAGEWID / 2 + 1, "Copyright (C) 1989-2000 S.Vakulenko");
    mvcaddstr(5, BASECOL(c) + PAGEWID / 2 + 1, "Directory");
    mvcaddstr(6, BASECOL(c) + PAGEWID / 2 + 1, d->shortcwd);
    sprintf(buf, "\3%d\2 file%s", d->nfiles, d->nfiles == 1 ? "" : "s");
    mvcaddstr(7, BASECOL(c) + PAGEWID / 2 + 2, buf);
    sprintf(buf, "\3%s\2 " UNIT "%s", ltoac(d->nbytes), d->nbytes == 1 ? "" : "s");
    mvcaddstr(8, BASECOL(c) + PAGEWID / 2 + 2, buf);
    if (d->pattern[0]) {
        sprintf(buf, "\3%s\2 " UNIT "%s in \3%d\2 matched file%s", ltoac(d->mbytes),
                d->mbytes == 1 ? "" : "s", d->mfiles, d->mfiles == 1 ? "" : "s");
        mvcaddstr(9, BASECOL(c) + PAGEWID / 2 + 3, buf);
    }
    if (d->tfiles) {
        sprintf(buf, "\3%s\2 " UNIT "%s in \3%d\2 selected file%s", ltoac(d->tbytes),
                d->tbytes == 1 ? "" : "s", d->tfiles, d->tfiles == 1 ? "" : "s");
        mvcaddstr(10, BASECOL(c) + PAGEWID / 2 + 3, buf);
    }
#ifdef notyet
    mvcaddstr(13, BASECOL(c) + PAGEWID / 2 + 1, "No .dirinfo file in this directory");
#endif
}

static void drawstatus(int col, struct file *f, int view)
{
#ifdef __trinix__
    /* a link shows where it leads, as mc: "sbin -> /usr/sbin" */
    struct file lf;
    if (f->link && statusdir) {
        char path[1024], to[512];
        long n;
        snprintf(path, sizeof(path), "%s/%s", statusdir, f->name);
        n = readlink(path, to, sizeof(to) - 1);
        if (n > 0) {
            to[n] = 0;
            lf = *f;
            snprintf(lf.name, sizeof(lf.name), "%s -> %s", f->name, to);
            f = &lf;
        }
    }
#endif
    /* draw current file status box */
    nlen = 15 + PAGEWID - (widewin ? 78 : 41);
    if (nlen > 120)
        nlen = 120;
    VMove(H + 3, col + 2);
    VSetDim();
    VPutChar(filetype(f));
    VSetNormal();
    if (widewin)
        switch (view) {
        case VIEW_FULL:
            VPutString(filnam(f->name, 1));
            drawtime(f);
            break;
        case VIEW_INFO:
        case VIEW_LONG:
        case VIEW_WIDE:
        case VIEW_BRIEF:
        case VIEW_COLS:
            drawfull(f, 1);
            drawlong(f);
            break;
        }
    else
        drawfull(f, 1);
}

/*
 * Redraw file window
 */
static void drawpage(int col, struct file *c, int n, struct dir *d)
{
    register int i;
    char *info;
    int hdr = d->view == VIEW_COLS;

    if (n > H - hdr)
        n = H - hdr;
    ++col;
    for (i = 0; i < n; ++i, ++c) {
        int row = i + 2 + hdr;

        VSetDim();
        /* trinix: the name right after the type; a link shows @ (~ to a
         * directory) in its place, a tagged file is bold */
        VMPutChar(row, col, c->link ? (filetype(c) == '/' ? '~' : '@') : filetype(c));
        if (c->tag)
            VSetBold();
        else
            VSetNormal();
        switch (d->view) {
        case VIEW_INFO:
            if (!widewin)
                goto draw_long;
            VPutString(filnam(c->name, 0)); /* 14 */
            VPutChar(' ');                  /* 1 */
            VPutChar(' ');                  /* 1 */
            if (!c->infoflag)
                setinfo(c, d);
            if (!c->dateflag)
                VSetDim();
            VPutString(filedate(c->infodate)); /* 8 */
            if (!c->dateflag)
                VSetPrev();
            if (c->rinfo && (lang == RUS || lang == UKR))
                info = c->rinfo;
            else
                info = c->info;
            if (info) {
                VPutChar(' ');    /* 1 */
                VPutChar(' ');    /* 1 */
                VPutString(info); /* 48 */
            }
            break;
        case VIEW_FULL:
            drawfull(c, 0);
            if (widewin)
                drawlong(c);
            break;
        case VIEW_LONG:
        draw_long:
            drawfull(c, 0);
            break;
        case VIEW_WIDE:
            VPutString(filnam_wide(c->name));
            break;
        case VIEW_BRIEF:
            VPutString(filnam(c->name, 0));
            break;
        case VIEW_COLS:
            VPutString(filnam(c->name, 0));
            VMPutString(row, colsep(d, 0) + 1, filesize(c));
            VMPutString(row, colsep(d, 1) + 1, shorttime(c->mtime));
            break;
        }
        if (c->tag)
            VSetNormal();
    }
}

static void drawfull(struct file *f, int tail)
{
    VPutString(filnam(f->name, tail)); /* 14 */
    VPutChar(' ');                     /* trinix: a size of 8 digits met the name */
    VPutString(filesize(f));           /* 8 */
    VPutChar(' ');                     /* 1 */
    VPutChar(' ');                     /* 1 */
    drawmode(filemode((int)f->mode), (int)f->uid, (int)f->gid);
}

static void drawmode(char *m, int file_uid, int file_gid)
{
    int u, g;

    u = (file_uid == uid);
    g = mygroup(file_gid);
    if (!u)
        VSetDim();
    VPutChar(*m++);
    VPutChar(*m++);
    VPutChar(*m++);
    if (u)
        VSetDim();
    else if (g)
        VSetPrev();
    VPutChar(*m++);
    VPutChar(*m++);
    VPutChar(*m++);
    if (!u) {
        if (g) {
            VSetDim();
        } else {
            VSetPrev();
        }
    }
    VPutChar(*m++);
    VPutChar(*m++);
    VPutChar(*m++);
    if (u || g)
        VSetPrev();
}

static void drawtime(struct file *f)
{
    VPrint("%4d/%-5d", f->dev, f->ino);
    if (f->nlink > 1)
        VPrint(" %-3d ", f->nlink);
    else
        VPutString("     ");
    VPutString(timestr(f->atime));
    VPutChar(' ');
    VPutChar(' ');
    VPutString(timestr(f->ctime));
}

static void drawlong(struct file *f)
{
    VPrint(" %8.8s.%-8.8s", username((int)f->uid), groupname((int)f->gid));
    VPutString(timestr(f->mtime));
}

static char *filnam(const char *p, int tail)
{
    static char buf[128];
    register char *s;
    const char *e, *q;
    int n = nlen;

    if (strlen(p) > n) {
        if (tail) {
            buf[0] = '~';
            strcpy(buf + 1, p + strlen(p) - (n - 1));
        } else {
            strncpy(buf, p, n - 1);
            buf[n - 1] = '~';
            buf[n]     = 0;
        }
        return (buf);
    }
    for (s = buf; s < buf + n; *s++ = ' ')
        ; /* clear buf */
    if (cdir->alignext && !tail) { /* trinix: the status line shows the name as it is */
        e = extension(p); /* make ptr to extension */
        for (s = buf; p < e; *s++ = *p++)
            ; /* copy file name */
        for (q = e; *q; ++q)
            ; /* search extension end */
        for (s = buf + n - 1, --q; q >= e; *s-- = *q--)
            ; /* copy extension */
    } else {
        e = p + n; /* make ptr to end */
        for (s = buf; *p && p < e; *s++ = *p++)
            ; /* copy file name */
    }
    buf[n] = 0;
    return (buf);
}

static char *filnam_wide(const char *p)
{
    static char buf[208];
    register char *s;
    const char *e, *q;
    int N = wlen;

    if (strlen(p) > N) {
        strncpy(buf, p, N - 1);
        buf[N - 1] = '~';
        buf[N]     = 0;
        return (buf);
    }
    for (s = buf; s < buf + N; *s++ = ' ')
        ; /* clear buf */
    if (cdir->alignext) {
        e = extension(p); /* make ptr to extension */
        for (s = buf; p < e; *s++ = *p++)
            ; /* copy file name */
        for (q = e; *q; ++q)
            ; /* search extension end */
        for (s = buf + N - 1, --q; q >= e; *s-- = *q--)
            ; /* copy extension */
    } else {
        e = p + N; /* make ptr to end */
        for (s = buf; *p && p < e; *s++ = *p++)
            ; /* copy file name */
    }
    buf[N] = 0;
    return (buf);
}
