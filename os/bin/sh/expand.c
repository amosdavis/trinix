/* expand.c - word expansion: ~, $name ${name...} $(cmd) `cmd`
 * $((arith)), quote removal, field splitting and pathname globbing.
 * Each output character carries a mark: 1 = quoted, 0 = literal,
 * 2 = produced by an unquoted expansion (subject to splitting). */
#include "sh.h"

enum { LITERAL, QUOTED, EXPANDED, BREAK_FIELD, EMPTY_FIELD };
struct xbuf { char *s, *m; int n, cap, split, vanished, err; };

static void xput(struct xbuf *b, int c, int mark)
{
    if (b->n + 2 > b->cap) {
        int nc = b->cap ? b->cap * 2 : 64;
        char *ns = xmalloc(nc), *nm = xmalloc(nc);
        if (b->n) { memcpy(ns, b->s, b->n); memcpy(nm, b->m, b->n); }
        free(b->s);
        free(b->m);
        b->s = ns;
        b->m = nm;
        b->cap = nc;
    }
    b->s[b->n] = c;
    b->m[b->n] = mark;
    b->n++;
    b->s[b->n] = 0;
}

static void xputs(struct xbuf *b, char *s, int mark) { while (s && *s) xput(b, *s++, mark); }

void fields_add(struct fields *f, char *s)
{
    if (f->n + 2 > f->cap) {
        int nc = f->cap ? f->cap * 2 : 16;
        char **nv = xmalloc(nc * sizeof(char *));
        for (int i = 0; i < f->n; i++) nv[i] = f->v[i];
        free(f->v);
        f->v = nv;
        f->cap = nc;
    }
    f->v[f->n++] = s;
    f->v[f->n] = 0;
}

void fields_free(struct fields *f)
{
    for (int i = 0; i < f->n; i++) free(f->v[i]);
    free(f->v);
    f->v = 0;
    f->n = 0;
    f->cap = 0;
}

static int namech(int c, int first)
{
    return c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (!first && c >= '0' && c <= '9');
}

static char numbuf[32];

static int fail_expand(struct xbuf *b, char *fmt, char *a, char *v)
{
    if (!b->err) sh_error(fmt, a, v);
    b->err = 1;
    expansion_error();
    return 0;
}

static char *ifs(void)
{
    char *s = get_var("IFS");
    return s ? s : " \t\n";
}

static char *special(int c)
{
    if (c == '?') { snprintf(numbuf, sizeof numbuf, "%d", last_status); return numbuf; }
    if (c == '$') { snprintf(numbuf, sizeof numbuf, "%d", shell_pid); return numbuf; }
    if (c == '#') { snprintf(numbuf, sizeof numbuf, "%d", posc - 1); return numbuf; }
    if (c == '!') {
        if (!last_bg) return 0;                  /* unset: no background job yet */
        snprintf(numbuf, sizeof numbuf, "%d", last_bg);
        return numbuf;
    }
    if (c == '-') {
        int n = 0;
        if (opt_e) numbuf[n++] = 'e';
        if (opt_f) numbuf[n++] = 'f';
        if (interactive) numbuf[n++] = 'i';
        if (opt_n) numbuf[n++] = 'n';
        if (opt_u) numbuf[n++] = 'u';
        if (opt_x) numbuf[n++] = 'x';
        numbuf[n] = 0;
        return numbuf;
    }
    if (c == '0') return shell_zero;
    if (c >= '1' && c <= '9') return c - '0' < posc ? posv[c - '0'] : 0;
    return 0;
}

static void positional(struct xbuf *b, int at, int quoted)
{
    int mark = quoted ? QUOTED : EXPANDED;
    int sep = *ifs();
    if (at && !b->split) sep = ' ';
    if (at && b->split && posc == 1) b->vanished++;
    for (int i = 1; i < posc; i++) {
        if (i > 1 && at && b->split) xput(b, 0, BREAK_FIELD);
        else if (i > 1 && sep) xput(b, sep, mark);
        else if (i > 1 && !quoted && b->split) xput(b, 0, BREAK_FIELD);   /* $* with IFS empty: still a field each */
        if (quoted && at && b->split && !*posv[i]) xput(b, 0, EMPTY_FIELD);
        xputs(b, posv[i], mark);
    }
}

static int expand_into(struct xbuf *b, char *w, int quoted_ctx, int stop);
static char *render_word(struct xbuf *b, int pattern);

static char *slice(char *s, int n)
{
    char *r = xmalloc(n + 1);
    memcpy(r, s, n);
    return r;
}

static char *value_of(char *name)
{
    if (name[0] >= '0' && name[0] <= '9') {
        int n = fd_number(name);
        return n < 0 || n >= posc ? 0 : n ? posv[n] : shell_zero;
    }
    if (name[0] && !name[1] && strchr("?$#!-", name[0])) return special(name[0]);
    return get_var(name);
}

static void trimmed(struct xbuf *b, char *v, char *pat, int op, int longest, int mark)
{
    char *text = xstrdup_(v ? v : "");
    int n = strlen(text);
    for (int k = 0; k <= n; k++) {
        int count = longest ? n - k : k;
        if (op == '%') {
            if (glob_match(pat, text + n - count)) { text[n - count] = 0; break; }
        } else {
            int c = text[count];
            text[count] = 0;
            int matched = glob_match(pat, text);
            text[count] = c;
            if (matched) { xputs(b, text + count, mark); free(text); return; }
        }
    }
    xputs(b, text, mark);
    free(text);
}

static void braced(struct xbuf *b, char *text, int q)
{
    int i = 0, len = text[0] == '#' && text[1] &&
                        !strchr(":-=+?%#", text[1]);
    if (text[0] == '#' && text[1] == '#') len = 1;
    if (len) i++;
    int begin = i;
    if (namech(text[i], 1)) while (namech(text[i], 0)) i++;
    else if (text[i] >= '0' && text[i] <= '9')
        while (text[i] >= '0' && text[i] <= '9') i++;
    else if (text[i] && strchr("?$#!-@*", text[i])) i++;
    if (i == begin) { fail_expand(b, "bad substitution: %s", text, 0); return; }
    char *name = slice(text + begin, i - begin);
    int list = !name[1] && (name[0] == '@' || name[0] == '*');
    int mark = q ? QUOTED : EXPANDED;
    if (list && !text[i] && !len) {
        positional(b, name[0] == '@', q);
        free(name);
        return;
    }
    char *v = list ? (posc > 1 ? posv[1] : 0) : value_of(name);
    int colon = text[i] == ':';
    if (colon) i++;
    int op = text[i], longest = 0;
    if (op) i++;
    if ((op == '#' || op == '%') && text[i] == op) { longest = 1; i++; }
    if ((len && op) || (colon && (!op || !strchr("-=+?", op))) ||
        (op && !strchr("-=+?%#", op))) {
        fail_expand(b, "bad substitution: %s", text, 0);
    } else if (len) {
        if (!v && !list && opt_u) fail_expand(b, "%s: parameter not set", name, 0);
        else {
            char num[32];
            snprintf(num, sizeof num, "%ld", list ? (long)(posc - 1) : v ? (long)strlen(v) : 0L);
            xputs(b, num, mark);
        }
    } else if (op == '#' || op == '%') {
        if (!v && opt_u) fail_expand(b, "%s: parameter not set", name, 0);
        else {
            char *copy = xstrdup_(v ? v : "");
            char *pat = expand_pattern(text + i);
            if (pat) trimmed(b, copy, pat, op, longest, mark);
            else b->err = 1;
            free(copy);
            free(pat);
        }
    } else {
        int unset = !v || (colon && !*v);
        if (op == '?' && unset) {
            char *message = expand_one(text + i);
            if (message) fail_expand(b, "%s: %s", name, *message ? message : "parameter not set");
            else b->err = 1;
            free(message);
        } else if (((op == '-' || op == '=') && unset) || (op == '+' && !unset)) {
            if (op == '=') {
                struct xbuf value;
                memset(&value, 0, sizeof value);
                expand_into(&value, text + i, q ? 2 : 0, 0);
                char *word = render_word(&value, 0);
                if (!word || set_var(name, word)) { b->err = 1; expansion_error(); }
                else xputs(b, word, mark);
                free(word);
            } else {
                int start = b->n;
                expand_into(b, text + i, q ? 2 : 0, 0);
                /* An unquoted operator word came from a substitution. */
                if (!q) for (int j = start; j < b->n; j++)
                    if (b->m[j] == LITERAL) b->m[j] = EXPANDED;
            }
        } else if (op != '+') {
            if (!op && !v && opt_u) fail_expand(b, "%s: parameter not set", name, 0);
            else if (list) positional(b, name[0] == '@', q);
            else xputs(b, v, mark);
        }
    }
    free(name);
}

/* $... at w; returns characters consumed */
static int dollar(struct xbuf *b, char *w, int q)
{
    int mark = q ? QUOTED : EXPANDED;
    if (w[1] == '(') {
        int end = lex_nested(w, 2, '(', ')');
        if (end < 0) { fail_expand(b, "unterminated substitution", 0, 0); return 1; }
        if (w[2] == '(') {
            char *expr = slice(w + 3, end - 5);
            char *expanded = expand_one(expr);
            free(expr);
            if (!expanded) { b->err = 1; return end; }
            int err;
            long n = arith(expanded, &err);
            if (err) fail_expand(b, "arithmetic error: %s", expanded, 0);
            else {
                char num[32];
                snprintf(num, sizeof num, "%ld", n);
                xputs(b, num, mark);
            }
            free(expanded);
        } else {
            char *cmd = slice(w + 2, end - 3);
            char *out = capture(cmd);
            if (out) xputs(b, out, mark);
            else { b->err = 1; expansion_error(); }
            free(out);
            free(cmd);
        }
        return end;
    }
    if (w[1] == '{') {
        int end = lex_nested(w, 2, '{', '}');
        if (end < 0) { fail_expand(b, "unterminated substitution", 0, 0); return 1; }
        char *text = slice(w + 2, end - 3);
        braced(b, text, q);
        free(text);
        return end;
    }
    if (w[1] == '@' || w[1] == '*') { positional(b, w[1] == '@', q); return 2; }
    int i = 1;
    if (w[i] && strchr("?$#!-0123456789", w[i])) i++;
    else if (namech(w[i], 1)) while (namech(w[i], 0)) i++;
    if (i == 1) { xput(b, '$', q ? QUOTED : LITERAL); return 1; }
    char *name = slice(w + 1, i - 1);
    char *v = value_of(name);
    if (!v && opt_u) fail_expand(b, "%s: parameter not set", name, 0);
    else xputs(b, v, mark);
    free(name);
    return i;
}

static int backquote(struct xbuf *b, char *w, int q)
{
    int i = 1;
    while (w[i] && w[i] != '`') { if (w[i] == '\\' && w[i + 1]) i++; i++; }
    char *cmd = xmalloc(i);
    memcpy(cmd, w + 1, i - 1);
    cmd[i - 1] = 0;
    char *out = capture(cmd);
    if (out) xputs(b, out, q ? QUOTED : EXPANDED);
    else { b->err = 1; expansion_error(); }
    free(out);
    free(cmd);
    return w[i] ? i + 1 : i;
}

static int expand_into(struct xbuf *b, char *w, int dq, int stop)
{
    int i = 0;
    if (!dq && w[0] == '~' && (w[1] == 0 || w[1] == '/')) {
        xputs(b, get_var("HOME") ? get_var("HOME") : "/", 1);
        i = 1;
    }
    while (!b->err && w[i] && w[i] != stop) {
        int c = w[i];
        if (!dq && c == '\'') {
            i++;
            int start = b->n;
            while (w[i] && w[i] != '\'') xput(b, w[i++], QUOTED);
            if (w[i]) i++;
            if (start == b->n) xput(b, 0, EMPTY_FIELD);
            continue;
        }
        if (dq != 1 && c == '"') {
            int start = b->n, vanished = b->vanished;
            i++;
            i += expand_into(b, w + i, 1, '"');
            if (w[i] == '"') i++;
            if (start == b->n && vanished == b->vanished) xput(b, 0, EMPTY_FIELD);
            continue;
        }
        if (c == '\\' && w[i + 1]) {
            if (w[i + 1] == '\n') { i += 2; continue; }
            if (dq && !strchr("$`\"\\", w[i + 1])) { xput(b, '\\', QUOTED); i++; continue; }
            xput(b, w[i + 1], QUOTED);
            i += 2;
            continue;
        }
        if (c == '$') { i += dollar(b, w + i, dq != 0); continue; }
        if (c == '`') { i += backquote(b, w + i, dq != 0); continue; }
        xput(b, c, dq ? QUOTED : LITERAL);
        i++;
    }
    return i;
}

static char *copy_field(struct xbuf *b, int first, int end, int pattern)
{
    char *r = xmalloc((pattern + 1) * (end - first) + 1);
    int k = 0;
    for (int i = first; i < end; i++) {
        int m = b->m[i], c = b->s[i];
        if (m == EMPTY_FIELD || m == BREAK_FIELD) continue;
        if (pattern && (c == '\\' || (m == QUOTED && strchr("*?[]-!^", c)))) r[k++] = '\\';
        r[k++] = c;
    }
    r[k] = 0;
    return r;
}

static char *render_word(struct xbuf *b, int pattern)
{
    char *r = b->err ? 0 : copy_field(b, 0, b->n, pattern);
    free(b->s);
    free(b->m);
    return r;
}

static char *expand_word(char *word, int pattern)
{
    struct xbuf b;
    memset(&b, 0, sizeof b);
    expand_into(&b, word, 0, 0);
    return render_word(&b, pattern);
}

char *expand_one(char *word) { return expand_word(word, 0); }
char *expand_pattern(char *word) { return expand_word(word, 1); }

char *expand_heredoc(char *body)
{
    struct xbuf b;
    memset(&b, 0, sizeof b);
    for (int i = 0; !b.err && body[i];) {
        if (body[i] == '\\' && body[i + 1] == '\n') i += 2;
        else if (body[i] == '\\' && body[i + 1] && strchr("$`\\", body[i + 1])) {
            xput(&b, body[i + 1], QUOTED);
            i += 2;
        } else if (body[i] == '$') i += dollar(&b, body + i, 1);
        else if (body[i] == '`') i += backquote(&b, body + i, 1);
        else xput(&b, body[i++], QUOTED);
    }
    return render_word(&b, 0);
}

static void finish_field(struct xbuf *b, int start, int end, struct fields *out)
{
    if (!opt_f) {
        for (int i = start; i < end; i++) {
            if (b->m[i] <= EXPANDED && b->m[i] != QUOTED && strchr("*?[", b->s[i])) {
                char *pat = copy_field(b, start, end, 1);
                int prior = out->n;
                glob_paths(pat, out);
                free(pat);
                if (out->n != prior) return;
                break;
            }
        }
    }
    fields_add(out, copy_field(b, start, end, 0));
}

/* 1 for IFS whitespace, 2 for a non-whitespace delimiter. Literal
 * and quoted characters never participate in IFS splitting. */
static int delimiter(struct xbuf *b, int i, char *sep)
{
    if (i >= b->n || b->m[i] != EXPANDED || !strchr(sep, b->s[i])) return 0;
    return strchr(" \t\n", b->s[i]) ? 1 : 2;
}

int expand_words(char **words, int n, struct fields *out)
{
    for (int w = 0; w < n; w++) {
        struct xbuf b;
        memset(&b, 0, sizeof b);
        b.split = 1;
        expand_into(&b, words[w], 0, 0);
        if (!b.err) {
            char *sep = ifs();
            int first = 0, i = 0;
            while (i < b.n) {
                if (b.m[i] == BREAK_FIELD) {
                    if (i > first) finish_field(&b, first, i, out);
                    first = ++i;
                    continue;
                }
                int d = delimiter(&b, i, sep);
                if (!d) { i++; continue; }
                int end = i;
                if (d == 1) while (delimiter(&b, i, sep) == 1) i++;
                int nonwhite = delimiter(&b, i, sep) == 2;
                if (nonwhite) {
                    i++;
                    while (delimiter(&b, i, sep) == 1) i++;
                }
                if (end > first || nonwhite) finish_field(&b, first, end, out);
                first = i;
            }
            if (b.n > first) finish_field(&b, first, b.n, out);
        }
        free(b.s);
        free(b.m);
        if (b.err) return -1;
    }
    return 0;
}

/* ---- arithmetic: integers, + - * / % ( ) comparisons && || ! ---- */

static char *ap;
static int aerr;

static void aws(void) { while (*ap == ' ' || *ap == '\t' || *ap == '\n') ap++; }
static long a_or(void);

static long a_prim(void)
{
    aws();
    if (*ap == '(') { ap++; long v = a_or(); aws(); if (*ap == ')') ap++; else aerr = 1; return v; }
    if (*ap == '-') { ap++; return -a_prim(); }
    if (*ap == '+') { ap++; return a_prim(); }
    if (*ap == '!') { ap++; return !a_prim(); }
    if (*ap >= '0' && *ap <= '9') { long v = 0; while (*ap >= '0' && *ap <= '9') v = v * 10 + *ap++ - '0'; return v; }
    if (namech(*ap, 1)) {
        char name[64];
        int n = 0;
        while (namech(*ap, n == 0) && n < 63) name[n++] = *ap++;
        name[n] = 0;
        char *v = get_var(name);
        return v ? atol(v) : 0;
    }
    aerr = 1;
    return 0;
}

static long a_mul(void)
{
    long v = a_prim();
    for (;;) {
        aws();
        if (*ap == '*') { ap++; v *= a_prim(); }
        else if (*ap == '/' || *ap == '%') {
            int op = *ap++;
            long d = a_prim();
            if (!d) { aerr = 1; return 0; }
            v = op == '/' ? v / d : v % d;
        } else return v;
    }
}

static long a_add(void)
{
    long v = a_mul();
    for (;;) {
        aws();
        if (*ap == '+') { ap++; v += a_mul(); }
        else if (*ap == '-') { ap++; v -= a_mul(); }
        else return v;
    }
}

static long a_rel(void)
{
    long v = a_add();
    for (;;) {
        aws();
        if (ap[0] == '<' && ap[1] == '=') { ap += 2; v = v <= a_add(); }
        else if (ap[0] == '>' && ap[1] == '=') { ap += 2; v = v >= a_add(); }
        else if (ap[0] == '=' && ap[1] == '=') { ap += 2; v = v == a_add(); }
        else if (ap[0] == '!' && ap[1] == '=') { ap += 2; v = v != a_add(); }
        else if (ap[0] == '<') { ap++; v = v < a_add(); }
        else if (ap[0] == '>') { ap++; v = v > a_add(); }
        else return v;
    }
}

static long a_and(void)
{
    long v = a_rel();
    for (;;) { aws(); if (ap[0] == '&' && ap[1] == '&') { ap += 2; long w = a_rel(); v = v && w; } else return v; }
}

static long a_or(void)
{
    long v = a_and();
    for (;;) { aws(); if (ap[0] == '|' && ap[1] == '|') { ap += 2; long w = a_and(); v = v || w; } else return v; }
}

long arith(char *expr, int *err)
{
    ap = expr;
    aerr = 0;
    long v = a_or();
    aws();
    if (*ap) aerr = 1;
    *err = aerr;
    return v;
}
