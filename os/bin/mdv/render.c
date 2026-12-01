/* render.c - Markdown laid out for the screen (mdv.h).
 *
 * The source is cut into lines and read block by block: fenced or
 * indented code, ATX headings, rules, tables (a row of cells and a
 * |---| separator line under it), quotes, list items, paragraphs.
 * Paragraphs and list items are wrapped at the width with hanging
 * indents; code is not wrapped but cut into width-long rows; a table's
 * columns take their natural widths and, when that is too wide, the
 * widest give way until it fits, their cells wrapped. Inline marks:
 * **bold**, *emphasis* and _emphasis_, `code`, [text](link), \x. */
#include <stdlib.h>
#include <string.h>
#include "mdv.h"

struct line *out;
long nout;
static long outcap;
static int W;                       /* the width */

/* ---- cells ---- */

struct buf { struct cell *v; int n, cap; };

static void bput(struct buf *b, int c, int a)
{
    if (b->n == b->cap) {
        b->cap = b->cap ? b->cap * 2 : 64;
        b->v = realloc(b->v, b->cap * sizeof(struct cell));
    }
    b->v[b->n].c = c;
    b->v[b->n].a = a;
    b->n++;
}

static void bstr(struct buf *b, char *s, int a)
{
    while (*s) bput(b, (unsigned char)*s++, a);
}

/* a finished screen line (copied) */
static void emit(struct cell *v, int n)
{
    if (nout == outcap) {
        outcap = outcap ? outcap * 2 : 256;
        out = realloc(out, outcap * sizeof(struct line));
    }
    out[nout].v = malloc((n + 1) * sizeof(struct cell));
    if (n) memcpy(out[nout].v, v, n * sizeof(struct cell));
    out[nout].n = n;
    nout++;
}

static void blank(void)
{
    if (nout && out[nout - 1].n) emit(0, 0);
}

/* ---- the source ---- */

/* the source as code points: a char each on trivm, UTF-8 elsewhere */
long decode(char *s, long n, int *cp)
{
    long k = 0;
#ifdef __trivm__
    for (long i = 0; i < n; i++) if (s[i] > 0 || s[i] == 0) cp[k++] = s[i];
#else
    for (long i = 0; i < n;) {
        int c = (unsigned char)s[i++], more = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0;
        if (more) c = c & (0x3F >> more);
        while (more-- > 0 && i < n && ((unsigned char)s[i] & 0xC0) == 0x80) c = c * 64 + ((unsigned char)s[i++] & 0x3F);
        cp[k++] = c;
    }
#endif
    return k;
}

static int *src;                    /* the code points */
static long *ls, *le;               /* each source line's start and end */
static long nl;

static int isblankl(long i)
{
    for (long p = ls[i]; p < le[i]; p++) if (src[p] != ' ' && src[p] != '\t') return 0;
    return 1;
}

static long indentof(long i)
{
    long p = ls[i];
    while (p < le[i] && src[p] == ' ') p++;
    return p - ls[i];
}

static int startswith(long i, char *s)
{
    long p = ls[i] + indentof(i);
    while (*s) { if (p >= le[i] || src[p] != *s) return 0; p++; s++; }
    return 1;
}

/* ---- inline marks ---- */

static int alnum(int c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c > 127; }

/* the text src[p..e) with its marks, into b (a: the attributes it starts with) */
static void inl(struct buf *b, long p, long e, int a)
{
    while (p < e) {
        int c = src[p];
        if (c == '\\' && p + 1 < e) { bput(b, src[p + 1], a); p += 2; continue; }
        if (c == '`') {                                     /* `code` */
            long q = p + 1;
            while (q < e && src[q] != '`') q++;
            if (q < e) {
                for (long k = p + 1; k < q; k++)
                    if (!(src[k] == '\\' && k + 1 < q && src[k + 1] == '|')) bput(b, src[k], a | A_CODE);
                p = q + 1;
                continue;
            }
        }
        if ((c == '*' || c == '_') && p + 1 < e && src[p + 1] == c) {   /* **bold** */
            long q = p + 2;
            while (q + 1 < e && !(src[q] == c && src[q + 1] == c)) q++;
            if (q + 1 < e) { inl(b, p + 2, q, a | A_BOLD); p = q + 2; continue; }
        }
        if ((c == '*' || c == '_') && p + 1 < e && src[p + 1] != ' ' &&
            (c == '*' || p == 0 || !alnum(src[p - 1]))) {                /* *emphasis* */
            long q = p + 1;
            while (q < e && !(src[q] == c && src[q - 1] != ' ' && (c == '*' || q + 1 >= e || !alnum(src[q + 1])))) q++;
            if (q < e) { inl(b, p + 1, q, a | A_UNDER); p = q + 1; continue; }
        }
        if (c == '[') {                                     /* [text](link) */
            long q = p + 1, depth = 1;
            while (q < e && depth) { if (src[q] == '[') depth++; else if (src[q] == ']') depth--; if (depth) q++; }
            if (q + 1 < e && src[q + 1] == '(') {
                long r = q + 2;
                while (r < e && src[r] != ')') r++;
                if (r < e) {
                    inl(b, p + 1, q, a | A_LINK);
                    if (r - (q + 2) > 4 && src[q + 2] == 'h' && src[q + 3] == 't' && src[q + 4] == 't' && src[q + 5] == 'p') {
                        bput(b, ' ', a);
                        bput(b, '<', a | A_DIM);
                        for (long k = q + 2; k < r; k++) bput(b, src[k], a | A_DIM);
                        bput(b, '>', a | A_DIM);
                    }
                    p = r + 1;
                    continue;
                }
            }
        }
        bput(b, c == '\t' ? ' ' : c, a);
        p++;
    }
}

/* ---- wrapping ---- */

/* the cells of t, wrapped at width w: first line after pre1, the rest
 * after pre2 (both prefixes the same width) */
static void wrap(struct buf *t, struct buf *pre1, struct buf *pre2, int w)
{
    int pw = pre1 ? pre1->n : 0, room = w - pw;
    struct buf ln = { 0, 0, 0 };
    int first = 1;
    if (room < 8) room = 8;
    long i = 0;
    while (i < t->n) {
        while (i < t->n && t->v[i].c == ' ') i++;       /* a new line starts at a word */
        if (i >= t->n) break;
        ln.n = 0;
        struct buf *pre = first ? pre1 : pre2;
        if (pre) for (int k = 0; k < pre->n; k++) bput(&ln, pre->v[k].c, pre->v[k].a);
        long brk = -1, j = i;
        while (j < t->n && j - i < room) { if (t->v[j].c == ' ') brk = j; j++; }
        long end = j >= t->n ? t->n : brk > i ? brk : j;   /* at a space, else cut the word */
        for (long k = i; k < end; k++) bput(&ln, t->v[k].c, t->v[k].a);
        emit(ln.v, ln.n);
        first = 0;
        i = end;
    }
    if (first) {                                        /* an empty item still shows its mark */
        ln.n = 0;
        if (pre1) for (int k = 0; k < pre1->n; k++) bput(&ln, pre1->v[k].c, pre1->v[k].a);
        emit(ln.v, ln.n);
    }
    free(ln.v);
}

/* ---- tables ---- */

#define MAXCOL 16

static int istablerow(long i) { return startswith(i, "|"); }

static int isseparator(long i)
{
    if (!istablerow(i)) return 0;
    for (long p = ls[i]; p < le[i]; p++)
        if (src[p] != '|' && src[p] != '-' && src[p] != ':' && src[p] != ' ') return 0;
    return 1;
}

/* the cells of source line i, inline-marked: their count */
static int cells(long i, struct buf *c, int a)
{
    long p = ls[i] + indentof(i), e = le[i];
    int n = 0;
    while (e > p && (src[e - 1] == ' ')) e--;
    if (p < e && src[p] == '|') p++;
    if (e > p && src[e - 1] == '|' && (e - 2 < p || src[e - 2] != '\\')) e--;
    while (p <= e && n < MAXCOL) {
        long q = p;
        while (q < e && !(src[q] == '|' && src[q - 1] != '\\')) q++;
        long s = p, t = q;
        while (s < t && src[s] == ' ') s++;
        while (t > s && src[t - 1] == ' ') t--;
        c[n].n = 0;
        inl(&c[n], s, t, a);
        n++;
        p = q + 1;
    }
    return n;
}

/* the rows of cell cl wrapped at width w: start of each row in rs, count */
static int cellrows(struct buf *cl, int w, int *rs, int max)
{
    int n = 0, i = 0;
    if (w < 1) w = 1;
    while (i < cl->n && n < max) {
        while (i < cl->n && cl->v[i].c == ' ') i++;
        if (i >= cl->n) break;
        int brk = -1, j = i;
        while (j < cl->n && j - i < w) { if (cl->v[j].c == ' ') brk = j; j++; }
        int end = j >= cl->n ? cl->n : brk > i ? brk : j;
        rs[2 * n] = i;
        rs[2 * n + 1] = end;
        n++;
        i = end;
    }
    return n;
}

static void border(struct buf *ln, int *cw, int nc, int l, int m, int r)
{
    ln->n = 0;
    bput(ln, l, A_BORDER);
    for (int k = 0; k < nc; k++) {
        for (int x = 0; x < cw[k] + 2; x++) bput(ln, 0x2500, A_BORDER);
        bput(ln, k + 1 < nc ? m : r, A_BORDER);
    }
    emit(ln->v, ln->n);
}

/* one table row (its cells wrapped into as many screen rows as needed) */
static void tablerow(struct buf *c, int nc, int *cw, int head)
{
    int rs[MAXCOL][128], nr[MAXCOL], tall = 1;
    struct buf ln = { 0, 0, 0 };
    for (int k = 0; k < nc; k++) {
        nr[k] = cellrows(&c[k], cw[k], rs[k], 64);
        if (nr[k] > tall) tall = nr[k];
    }
    for (int r = 0; r < tall; r++) {
        ln.n = 0;
        bput(&ln, 0x2502, A_BORDER);
        for (int k = 0; k < nc; k++) {
            int used = 0;
            bput(&ln, ' ', 0);
            if (r < nr[k])
                for (int x = rs[k][2 * r]; x < rs[k][2 * r + 1]; x++, used++)
                    bput(&ln, c[k].v[x].c, c[k].v[x].a | (head ? A_BOLD : 0));
            while (used++ < cw[k]) bput(&ln, ' ', 0);
            bput(&ln, ' ', 0);
            bput(&ln, 0x2502, A_BORDER);
        }
        emit(ln.v, ln.n);
    }
    free(ln.v);
}

/* lines i.. are a table: lay it out; returns the line after it */
static long table(long i)
{
    long first = i, last = i;
    while (last < nl && istablerow(last)) last++;
    struct buf c[MAXCOL];
    int cw[MAXCOL], nc = 0;
    memset(c, 0, sizeof c);
    for (int k = 0; k < MAXCOL; k++) cw[k] = 0;
    for (long r = first; r < last; r++) {             /* natural widths */
        if (isseparator(r)) continue;
        int n = cells(r, c, 0);
        if (n > nc) nc = n;
        for (int k = 0; k < n; k++) if (c[k].n > cw[k]) cw[k] = c[k].n;
    }
    int room = W - 1 - 3 * nc, sum = 0, nat[MAXCOL];
    for (int k = 0; k < nc; k++) { if (cw[k] < 1) cw[k] = 1; nat[k] = cw[k]; sum += cw[k]; }
    if (sum > room && room > nc * 4) {
        /* too wide: a column narrower than its fair share keeps its
         * width, the others share what is left in proportion to their
         * text, so a column of labels stays a column of labels */
        int fixed = 0, free = room, nfree = nc, changed = 1;
        int keep[MAXCOL];
        for (int k = 0; k < nc; k++) keep[k] = 0;
        while (changed) {
            changed = 0;
            for (int k = 0; k < nc; k++)
                if (!keep[k] && nat[k] * nfree <= free) { keep[k] = 1; free -= nat[k]; nfree--; changed = 1; }
        }
        int rest = 0;
        for (int k = 0; k < nc; k++) if (!keep[k]) rest += nat[k];
        for (int k = 0; k < nc; k++) {
            if (keep[k]) { cw[k] = nat[k]; fixed += nat[k]; continue; }
            cw[k] = rest ? (int)((long)free * nat[k] / rest) : 1;
            if (cw[k] < 4) cw[k] = 4;
        }
        (void)fixed;
    }
    /* rows that wrap get a line between them, so a row reads as one */
    int sep = 0, rsv[MAXCOL * 2 * 64];
    for (long r = first; r < last && !sep; r++) {
        if (isseparator(r)) continue;
        int n = cells(r, c, 0);
        for (int k = 0; k < n && k < nc; k++) if (cellrows(&c[k], cw[k], rsv, 64) > 1) sep = 1;
    }
    struct buf ln = { 0, 0, 0 };
    border(&ln, cw, nc, 0x250C, 0x252C, 0x2510);
    int head = 1, body = 0;
    for (long r = first; r < last; r++) {
        if (isseparator(r)) {
            if (head) border(&ln, cw, nc, 0x251C, 0x253C, 0x2524);
            head = 0;
            continue;
        }
        int n = cells(r, c, 0);
        for (int k = n; k < nc; k++) c[k].n = 0;
        int ishead = head && r + 1 < last && isseparator(r + 1);
        if (!ishead && sep && body++) border(&ln, cw, nc, 0x251C, 0x253C, 0x2524);
        tablerow(c, nc, cw, ishead);
    }
    border(&ln, cw, nc, 0x2514, 0x2534, 0x2518);
    free(ln.v);
    for (int k = 0; k < MAXCOL; k++) free(c[k].v);
    return last;
}

/* ---- blocks ---- */

static int listmark(long i, long *textat, int *num)
{
    long p = ls[i] + indentof(i), q = p;
    if (p < le[i] && (src[p] == '-' || src[p] == '*' || src[p] == '+') && p + 1 < le[i] && src[p + 1] == ' ') {
        *textat = p + 2;
        *num = 0;
        return 1;
    }
    while (q < le[i] && src[q] >= '0' && src[q] <= '9') q++;
    if (q > p && q - p < 4 && q + 1 < le[i] && src[q] == '.' && src[q + 1] == ' ') {
        *textat = q + 2;
        *num = 1;
        return 1;
    }
    return 0;
}

static int isrule(long i)
{
    long p = ls[i] + indentof(i), n = 0;
    int c = p < le[i] ? src[p] : 0;
    if (c != '-' && c != '*' && c != '_') return 0;
    for (; p < le[i]; p++) { if (src[p] == c) n++; else if (src[p] != ' ') return 0; }
    return n >= 3;
}

static int heading(long i)
{
    long p = ls[i], n = 0;
    while (p < le[i] && src[p] == '#') { p++; n++; }
    return n >= 1 && n <= 6 && p < le[i] && src[p] == ' ' ? (int)n : 0;
}

/* a line that ends a paragraph or a list item's text */
static int breaks(long i)
{
    long t;
    int num;
    return isblankl(i) || heading(i) || startswith(i, "```") || istablerow(i) || startswith(i, ">") ||
           isrule(i) || listmark(i, &t, &num);
}

void render(char *text, long n, int width)
{
    struct buf t = { 0, 0, 0 }, p1 = { 0, 0, 0 }, p2 = { 0, 0, 0 };
    for (long k = 0; k < nout; k++) free(out[k].v);
    nout = 0;
    W = width < 20 ? 20 : width;
    free(src); free(ls); free(le);
    src = malloc((n + 1) * sizeof(int));
    long m = decode(text, n, src);
    ls = malloc((m + 2) * sizeof(long));
    le = malloc((m + 2) * sizeof(long));
    nl = 0;
    for (long p = 0; p <= m; ) {
        long q = p;
        while (q < m && src[q] != '\n') q++;
        if (q == m && p == m) break;
        ls[nl] = p;
        le[nl++] = q;
        p = q + 1;
    }
    long i = 0;
    int incode = 0;                                       /* the line before was indented code */
    while (i < nl) {
        long ta;
        int num, h = heading(i), wascode = incode;
        incode = 0;
        if (isblankl(i)) { blank(); i++; continue; }
        if (startswith(i, "```")) {                       /* fenced code */
            blank();
            for (i++; i < nl && !startswith(i, "```"); i++) {
                t.n = 0;
                bstr(&t, "  ", 0);
                for (long p = ls[i]; p < le[i]; p++) bput(&t, src[p] == '\t' ? ' ' : src[p], A_CODE);
                for (int s = 0; s < t.n || s == 0; s += W) emit(t.v + s, t.n - s < W ? t.n - s : W);
            }
            i++;
            blank();
            continue;
        }
        if (indentof(i) >= 4 && (i == 0 || isblankl(i - 1) || wascode)) {
            t.n = 0;                                      /* indented code */
            int ca = A_CODE;                              /* "  # a comment" after a command: dim */
            for (long p = ls[i] + 4; p < le[i]; p++) {
                if (src[p] == '#' && p >= ls[i] + 6 && src[p - 1] == ' ' && src[p - 2] == ' ') ca = A_CODE | A_DIM;
                bput(&t, src[p] == '\t' ? ' ' : src[p], ca);
            }
            p1.n = 0;
            bstr(&p1, "  ", 0);
            for (int s = 0; s < t.n || s == 0; s += W - 2) {
                p2.n = 0;
                bstr(&p2, "  ", 0);
                for (int k = s; k < t.n && k < s + W - 2; k++) bput(&p2, t.v[k].c, t.v[k].a);
                emit(p2.v, p2.n);
            }
            i++;
            incode = 1;
            continue;
        }
        if (h) {                                          /* # heading */
            blank();
            t.n = 0;
            long p = ls[i] + h + 1;
            inl(&t, p, le[i], A_BOLD | (h <= 2 ? A_HEAD : 0));
            wrap(&t, 0, 0, W);
            if (h == 1) {
                t.n = 0;
                int len = out[nout - 1].n;
                for (int k = 0; k < len; k++) bput(&t, 0x2550, A_BORDER);
                emit(t.v, t.n);
            }
            blank();
            i++;
            continue;
        }
        if (isrule(i)) {
            t.n = 0;
            for (int k = 0; k < W - 1; k++) bput(&t, 0x2500, A_BORDER);
            emit(t.v, t.n);
            i++;
            continue;
        }
        if (istablerow(i) && i + 1 < nl && isseparator(i + 1)) { i = table(i); continue; }
        if (startswith(i, ">")) {                         /* > quote */
            t.n = 0;
            for (; i < nl && startswith(i, ">"); i++) {
                long p = ls[i] + indentof(i) + 1;
                if (p < le[i] && src[p] == ' ') p++;
                if (t.n) bput(&t, ' ', 0);
                inl(&t, p, le[i], 0);
            }
            p1.n = 0;
            bput(&p1, 0x2502, A_BORDER);
            bput(&p1, ' ', 0);
            wrap(&t, &p1, &p1, W);
            continue;
        }
        if (listmark(i, &ta, &num)) {                     /* - item, 1. item */
            int depth = (int)(indentof(i) / 2);
            t.n = 0;
            inl(&t, ta, le[i], 0);
            long mark = ls[i] + indentof(i);
            for (i++; i < nl && !breaks(i) && indentof(i) > 0; i++) {
                bput(&t, ' ', 0);
                inl(&t, ls[i] + indentof(i), le[i], 0);
            }
            p1.n = p2.n = 0;
            for (int k = 0; k < depth * 2 + 1; k++) { bput(&p1, ' ', 0); bput(&p2, ' ', 0); }
            if (num) {
                for (long k = mark; k < ta - 1; k++) bput(&p1, src[k], A_BOLD);
            } else bput(&p1, 0x2022, A_BOLD);
            while (p1.n < p2.n + (num ? (int)(ta - mark) : 2)) bput(&p1, ' ', 0);
            while (p2.n < p1.n) bput(&p2, ' ', 0);
            wrap(&t, &p1, &p2, W);
            continue;
        }
        t.n = 0;                                          /* a paragraph */
        for (; i < nl && !(t.n && breaks(i)); i++) {
            if (t.n) bput(&t, ' ', 0);
            inl(&t, ls[i] + indentof(i), le[i], 0);
        }
        wrap(&t, 0, 0, W);
    }
    free(t.v); free(p1.v); free(p2.v);
}
