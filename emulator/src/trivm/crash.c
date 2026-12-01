/* crash.c - post-mortem report for kernel faults and panics: cause,
 * registers and a backtrace along the fp chain (trc frames: [fp] = old
 * fp, [fp+3] = return address), symbolized with a tld link map (-s). */
#include "vm.h"
#include <stdlib.h>
#include <string.h>

struct ksym { int64_t addr; char name[128]; };
static struct ksym *syms;
static int nsyms;

static int cmp(const void *a, const void *b)
{
    int64_t x = ((const struct ksym *)a)->addr, y = ((const struct ksym *)b)->addr;
    return (x > y) - (x < y);
}

/* tld -M map: "<addr>  <name>" lines; module-local labels (.L .S .F)
 * are skipped so addresses resolve to function names */
void crash_load_symbols(const char *path)
{
    FILE *f = fopen(path, "r");
    char line[256];
    int cap = 0;
    if (!f) { fprintf(stderr, "trivm: cannot read symbols %s\n", path); return; }
    while (fgets(line, sizeof line, f)) {
        long long a;
        char name[128];
        if (sscanf(line, " %lld %127s", &a, name) != 2) continue;
        char *base = strchr(name, '$') ? strchr(name, '$') + 1 : name;
        if (base[0] == '.' || strchr(name, '/')) continue;
        if (nsyms == cap) {
            cap = cap ? cap * 2 : 512;
            syms = realloc(syms, cap * sizeof *syms);
        }
        syms[nsyms].addr = a;
        snprintf(syms[nsyms].name, sizeof syms[nsyms].name, "%s", name);
        nsyms++;
    }
    fclose(f);
    qsort(syms, nsyms, sizeof *syms, cmp);
}

static const char *sym(int64_t a, int64_t *off)
{
    int lo = 0, hi = nsyms - 1, best = -1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (syms[mid].addr <= a) { best = mid; lo = mid + 1; } else hi = mid - 1;
    }
    if (best < 0) { *off = a; return "?"; }
    *off = a - syms[best].addr;
    return syms[best].name;
}

static void where(const char *label, int64_t a)
{
    int64_t off;
    const char *s = sym(a, &off);
    fprintf(stderr, "  %-6s %9lld  %s+%lld\n", label, (long long)a, s, (long long)off);
}

static const char *cause_name(int c)
{
    static const char *n[] = { "?", "syscall", "irq", "page fault (read)", "page fault (write)",
                               "illegal instruction", "division by zero", "privileged",
                               "misaligned access" };
    return c >= 0 && c <= 8 ? n[c] : "?";
}

void crash_report(VM *vm, int cause, int64_t val, int64_t pc, int panic)
{
    fprintf(stderr, "\n==== trivm: %s ====\n", panic ? "kernel panic" : "kernel fault");
    if (!panic) fprintf(stderr, "  cause  %s (value %lld)\n", cause_name(cause), (long long)val);
    where("pc", pc);
    where("lr", vm->r[REG_LR]);
    for (int i = 1; i <= 26; i++)
        fprintf(stderr, "  r%-2d %14lld%s", i, (long long)vm->r[i], i % 4 == 0 ? "\n" : "");
    fprintf(stderr, "\n  backtrace:\n");
    int64_t fp = vm->r[REG_FP];
    for (int depth = 0; depth < 24 && fp > 0 && fp % 3 == 0 && fp + 5 < vm->memsz; depth++) {
        int64_t ret = mem_rw(vm, fp + 3), next = mem_rw(vm, fp);
        int64_t off;
        const char *s = sym(ret, &off);
        fprintf(stderr, "    #%-2d %9lld  %s+%lld\n", depth, (long long)ret, s, (long long)off);
        if (next <= fp) break;
        fp = next;
    }
    if (!nsyms) fprintf(stderr, "  (run with -s out/os/kernel.map for symbol names)\n");
}
