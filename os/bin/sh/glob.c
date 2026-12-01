/* Pattern matching for case, parameter trimming and path expansion. */
#include "sh.h"
#include <dirent.h>
#include <sys/stat.h>

static int character(char **p)
{
    if (**p == '\\' && (*p)[1]) (*p)++;
    return (unsigned char)*(*p)++;
}

static int bracket(char **pat, int c)
{
    char *p = *pat + 1;
    int invert = *p == '!' || *p == '^', matched = 0;
    if (invert) p++;
    char *first = p;
    for (; *p && (*p != ']' || p == first);) {
        int lo = character(&p);
        if (*p == '-' && p[1] && p[1] != ']') {
            p++;
            int hi = character(&p);
            if (c >= lo && c <= hi) matched = 1;
        } else if (c == lo) matched = 1;
    }
    if (!*p) return -1;
    *pat = p + 1;
    return matched != invert;
}

int glob_match(char *pat, char *s)
{
    char *star = 0, *next = 0;
    while (*s) {
        if (*pat == '*') {
            while (*pat == '*') pat++;
            star = pat;
            next = s;
            if (!*pat) return 1;
            continue;
        }
        char *p = pat;
        int c = (unsigned char)*s, same = 0;
        if (*p == '?') { p++; same = 1; }
        else if (*p == '[') {
            same = bracket(&p, c);
            if (same < 0) { p++; same = c == '['; }
        } else if (*p) same = character(&p) == c;
        if (same) { pat = p; s++; }
        else if (star) { pat = star; s = ++next; }
        else return 0;
    }
    while (*pat == '*') pat++;
    return !*pat;
}

static int cmpstr(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static char *path_join(char *dir, char *name)
{
    int n = strlen(dir), m = strlen(name);
    int slash = n && dir[n - 1] != '/';
    char *s = xmalloc(n + slash + m + 1);
    memcpy(s, dir, n);
    if (slash) s[n++] = '/';
    memcpy(s + n, name, m);
    return s;
}

static void walk(char *dir, char *pat, struct fields *out);

static void candidate(char *dir, char *name, char *tail, struct fields *out)
{
    char *path = path_join(dir, name);
    if (*tail) {
        while (*tail == '/') tail++;
        if (*tail) walk(path, tail, out);
        else {
            struct stat st;
            if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) fields_add(out, path_join(path, ""));
        }
    } else if (access(path, F_OK) == 0) fields_add(out, xstrdup_(path));
    free(path);
}

static void walk(char *dir, char *pat, struct fields *out)
{
    int n = 0;
    while (pat[n] && pat[n] != '/') n++;
    if (!n) return;
    char *comp = xmalloc(n + 1);
    memcpy(comp, pat, n);
    int magic = 0;
    for (char *p = comp; *p;) {
        if (strchr("*?[", *p)) { magic = 1; break; }
        character(&p);
    }
    if (!magic) {
        char *p = comp, *d = comp;
        while (*p) { int c = character(&p); *d++ = (char)c; }
        *d = 0;
        candidate(dir, comp, pat + n, out);
    } else {
        DIR *d = opendir(*dir ? dir : ".");
        if (d) {
            struct dirent *e;
            char *first = comp;
            int explicit_dot = character(&first) == '.';
            while ((e = readdir(d))) {
                if (e->d_name[0] == '.' && !explicit_dot) continue;
                if (glob_match(comp, e->d_name)) candidate(dir, e->d_name, pat + n, out);
            }
            closedir(d);
        }
    }
    free(comp);
}

void glob_paths(char *pat, struct fields *out)
{
    int start = out->n;
    char *base = *pat == '/' ? "/" : "";
    while (*pat == '/') pat++;
    walk(base, pat, out);
    if (out->n - start > 1) qsort(out->v + start, out->n - start, sizeof(char *), cmpstr);
}
