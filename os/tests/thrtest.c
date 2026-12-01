/* thrtest - threads: the cases of the threads suite (tests/threads/run.sh).
 *
 *   thrtest create N | mutex | cond | barrier | futex | errno | malloc |
 *           exit | spin | fork | shrink | exec | guard | stdio | misc | all [N]
 *
 * Each case prints "<case> ok ..." when it holds; exit, spin, shrink,
 * exec and guard end the process in their own way (see the suite). */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/wait.h>

#define NT 4

static void die(char *what)
{
    printf("%s FAILED\n", what);
    exit(1);
}

static void *twice(void *a) { return (void *)((long)a * 2); }

/* many threads, created and joined in batches */
static void t_create(long n)
{
    pthread_t t[NT];
    long sum = 0;
    for (long i = 0; i < n; i += NT) {
        for (int k = 0; k < NT; k++)
            if (pthread_create(&t[k], 0, twice, (void *)(i + k))) die("create");
        for (int k = 0; k < NT; k++) {
            void *r;
            if (pthread_join(t[k], &r)) die("join");
            sum += (long)r;
        }
    }
    long m = n / NT * NT;
    if (sum != m * (m - 1)) die("create");
    printf("create ok %ld\n", m);
}

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static long counter;

static void *count(void *a)
{
    for (int i = 0; i < 20000; i++) {
        pthread_mutex_lock(&mu);
        counter++;
        pthread_mutex_unlock(&mu);
    }
    return a;
}

static void t_mutex(void)
{
    pthread_t t[NT];
    counter = 0;
    for (int k = 0; k < NT; k++) pthread_create(&t[k], 0, count, 0);
    for (int k = 0; k < NT; k++) pthread_join(t[k], 0);
    if (counter != NT * 20000) die("mutex");
    printf("mutex ok %ld\n", counter);
}

/* producers and consumers over a small queue */
#define QN 8
static pthread_cond_t notfull = PTHREAD_COND_INITIALIZER, notempty = PTHREAD_COND_INITIALIZER;
static long q[QN], qh, qt, consumed;

static void *producer(void *a)
{
    for (long i = 1; i <= 500; i++) {
        pthread_mutex_lock(&mu);
        while (qt - qh == QN) pthread_cond_wait(&notfull, &mu);
        q[qt++ % QN] = i;
        pthread_cond_signal(&notempty);
        pthread_mutex_unlock(&mu);
    }
    return a;
}

static void *consumer(void *a)
{
    long got = 0;
    for (int i = 0; i < 500; i++) {
        pthread_mutex_lock(&mu);
        while (qt == qh) pthread_cond_wait(&notempty, &mu);
        got += q[qh++ % QN];
        pthread_cond_signal(&notfull);
        pthread_mutex_unlock(&mu);
    }
    return (void *)got;
}

static void t_cond(void)
{
    pthread_t p[2], c[2];
    long sum = 0;
    qh = qt = 0;
    for (int k = 0; k < 2; k++) { pthread_create(&p[k], 0, producer, 0); pthread_create(&c[k], 0, consumer, 0); }
    for (int k = 0; k < 2; k++) {
        void *r;
        pthread_join(p[k], 0);
        pthread_join(c[k], &r);
        sum += (long)r;
    }
    if (sum != 2 * 500 * 501 / 2) die("cond");
    /* a timed wait that times out */
    struct timespec ts;
    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_nsec += 50000000;
    if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }
    pthread_mutex_lock(&mu);
    int r = pthread_cond_timedwait(&notempty, &mu, &ts);
    pthread_mutex_unlock(&mu);
    if (r != ETIMEDOUT) die("cond timedwait");
    printf("cond ok %ld\n", sum);
}

static pthread_barrier_t bar;
static long slot[NT];

static void *rounds(void *a)
{
    long me = (long)a, bad = 0;
    for (long r = 1; r <= 50; r++) {
        slot[me] = r * 10 + me;
        pthread_barrier_wait(&bar);
        for (int k = 0; k < NT; k++) if (slot[k] != r * 10 + k) bad++;
        pthread_barrier_wait(&bar);
    }
    return (void *)bad;
}

static void t_barrier(void)
{
    pthread_t t[NT];
    long bad = 0;
    pthread_barrier_init(&bar, 0, NT);
    for (long k = 0; k < NT; k++) pthread_create(&t[k], 0, rounds, (void *)k);
    for (int k = 0; k < NT; k++) { void *r; pthread_join(t[k], &r); bad += (long)r; }
    if (bad) die("barrier");
    printf("barrier ok 50 rounds\n");
}

static int fword;

static void *fwaiter(void *a)
{
    while (__casi(&fword, 0, 0) == 0) _futex(&fword, FUTEX_WAIT, 0, 0);
    return a;
}

static void t_futex(void)
{
    pthread_t t;
    __casi(&fword, 1, 0);       /* from the round before */
    if (_futex(&fword, FUTEX_WAIT, 5, 0) != -EAGAIN) die("futex EAGAIN");
    if (_futex(&fword, FUTEX_WAIT, 0, 30) != -ETIMEDOUT) die("futex timeout");
    pthread_create(&t, 0, fwaiter, 0);
    msleep(50);                        /* let it sleep (a test of the wake, not needed for it) */
    __casi(&fword, 0, 1);
    long woke = _futex(&fword, FUTEX_WAKE, 10, 0);
    pthread_join(t, 0);
    if (woke < 0 || woke > 1) die("futex wake");
    printf("futex ok\n");
}

/* every thread fails its own way and must see its own errno */
static void *errs(void *a)
{
    long me = (long)a, bad = 0;
    for (int i = 0; i < 300; i++) {
        if (me == 0) { close(-1); if (errno != EBADF) bad++; }
        if (me == 1) { open("/nonexistent/x", O_RDONLY); if (errno != ENOENT) bad++; }
        if (me == 2) { kill(999999, 0); if (errno != ESRCH) bad++; }
        if (me == 3) { chdir("/etc/passwd"); if (errno != ENOTDIR) bad++; }
    }
    return (void *)bad;
}

static void t_errno(void)
{
    pthread_t t[NT];
    long bad = 0;
    errno = 0;
    for (long k = 0; k < NT; k++) pthread_create(&t[k], 0, errs, (void *)k);
    for (int k = 0; k < NT; k++) { void *r; pthread_join(t[k], &r); bad += (long)r; }
    if (bad || errno != 0) die("errno");
    printf("errno ok\n");
}

static void *mstress(void *a)
{
    long seed = (long)a + 1, bad = 0;
    char *p[32];
    memset(p, 0, sizeof p);
    for (int i = 0; i < 3000; i++) {
        seed = seed * 1103515245 % 2147483647 + 12345;
        int k = (int)(seed % 32 + 32) % 32;
        if (p[k]) {
            long n = (unsigned char)p[k][0] + 1;
            for (long j = 1; j < n; j++) if (p[k][j] != (char)(k + j)) bad++;
            free(p[k]);
            p[k] = 0;
        } else {
            long n = (seed / 32 % 200 + 200) % 200 + 2;
            p[k] = malloc(n);
            p[k][0] = (char)(n - 1);
            for (long j = 1; j < n; j++) p[k][j] = (char)(k + j);
        }
    }
    for (int k = 0; k < 32; k++) free(p[k]);
    return (void *)bad;
}

static void t_malloc(void)
{
    pthread_t t[NT];
    long bad = 0;
    for (long k = 0; k < NT; k++) pthread_create(&t[k], 0, mstress, (void *)k);
    for (int k = 0; k < NT; k++) { void *r; pthread_join(t[k], &r); bad += (long)r; }
    if (bad) die("malloc");
    printf("malloc ok\n");
}

static void *spinner(void *a) { for (;;) ; return a; }

static void *exiter(void *a) { msleep(20); exit(7); return a; }

/* exit() in a thread ends the process, spinning threads included */
static void t_exit(void)
{
    pthread_t t[3];
    pthread_create(&t[0], 0, spinner, 0);
    pthread_create(&t[1], 0, spinner, 0);
    pthread_create(&t[2], 0, exiter, 0);
    pthread_join(t[0], 0);             /* never returns */
    die("exit");
}

static void t_spin(void)
{
    pthread_t t[NT];
    for (int k = 0; k < NT; k++) pthread_create(&t[k], 0, spinner, 0);
    printf("spinning\n");
    fflush(stdout);
    pthread_join(t[0], 0);
}

static void *forker(void *a)
{
    int pid = fork();
    if (pid == 0) {
        char *m = malloc(1000);         /* malloc and stdio work in the child */
        strcpy(m, "fork child ok");
        printf("%s\n", m);
        exit(5);
    }
    int st = 0;
    if (pid < 0 || waitpid(pid, &st, 0) != pid || WEXITSTATUS(st) != 5) return (void *)1;
    return a;
}

static void *busy(void *a)
{
    for (int i = 0; i < 200; i++) free(malloc(100));
    return a;
}

static void t_fork(void)
{
    pthread_t t[3];
    void *r;
    pthread_create(&t[0], 0, busy, 0);
    pthread_create(&t[1], 0, forker, 0);
    pthread_create(&t[2], 0, busy, 0);
    pthread_join(t[0], 0);
    pthread_join(t[1], &r);
    pthread_join(t[2], 0);
    if (r) die("fork");
    printf("fork ok\n");
}

/* sbrk shrinks while another thread reads the pages: its next read
 * must fault (TLB shootdown), not see the old frame. The thread is
 * made first, so the region is at the top of the heap. */
static long *region;
static int phase;

static void *reader(void *a)
{
    long s = 0;
    while (__casi(&phase, 0, 0) != 1) ;
    __casi(&phase, 1, 2);
    while (__casi(&phase, 0, 0) == 2) s += region[0];   /* keeps the TLB warm */
    s += region[0];                     /* the page is gone now */
    printf("shrink FAILED: read %ld after sbrk shrank\n", region[0]);
    exit(1);
    return (void *)s;
}

static void t_shrink(void)
{
    pthread_t t;
    long n = 3 * sysconf(_SC_PAGESIZE);    /* three pages: their mappings go */
    pthread_create(&t, 0, reader, 0);
    region = sbrk(n);
    region[0] = 42;
    __casi(&phase, 0, 1);
    while (__casi(&phase, 0, 0) != 2) ;
    msleep(20);
    sbrk(-n);
    __casi(&phase, 2, 3);
    pthread_join(t, 0);
}

static void *execer(void *a)
{
    msleep(20);
    execl("/bin/echo", "echo", "exec ok", (char *)0);
    printf("exec FAILED\n");
    return a;
}

static void t_exec(void)
{
    pthread_t t[3];
    pthread_create(&t[0], 0, spinner, 0);
    pthread_create(&t[1], 0, spinner, 0);
    pthread_create(&t[2], 0, execer, 0);
    pthread_join(t[0], 0);
}

static long deep(long n) { char b[1000]; b[n % 1000] = (char)n; return n ? deep(n - 1) + b[n % 1000] : 0; }

static void *overflow(void *a) { printf("guard: %ld\n", deep(1000000)); return a; }

/* a thread overflowing its stack hits the guard page */
static void t_guard(void)
{
    pthread_t t;
    pthread_create(&t, 0, overflow, 0);
    pthread_join(t, 0);
}

/* detached threads reuse their stacks; once runs once; key destructors;
 * a recursive mutex; pthread_atfork */
static int det_done, once_runs, dtor_runs, atf_child;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_key_t key;

static void once_fn(void) { msleep(10); __casi(&once_runs, once_runs, once_runs + 1); }
static void dtor(void *v) { if ((long)v == 42) for (;;) { long o = __casi(&dtor_runs, 0, 0); if (__casi(&dtor_runs, o, o + 1) == o) break; } }

static void *detached(void *a)
{
    for (;;) { long o = __casi(&det_done, 0, 0); if (__casi(&det_done, o, o + 1) == o) break; }
    return a;
}

static void *oncer(void *a)
{
    pthread_once(&once, once_fn);
    pthread_setspecific(key, (void *)42);
    return a;
}

static void atf_c(void) { atf_child = 1; }

static void t_misc(void)
{
    pthread_t t[NT];
    pthread_attr_t at;
    pthread_attr_init(&at);
    pthread_attr_setdetachstate(&at, PTHREAD_CREATE_DETACHED);
    det_done = 0;
    long before = (long)sbrk(0);
    for (int i = 0; i < 200; i++) {
        while (pthread_create(&t[0], &at, detached, 0) != 0) msleep(1);
        if (i % 8 == 7) while (__casi(&det_done, 0, 0) < i + 1) msleep(1);
    }
    while (__casi(&det_done, 0, 0) < 200) msleep(1);
    long grew = ((long)sbrk(0) - before) / __TSTACK;      /* stack regions taken */
    if (grew > 16) die("detach (stacks not reused)");
    pthread_key_create(&key, dtor);
    for (int k = 0; k < NT; k++) pthread_create(&t[k], 0, oncer, 0);
    for (int k = 0; k < NT; k++) pthread_join(t[k], 0);
    if (__casi(&once_runs, 0, 0) != 1) die("once");
    if (__casi(&dtor_runs, 0, 0) != NT) die("key destructor");
    pthread_key_delete(key);
    pthread_mutex_t m;
    pthread_mutexattr_t ma;
    pthread_mutexattr_init(&ma);
    pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&m, &ma);
    pthread_mutex_lock(&m);
    pthread_mutex_lock(&m);
    if (pthread_mutex_unlock(&m) || pthread_mutex_unlock(&m) || pthread_mutex_trylock(&m)) die("recursive mutex");
    pthread_mutex_unlock(&m);
    pthread_atfork(0, 0, atf_c);
    int pid = fork(), st = 0;
    if (pid == 0) exit(atf_child ? 3 : 4);
    if (waitpid(pid, &st, 0) != pid || WEXITSTATUS(st) != 3 || atf_child) die("atfork");
    printf("misc ok\n");
}

static void *lines(void *a)
{
    for (int i = 0; i < 100; i++) printf("line %ld %d of thread %ld\n", (long)a, i, (long)a);
    return a;
}

/* printf from four threads: no line is torn */
static void t_stdio(void)
{
    pthread_t t[NT];
    for (long k = 0; k < NT; k++) pthread_create(&t[k], 0, lines, (void *)k);
    for (int k = 0; k < NT; k++) pthread_join(t[k], 0);
    printf("stdio done\n");
}

int main(int argc, char **argv)
{
    char *c = argc > 1 ? argv[1] : "all";
    long n = argc > 2 ? atol(argv[2]) : 1;
    if (!strcmp(c, "create")) t_create(argc > 2 ? n : 200);
    else if (!strcmp(c, "mutex")) t_mutex();
    else if (!strcmp(c, "cond")) t_cond();
    else if (!strcmp(c, "barrier")) t_barrier();
    else if (!strcmp(c, "futex")) t_futex();
    else if (!strcmp(c, "errno")) t_errno();
    else if (!strcmp(c, "malloc")) t_malloc();
    else if (!strcmp(c, "exit")) t_exit();
    else if (!strcmp(c, "spin")) t_spin();
    else if (!strcmp(c, "fork")) t_fork();
    else if (!strcmp(c, "shrink")) t_shrink();
    else if (!strcmp(c, "exec")) t_exec();
    else if (!strcmp(c, "guard")) t_guard();
    else if (!strcmp(c, "stdio")) t_stdio();
    else if (!strcmp(c, "misc")) t_misc();
    else if (!strcmp(c, "all"))       /* the cases that return, n times: a stress loop */
        for (long i = 0; i < n; i++) {
            t_create(40); t_mutex(); t_cond(); t_barrier(); t_futex(); t_errno(); t_malloc(); t_fork();
        }
    else { fprintf(stderr, "thrtest: unknown case %s\n", c); return 2; }
    printf("nharts %ld\n", sysconf(_SC_NPROCESSORS_ONLN));
    return 0;
}
