/* core.c - core dumps: when a process dies of a fault (or of SIGQUIT,
 * SIGILL, SIGABRT, SIGFPE, SIGSEGV with the default action), its
 * registers and writable memory go to the file `core` in its working
 * directory, or to /tmp/core.<pid> when that is not possible. tdb reads
 * them (os/bin/tdb.c).
 *
 * Layout (words, then the machine's units; on trivm a word is 3
 * trytes, CORE_NREGS 27):
 *   word 0      CORE_MAGIC (3^14 + 1); written in the machine's words, it
 *               tells one machine's core files from another's
 *        1      version (1)
 *        2..8   pid, uid, signal, cause, fault value, pc, status
 *        9      number of segments
 *        10..   the registers, CORE_NREGS of them (machine.h)
 *        10 + CORE_NREGS  the machine (CORE_MACHINE, machine.h: 3^9 for
 *               trivm, at word 37; 0 in cores written before it was there)
 *        then 2 words 0
 *   120 trytes  program path (NUL padded)
 *   18 trytes   process name
 *   segments:   start address, length in trytes, then the trytes
 * Only writable pages are saved (data, bss, heap, stack); the text is
 * in the program file.
 */
#include "kernel.h"

#define CORE_MAGIC 4782970L

/* sysctl kernel.core_dumps and kernel.core_pattern: %p pid, %e name,
 * %u uid, %% a percent sign; a relative name is in the working
 * directory */
int core_dumps = 1;
char core_pattern[MAXPATH] = "core";
#define HDR_WORDS (CORE_NREGS + 13)  /* 40 on trivm */

static long put(struct inode *ip, long off, long src, long n)
{
    return writei(ip, 0, src, off, n) == n ? off + n : -1;
}

/* the frame of a writable page, else 0 */
static long wframe(struct proc *p, long pg)
{
    int prot;
    long f = pmap_lookup(p->tg->pt, pg, &prot);
    return prot == PROT_RW ? f : 0;
}

/* the runs of consecutive writable pages: their number, or (write)
 * each as a segment into ip at off: the offset after them, -1 */
static long segments(struct proc *p, struct inode *ip, long off, int write)
{
    long n = 0, pg = uvm_next(p, -1);
    while (pg >= 0) {
        if (!wframe(p, pg)) { pg = uvm_next(p, pg); continue; }   /* read-only */
        long first = pg, last = pg;
        while ((pg = uvm_next(p, last)) == last + 1 && wframe(p, pg)) last = pg;
        n++;
        if (write) {
            long seg[2];
            seg[0] = first * PAGE;
            seg[1] = (last + 1 - first) * PAGE;
            if ((off = put(ip, off, (long)seg, 2 * WORD)) < 0) return -1;
            for (long k = first; k <= last; k++)
                if ((off = put(ip, off, (long)P2V(wframe(p, k) * PAGE), PAGE)) < 0) return -1;
        }
    }
    return write ? off : n;
}

static int write_core(struct proc *p, char *path, long sig, long cause, long val)
{
    int err;
    struct inode *ip = kcreate_file(path, 0600, &err);
    if (!ip) return -1;
    if (ip->uid != p->uid || !permitted(ip, 2)) { iput(ip); return -1; }
    itrunc(ip);
    long h[HDR_WORDS];
    kmemset((char *)h, 0, sizeof h);
    h[0] = CORE_MAGIC;
    h[1] = 1;
    h[2] = p->pid;
    h[3] = p->uid;
    h[4] = sig;
    h[5] = cause;
    h[6] = val;
    h[9] = segments(p, ip, 0, 0);
    h[10 + CORE_NREGS] = CORE_MACHINE;
    arch_core_regs(p, &h[7], &h[8], h + 10);
    char names[138];
    kmemset(names, 0, sizeof names);
    safestrcpy(names, p->exe, 120);
    safestrcpy(names + 120, p->name, 16);
    long off = put(ip, 0, (long)h, HDR_WORDS * WORD);
    if (off >= 0) off = put(ip, off, (long)names, 138);
    if (off >= 0) off = segments(p, ip, off, 1);
    iput(ip);
    return off < 0 ? -1 : 0;
}

static void put_num(char *d, long *n, long v)
{
    char t[24];
    int i = 0;
    do { t[i++] = (char)('0' + v % 10); v = v / 10; } while (v);
    while (i > 0 && *n < MAXPATH - 1) d[(*n)++] = t[--i];
}

/* write the core of the current process; returns the file name or 0 */
char *core_dump(long sig, long cause, long val)
{
    static char path[MAXPATH];
    char name[MAXPATH];
    struct proc *p = cur;
    long n = 0;
    if (!core_dumps || cur->nocore) return 0;
    for (char *s = core_pattern; *s && n < MAXPATH - 1; s++) {
        if (*s != '%' || !s[1]) { name[n++] = *s; continue; }
        s++;
        if (*s == 'p') put_num(name, &n, p->pid);
        else if (*s == 'u') put_num(name, &n, p->uid);
        else if (*s == 'e') for (char *e = p->name; *e && n < MAXPATH - 1; e++) name[n++] = *e;
        else name[n++] = *s;
    }
    name[n] = 0;
    if (name[0] == '/') safestrcpy(path, name, MAXPATH);
    else {
        safestrcpy(path, p->tg->cwdpath, MAXPATH - 2);
        long k = kstrlen(path);
        if (k == 0 || path[k - 1] != '/') path[k++] = '/';
        safestrcpy(path + k, name, MAXPATH - k);
    }
    if (write_core(p, name, sig, cause, val) == 0) return path;
    char *t = "/tmp/core.";
    n = 0;
    while (*t) path[n++] = *t++;
    put_num(path, &n, p->pid);
    path[n] = 0;
    if (write_core(p, path, sig, cause, val) == 0) return path;
    return 0;
}

/* signals whose default action leaves a core */
int sig_core(long sig)
{
    return sig == SIGQUIT || sig == SIGILL || sig == SIGABRT || sig == SIGFPE || sig == SIGSEGV;
}
