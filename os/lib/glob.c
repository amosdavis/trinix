/* glob.c - expand a pathname pattern (* ? [..] in any component). */
#include <glob.h>
#include <fnmatch.h>
#include <dirent.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>

static int has_magic(const char *s, int noescape)
{
    for (; *s; s++) {
        if (*s == '\\' && !noescape && s[1]) { s++; continue; }
        if (*s == '*' || *s == '?' || *s == '[') return 1;
    }
    return 0;
}

static int add(glob_t *g, char *path, int flags)
{
    size_t n = g->gl_offs + g->gl_pathc;
    char **v = realloc(g->gl_pathv, (n + 2) * sizeof(char *));
    if (!v) return GLOB_NOSPACE;
    g->gl_pathv = v;
    long len = (long)strlen(path);
    char *c = malloc(len + 2);
    if (!c) return GLOB_NOSPACE;
    strcpy(c, path);
    if (flags & GLOB_MARK) {
        struct stat st;
        if (stat(c, &st) == 0 && S_ISDIR(st.st_mode) && (len == 0 || c[len - 1] != '/')) {
            c[len] = '/';
            c[len + 1] = 0;
        }
    }
    v[n] = c;
    v[n + 1] = 0;
    g->gl_pathc++;
    return 0;
}

/* dir is the expanded prefix ("" or ending in '/'), rest the pattern
 * still to match */
static int expand(char *dir, const char *rest, int flags, int (*errf)(const char *, int), glob_t *g)
{
    const char *slash = strchr(rest, '/');
    long n = slash ? slash - rest : (long)strlen(rest);
    char comp[256], path[1024];
    if (n >= (long)sizeof comp) return 0;
    memcpy(comp, rest, n);
    comp[n] = 0;
    if (!has_magic(comp, flags & GLOB_NOESCAPE)) {
        /* a literal component: no directory read needed */
        char lit[256];
        long k = 0;
        for (long i = 0; i < n; i++) {
            if (comp[i] == '\\' && !(flags & GLOB_NOESCAPE) && i + 1 < n) i++;
            lit[k++] = comp[i];
        }
        lit[k] = 0;
        snprintf(path, sizeof path, "%s%s", dir, lit);
        if (!slash) {
            struct stat st;
            return lstat(path, &st) == 0 ? add(g, path, flags) : 0;
        }
        strcat(path, "/");
        return expand(path, slash + 1, flags, errf, g);
    }
    DIR *d = opendir(*dir ? dir : ".");
    if (!d) {
        if ((errf && errf(*dir ? dir : ".", errno)) || (flags & GLOB_ERR)) return GLOB_ABORTED;
        return 0;
    }
    struct dirent *e;
    int r = 0;
    while (!r && (e = readdir(d))) {
        if (e->d_name[0] == '.' && comp[0] != '.') continue;   /* dot files need a dot */
        if (fnmatch(comp, e->d_name, (flags & GLOB_NOESCAPE) ? FNM_NOESCAPE : 0)) continue;
        snprintf(path, sizeof path, "%s%s", dir, e->d_name);
        if (!slash) r = add(g, path, flags);
        else {
            struct stat st;
            if (stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
                strcat(path, "/");
                r = expand(path, slash + 1, flags, errf, g);
            }
        }
    }
    closedir(d);
    return r;
}

static int cmp(const void *a, const void *b) { return strcmp(*(char **)a, *(char **)b); }

int glob(const char *pattern, int flags, int (*errfunc)(const char *path, int err), glob_t *g)
{
    size_t first;
    int r;
    if (!(flags & GLOB_APPEND)) {
        g->gl_pathc = 0;
        g->gl_pathv = 0;
        if (!(flags & GLOB_DOOFFS)) g->gl_offs = 0;
        g->gl_pathv = calloc(g->gl_offs + 1, sizeof(char *));
        if (!g->gl_pathv) return GLOB_NOSPACE;
    }
    first = g->gl_pathc;
    if (pattern[0] == '/') {
        const char *p = pattern;
        while (*p == '/') p++;
        r = expand("/", p, flags, errfunc, g);
    } else r = expand("", pattern, flags, errfunc, g);
    if (r) return r;
    if (g->gl_pathc == first) {
        if (!(flags & GLOB_NOCHECK)) return GLOB_NOMATCH;
        return add(g, (char *)pattern, flags & ~GLOB_MARK);
    }
    if (!(flags & GLOB_NOSORT))
        qsort(g->gl_pathv + g->gl_offs + first, g->gl_pathc - first, sizeof(char *), cmp);
    return 0;
}

void globfree(glob_t *g)
{
    for (size_t i = 0; i < g->gl_pathc; i++) free(g->gl_pathv[g->gl_offs + i]);
    free(g->gl_pathv);
    g->gl_pathv = 0;
    g->gl_pathc = 0;
}
