/* tlmtok.c - loading a TLM1 model (<tnn.h>, nn/trilm/convert.py writes
 * it) and its tokenizer: GPT-NeoX byte-level BPE. nn/trilm/tlm.py does
 * the same on the host. Text is a Tryton/trinix string: one code point
 * per tryte. */
#include <tnn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#define HDR 64
#define NCLS 9842                      /* character classes for code points 0..9841 */

static int rdw(int fd, void *p, long words)
{
    char *c = p;
    long n = words * 3;
    while (n > 0) {
        long k = read(fd, c, n);
        if (k <= 0) return -1;
        c += k;
        n -= k;
    }
    return 0;
}

static long *rdnew(int fd, long words, int *bad)
{
    long *p = malloc((words ? words : 1) * sizeof(long));
    if (!p || rdw(fd, p, words) < 0) *bad = 1;
    return p;
}

static long hslot(long a, long b, long size)
{
    long h = (a * 50331 + b) % size;
    return h < 0 ? h + size : h;
}

int tlm_load(struct tnn_model *m, const char *path)
{
    long h[HDR], nw;
    int bad = 0, fd = open(path, O_RDONLY);
    struct tlm *t;
    memset(m, 0, sizeof *m);
    if (fd < 0) { fprintf(stderr, "tlm: cannot open %s\n", path); return -1; }
    if (rdw(fd, h, HDR) < 0 || h[0] != TLM_MAGIC || h[1] != 1) {
        fprintf(stderr, "tlm: %s is not a TLM1 model\n", path);
        close(fd);
        return -1;
    }
    t = calloc(1, sizeof *t);
    t->fd = fd;
    t->dim = h[2]; t->nlayers = h[3]; t->nheads = h[4]; t->hdim = h[5]; t->ffn = h[6];
    t->vocab = h[7]; t->ctx = h[8]; t->aplanes = h[9]; t->hplanes = h[10]; t->nexp = h[11];
    t->eos = h[12]; t->ntok = h[13]; t->nmerge = h[14];
    t->qmax = 1;
    for (long i = 0; i < t->aplanes; i++) t->qmax *= 3;
    t->qmax = (t->qmax - 1) / 2;
    t->off_emb = h[20];
    t->erow = 2 + (t->dim + 2) / 3;
    lseek(fd, h[16] * 3, SEEK_SET);
    t->eh = rdnew(fd, t->nexp, &bad);
    t->el = rdnew(fd, 729, &bad);
    t->cos = rdnew(fd, t->ctx * t->hdim / 2, &bad);
    t->sin = rdnew(fd, t->ctx * t->hdim / 2, &bad);
    lseek(fd, h[17] * 3, SEEK_SET);
    t->layer = calloc(t->nlayers, sizeof(struct tlm_layer));
    for (long l = 0; l < t->nlayers && !bad; l++) {
        struct tlm_layer *L = &t->layer[l];
        rdw(fd, &L->g1e, 1);
        L->g1 = rdnew(fd, t->dim, &bad);
        rdw(fd, &L->g2e, 1);
        L->g2 = rdnew(fd, t->dim, &bad);
        for (int i = 0; i < 7 && !bad; i++) {
            struct tlm_mat *a = &L->mat[i];
            if (rdw(fd, &a->m, 4) < 0) bad = 1;
            a->words = (a->cols + 26) / 27;
            a->w = rdnew(fd, a->rows * a->words, &bad);
        }
    }
    lseek(fd, h[18] * 3, SEEK_SET);
    rdw(fd, &t->gfe, 1);
    t->gf = rdnew(fd, t->dim, &bad);
    lseek(fd, h[19] * 3, SEEK_SET);
    nw = (t->dim + 26) / 27;
    t->htf = rdnew(fd, 2 * t->vocab, &bad);
    t->hw = rdnew(fd, t->hplanes * t->vocab * nw, &bad);
    lseek(fd, h[21] * 3, SEEK_SET);
    t->toff = rdnew(fd, t->ntok + 1, &bad);
    if (!bad) t->tbytes = (char *)rdnew(fd, (t->toff[t->ntok] + 2) / 3, &bad);
    t->mg = rdnew(fd, 3 * t->nmerge, &bad);
    t->ccls = (char *)rdnew(fd, (NCLS + 2) / 3, &bad);
    rdw(fd, &t->nadded, 1);
    t->added = rdnew(fd, t->nadded, &bad);
    if (bad) {
        fprintf(stderr, "tlm: %s: short file or out of memory\n", path);
        close(fd);
        return -1;
    }
    /* merges: a hash table from the pair to its rank + 1 */
    t->mhsize = 1;
    while (t->mhsize < 2 * t->nmerge) t->mhsize *= 3;
    t->mh = calloc(t->mhsize, sizeof(long));
    for (long r = 0; r < t->nmerge; r++) {
        long s = hslot(t->mg[3 * r], t->mg[3 * r + 1], t->mhsize);
        while (t->mh[s]) s = (s + 1) % t->mhsize;
        t->mh[s] = r + 1;
    }
    for (long b = 0; b < 256; b++) t->byteid[b] = -1;
    for (long i = 0; i < t->ntok; i++)
        if (t->toff[i + 1] - t->toff[i] == 1) {
            long b = t->tbytes[t->toff[i]];
            if (t->byteid[b] < 0) t->byteid[b] = i;
        }
    /* state and scratch */
    {
        long big = t->ffn > t->dim ? t->ffn : t->dim, kv = t->nlayers * t->ctx * t->dim;
        t->kc = calloc(kv, sizeof(long));
        t->vc = calloc(kv, sizeof(long));
        t->x = calloc(t->dim, sizeof(long));
        t->logits = calloc(t->vocab, sizeof(long));
        t->q8 = calloc(big, sizeof(long));
        t->pl = calloc(t->aplanes * ((big + 26) / 27), sizeof(long));
        t->acc = calloc(t->vocab > big ? t->vocab : big, sizeof(long));
        t->t1 = calloc(big, sizeof(long));
        t->t2 = calloc(big > t->erow ? big : t->erow, sizeof(long));
        t->t3 = calloc(big, sizeof(long));
        t->sc = calloc(t->ctx * TLM_MAXT, sizeof(long));   /* attention scores: one row per part */
        t->sutf = calloc(2, sizeof(long));
        t->kc0 = t->kc;                /* one slot of the whole context */
        t->vc0 = t->vc;
        t->nslots = t->fit = 1;
        t->ctx0 = t->ctx;
        if (!t->kc || !t->vc || !t->x || !t->logits || !t->q8 || !t->pl || !t->acc || !t->t1 ||
            !t->t2 || !t->t3 || !t->sc || !t->mh || !t->sutf) {
            fprintf(stderr, "tlm: out of memory\n");
            close(fd);
            return -1;
        }
    }
    m->lm = t;
    tlm_threads();                     /* the pool for the matrix products (tlmpar.c) */
    for (int i = 0; i < 32 && h[32 + i] > 0; i++) m->name[i] = (char)h[32 + i];
    m->levels = t->qmax;
    m->planes = (int)t->aplanes;
    m->nlayers = 0;                    /* no TNN1 layers */
    return 0;
}

/* ---- KV cache slots ----
 * Slots that fit go into the cache load() made (no new memory); the
 * rest get blocks of their own. Each slot keeps piece()'s UTF-8 state. */
int tlm_slots(struct tlm *t, long n, long ctx)
{
    long per = t->nlayers * ctx * t->dim, fit = t->ctx0 / ctx;
    free(t->kx);
    free(t->vx);
    free(t->sutf);
    t->kx = t->vx = 0;
    t->nslots = t->ctx = t->slot = t->cp = t->need = 0;
    if (fit > n) fit = n;
    t->sutf = calloc(2 * n, sizeof(long));
    if (n > fit) {
        t->kx = calloc((n - fit) * per, sizeof(long));
        t->vx = calloc((n - fit) * per, sizeof(long));
    }
    if (!t->sutf || (n > fit && (!t->kx || !t->vx))) return -1;
    memset(t->kc0, 0, fit * per * sizeof(long));
    memset(t->vc0, 0, fit * per * sizeof(long));
    t->nslots = n;
    t->fit = fit;
    t->ctx = ctx;
    tlm_use_slot(t, 0);
    return 0;
}

void tlm_use_slot(struct tlm *t, long i)
{
    long per = t->nlayers * t->ctx * t->dim;
    t->sutf[2 * t->slot] = t->cp;
    t->sutf[2 * t->slot + 1] = t->need;
    t->slot = i;
    t->cp = t->sutf[2 * i];
    t->need = t->sutf[2 * i + 1];
    t->kc = i < t->fit ? t->kc0 + i * per : t->kx + (i - t->fit) * per;
    t->vc = i < t->fit ? t->vc0 + i * per : t->vx + (i - t->fit) * per;
}

/* ---- the tokenizer ---- */
static int cls(struct tlm *t, long c) { return c >= 0 && c < NCLS ? t->ccls[c] : 1; }

static long rank(struct tlm *t, long a, long b, long *merged)
{
    long s = hslot(a, b, t->mhsize);
    while (t->mh[s]) {
        long r = t->mh[s] - 1;
        if (t->mg[3 * r] == a && t->mg[3 * r + 1] == b) { *merged = t->mg[3 * r + 2]; return r; }
        s = (s + 1) % t->mhsize;
    }
    return -1;
}

/* BPE on the UTF-8 bytes of s[0..n): appends the ids to out */
static long bpe(struct tlm *t, const char *s, long n, long *out, long k, long max)
{
    long *ids = malloc((3 * n + 1) * sizeof(long)), m = 0;
    for (long i = 0; i < n; i++) {
        long c = s[i], b[3], nb = 0;
        if (c < 0x80) b[nb++] = c;
        else if (c < 0x800) { b[nb++] = 0xC0 | (c >> 6); b[nb++] = 0x80 | (c & 0x3F); }
        else { b[nb++] = 0xE0 | (c >> 12); b[nb++] = 0x80 | ((c >> 6) & 0x3F); b[nb++] = 0x80 | (c & 0x3F); }
        for (long j = 0; j < nb; j++) ids[m++] = t->byteid[b[j]];
    }
    while (m > 1) {
        long best = -1, at = 0, id = 0, mid;
        for (long i = 0; i + 1 < m; i++) {
            long r = rank(t, ids[i], ids[i + 1], &mid);
            if (r >= 0 && (best < 0 || r < best)) { best = r; at = i; id = mid; }
        }
        if (best < 0) break;
        ids[at] = id;
        for (long i = at + 1; i + 1 < m; i++) ids[i] = ids[i + 1];
        m--;
    }
    for (long i = 0; i < m && k < max; i++) out[k++] = ids[i];
    free(ids);
    return k;
}

/* GPT-2's pre-tokenizer on s[0..n), then BPE on each piece */
static long words(struct tlm *t, const char *s, long n, long *out, long k, long max)
{
    long i = 0;
    while (i < n) {
        long j = i;
        if (s[i] == '\'' && i + 1 < n && (s[i + 1] == 's' || s[i + 1] == 't' || s[i + 1] == 'm' || s[i + 1] == 'd'))
            j = i + 2;
        else if (s[i] == '\'' && i + 2 < n && ((s[i + 1] == 'r' && s[i + 2] == 'e') ||
                 (s[i + 1] == 'v' && s[i + 2] == 'e') || (s[i + 1] == 'l' && s[i + 2] == 'l')))
            j = i + 3;
        else {
            long q = s[i] == ' ' && i + 1 < n && cls(t, s[i + 1]) != 3 ? i + 1 : i;
            int c = cls(t, s[q]);
            if (c != 3) {
                j = q;
                while (j < n && cls(t, s[j]) == c) j++;
            } else {
                while (j < n && cls(t, s[j]) == 3) j++;
                if (j < n && j - i > 1) j--;
            }
        }
        k = bpe(t, s + i, j - i, out, k, max);
        i = j;
    }
    return k;
}

long tlm_encode(struct tlm *t, const char *s, long *out, long max)
{
    long n = strlen(s), start = 0, k = 0;
    for (long i = 0; i <= n;) {
        long hit = -1, hl = 0;
        for (long a = 0; a < t->nadded && i < n; a++) {
            long id = t->added[a], len = t->toff[id + 1] - t->toff[id];
            if (len > hl && i + len <= n && !memcmp(s + i, t->tbytes + t->toff[id], len)) { hit = id; hl = len; }
        }
        if (hit < 0 && i < n) { i++; continue; }
        k = words(t, s + start, i - start, out, k, max);
        if (hit < 0) break;
        if (k < max) out[k++] = hit;
        i += hl;
        start = i;
    }
    return k;
}

long tlm_piece(struct tlm *t, long tok, char *out)
{
    long k = 0, cp = t->cp, need = t->need, a = 0, b = 0;
    if (tok < t->ntok) { a = t->toff[tok]; b = t->toff[tok + 1]; }
    for (long i = a; i < b; i++) {
        long c = t->tbytes[i];
        if (need && (c & 0xC0) == 0x80) {
            cp = cp << 6 | (c & 0x3F);
            if (--need == 0) out[k++] = cp > 0 && cp <= 9841 ? (char)cp : '?';
            continue;
        }
        if (need) { out[k++] = '?'; need = 0; }
        if (c < 0x80) out[k++] = c ? (char)c : '?';
        else if (c >= 0xF0) { cp = c & 7; need = 3; }
        else if (c >= 0xE0) { cp = c & 15; need = 2; }
        else if (c >= 0xC0) { cp = c & 31; need = 1; }
        else out[k++] = '?';
    }
    t->cp = cp;
    t->need = need;
    out[k] = 0;
    return k;
}
