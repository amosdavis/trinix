/* cc - compiler driver: .c -> trc -> .tas -> tas -> .o -> tld -> TRX.
 *
 *   cc [-c] [-S] [-o out] [-I dir] [-D x] files...    (.c .tas .o .a)
 *
 * Links with /usr/lib/crt0.o and /usr/lib/libc.a unless -nostdlib.
 * Intermediate files go to a directory of this run's own,
 * /tmp/cc<pid>/<n>/, under the source's own name (tas names the module
 * after it): parallel builds (make -j) of files with the same name, like
 * gen.c in trc and in ty, no longer meet in /tmp.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>

static int verbose;

static int run(char **argv)
{
    if (verbose) {
        for (int i = 0; argv[i]; i++) fprintf(stderr, "%s ", argv[i]);
        fprintf(stderr, "\n");
    }
    int pid = fork();
    if (pid < 0) { perror("cc: fork"); return 1; }
    if (pid == 0) {
        execvp(argv[0], argv);
        fprintf(stderr, "cc: cannot run %s\n", argv[0]);
        _exit(127);
    }
    int st;
    waitpid(pid, &st, 0);
    return st;
}

static char *ext(char *f) { char *d = strrchr(f, '.'); return d ? d : ""; }

static char *base_with(char *f, char *newext, char *dir)
{
    char buf[256];
    char *b = strrchr(f, '/');
    b = b ? b + 1 : f;
    int n = (int)(ext(b) - b);
    if (!*ext(b)) n = (int)strlen(b);
    snprintf(buf, sizeof buf, "%s%.*s%s", dir, n, b, newext);
    return strdup(buf);
}

/* the run's temporary directories, empty by now */
static void cleanup(char dirs[][80], int n, char *tmp)
{
    for (int i = 0; i < n; i++) rmdir(dirs[i]);
    if (n) rmdir(tmp);
}

int main(int argc, char **argv)
{
    char *out = 0, *incs[16], *defs[16], *objs[128];
    int ninc = 0, ndef = 0, nobj = 0, conly = 0, sonly = 0, nostd = 0;
    char *files[128];
    int nf = 0;
    for (int i = 1; i < argc; i++) {
        char *a = argv[i];
        if (!strcmp(a, "-o") && i + 1 < argc) out = argv[++i];
        else if (!strcmp(a, "-c")) conly = 1;
        else if (!strcmp(a, "-S")) sonly = 1;
        else if (!strcmp(a, "-v")) verbose = 1;
        else if (!strcmp(a, "-nostdlib")) nostd = 1;
        else if ((!strcmp(a, "-I") || !strcmp(a, "-D")) && i + 1 < argc) {   /* -I dir: one -Idir for trc */
            char *j = malloc(strlen(argv[i + 1]) + 3);
            sprintf(j, "%s%s", a, argv[++i]);
            if (a[1] == 'I' && ninc < 15) incs[ninc++] = j;
            else if (a[1] == 'D' && ndef < 15) defs[ndef++] = j;
        }
        else if (!strncmp(a, "-I", 2) && ninc < 15) incs[ninc++] = a;
        else if (!strncmp(a, "-D", 2) && ndef < 15) defs[ndef++] = a;
        else if (a[0] == '-') { fprintf(stderr, "cc: unknown option %s\n", a); return 2; }
        else if (nf < 128) files[nf++] = a;
    }
    if (!nf) { fprintf(stderr, "usage: cc [-c] [-S] [-o out] [-I dir] [-D x] files...\n"); return 2; }
    char tmp[64], dirs[128][80];
    int ndirs = 0;
    snprintf(tmp, sizeof tmp, "/tmp/cc%d", (int)getpid());
    for (int i = 0; i < nf; i++) {
        char *f = files[i], *e = ext(f);
        char *tasf = f, *dir = "/tmp/";
        if ((!strcmp(e, ".c") && !sonly) || (!strcmp(e, ".tas") && !conly)) {
            if (!ndirs) mkdir(tmp, 0700);
            snprintf(dirs[ndirs], 80, "%s/%d/", tmp, i);
            mkdir(dirs[ndirs], 0700);
            dir = dirs[ndirs++];
        }
        if (!strcmp(e, ".c")) {
            char *av[40];
            int k = 0;
            tasf = sonly ? (out && nf == 1 ? out : base_with(f, ".tas", "")) : base_with(f, ".tas", dir);
            av[k++] = "trc";
            for (int j = 0; j < ninc; j++) av[k++] = incs[j];
            for (int j = 0; j < ndef; j++) av[k++] = defs[j];
            av[k++] = "-o";
            av[k++] = tasf;
            av[k++] = f;
            av[k] = 0;
            if (run(av)) { cleanup(dirs, ndirs, tmp); return 1; }
            if (sonly) continue;
        }
        if (!strcmp(e, ".c") || !strcmp(e, ".tas")) {
            char *of = conly ? (out && nf == 1 ? out : base_with(f, ".o", "")) : base_with(f, ".o", dir);
            char *av[6];
            av[0] = "tas"; av[1] = "-o"; av[2] = of; av[3] = tasf; av[4] = 0;
            if (run(av)) { cleanup(dirs, ndirs, tmp); return 1; }
            if (tasf != f) unlink(tasf);
            objs[nobj++] = of;
        } else objs[nobj++] = f;
    }
    if (conly || sonly) { cleanup(dirs, ndirs, tmp); return 0; }
    char *av[140];
    int k = 0;
    av[k++] = "tld";
#ifdef __riscv
    av[k++] = "-b";                    /* programs at UTEXT (tld's default is the kernel's) */
    av[k++] = "65536";
#endif
    av[k++] = "-o";
    av[k++] = out ? out : "a.out";
    if (!nostd) av[k++] = "/usr/lib/crt0.o";
    for (int j = 0; j < nobj; j++) av[k++] = objs[j];
    if (!nostd) av[k++] = "/usr/lib/libc.a";
    av[k] = 0;
    int r = run(av);
    for (int j = 0; j < nobj; j++) if (!strncmp(objs[j], tmp, strlen(tmp))) unlink(objs[j]);
    cleanup(dirs, ndirs, tmp);
    return r ? 1 : 0;
}
