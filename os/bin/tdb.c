/* tdb - post-mortem debugger for trinix core dumps.
 *
 *   tdb [core [program]]          what happened: signal, registers, backtrace
 *   tdb core x ADDR|SYMBOL [N]    N words of memory (default 8)
 *   tdb core sym ADDR|SYMBOL      the symbol for an address, or the reverse
 *   tdb core heap                 walk libc's free lists (os/lib/stdlib.c)
 *   tdb core find VALUE           the addresses whose word equals VALUE
 *
 * The core format is described in os/kernel/core.c; the symbol table
 * that tld appends to a program in tools/tld/tld.c. The program defaults to
 * the path recorded in the core.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>

#define P9 19683L
#define CORE_MAGIC 4782970L
#define CORE_TRIVM 19683L      /* header word 37: the machine (0 in old cores) */
#define TRX_MAGIC 4782969L
#define SYM_MAGIC 4782971L

struct seg { long addr, len; char *data; };
struct sym { long addr; int sec; char *name; };

static struct seg segs[64];
static int nsegs;
static long hdr[40];
static char exe[121], pname[19];
static struct sym *syms;
static long nsyms;

static char *slurp(char *path, long *len)
{
    int fd = open(path, O_RDONLY);
    long cap = 65536, n = 0, k;
    char *b;
    if (fd < 0) return 0;
    b = malloc(cap);
    while ((k = read(fd, b + n, cap - n)) > 0) {
        n += k;
        if (n == cap) {
            char *nb = malloc(cap * 2);
            memcpy(nb, b, n);
            free(b);
            b = nb;
            cap *= 2;
        }
    }
    close(fd);
    *len = n;
    return b;
}

/* the word at tryte offset off of a file image */
static long word(char *b, long off)
{
    return b[off] + b[off + 1] * P9 + b[off + 2] * P9 * P9;
}

static int load_core(char *path)
{
    long n, off, i;
    char *b = slurp(path, &n);
    if (!b) { fprintf(stderr, "tdb: cannot read %s\n", path); return -1; }
    if (n < 258 || word(b, 0) != CORE_MAGIC) { fprintf(stderr, "tdb: %s is not a core file\n", path); return -1; }
    for (i = 0; i < 40; i++) hdr[i] = word(b, i * 3);
    if (hdr[37] != 0 && hdr[37] != CORE_TRIVM) {
        fprintf(stderr, "tdb: %s is a core of another machine (%ld)\n", path, hdr[37]);
        return -1;
    }
    memcpy(exe, b + 120, 120);
    memcpy(pname, b + 240, 18);
    off = 258;
    for (i = 0; i < hdr[9] && nsegs < 64 && off + 6 <= n; i++) {
        segs[nsegs].addr = word(b, off);
        segs[nsegs].len = word(b, off + 3);
        segs[nsegs].data = b + off + 6;
        off += 6 + segs[nsegs].len;
        if (off > n) break;
        nsegs++;
    }
    return 0;
}

static void load_syms(char *path)
{
    long n, off, i, k;
    char *b = slurp(path, &n);
    if (!b || n < 24 || word(b, 0) != TRX_MAGIC) return;
    off = 24 + (word(b, 9) + word(b, 15)) * 3;      /* after text and data */
    if (off + 6 > n || word(b, off) != SYM_MAGIC) return;
    nsyms = word(b, off + 3);
    syms = malloc(nsyms * sizeof(struct sym));
    off += 6;
    for (i = 0; i < nsyms && off + 9 <= n; i++) {
        long len = word(b, off + 6);
        syms[i].addr = word(b, off);
        syms[i].sec = (int)word(b, off + 3);
        syms[i].name = malloc(len + 3);
        off += 9;
        for (k = 0; k < len; k += 3) {
            long w = word(b, off);
            /* three characters per word, each below 9841: unpack */
            long c0 = w % P9;
            if (c0 > 9841) c0 -= P9;
            if (c0 < -9841) c0 += P9;
            w = (w - c0) / P9;
            long c1 = w % P9;
            if (c1 > 9841) c1 -= P9;
            if (c1 < -9841) c1 += P9;
            syms[i].name[k] = (char)c0;
            syms[i].name[k + 1] = (char)c1;
            syms[i].name[k + 2] = (char)((w - c1) / P9);
            off += 3;
        }
        syms[i].name[len] = 0;
    }
    nsyms = i;
}

/* "name+off" for an address, or 0 */
static char *symname(long a, int text_only)
{
    static char buf[160];
    struct sym *best = 0;
    for (long i = 0; i < nsyms; i++)
        if (syms[i].addr <= a && (!text_only || syms[i].sec == 0) &&
            (!best || syms[i].addr > best->addr)) best = &syms[i];
    if (!best) return 0;
    if (a == best->addr) snprintf(buf, sizeof buf, "%s", best->name);
    else snprintf(buf, sizeof buf, "%s+%ld", best->name, a - best->addr);
    return buf;
}

static int lookup(char *s, long *a)
{
    char *e;
    *a = strtol(s, &e, 0);
    if (*s && !*e) return 1;
    for (long i = 0; i < nsyms; i++) {
        char *d = strchr(syms[i].name, '$');
        if (!strcmp(syms[i].name, s) || (d && !strcmp(d + 1, s))) { *a = syms[i].addr; return 1; }
    }
    return 0;
}

static int mem(long a, long *v)
{
    for (int i = 0; i < nsegs; i++)
        if (a >= segs[i].addr && a + 3 <= segs[i].addr + segs[i].len) {
            *v = word(segs[i].data, a - segs[i].addr);
            return 1;
        }
    return 0;
}

static char *signame(long s)
{
    switch (s) {
    case 3: return "SIGQUIT"; case 4: return "SIGILL"; case 6: return "SIGABRT";
    case 8: return "SIGFPE"; case 11: return "SIGSEGV";
    }
    return "signal";
}

static char *causename(long c)
{
    switch (c) {
    case 3: return "page fault (read)"; case 4: return "page fault (write)";
    case 5: return "illegal instruction"; case 6: return "division by zero";
    case 7: return "privileged operation"; case 8: return "misaligned access";
    }
    return 0;
}

static void where(long pc)
{
    char *s = symname(pc, 1);
    printf("%8ld  %s\n", pc, s ? s : "?");
}

static void report(void)
{
    static char *rn[27] = { "r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7", "r8", "r9",
        "r10", "r11", "r12", "r13", "r14", "r15", "r16", "r17", "r18", "r19", "r20",
        "r21", "r22", "r23", "sp", "fp", "lr" };
    long *r = hdr + 10, fp, ret, depth;
    char *c = causename(hdr[5]);
    printf("program %s (%s), pid %ld, uid %ld\n", exe, pname, hdr[2], hdr[3]);
    printf("killed by %s", signame(hdr[4]));
    if (c) printf(": %s at %ld", c, hdr[6]);
    printf("\n\npc %ld  %s\n\n", hdr[7], symname(hdr[7], 1) ? symname(hdr[7], 1) : "");
    for (int i = 1; i < 27; i++) {
        printf("%-4s %14ld%s", rn[i], r[i], i % 3 == 2 ? "\n" : "   ");
    }
    printf("\nbacktrace:\n");
    where(hdr[7]);
    fp = r[25];
    for (depth = 0; depth < 64 && fp > 0; depth++) {
        long next;
        if (!mem(fp + 3, &ret) || !mem(fp, &next) || ret <= 0) break;
        where(ret - 3);                      /* the CALL */
        if (next <= fp) break;               /* frames go up the stack */
        fp = next;
    }
    if (!nsyms) printf("(no symbols: %s missing or linked with -s)\n", exe);
}

int main(int argc, char **argv)
{
    char *core = argc > 1 ? argv[1] : "core";
    int a = 2;
    if (load_core(core) < 0) return 1;
    if (argc > 2 && strcmp(argv[2], "x") && strcmp(argv[2], "sym") && strcmp(argv[2], "heap") && strcmp(argv[2], "find")) { load_syms(argv[2]); a = 3; }
    else load_syms(exe);
    if (argc <= a) { report(); return 0; }
    if (!strcmp(argv[a], "find") && argc > a + 1) {
        long want = atol(argv[a + 1]);
        for (int i = 0; i < nsegs; i++)
            for (long k = 0; k + 3 <= segs[i].len; k++)
                if (word(segs[i].data, k) == want) {
                    char *s = symname(segs[i].addr + k, 0);
                    printf("%8ld  %s\n", segs[i].addr + k, s ? s : "");
                }
        return 0;
    }
    if (!strcmp(argv[a], "heap")) {
        long addr, p, size, next, n = 0, total = 0;
        if (!lookup("freelist", &addr) || !mem(addr, &p)) { fprintf(stderr, "tdb: no free list symbol\n"); return 1; }
        printf("free list at %ld:\n", addr);
        while (p && n < 10000) {
            if (p % 3 || !mem(p, &size) || !mem(p + 3, &next)) {
                printf("  %ld  BAD NODE (misaligned or outside the core)\n", p);
                return 1;
            }
            printf("  %8ld  %6ld words  next %ld%s\n", p, size, next, next && next <= p ? "  (out of order)" : "");
            total += size;
            p = next;
            n++;
        }
        printf("%ld free blocks, %ld words\n", n, total);
        /* small blocks are recycled through per-size lists (stdlib.c) */
        long sm, nsm = 0, wsm = 0;
        if (lookup("small", &sm))
            for (long k = 0; k < 48; k++) {
                long q, c = 0;
                if (!mem(sm + 3 * k, &q)) break;
                while (q && c < 100000) {
                    long qn;
                    if (q % 3 || !mem(q + 3, &qn)) { printf("  small[%ld]: BAD NODE %ld\n", k, q); break; }
                    c++;
                    q = qn;
                }
                if (c) printf("  small[%2ld]: %ld blocks\n", k, c);
                nsm += c;
                wsm += c * k;
            }
        printf("%ld small free blocks, %ld words\n", nsm, wsm);
        return 0;
    }
    long addr, n = argc > a + 2 ? atol(argv[a + 2]) : 8, v;
    if (argc <= a + 1 || !lookup(argv[a + 1], &addr)) {
        fprintf(stderr, "usage: tdb core [program] [x ADDR|SYMBOL [N] | sym ADDR|SYMBOL]\n");
        return 2;
    }
    if (!strcmp(argv[a], "sym")) {
        char *s = symname(addr, 0);
        printf("%ld  %s\n", addr, s ? s : "?");
        return 0;
    }
    for (long i = 0; i < n; i++, addr += 3) {
        char *s = symname(addr, 0);
        if (mem(addr, &v)) printf("%8ld  %14ld   %s\n", addr, v, s ? s : "");
        else printf("%8ld  (not in the core)\n", addr);
    }
    return 0;
}
