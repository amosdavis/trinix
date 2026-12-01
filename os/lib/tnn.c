/* tnn.c - the ternary neural-network runtime (see <tnn.h>). */
#include <tnn.h>
#include <tern.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long pow3[28];

static void init_pow3(void)
{
    if (pow3[0]) return;
    pow3[0] = 1;
    for (int i = 1; i < 28; i++) pow3[i] = pow3[i - 1] * 3;
}

/* the next whitespace-separated word of f; 0 at the end */
static int word(FILE *f, char *buf, int n)
{
    int c, k = 0;
    while ((c = getc(f)) == ' ' || c == '\n' || c == '\t' || c == '\r') ;
    while (c != EOF && c != ' ' && c != '\n' && c != '\t' && c != '\r') {
        if (k < n - 1) buf[k++] = (char)c;
        c = getc(f);
    }
    buf[k] = 0;
    return k > 0;
}

static int num(FILE *f, long *v)
{
    char b[32], *e;
    if (!word(f, b, sizeof b)) return 0;
    *v = strtol(b, &e, 10);
    return *e == 0;
}

static int key(FILE *f, char *want)
{
    char b[32];
    return word(f, b, sizeof b) && !strcmp(b, want);
}

int tnn_load(struct tnn_model *m, const char *path)
{
    FILE *f = fopen(path, "r");
    long nl, planes;
    memset(m, 0, sizeof *m);
    if (!f) { fprintf(stderr, "tnn: cannot open %s\n", path); return -1; }
    if (!key(f, "TNN1") || !word(f, m->name, sizeof m->name)) goto bad;
    if (!key(f, "levels") || !num(f, &m->levels) || !key(f, "planes") || !num(f, &planes) ||
        !key(f, "layers") || !num(f, &nl)) goto bad;
    m->planes = (int)planes;
    if (nl < 1 || nl > TNN_MAXLAYERS || m->planes < 1 || m->planes > 27) goto bad;
    for (int i = 0; i < nl; i++) {
        struct tnn_layer *l = &m->layer[i];
        if (!key(f, "dense") || !num(f, &l->rows) || !num(f, &l->cols) || !num(f, &l->words)) goto bad;
        if (l->rows < 1 || l->cols < 1 || l->words != (l->cols + 26) / 27) goto bad;
        if (i > 0 && l->cols != m->layer[i - 1].rows) goto bad;
        l->w = malloc(l->rows * l->words * sizeof(long));
        if (!l->w) { fprintf(stderr, "tnn: out of memory\n"); fclose(f); return -1; }
        m->nlayers = i + 1;
        for (long k = 0; k < l->rows * l->words; k++)
            if (!num(f, &l->w[k])) goto bad;
    }
    fclose(f);
    return 0;
bad:
    fprintf(stderr, "tnn: %s is not a TNN1 model\n", path);
    fclose(f);
    tnn_free(m);
    return -1;
}

void tnn_free(struct tnn_model *m)
{
    for (int i = 0; i < m->nlayers; i++) free(m->layer[i].w);
    m->nlayers = 0;
}

void tnn_planes(const long *x, long n, int planes, long *out)
{
    long nw = (n + 26) / 27;
    init_pow3();
    memset(out, 0, planes * nw * sizeof(long));
    for (long k = 0; k < n; k++) {
        long v = x[k], w = k / 27, p = pow3[k % 27];
        for (int j = 0; j < planes && v; j++) {
            long d = v % 3;                    /* balanced digit: -1, 0, +1 */
            if (d == 2) d = -1;
            if (d == -2) d = 1;
            out[j * nw + w] += d * p;
            v = (v - d) / 3;
        }
    }
}

void tnn_dense(const struct tnn_layer *l, const long *planes, int np, long *acc)
{
    long nw = l->words;
    init_pow3();
    for (long r = 0; r < l->rows; r++) {
        const long *row = l->w + r * nw;
        long a = 0;
        for (int j = 0; j < np; j++) {
            const long *pl = planes + j * nw;
            long s = 0;
            for (long c = 0; c < nw; c++) s += t_dot(row[c], pl[c]);
            a += s * pow3[j];
        }
        acc[r] = a;
    }
}

void tnn_requant(long *v, long n, long levels)
{
    long mx = 0;
    for (long i = 0; i < n; i++) {
        if (v[i] < 0) v[i] = 0;
        if (v[i] > mx) mx = v[i];
    }
    for (long i = 0; i < n; i++) v[i] = mx ? (v[i] * levels + mx / 2) / mx : 0;
}

long tnn_argmax(const long *v, long n)
{
    long best = 0;
    for (long i = 1; i < n; i++) if (v[i] > v[best]) best = i;
    return best;
}

long tnn_forward(const struct tnn_model *m, const long *x, long *logits)
{
    long maxn = 0;
    for (int i = 0; i < m->nlayers; i++) {
        if (m->layer[i].cols > maxn) maxn = m->layer[i].cols;
        if (m->layer[i].rows > maxn) maxn = m->layer[i].rows;
    }
    long *cur = malloc(maxn * sizeof(long)), *acc = malloc(maxn * sizeof(long));
    long *pl = malloc(m->planes * ((maxn + 26) / 27) * sizeof(long));
    memcpy(cur, x, m->layer[0].cols * sizeof(long));
    for (int i = 0; i < m->nlayers; i++) {
        const struct tnn_layer *l = &m->layer[i];
        tnn_planes(cur, l->cols, m->planes, pl);
        tnn_dense(l, pl, m->planes, acc);
        if (i + 1 < m->nlayers) tnn_requant(acc, l->rows, m->levels);
        memcpy(cur, acc, l->rows * sizeof(long));
    }
    const struct tnn_layer *last = &m->layer[m->nlayers - 1];
    if (logits) memcpy(logits, cur, last->rows * sizeof(long));
    long r = tnn_argmax(cur, last->rows);
    free(cur);
    free(acc);
    free(pl);
    return r;
}
