/* lex.c - shell tokens. Words keep their quotes and $-constructs as
 * written; expand.c interprets them when the command runs. */
#include "sh.h"

void lex_init(struct lexer *L, char *src)
{
    memset(L, 0, sizeof(struct lexer));
    L->src = src;
    L->line = 1;
}

void lex_free(struct lexer *L)
{
    free(L->text);
    free(L->pending_heredoc);
}

int is_reserved(char *w, char *kw) { return w && !strcmp(w, kw); }

static int meta(int c)
{
    return c == 0 || c == ' ' || c == '\t' || c == '\n' || c == ';' || c == '&' ||
           c == '|' || c == '(' || c == ')' || c == '<' || c == '>';
}

/* skip a balanced $( ... ) / $(( ... )) / ${ ... } / `...`; p points
 * just after the opening; returns position after the close or -1 */
int lex_nested(char *s, int p, int open, int close)
{
    int depth = 1;
    while (s[p]) {
        int c = s[p];
        if (c == '\\' && s[p + 1]) { p += 2; continue; }
        if (c == '\'' && open != '{') {
            p++;
            while (s[p] && s[p] != '\'') p++;
            if (!s[p]) return -1;
            p++;
            continue;
        }
        if (c == '"') {
            p++;
            while (s[p] && s[p] != '"') { if (s[p] == '\\' && s[p + 1]) p++; p++; }
            if (!s[p]) return -1;
            p++;
            continue;
        }
        if (c == '\n') { /* counted by the caller via line scan */ }
        if (c == open) depth++;
        else if (c == close && --depth == 0) return p + 1;
        p++;
    }
    return -1;
}

static int scan_word(struct lexer *L)
{
    char *s = L->src;
    int p = L->pos;
    while (!meta(s[p])) {
        int c = s[p];
        if (c == '\\') {
            if (!s[p + 1]) { L->incomplete = 1; return -1; }
            p += 2;
            continue;
        }
        if (c == '\'') {
            p++;
            while (s[p] && s[p] != '\'') p++;
            if (!s[p]) { L->incomplete = 1; return -1; }
            p++;
            continue;
        }
        if (c == '"') {
            p++;
            while (s[p] && s[p] != '"') {
                if (s[p] == '\\' && s[p + 1]) p++;
                else if (s[p] == '$' && s[p + 1] == '(') {
                    int q = lex_nested(s, p + 2, '(', ')');
                    if (q < 0) { L->incomplete = 1; return -1; }
                    p = q;
                    continue;
                } else if (s[p] == '`') {
                    p++;
                    while (s[p] && s[p] != '`') { if (s[p] == '\\' && s[p + 1]) p++; p++; }
                    if (!s[p]) { L->incomplete = 1; return -1; }
                }
                p++;
            }
            if (!s[p]) { L->incomplete = 1; return -1; }
            p++;
            continue;
        }
        if (c == '`') {
            p++;
            while (s[p] && s[p] != '`') { if (s[p] == '\\' && s[p + 1]) p++; p++; }
            if (!s[p]) { L->incomplete = 1; return -1; }
            p++;
            continue;
        }
        if (c == '$' && (s[p + 1] == '(' || s[p + 1] == '{')) {
            int q = s[p + 1] == '(' ? lex_nested(s, p + 2, '(', ')') : lex_nested(s, p + 2, '{', '}');
            if (q < 0) { L->incomplete = 1; return -1; }
            p = q;
            continue;
        }
        p++;
    }
    return p;
}

/* read here-document bodies after a newline */
int read_heredocs(struct lexer *L)
{
    for (int i = 0; i < L->npending; i++) {
        struct redir *r = L->pending_heredoc[i];
        char *delim = r->word;
        long cap = 256, n = 0;
        char *body = xmalloc(cap);
        for (;;) {
            char *s = L->src + L->pos;
            if (!*s) { free(body); L->incomplete = 1; return -1; }
            int len = 0;
            while (s[len] && s[len] != '\n') len++;
            int skip = 0;
            if (r->strip_tabs) while (s[skip] == '\t') skip++;
            int is_end = (int)strlen(delim) == len - skip && !strncmp(s + skip, delim, len - skip);
            L->pos += len + (s[len] == '\n');
            L->line++;
            if (is_end) break;
            s += skip;
            len -= skip;
            while (n + len + 2 > cap) {
                cap *= 2;
                char *nb = xmalloc(cap);
                memcpy(nb, body, n);
                free(body);
                body = nb;
            }
            memcpy(body + n, s, len);
            n += len;
            body[n++] = '\n';
        }
        body[n] = 0;
        r->word = body;
        free(delim);
    }
    L->npending = 0;
    return 0;
}

void lex_next(struct lexer *L)
{
    char *s = L->src;
    free(L->text);
    L->text = 0;
    L->rfd = -1;
    for (;;) {
        while (s[L->pos] == ' ' || s[L->pos] == '\t' || s[L->pos] == '\r') L->pos++;
        if (s[L->pos] == '\\' && s[L->pos + 1] == '\n') { L->pos += 2; L->line++; continue; }
        if (s[L->pos] == '#') { while (s[L->pos] && s[L->pos] != '\n') L->pos++; }
        break;
    }
    int c = s[L->pos], d = c ? s[L->pos + 1] : 0;
    if (!c) { L->tok = T_EOF; return; }
    if (c == '\n') {
        L->pos++;
        L->line++;
        L->tok = T_NL;
        if (L->npending) read_heredocs(L);
        return;
    }
    if (c == ';' && d == ';') { L->pos += 2; L->tok = T_DSEMI; return; }
    if (c == ';') { L->pos++; L->tok = T_SEMI; return; }
    if (c == '&' && d == '&') { L->pos += 2; L->tok = T_AND; return; }
    if (c == '&') { L->pos++; L->tok = T_AMP; return; }
    if (c == '|' && d == '|') { L->pos += 2; L->tok = T_OR; return; }
    if (c == '|') { L->pos++; L->tok = T_PIPE; return; }
    if (c == '(') { L->pos++; L->tok = T_LPAR; return; }
    if (c == ')') { L->pos++; L->tok = T_RPAR; return; }
    /* [n]< [n]> [n]>> [n]<& [n]>& [n]<< */
    int p = L->pos, fd = -1;
    if (c >= '0' && c <= '9') {
        int q = p;
        while (s[q] >= '0' && s[q] <= '9') q++;
        if (s[q] == '<' || s[q] == '>') {
            int n = q - p;
            char *num = xmalloc(n + 1);
            memcpy(num, s + p, n);
            fd = fd_number(num);
            free(num);
            if (fd < 0) { L->error = 1; L->tok = T_EOF; return; }
            p = q;
            c = s[p];
            d = s[p + 1];
        }
    }
    if (c == '<' || c == '>') {
        char op[4] = { 0 };
        op[0] = c;
        p++;
        if ((c == '>' && d == '>') || d == '&' || (c == '<' && (d == '<' || d == '>'))) {
            op[1] = d;
            p++;
            if (c == '<' && d == '<' && s[p] == '-') { op[2] = '-'; p++; }
        }
        L->pos = p;
        L->rfd = fd;
        L->text = xstrdup_(op);
        L->tok = T_REDIR;
        return;
    }
    int e = scan_word(L);
    if (e < 0) { L->tok = T_EOF; return; }
    int n = e - L->pos;
    L->text = xmalloc(n + 1);
    memcpy(L->text, s + L->pos, n);
    L->text[n] = 0;
    for (int i = L->pos; i < e; i++) if (s[i] == '\n') L->line++;
    L->pos = e;
    L->tok = T_WORD;
}
