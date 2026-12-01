/* trilm - generate text with a ternary language model (TLM1, <tnn.h>).
 * The same steps as nn/trilm/trilm.ty, in C: a test and benchmark aid.
 *
 *   trilm [-m MODEL] [-n N] [-t TEMP] [-s SEED] [-v] [-b] [-d] PROMPT...
 *
 * MODEL defaults to /var/db/nn/trilm99m.tlm; N tokens (default 32);
 * TEMP in thousandths (0: greedy, the default) with the Lehmer generator
 * seeded by SEED; -v prints the token ids and the top logits, -b the
 * user instructions spent per token (the UINSTRET counter, /proc/cpuinfo:
 * all harts) and the tokens per second by the clock,
 * -d the residual after each layer of the first token (to compare with
 * nn/trilm/tlm.py). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <tnn.h>

static long uinstret(void)                 /* thousands of user instructions */
{
    char buf[2048], *p;
    long n = 0, k;
    int fd = open("/proc/cpuinfo", O_RDONLY);
    if (fd < 0) return -1;
    while ((k = read(fd, buf + n, sizeof buf - 1 - n)) > 0) n += k;
    close(fd);
    buf[n] = 0;
    p = strstr(buf, "k user)");
    if (!p) return -1;
    while (p > buf && p[-1] >= '0' && p[-1] <= '9') p--;
    return atol(p);
}

static long lehmer(long x)                 /* x * 48271 mod 2^31 - 1, Schrage's way */
{
    x = 48271 * (x % 44488) - 3399 * (x / 44488);
    return x < 0 ? x + 2147483647 : x;
}

static int debug;

static void dump(struct tlm *t, char *what)
{
    long s = 0;
    for (long i = 0; i < t->dim; i++) s += t->x[i] * (i % 7 + 1);
    printf("%s: %ld %ld %ld %ld\n", what, s, t->x[0], t->x[1], t->x[511]);
}

static void layers(struct tlm *t, long pos)
{
    if (debug) dump(t, "embed");
    for (long l = 0; l < t->nlayers; l++) {
        tlm_attn(t, l, pos);
        if (debug) dump(t, "attn");
        tlm_mlp(t, l);
        if (debug) dump(t, "mlp");
    }
}

int main(int argc, char **argv)
{
    static char prompt[4096], piece[1024];
    static long ids[4096];
    struct tnn_model m;
    char *path = "/var/db/nn/trilm99m.tlm";
    long n = 32, temp = 0, seed = 1, verbose = 0, bench = 0, np, pos = 0, tok, u0, u1, ub;
    int i = 1;
    for (; i < argc && argv[i][0] == '-'; i++) {
        if (!strcmp(argv[i], "-v")) verbose = 1;
        else if (!strcmp(argv[i], "-d")) debug = 1;
        else if (!strcmp(argv[i], "-b")) bench = 1;
        else if (i + 1 < argc && !strcmp(argv[i], "-m")) path = argv[++i];
        else if (i + 1 < argc && !strcmp(argv[i], "-n")) n = atol(argv[++i]);
        else if (i + 1 < argc && !strcmp(argv[i], "-t")) temp = atol(argv[++i]);
        else if (i + 1 < argc && !strcmp(argv[i], "-s")) seed = atol(argv[++i]);
        else break;
    }
    for (; i < argc; i++) {
        if (prompt[0]) strcat(prompt, " ");
        if (strlen(prompt) + strlen(argv[i]) + 2 > sizeof prompt) break;
        strcat(prompt, argv[i]);
    }
    if (!prompt[0]) {
        fprintf(stderr, "usage: trilm [-m MODEL] [-n N] [-t TEMP] [-s SEED] [-v] [-b] [-d] PROMPT...\n");
        return 2;
    }
    u0 = uinstret();
    if (tlm_load(&m, path) < 0) return 1;
    struct tlm *t = m.lm;
    u1 = uinstret();
    if (bench) printf("load: %ld thousand instructions\n", u1 - u0);
    np = tlm_encode(t, prompt, ids, 4096);
    if (np < 1 || np + n > t->ctx) {
        fprintf(stderr, "trilm: the prompt has %ld tokens, the context %ld\n", np, t->ctx);
        return 1;
    }
    if (verbose) {
        printf("prompt tokens:");
        for (long k = 0; k < np; k++) printf(" %ld", ids[k]);
        printf("\n");
    }
    printf("%s", prompt);
    fflush(stdout);
    u0 = uinstret();
    for (; pos < np - 1; pos++) {              /* the prompt: no head until the last token */
        tlm_embed(t, ids[pos]);
        layers(t, pos);
    }
    u1 = uinstret();
    tok = ids[np - 1];
    long t0 = uptime(), done = 0;
    for (long k = 0; k < n; k++, pos++) {
        long b0 = uinstret(), b1;
        tlm_embed(t, tok);
        layers(t, pos);
        b1 = uinstret();
        tok = tlm_head(t);
        ub = uinstret() - b1;
        if (temp > 0) {
            seed = lehmer(seed);
            tok = tlm_sample(t, temp, seed);
        }
        if (verbose) {
            long a = tok;
            printf("\n[%ld: token %ld, logit %ld]", pos + 1, a, t->logits[a]);
        }
        if (bench && k == 0 && tlm_nthreads() == 1)     /* the counter is one hart's */
            printf("\n[per token: layers %ld thousand instructions, head %ld thousand; prompt %ld tokens %ld thousand]\n",
                   b1 - b0, ub, np - 1, u1 - u0);
        tlm_piece(t, tok, piece);
        printf("%s", piece);
        fflush(stdout);
        done++;
        if (tok == t->eos) break;
    }
    printf("\n");
    if (bench) {                               /* wall clock: the threads show here */
        long ms = uptime() - t0;
        printf("[%ld tokens in %ld ms: %ld.%02ld tokens/s, %ld threads]\n", done, ms,
               ms ? done * 1000 / ms : 0, ms ? done * 100000 / ms % 100 : 0, tlm_nthreads());
    }
    return 0;
}
