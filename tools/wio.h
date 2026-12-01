/* wio.h - word I/O shared by the toolchain (tas, tld, tfs, tdis).
 *
 * Binary trivm files (TRX executables, disk images) are word streams.
 * On the host a word is 8 bytes: a little-endian u64 holding 27 BCT
 * trits (2 bits each: 00 = 0, 01 = +1, 10 = -1). Inside trivm a file is
 * a sequence of trytes and a word is 3 trytes, low first. The tools are
 * written in the C subset trc compiles, so the same source builds on
 * both sides; only these two functions differ.
 */
#ifndef WIO_H
#define WIO_H

#include <stdio.h>
#include <string.h>

#define TRX_MAGIC 4782969L      /* 3^14: first word of a TRX file */
#define OBJ_MAGIC 4782972L      /* 3^14 + 3: a TOB3 object (docs/TOOLCHAIN.md) */
#define LIB_MAGIC 4782973L      /* 3^14 + 4: a TLIB library */
#define TLM_MAGIC 4782974L      /* 3^14 + 5: a TLM1 language model (nn/trilm) */
#define P9V  19683L
#define P27V 7625597484987L

/* wrap to the balanced range of n trytes' worth of trits */
static long bal(long v, long mod)
{
    long h = (mod - 1) / 2;
    v = v % mod;
    if (v > h) v = v - mod;
    if (v < -h) v = v + mod;
    return v;
}

#ifdef __trivm__

static void put_word(FILE *f, long v)
{
    /* (char) keeps the low 9 trits, balanced: one TEXT instruction */
    long t0 = (char)v;
    long r = (v - t0) / P9V;
    long t1 = (char)r;
    putc((int)t0, f);
    putc((int)t1, f);
    putc((char)((r - t1) / P9V), f);
}

/* returns 0 at end of file, sets *v. fread, not getc: a tryte can be
 * -1, which getc cannot tell from EOF */
static int get_word(FILE *f, long *v)
{
    char c[3];
    if (fread(c, 1, 3, f) != 3) return 0;
    *v = c[0] + c[1] * P9V + c[2] * P9V * P9V;
    return 1;
}

/* n trytes, padded with zeros to whole words */
static void put_trytes(FILE *f, long *t, long n)
{
    long w = (n + 2) / 3 * 3;
    for (long i = 0; i < w; i++) putc(i < n ? (char)t[i] : 0, f);
}

static int get_trytes(FILE *f, long *t, long n)
{
    char buf[729];
    long w = (n + 2) / 3 * 3, done = 0;
    while (done < w) {
        long k = w - done > 729 ? 729 : w - done;
        if ((long)fread(buf, 1, k, f) != k) return 0;
        for (long i = 0; i < k && done + i < n; i++) t[done + i] = buf[i];
        done += k;
    }
    return 1;
}

static long word_pos(FILE *f) { return ftell(f) / 3; }
static void seek_word(FILE *f, long w) { fseek(f, w * 3, SEEK_SET); }

#else

static void put_word(FILE *f, long v)
{
    unsigned long long w = 0;
    v = bal(v, P27V);
    long a = v < 0 ? -v : v;
    for (int i = 0; i < 27; i++) {
        int d = (int)(a % 3);
        a = a / 3;
        if (d > 1) { a++; d = d - 3; }
        int t = v < 0 ? -d : d;
        unsigned long long code = t == 0 ? 0 : t > 0 ? 1 : 2;
        w |= code << (2 * i);
    }
    for (int i = 0; i < 8; i++) fputc((int)((w >> (8 * i)) & 255), f);
}

static int get_word(FILE *f, long *v)
{
    unsigned long long w = 0;
    for (int i = 0; i < 8; i++) {
        int c = fgetc(f);
        if (c == EOF) return 0;
        w |= (unsigned long long)c << (8 * i);
    }
    long x = 0, p = 1;
    for (int i = 0; i < 27; i++) {
        int code = (int)((w >> (2 * i)) & 3);
        x += (code == 1 ? 1 : code == 2 ? -1 : 0) * p;
        p = p * 3;
    }
    *v = x;
    return 1;
}


static void put_trytes(FILE *f, long *t, long n)
{
    for (long i = 0; i < n; i += 3)
        put_word(f, t[i] + (i + 1 < n ? t[i + 1] : 0) * P9V + (i + 2 < n ? t[i + 2] : 0) * P9V * P9V);
}

static int get_trytes(FILE *f, long *t, long n)
{
    for (long i = 0; i < n; i += 3) {
        long v, t0, t1, r;
        if (!get_word(f, &v)) return 0;
        t0 = bal(v, P9V);
        r = (v - t0) / P9V;
        t1 = bal(r, P9V);
        t[i] = t0;
        if (i + 1 < n) t[i + 1] = t1;
        if (i + 2 < n) t[i + 2] = bal((r - t1) / P9V, P9V);
    }
    return 1;
}

static long word_pos(FILE *f) { return ftell(f) / 8; }
static void seek_word(FILE *f, long w) { fseek(f, w * 8, SEEK_SET); }

#endif

/* a name: its length, then its characters three to a word */
static void put_str(FILE *f, char *s)
{
    long n = (long)strlen(s), t[256];
    if (n > 255) n = 255;
    for (long i = 0; i < n; i++) t[i] = s[i];
    put_word(f, n);
    put_trytes(f, t, n);
}

static int get_str(FILE *f, char *buf)
{
    long n, t[256];
    if (!get_word(f, &n) || n < 0 || n > 255 || !get_trytes(f, t, n)) return 0;
    for (long i = 0; i < n; i++) buf[i] = (char)t[i];
    buf[n] = 0;
    return 1;
}
#endif
