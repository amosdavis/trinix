/* sysrc - read and set the variables of /etc/rc.conf (docs/OS.md
 * "Services"), as BSD's sysrc(8):
 *
 *   sysrc NAME           its value: /etc/rc.conf, else /etc/defaults/rc.conf
 *   sysrc NAME=VALUE     set it in /etc/rc.conf ("NAME: old -> new")
 *   sysrc -x NAME        remove it from /etc/rc.conf (the default again)
 *
 * A line of rc.conf is NAME="VALUE" (or NAME=VALUE); the last one wins,
 * as when sh reads the file. Comments and other lines stay as they are.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CONF "/etc/rc.conf"
#define DEFAULTS "/etc/defaults/rc.conf"

/* the whole of FILE, NUL-terminated; 0 if it cannot be read. Lines of
 * any length and any number: a file read in fixed pieces lost its tail
 * and split long lines in two. */
static char *slurp(char *file)
{
    FILE *f = fopen(file, "r");
    if (!f) return 0;
    long cap = 4096, n = 0, k;
    char *b = malloc(cap);
    while (b && (k = (long)fread(b + n, 1, cap - n - 1, f)) > 0)
        if ((n += k) == cap - 1) b = realloc(b, cap *= 2);
    fclose(f);
    if (b) b[n] = 0;
    return b;
}

/* the next line of a slurped file (its newline cut), or 0 at the end */
static char *nextline(char **pos)
{
    char *l = *pos;
    if (!l || !*l) return 0;
    char *e = strchr(l, '\n');
    if (e) { *e = 0; *pos = e + 1; }
    else *pos = l + strlen(l);
    return l;
}

/* the value of NAME in FILE into v; 1 when found */
static int lookup(char *file, char *name, char *v, int vmax)
{
    char *text = slurp(file), *pos = text, *line;
    int found = 0;
    size_t n = strlen(name);
    if (!text) return 0;
    while ((line = nextline(&pos))) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (strncmp(p, name, n) || p[n] != '=') continue;
        p += n + 1;
        int q = *p == '"' || *p == '\'';
        char end = q ? *p++ : 0;
        int k = 0;
        while (*p && *p != '\n' && k < vmax - 1) {
            if (q ? *p == end : (*p == ' ' || *p == '\t' || *p == '#')) break;
            v[k++] = *p++;
        }
        v[k] = 0;
        found = 1;
    }
    free(text);
    return found;
}

static int valid(char *name)
{
    if (!*name) return 0;
    for (char *p = name; *p; p++)
        if (!(*p == '_' || (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (p > name && *p >= '0' && *p <= '9')))
            return 0;
    return 1;
}

/* rewrite rc.conf: drop NAME's lines, then append NAME="VALUE" unless
 * value is 0 */
static int rewrite(char *name, char *value)
{
    int placed = 0;
    size_t len = strlen(name);
    char *text = slurp(CONF), *pos = text, *line;
    FILE *f = fopen(CONF ".new", "w");
    if (!f) { perror(CONF ".new"); free(text); return 1; }
    while ((line = nextline(&pos))) {
        char *p = line;
        while (*p == ' ' || *p == '\t') p++;
        if (!strncmp(p, name, len) && p[len] == '=') {
            if (value && !placed) fprintf(f, "%s=\"%s\"\n", name, value);   /* in place of the first */
            placed = 1;
            continue;
        }
        fprintf(f, "%s\n", line);
    }
    free(text);
    if (value && !placed) fprintf(f, "%s=\"%s\"\n", name, value);
    if (fclose(f) || rename(CONF ".new", CONF) < 0) { perror(CONF); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    char old[256];
    if (argc == 3 && !strcmp(argv[1], "-x")) {
        if (!valid(argv[2])) { fprintf(stderr, "sysrc: bad name %s\n", argv[2]); return 2; }
        return rewrite(argv[2], 0);
    }
    if (argc != 2 || argv[1][0] == '-') {
        fprintf(stderr, "usage: sysrc NAME | NAME=VALUE | -x NAME\n");
        return 2;
    }
    char *eq = strchr(argv[1], '=');
    if (!eq) {
        if (!lookup(CONF, argv[1], old, sizeof old) && !lookup(DEFAULTS, argv[1], old, sizeof old)) {
            fprintf(stderr, "sysrc: unknown variable '%s'\n", argv[1]);
            return 1;
        }
        printf("%s: %s\n", argv[1], old);
        return 0;
    }
    *eq = 0;
    char *name = argv[1], *value = eq + 1;
    if (!valid(name) || strchr(value, '"') || strchr(value, '\n')) {
        fprintf(stderr, "sysrc: bad assignment %s=%s\n", name, value);
        return 2;
    }
    if (!lookup(CONF, name, old, sizeof old) && !lookup(DEFAULTS, name, old, sizeof old)) old[0] = 0;
    if (rewrite(name, value)) return 1;
    printf("%s: %s -> %s\n", name, old, value);
    return 0;
}
