/* spin NAME N - CPU-bound loop printing progress (preemption test).
 * Each step burns 300 ms of this process's own CPU time (times()), not
 * of the clock: on a loaded host, or beside other processes, a step
 * takes longer but the steps of two spinners still interleave only if
 * the scheduler preempts them. */
#include <stdio.h>
#include <stdlib.h>
#include <sys/times.h>
int main(int argc, char **argv)
{
    char *name = argc > 1 ? argv[1] : "spin";
    int n = argc > 2 ? atoi(argv[2]) : 5;
    struct tms t;
    times(&t);
    long cpu = t.tms_utime;
    for (int i = 0; i < n; i++) {
        long x = 0;
        cpu += 30;                                 /* ticks of 10 ms */
        do {
            for (long k = 0; k < 1000; k++) x += k % 7;
            times(&t);
        } while (t.tms_utime < cpu);
        printf("%s %d\n", name, i);
    }
    return 0;
}
