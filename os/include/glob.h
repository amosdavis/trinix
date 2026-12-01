/* glob.h - pathname pattern expansion (os/lib/glob.c) */
#ifndef _GLOB_H
#define _GLOB_H
#include <sys/types.h>
typedef struct {
    size_t gl_pathc;           /* matched paths */
    char **gl_pathv;
    size_t gl_offs;            /* leading NULL slots (GLOB_DOOFFS) */
} glob_t;
#define GLOB_ERR      1
#define GLOB_MARK     2        /* append / to directories */
#define GLOB_NOSORT   4
#define GLOB_DOOFFS   8
#define GLOB_NOCHECK  16       /* no match: return the pattern itself */
#define GLOB_APPEND   32
#define GLOB_NOESCAPE 64
#define GLOB_NOSPACE  1
#define GLOB_ABORTED  2
#define GLOB_NOMATCH  3
int glob(const char *pattern, int flags, int (*errfunc)(const char *path, int err), glob_t *g);
void globfree(glob_t *g);
#endif
