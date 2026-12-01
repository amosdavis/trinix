/* tlmpar.c - the matrix products of libtnn's language models on several
 * harts (nn/README.md "Threads").
 *
 * A pool of worker threads is made once, at tlm_load: TRILM_THREADS of
 * them in all (the caller counts), the number of harts by default. A
 * product is split by rows: the caller publishes the job, takes the
 * first part itself and waits until every worker has done its part.
 * Each row is computed by the same kernel as on one thread, so the
 * results are the same, bit for bit.
 *
 * Waiting: a worker spins a while on the job counter, then sleeps on
 * it (futex); the caller does the same on the count of parts left. The
 * counters change only by CAS, which orders the job's data and the
 * results between the harts.
 */
#include <tnn.h>
#include <pthread.h>
#include <stdlib.h>
#include <unistd.h>

#define MAXT TLM_MAXT
#define SPIN 20000
#define MINROWS 64                     /* smaller products run on the caller alone */

void tlm_head45(const long *w, long rows, long nw, const long *pl, long *acc, long stride);
void tlm_dense1(const long *w, long rows, long nw, const long *pl, int np, long *acc);

/* a job: fn(a, k, r0, r1) for part k, rows r0..r1-1 of rows */
struct job { void (*fn)(void *a, int k, long r0, long r1); void *a; long rows; };

static struct {
    int n;                             /* threads, the caller included; 0: no pool */
    int gen;                           /* job number: workers wait for it to change */
    int left;                          /* parts not done yet */
    int sleepers, csleep;              /* workers asleep on gen; the caller asleep on left */
    struct job job;
} P;

static long get(int *p) { return __casi(p, 0, 0); }

static long add(int *p, long d)
{
    for (;;) {
        long o = get(p);
        if (__casi(p, o, o + d) == o) return o + d;
    }
}

/* part k of n of the job's rows (even boundaries: the kernels take rows in pairs) */
static void part(struct job *j, int k, int n)
{
    long per = (j->rows / n + 1) / 2 * 2, r0 = per * k, r1 = k == n - 1 ? j->rows : r0 + per;
    if (r1 > j->rows) r1 = j->rows;
    if (r0 < r1) j->fn(j->a, k, r0, r1);
}

static void *worker(void *a)
{
    int k = (int)(long)a;
    long seen = 0;
    for (;;) {
        long g;
        for (int i = 0; i < SPIN && P.gen == seen; i++) ;      /* a plain read: a hint */
        while ((g = get(&P.gen)) == seen) {
            add(&P.sleepers, 1);
            _futex(&P.gen, FUTEX_WAIT, seen, 0);
            add(&P.sleepers, -1);
        }
        seen = g;
        part(&P.job, k, P.n);
        if (add(&P.left, -1) == 0 && get(&P.csleep)) _futex(&P.left, FUTEX_WAKE, 1, 0);
    }
    return 0;
}

static void run(struct job *j)
{
    P.job = *j;
    __casi(&P.left, 0, P.n - 1);
    add(&P.gen, 1);                    /* publishes the job */
    if (get(&P.sleepers)) _futex(&P.gen, FUTEX_WAKE, MAXT, 0);
    part(j, 0, P.n);
    for (int i = 0; i < SPIN && P.left; i++) ;
    long l;
    while ((l = get(&P.left)) != 0) {
        __casi(&P.csleep, 0, 1);
        if (get(&P.left)) _futex(&P.left, FUTEX_WAIT, l, 0);
        __casi(&P.csleep, 1, 0);
    }
}

/* fn over rows, split between the threads; the parts it gets are
 * 0..tlm_nthreads()-1, in the order of their rows */
void tlm_par(void (*fn)(void *a, int k, long r0, long r1), void *a, long rows)
{
    struct job j;
    j.fn = fn; j.a = a; j.rows = rows;
    if (P.n < 2 || rows < 2) { if (rows > 0) fn(a, 0, 0, rows); return; }
    run(&j);
}

/* a child of fork has none of the workers: it works alone */
static void pool_child(void) { P.n = 0; }

/* the pool: once per process */
void tlm_threads(void)
{
    static int done;
    if (done) return;
    done = 1;
    char *e = getenv("TRILM_THREADS");
    long n = e ? atol(e) : sysconf(_SC_NPROCESSORS_ONLN);
    if (n > MAXT) n = MAXT;
    for (long k = 1; k < n; k++) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        if (pthread_create(&t, &a, worker, (void *)k)) { n = k; break; }
    }
    P.n = n > 1 ? (int)n : 0;
    if (P.n) pthread_atfork(0, 0, pool_child);
}

long tlm_nthreads(void) { return P.n ? P.n : 1; }

struct prod { const long *w; long nw, stride; const long *pl; int np; long *acc; };

static void dense_rows(void *a, int k, long r0, long r1)
{
    struct prod *p = a;
    (void)k;
    tlm_dense1(p->w + r0 * p->nw, r1 - r0, p->nw, p->pl, p->np, p->acc + r0);
}

void tlm_dense(const long *w, long rows, long nw, const long *pl, int np, long *acc)
{
    struct prod p;
    p.w = w; p.nw = nw; p.stride = 0; p.pl = pl; p.np = np; p.acc = acc;
    if (rows < MINROWS) dense_rows(&p, 0, 0, rows);
    else tlm_par(dense_rows, &p, rows);
}

static void head_rows(void *a, int k, long r0, long r1)
{
    struct prod *p = a;
    (void)k;
    tlm_head45(p->w + r0 * p->nw, r1 - r0, p->nw, p->pl, p->acc + r0, p->stride);
}

/* the head: 4 weight planes of rows x nw words each */
void tlm_head4(const long *w, long rows, long nw, const long *pl, long *acc)
{
    struct prod p;
    p.w = w; p.nw = nw; p.stride = rows * nw; p.pl = pl; p.np = 5; p.acc = acc;
    tlm_par(head_rows, &p, rows);
}
