/* scanf.c - sscanf, fscanf, scanf and their v forms (C99 conversions).
 *
 * Conversions: d i u o x X p, f e g E G a, s c [set] n and %%, with
 * field widths (%31s), assignment suppression (%*d) and the length
 * modifiers hh h l ll L j z t. Whitespace in the format matches any
 * amount of whitespace, including none. The result is the number of
 * assignments, or EOF when the input ends before the first conversion.
 * On trinix short and int and long are all one word, so h, l, j, z and
 * t store a word; hh stores a char; ll a 64-bit long long.
 */
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <ctype.h>
#include <string.h>

struct src {
    char *s;                    /* a string, or */
    FILE *f;                    /* a stream */
    long count;                 /* characters taken so far (%n) */
};

static int get(struct src *in)
{
    int c;
    if (in->s) {
        if (!*in->s) return EOF;
        c = *in->s++;                       /* a whole tryte: text may hold any code point */
    } else {
        c = getc(in->f);
        if (c == EOF && (feof(in->f) || ferror(in->f))) return EOF;
    }
    in->count++;
    return c;
}

static void unget(struct src *in, int c)
{
    if (c == EOF) return;
    in->count--;
    if (in->s) in->s--;
    else ungetc(c, in->f);
}

static int skip_space(struct src *in)
{
    int c;
    while ((c = get(in)) != EOF && isspace(c)) ;
    unget(in, c);
    return c;
}

/* [set]: fmt points after '['; fills set[256] (and *other, for the
 * characters beyond 255), returns the char after ']' */
static const char *scanset(const char *fmt, char *set, int *other)
{
    int neg = 0;
    if (*fmt == '^') { neg = 1; fmt++; }
    memset(set, neg, 256);
    *other = neg;
    if (*fmt == ']') { set[']'] = !neg; fmt++; }
    while (*fmt && *fmt != ']') {
        int a = (unsigned char)*fmt;
        if (fmt[1] == '-' && fmt[2] && fmt[2] != ']') {
            int b = (unsigned char)fmt[2];
            for (int c = a; c <= b && c < 256; c++) set[c] = !neg;
            fmt += 3;
        } else {
            if (a >= 0 && a < 256) set[a] = !neg;
            fmt++;
        }
    }
    return *fmt ? fmt + 1 : fmt;
}

/* the characters of a number, up to width, into buf; 0 when none */
static int number(struct src *in, int width, int base, int flt, char *buf, int cap)
{
    int n = 0, c = get(in), digits = 0, dot = 0, exp = 0;
    if (width <= 0 || width > cap - 1) width = cap - 1;
    if ((c == '+' || c == '-') && n < width) { buf[n++] = (char)c; c = get(in); }
    if (!flt && (base == 0 || base == 16) && c == '0' && n < width) {
        buf[n++] = '0';
        digits = 1;
        c = get(in);
        if ((c == 'x' || c == 'X') && n < width) {
            int d = get(in);                     /* 0x needs a hex digit after it */
            if (isxdigit(d) && n + 1 < width) { buf[n++] = (char)c; c = d; base = 16; digits = 0; }
            else { unget(in, d); }
        } else if (base == 0) base = 8;
    }
    if (!flt && base == 0) base = 10;
    for (; c != EOF && n < width; c = get(in)) {
        if (flt) {
            if (isdigit(c)) digits = 1;
            else if (c == '.' && !dot && !exp) dot = 1;
            else if ((c == 'e' || c == 'E') && digits && !exp) exp = 1;
            else if ((c == '+' || c == '-') && exp && (buf[n - 1] == 'e' || buf[n - 1] == 'E')) ;
            else break;
        } else {
            int v = isdigit(c) ? c - '0' : isalpha(c) ? tolower(c) - 'a' + 10 : 99;
            if (v >= base) break;
            digits = 1;
        }
        buf[n++] = (char)c;
    }
    unget(in, c);                                /* the first character not taken */
    buf[n] = 0;
    if (flt && !digits) {                        /* inf, nan */
        int k = n;
        const char *w = 0;
        c = get(in);
        if (c == 'i' || c == 'I') w = "inf";
        else if (c == 'n' || c == 'N') w = "nan";
        if (!w) { unget(in, c); return 0; }
        buf[k++] = (char)c;
        for (int i = 1; w[i] && k < width; i++) {
            c = get(in);
            if (tolower(c) != w[i]) { unget(in, c); return 0; }
            buf[k++] = (char)c;
        }
        buf[k] = 0;
        return k;
    }
    return digits ? n : 0;
}

static int vscan(struct src *in, const char *fmt, va_list ap)
{
    int assigned = 0, matched = 0;
    char set[256], num[128];
    for (; *fmt; fmt++) {
        if (isspace((unsigned char)*fmt)) { skip_space(in); continue; }
        if (*fmt != '%' || fmt[1] == '%') {
            if (*fmt == '%') { fmt++; skip_space(in); }
            int c = get(in);
            if (c != *fmt) { unget(in, c); return c == EOF && !matched ? EOF : assigned; }
            continue;
        }
        fmt++;
        int suppress = 0, width = 0, len = 0;   /* len: -2 hh, -1 h, 1 l, 2 ll/L */
        if (*fmt == '*') { suppress = 1; fmt++; }
        while (isdigit((unsigned char)*fmt)) width = width * 10 + *fmt++ - '0';
        for (;; fmt++) {
            if (*fmt == 'h') len = len == -1 ? -2 : -1;
            else if (*fmt == 'l') len = len == 1 ? 2 : 1;
            else if (*fmt == 'L' || *fmt == 'q') len = 2;
            else if (*fmt == 'j' || *fmt == 'z' || *fmt == 't') len = 1;
            else break;
        }
        int conv = *fmt;
        if (!conv) break;
        if (conv == 'n') {
            if (!suppress) *va_arg(ap, int *) = (int)in->count;
            continue;
        }
        if (conv != 'c' && conv != '[') {
            if (skip_space(in) == EOF) return matched ? assigned : EOF;
        }
        if (conv == 'c') {
            char *d = suppress ? 0 : va_arg(ap, char *);
            if (width == 0) width = 1;
            for (int i = 0; i < width; i++) {
                int c = get(in);
                if (c == EOF) return i || matched ? assigned : EOF;
                if (d) d[i] = (char)c;
            }
            matched = 1;
            if (d) assigned++;
        } else if (conv == 's' || conv == '[') {
            int other = 1, c = 0;
            if (conv == '[') fmt = scanset(fmt + 1, set, &other) - 1;
            else { memset(set, 1, 256); for (int k = 0; k < 256; k++) if (isspace(k)) set[k] = 0; }
            char *d = suppress ? 0 : va_arg(ap, char *);
            int n = 0;
            while ((width == 0 || n < width) && (c = get(in)) != EOF) {
                if (!(c >= 0 && c < 256 ? set[c] : other)) { unget(in, c); break; }
                if (d) d[n] = (char)c;
                n++;
            }
            if (n == 0) return matched ? assigned : (c == EOF ? EOF : assigned);
            if (d) { d[n] = 0; assigned++; }
            matched = 1;
        } else if (strchr("diuoxXp", conv)) {
            int base = conv == 'd' || conv == 'u' ? 10 : conv == 'i' ? 0 : conv == 'o' ? 8 : 16;
            if (!number(in, width, base, 0, num, sizeof num)) return assigned;
            matched = 1;
            if (suppress) continue;
            if (conv == 'p') { *va_arg(ap, void **) = (void *)strtol(num, 0, 16); assigned++; continue; }
            if (len == 2) {
                long long v = conv == 'd' || conv == 'i' ? strtoll(num, 0, base) : (long long)strtoull(num, 0, base);
                *va_arg(ap, long long *) = v;
            } else {
                long v = conv == 'd' || conv == 'i' ? strtol(num, 0, base) : (long)strtoul(num, 0, base);
                if (len == -2) *va_arg(ap, char *) = (char)v;
                else *va_arg(ap, long *) = v;
            }
            assigned++;
        } else if (strchr("feEgGaA", conv)) {
            if (!number(in, width, 10, 1, num, sizeof num)) return assigned;
            matched = 1;
            if (suppress) continue;
            if (len == 2) *va_arg(ap, long double *) = strtold(num, 0);
            else if (len == 1) *va_arg(ap, double *) = strtod(num, 0);
            else *va_arg(ap, float *) = strtof(num, 0);   /* rounded once */
            assigned++;
        } else break;
    }
    return assigned;
}

int vsscanf(const char *s, const char *fmt, va_list ap)
{
    struct src in;
    in.s = (char *)s;
    in.f = 0;
    in.count = 0;
    return vscan(&in, fmt, ap);
}

int vfscanf(FILE *f, const char *fmt, va_list ap)
{
    struct src in;
    in.s = 0;
    in.f = f;
    in.count = 0;
    return vscan(&in, fmt, ap);
}

int sscanf(const char *s, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vsscanf(s, fmt, ap);
    va_end(ap);
    return r;
}

int fscanf(FILE *f, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vfscanf(f, fmt, ap);
    va_end(ap);
    return r;
}

int scanf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int r = vfscanf(stdin, fmt, ap);
    va_end(ap);
    return r;
}
