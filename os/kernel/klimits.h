/* klimits.h - the tunable limits (docs/OS.md "Limits") and the tables
 * that grow with them: descriptor tables (fd.c), kernel tables in
 * chunks of frames (ktab.c), sysctl (sysctl.c). Included by kernel.h. */
#ifndef KLIMITS_H
#define KLIMITS_H

/* file.c: the open file table */
extern long maxfiles, openfiles;       /* kernel.maxfiles, kernel.openfiles */
int fdalloc(struct file *f);

/* fd.c: descriptor tables and RLIMIT_NOFILE */
extern long nr_open;                   /* fs.nr_open */
long fd_alloc_from(struct file *f, long from);
struct file *fd_get(struct tgroup *g, long fd);
long fd_room(struct tgroup *g, long fd);
void fd_clear(struct tgroup *g, long fd);
long fd_top(struct tgroup *g);
void fd_init(struct tgroup *g);
void fd_fork(struct tgroup *g, struct tgroup *from);
void fd_closeall(struct tgroup *g);
void fd_exec(struct tgroup *g);
long sys_rlimit(long res, long nva, long ova);

/* ktab.c: tables that grow in chunks of frames; entries never move */
struct ktab { long esize; long cframes, per, n; long *dir; };
int ktab_grow(struct ktab *t);
long ktab_len(struct ktab *t);
char *ktab_entry(struct ktab *t, long c, long k);
char *ktab_at(struct ktab *t, long i);
void frames_release(void *addr, long n);

/* sysctl.c: /proc/sys/<dir>/.../<name>; dirs nest (parent -1: top) */
struct sysdir { char *name; int parent; };
struct sysctl { int dir; char *name; int rw; long *num; long lo, hi; };
extern struct sysdir sysdirs[];
extern struct sysctl sysctls[];
long sysctl_value(int i, char *buf, long cap);
long sysctl_write(int i, char *v, long len);
extern long runlevel;

#endif
