/* fpswitch.c - floating point survives the scheduler and signals: two
 * processes run a long floating-point loop at the same time (the timer
 * switches between them in the middle of their arithmetic) while a
 * third keeps sending the parent signals whose handler computes with
 * floating point too. Each result must equal the same loop run alone,
 * bit for bit. Prints "fpswitch ok". */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <sys/wait.h>

static volatile double hsum;
static volatile int hits;

/* a loop whose every step depends on the last, so one wrong register
 * anywhere changes the end result */
static double work(double x, long n)
{
    double a = x, b = 1.0 / x, c = 0;
    for (long i = 0; i < n; i++) {
        a = a * 1.0000001 + b * 1e-7;
        b = b - a * 1e-9 + 0.5e-9;
        c = c + a / (b + 3.0) - (double)(i % 7) * 1e-12;
        if (c > 1e6) c = c / 3;
    }
    return a + b * 2 + c * 3;
}

static void onsig(int sig)
{
    double h = sig;
    for (int i = 0; i < 200; i++) h = h * 1.25 - h / 3 + 0.5;
    hsum = hsum + h;
    hits++;
}

static int same(double x, double y) { return memcmp(&x, &y, sizeof x) == 0; }

int main(void)
{
    long n = 300000;
    double want1 = work(1.5, n), want2 = work(2.75, n), got;
    int p[2], bad = 0;
    if (pipe(p) < 0) { printf("fpswitch: pipe\n"); return 1; }
    for (int k = 0; k < 2; k++) {
        if (fork() == 0) {
            double r = work(k ? 2.75 : 1.5, n);
            write(p[1], &r, sizeof r);
            _exit(0);
        }
    }
    signal(SIGUSR1, onsig);
    int parent = getpid(), killer = fork();
    if (killer == 0) {
        for (int i = 0; i < 40; i++) { kill(parent, SIGUSR1); msleep(5); }
        _exit(0);
    }
    got = work(1.5, n);                          /* the parent, interrupted */
    if (!same(got, want1)) { printf("FAIL parent under signals: %.17g, want %.17g\n", got, want1); bad++; }
    for (int k = 0; k < 2; k++) {
        double r;
        if (read(p[0], &r, sizeof r) != sizeof r) { printf("FAIL read\n"); bad++; continue; }
        if (!same(r, want1) && !same(r, want2)) { printf("FAIL child result %.17g\n", r); bad++; }
    }
    for (int k = 0; k < 3; k++) wait(0);
    printf("signals handled: %s\n", hits > 0 ? "yes" : "no");
    printf(bad ? "fpswitch FAILED\n" : "fpswitch ok\n");
    return bad != 0;
}
