/* tlm.c - a ternary language model (TLM1) in integers: see <tnn.h> and
 * nn/README.md. nn/trilm/tlm.py is the same computation on the
 * host; every rounding here has its twin there.
 *
 * Fixed-point units (powers of 3): residual x 3^-10, q/k/v 3^-7,
 * gate/up 3^-10, exp argument 3^-6, exp and probabilities 3^-12, RoPE
 * 3^-12, logits 3^-9. A scale is a pair (m, e): m * 3^e, m in [3^12, 3^13). */
#include <tnn.h>
#include <tern.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#define XU 10
#define AU 7
#define FU 10
#define ZU 6
#define EU 12
#define CU 12
#define LU 9
#define HDR 64

static long p3[27] = {
    1, 3, 9, 27, 81, 243, 729, 2187, 6561, 19683, 59049, 177147, 531441, 1594323,
    4782969, 14348907, 43046721, 129140163, 387420489, 1162261467, 3486784401,
    10460353203, 31381059609, 94143178827, 282429536481, 847288609443, 2541865828329
};

/* round(v / 3^k) to nearest: dropping k balanced trits (k < 0
 * multiplies). One SHL. */
#define RSH(v, k) t_shl((v), -(k))

/* round(a / b), b > 0, halves away from zero */
static long rdiv(long a, long b)
{
    return a >= 0 ? (2 * a + b) / (2 * b) : -((-2 * a + b) / (2 * b));
}

static long isqrt(long n)
{
    long x = n, y = (n + 1) / 2;
    if (n < 2) return n;
    while (y < x) { x = y; y = (x + n / x) / 2; }
    return x;
}

typedef struct { long m, e; } tf;

/* m < 3^26 */
static tf tf_norm(long m, long e)
{
    tf r;
    long k = 13;
    if (m == 0) { r.m = r.e = 0; return r; }
    while (k > 0 && m < p3[12 + k]) k--;          /* the least k with m < 3^(13+k) */
    if (k) {
        m = RSH(m, k);
        e += k;
        if (m == p3[13]) { m = p3[12]; e++; }
    }
    while (m < p3[12]) { m *= 3; e--; }
    r.m = m;
    r.e = e;
    return r;
}

static tf tf_mul(tf a, tf b) { return tf_norm(a.m * b.m, a.e + b.e); }

/* v' = round(v / 3^k) in [3^lo, 3^(lo+1)], v >= 1; returns v', sets *k */
static long norm_to(long v, long lo, long *kp)
{
    long k = 0;
    while (v >= p3[lo + 1 + k]) k++;
    if (!k) while (v * p3[-k] < p3[lo]) k--;
    *kp = k;
    return RSH(v, k);
}

static tf tf_div(long a, long b)
{
    long ka, kb, an = norm_to(a, 24, &ka), bn = norm_to(b, 11, &kb);
    return tf_norm(rdiv(an, bn), ka - kb);
}

/* out[i] = round(v[i] * t * 3^eo): v shifted below 3^13 first */
static void scalev(const long *v, long n, tf t, long eo, long *out)
{
    long m = t.m, f = t.e + eo;
    if (!m) { memset(out, 0, n * sizeof(long)); return; }
    for (long i = 0; i < n; i++) {
        long x = v[i], a = x < 0 ? -x : x, k = 0;
        while (k < 14 && a >= p3[13 + k]) k++;
        out[i] = RSH(RSH(x, k) * m, -(f + k));
    }
}

static long amax(const long *v, long n)
{
    long mx = 0;
    for (long i = 0; i < n; i++) {
        long a = v[i] < 0 ? -v[i] : v[i];
        if (a > mx) mx = a;
    }
    return mx;
}

/* per-vector absmax quantization to -qmax..qmax: q, and v ~ q * step */
static tf quant(const long *v, long n, long qmax, long *q)
{
    long mx = amax(v, n), s = 0, mxs, d2;
    tf st;
    if (!mx) { memset(q, 0, n * sizeof(long)); st.m = st.e = 0; return st; }
    while (mx >= p3[19 + s]) s++;
    mxs = RSH(mx, s);
    d2 = 2 * mxs;
    for (long i = 0; i < n; i++) {               /* rdiv(qmax * RSH(v, s), mxs) */
        long a = qmax * RSH(v[i], s);
        q[i] = a >= 0 ? (2 * a + mxs) / d2 : -((mxs - 2 * a) / d2);
    }
    st = tf_div(mxs, qmax);
    st.e += s;
    return st;
}

/* RMSNorm(x) * g, quantized into t->q8; the step in real units */
static tf norm_quant(struct tlm *t, const long *x, const long *g, long G)
{
    long n = t->dim, mx = amax(x, n), k, ss = 0, *h = t->t1;
    tf st;
    if (!mx) { memset(t->q8, 0, n * sizeof(long)); st.m = st.e = 0; return st; }
    norm_to(mx, 9, &k);
    for (long i = 0; i < n; i++) {
        long xs = RSH(x[i], k);
        ss += xs * xs;
        h[i] = xs * g[i];
    }
    st = tf_mul(quant(h, n, t->qmax, t->q8), tf_div(1, isqrt(rdiv(ss, n) * 729)));
    st.e += 3 - G;
    return st;
}

/* exp(-u / 3^6) in units of 3^-12, u >= 0 */
#define EXPU(t, u) ((u) / 729 < (t)->nexp ? RSH((t)->eh[(u) / 729] * (t)->el[(u) % 729], 12) : 0)

/* the trit planes of q (|q| <= qmax < 3^np / 2), interleaved: word c of
 * plane j at pl[c * np + j] */
void tlm_planes(const long *q, long n, int np, long *pl)
{
    long nw = (n + 26) / 27;
    if (np == 5) {
        for (long c = 0, i = 0; c < nw; c++, pl += 5) {
            long p0 = 0, p1 = 0, p2 = 0, p3_ = 0, p4 = 0;
            for (long k = 0; k < 27 && i < n; k++, i++) {
                long v = q[i], p = p3[k];
                p0 += t_ext(v, 0, 1) * p;
                p1 += t_ext(v, 1, 1) * p;
                p2 += t_ext(v, 2, 1) * p;
                p3_ += t_ext(v, 3, 1) * p;
                p4 += t_ext(v, 4, 1) * p;
            }
            pl[0] = p0; pl[1] = p1; pl[2] = p2; pl[3] = p3_; pl[4] = p4;
        }
        return;
    }
    memset(pl, 0, nw * np * sizeof(long));
    for (long i = 0; i < n; i++) {
        long v = q[i], p = p3[i % 27], *o = pl + (i / 27) * np;
        for (int j = 0; j < np && v; j++) {
            long d = t_ext(v, 0, 1);
            o[j] += d * p;
            v = RSH(v, 1);
        }
    }
}

/* os/lib/arch/trivm/tlm_s.tas: 5 activation planes; the head with 4
 * weight planes */
void tlm_mv5(const long *w, long rows, long nw, const long *pl, long *acc);
void tlm_head4(const long *w, long rows, long nw, const long *pl, long *acc);   /* tlmpar.c */

#ifndef __trivm__
/* their C twins for other machines: the same sums, by the definition */
void tlm_mv5(const long *w, long rows, long nw, const long *pl, long *acc)
{
    for (long r = 0; r < rows; r++, w += nw) {
        long s = 0;
        for (int j = 4; j >= 0; j--) {
            long sj = 0;
            for (long c = 0; c < nw; c++) sj += t_dot(w[c], pl[c * 5 + j]);
            s = 3 * s + sj;
        }
        acc[r] = s;
    }
}

/* w: 4 weight planes, S words apart; acc[r] = sum over i, j of 3^(i+j)
 * times the dot product of weight plane i and activation plane j */
void tlm_head45(const long *w, long rows, long nw, const long *pl, long *acc, long S)
{
    for (long r = 0; r < rows; r++, w += nw) {
        long s = 0;
        for (int k = 7; k >= 0; k--) {           /* k = i + j */
            long sk = 0;
            for (int i = 0; i < 4; i++)
                if (k - i >= 0 && k - i < 5)
                    for (long c = 0; c < nw; c++) sk += t_dot(w[i * S + c], pl[c * 5 + k - i]);
            s = 3 * s + sk;
        }
        acc[r] = s;
    }
}
#endif

/* the dense kernel on the calling thread (tlm_dense in tlmpar.c splits
 * the rows between threads) */
void tlm_dense1(const long *w, long rows, long nw, const long *pl, int np, long *acc)
{
    if (np == 5) {
        tlm_mv5(w, rows, nw, pl, acc);
        return;
    }
    for (long r = 0; r < rows; r++) {
        const long *row = w + r * nw;
        long s = 0;
        for (int j = np - 1; j >= 0; j--) {
            long sj = 0;
            for (long c = 0; c < nw; c++) sj += t_dot(row[c], pl[c * np + j]);
            s = 3 * s + sj;
        }
        acc[r] = s;
    }
}

/* out = (the matrix . q8) * mat scale * step, in units of 3^-eo */
static void matvec(struct tlm *t, struct tlm_mat *a, tf step, long eo, long *out)
{
    tf c;
    c.m = a->m;
    c.e = a->e;
    c = tf_mul(c, step);
    tlm_dense(a->w, a->rows, a->words, t->pl, (int)t->aplanes, t->acc);
    scalev(t->acc, a->rows, c, eo, out);
}

int tlm_embed(struct tlm *t, long tok)
{
    long *w = t->t2;
    char *e = (char *)(w + 2);
    tf s;
    if (lseek(t->fd, (t->off_emb + tok * t->erow) * 3, SEEK_SET) < 0 ||
        read(t->fd, w, t->erow * 3) != t->erow * 3) return -1;
    s.m = w[0];
    s.e = w[1];
    for (long i = 0; i < t->dim; i++) t->t1[i] = e[i];
    scalev(t->t1, t->dim, s, XU, t->x);
    return 0;
}

/* attention's inner loops, in functions of their own so that trc keeps
 * every variable in a register */
static long dotw(const long *a, const long *b, long n)
{
    long s = 0;
    for (const long *e = a + n; a < e; a++, b++) s += *a * *b;
    return s;
}

static void axpy(long *o, const long *v, long w, long n)
{
    for (const long *e = v + n; v < e; v++, o++) *o += w * *v;
}

/* heads r0..r1-1 of attention: scores, softmax, the sum of values, into
 * t->t3; part k has its own row of scores */
struct ahead { struct tlm *t; long *q, l, pos; };

static void attn_heads(void *a, int k, long r0, long r1)
{
    struct ahead *ah = a;
    struct tlm *t = ah->t;
    long D = t->hdim, n = t->dim, pos = ah->pos, l = ah->l, *o = t->t3, *z = t->sc + k * t->ctx;
    for (long h = r0 * D; h < r1 * D; h += D) {
        long zmax = 0, E = 0, *qh = ah->q + h;
        for (long p = 0; p <= pos; p++) {
            z[p] = rdiv(dotw(qh, t->kc + (l * t->ctx + p) * n + h, D), 8 * p3[2 * AU - ZU]);
            if (p == 0 || z[p] > zmax) zmax = z[p];
        }
        for (long p = 0; p <= pos; p++) {
            z[p] = EXPU(t, zmax - z[p]);
            E += z[p];
        }
        for (long i = 0; i < D; i++) o[h + i] = 0;
        for (long p = 0; p <= pos; p++) {
            axpy(o + h, t->vc + (l * t->ctx + p) * n + h, rdiv(z[p] * p3[EU], E), D);
        }
        for (long i = 0; i < D; i++) o[h + i] = RSH(o[h + i], EU);
    }
}

void tlm_attn(struct tlm *t, long l, long pos)
{
    struct ahead ah;
    struct tlm_layer *L = &t->layer[l];
    long D = t->hdim, half = D / 2, n = t->dim;
    long *q = t->t2, *k = t->kc + (l * t->ctx + pos) * n, *v = t->vc + (l * t->ctx + pos) * n;
    long *c = t->cos + pos * half, *s = t->sin + pos * half, *o = t->t3;
    tf st = norm_quant(t, t->x, L->g1, L->g1e);
    tlm_planes(t->q8, n, (int)t->aplanes, t->pl);
    matvec(t, &L->mat[0], st, AU, q);
    matvec(t, &L->mat[1], st, AU, k);
    matvec(t, &L->mat[2], st, AU, v);
    for (long h = 0; h < n; h += D)                     /* RoPE: pairs (i, i + D/2) of each head */
        for (long i = 0; i < half; i++) {
            long a = q[h + i], b = q[h + i + half];
            q[h + i] = RSH(a * c[i] - b * s[i], CU);
            q[h + i + half] = RSH(b * c[i] + a * s[i], CU);
            a = k[h + i];
            b = k[h + i + half];
            k[h + i] = RSH(a * c[i] - b * s[i], CU);
            k[h + i + half] = RSH(b * c[i] + a * s[i], CU);
        }
    ah.t = t; ah.q = q; ah.l = l; ah.pos = pos;
    if (pos >= 32) tlm_par(attn_heads, &ah, t->nheads);    /* worth the threads from here */
    else attn_heads(&ah, 0, 0, t->nheads);
    st = quant(o, n, t->qmax, t->q8);
    st.e -= AU;
    tlm_planes(t->q8, n, (int)t->aplanes, t->pl);
    matvec(t, &L->mat[3], st, XU, o);
    for (long i = 0; i < n; i++) t->x[i] += o[i];
}

void tlm_mlp(struct tlm *t, long l)
{
    struct tlm_layer *L = &t->layer[l];
    long n = t->dim, f = t->ffn, *g = t->t2, *u = t->t3;
    tf st = norm_quant(t, t->x, L->g2, L->g2e);
    tlm_planes(t->q8, n, (int)t->aplanes, t->pl);
    matvec(t, &L->mat[4], st, FU, g);
    matvec(t, &L->mat[5], st, FU, u);
    for (long i = 0; i < f; i++) {                     /* SiLU(g) * u, sigmoid from exp */
        long a = g[i] < 0 ? -g[i] : g[i];
        long sp = rdiv(p3[2 * EU], p3[EU] + EXPU(t, RSH(a, FU - ZU)));
        long sig = g[i] >= 0 ? sp : p3[EU] - sp;
        g[i] = RSH(g[i] * sig, EU) * u[i];
    }
    st = quant(g, f, t->qmax, t->q8);
    st.e -= 2 * FU;
    tlm_planes(t->q8, f, (int)t->aplanes, t->pl);
    matvec(t, &L->mat[6], st, XU, u);
    for (long i = 0; i < n; i++) t->x[i] += u[i];
}

/* the head's logits times tf_mul(row scale, st), inline; the first
 * largest of each part (parts are in row order: merged with a strict >,
 * that is the first largest of all, as one loop finds it) */
struct hscale { struct tlm *t; tf st; long best[TLM_MAXT]; };

static void head_scale(void *a, int part, long r0, long r1)
{
    struct hscale *h = a;
    struct tlm *t = h->t;
    tf st = h->st;
    long best = r0;
    for (long r = r0; r < r1; r++) {
        long p = t->htf[2 * r] * st.m, k = p >= p3[25] ? 13 : 12, m = RSH(p, k);
        long e = t->htf[2 * r + 1] + st.e + k + LU, x = t->logits[r], a = x < 0 ? -x : x, j = 0;
        if (m == p3[13]) { m = p3[12]; e++; }
        while (j < 14 && a >= p3[13 + j]) j++;
        x = RSH(RSH(x, j) * m, -(e + j));
        t->logits[r] = x;
        if (x > t->logits[best]) best = r;
    }
    h->best[part] = best;
}

long tlm_head(struct tlm *t)
{
    long nw = (t->dim + 26) / 27, V = t->vocab, best;
    struct hscale h;
    tf st = norm_quant(t, t->x, t->gf, t->gfe);
    tlm_planes(t->q8, t->dim, (int)t->aplanes, t->pl);
    if (t->hplanes == 4 && t->aplanes == 5)
        tlm_head4(t->hw, V, nw, t->pl, t->logits);
    else {
        for (long r = 0; r < V; r++) t->logits[r] = 0;
        for (long i = t->hplanes - 1; i >= 0; i--) {
            tlm_dense(t->hw + i * V * nw, V, nw, t->pl, (int)t->aplanes, t->acc);
            for (long r = 0; r < V; r++) t->logits[r] = 3 * t->logits[r] + t->acc[r];
        }
    }
    h.t = t;
    h.st = st;
    for (int k = 0; k < TLM_MAXT; k++) h.best[k] = -1;
    tlm_par(head_scale, &h, V);
    best = h.best[0];
    for (int k = 1; k < TLM_MAXT; k++)
        if (h.best[k] >= 0 && t->logits[h.best[k]] > t->logits[best]) best = h.best[k];
    return best;
}

long tlm_sample(struct tlm *t, long temp, long rnd)
{
    long mx = 0, E = 0, *lg = t->logits, *e = t->acc;
    for (long r = 1; r < t->vocab; r++) if (lg[r] > lg[mx]) mx = r;
    if (temp <= 0) return mx;
    for (long r = 0; r < t->vocab; r++) {
        long u = rdiv((lg[mx] - lg[r]) * 1000, temp * p3[LU - ZU]);
        e[r] = EXPU(t, u);
        E += e[r];
    }
    rnd %= E;
    for (long r = 0; r < t->vocab; r++) {
        rnd -= e[r];
        if (rnd < 0) return r;
    }
    return mx;
}
