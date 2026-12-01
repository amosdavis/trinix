/* termcap.c - the classic termcap interface. Entries come from the file
 * named by $TERMCAP (or the entry itself, when $TERMCAP does not start
 * with '/'), else /etc/termcap. "tc=name" continues an entry with
 * another one. */
#include <termcap.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

char PC, *BC, *UP;
short ospeed;

#define ENTMAX 4096
static char ent[ENTMAX];           /* the current entry, caps after the names */

static int name_matches(char *names, char *name)
{
    long n = (long)strlen(name);
    char *p = names;
    for (;;) {
        char *e = p;
        while (*e && *e != '|' && *e != ':') e++;
        if (e - p == n && !strncmp(p, name, n)) return 1;
        if (*e != '|') return 0;
        p = e + 1;
    }
}

/* read the file into logical lines (backslash-newline joined) and find
 * the entry for name; copy it to out */
static int find_entry(char *file, char *name, char *out, long cap)
{
    FILE *f = fopen(file, "r");
    char line[1024];
    long n = 0;
    int in = 0, found = 0;
    if (!f) return -1;
    while (fgets(line, sizeof line, f)) {
        long l = (long)strlen(line);
        while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) l--;
        line[l] = 0;
        int cont = l > 0 && line[l - 1] == '\\';
        if (cont) line[--l] = 0;
        if (!in) {
            if (line[0] == '#' || line[0] == 0 || line[0] == ' ' || line[0] == '\t') continue;
            if (!name_matches(line, name)) { while (cont && fgets(line, sizeof line, f)) { l = (long)strlen(line); while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) l--; cont = l > 0 && line[l - 1] == '\\'; } continue; }
            in = 1;
        }
        char *s = line;
        while (*s == ' ' || *s == '\t') s++;
        long k = (long)strlen(s);
        if (n + k >= cap) k = cap - n - 1;
        memcpy(out + n, s, k);
        n += k;
        if (!cont) { found = 1; break; }
    }
    fclose(f);
    out[n] = 0;
    return found ? 1 : 0;
}

static int load(char *name, char *out, long cap, int depth)
{
    char *tc = getenv("TERMCAP");
    int r;
    if (tc && tc[0] && tc[0] != '/' && name_matches(tc, name)) {
        strncpy(out, tc, cap - 1);
        out[cap - 1] = 0;
        r = 1;
    } else r = find_entry(tc && tc[0] == '/' ? tc : "/etc/termcap", name, out, cap);
    if (r <= 0) return r;
    /* tc=: replace with the other entry's capabilities */
    char *t = strstr(out, ":tc=");
    if (t && depth < 8) {
        char other[64], *e = t + 4;
        long k = 0;
        while (*e && *e != ':' && k < 63) other[k++] = *e++;
        other[k] = 0;
        long keep = t - out;
        char *more = malloc(ENTMAX);
        if (more && load(other, more, ENTMAX, depth + 1) > 0) {
            char *caps = strchr(more, ':');
            if (caps) {
                strncpy(out + keep, caps, cap - keep - 1);
                out[cap - 1] = 0;
            }
        }
        free(more);
    }
    return 1;
}

int tgetent(char *bp, char *name)
{
    int r = load(name, ent, ENTMAX, 0);
    if (r <= 0) return r;
    if (bp) { strncpy(bp, ent, 1023); bp[1023] = 0; }
    char *pc = tgetstr("pc", 0);
    PC = pc ? pc[0] : 0;
    BC = tgetstr("bc", 0);
    UP = tgetstr("up", 0);
    return 1;
}

/* the text after ":id" in the entry, or 0; a later "id@" cancels it */
static char *cap_find(char *id)
{
    char *p = ent;
    while ((p = strchr(p, ':')) != 0) {
        p++;
        if (p[0] == id[0] && p[1] == id[1]) {
            if (p[2] == '@') return 0;
            return p + 2;
        }
    }
    return 0;
}

int tgetnum(char *id)
{
    char *p = cap_find(id);
    if (!p || *p != '#') return -1;
    return (int)strtol(p + 1, 0, 0);
}

int tgetflag(char *id)
{
    char *p = cap_find(id);
    return p && (*p == ':' || *p == 0);
}

char *tgetstr(char *id, char **area)
{
    static char own[1024];
    static long ownpos;
    char *p = cap_find(id), *d, *start;
    if (!p || *p != '=') return 0;
    p++;
    if (area && *area) start = *area;
    else { if (ownpos > 900) ownpos = 0; start = own + ownpos; }
    d = start;
    while (*p && *p != ':') {
        int c = *p++;
        if (c == '\\') {
            c = *p++;
            if (c == 'E' || c == 'e') c = 27;
            else if (c == 'n') c = '\n';
            else if (c == 'r') c = '\r';
            else if (c == 't') c = '\t';
            else if (c == 'b') c = '\b';
            else if (c == 'f') c = '\f';
            else if (c == 's') c = ' ';
            else if (c >= '0' && c <= '7') {
                int v = c - '0';
                for (int i = 0; i < 2 && *p >= '0' && *p <= '7'; i++) v = v * 8 + *p++ - '0';
                c = v ? v : 0200;            /* \0 means a NUL that does not end it */
            }
        } else if (c == '^' && *p) {
            c = *p++;
            c = c == '?' ? 127 : c % 32;
        }
        *d++ = (char)c;
    }
    *d++ = 0;
    if (area && *area) *area = d;
    else ownpos += d - start;
    return start;
}

/* cursor addressing: %d %2 %3 %. %+c %>xy %r %i %% (row is first) */
char *tgoto(char *cm, int col, int row)
{
    static char buf[64];
    int a[2], k = 0, n = 0;
    a[0] = row;
    a[1] = col;
    if (!cm) return "OOPS";
    for (char *p = cm; *p && n < 60; p++) {
        if (*p != '%') { buf[n++] = *p; continue; }
        p++;
        int v = a[k < 2 ? k : 1];
        switch (*p) {
        case 'd': n += sprintf(buf + n, "%d", v); k++; break;
        case '2': n += sprintf(buf + n, "%02d", v); k++; break;
        case '3': n += sprintf(buf + n, "%03d", v); k++; break;
        case '.': buf[n++] = (char)v; k++; break;
        case '+': buf[n++] = (char)(v + *++p); k++; break;
        case '>': if (v > p[1]) a[k < 2 ? k : 1] += p[2]; p += 2; break;
        case 'r': { int t = a[0]; a[0] = a[1]; a[1] = t; break; }
        case 'i': a[0]++; a[1]++; break;
        case '%': buf[n++] = '%'; break;
        default: return "OOPS";
        }
    }
    buf[n] = 0;
    return buf;
}

/* output a capability, skipping padding (leading digits, $<...>) */
int tputs(char *str, int affcnt, int (*outc)(int))
{
    (void)affcnt;
    if (!str) return -1;
    while ((*str >= '0' && *str <= '9') || *str == '.' || *str == '*') str++;
    for (; *str; str++) {
        if (str[0] == '$' && str[1] == '<') {
            while (*str && *str != '>') str++;
            if (!*str) break;
            continue;
        }
        outc((unsigned char)*str);
    }
    return 0;
}
