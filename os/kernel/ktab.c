/* ktab.c - kernel tables that grow at run time.
 *
 * A table is a list of chunks, each a run of frames holding `per`
 * entries of one size. A new chunk is added when the table is full and
 * its limit allows more; a chunk is never moved or given back, so a
 * pointer to an entry stays valid for good (open files, in-core
 * inodes, pipes and sockets are referred to by pointer everywhere).
 * The chunk addresses are kept in one frame of their own: 729 chunks.
 * Entries come zeroed. Callers walk a table chunk by chunk:
 *
 *     for (long c = 0; c < t->n; c++)
 *         for (long k = 0; k < t->per; k++) { e = ktab_entry(t, c, k); ... }
 */
#include "kernel.h"

int ktab_grow(struct ktab *t)
{
    if (!t->dir) {
        t->dir = (long *)frames_alloc(1);
        if (!t->dir) return -ENOMEM;
        t->per = t->cframes * PAGE / t->esize;
    }
    if (t->n >= PAGE / WORD) return -ENOMEM;
    long c = (long)frames_alloc(t->cframes);
    if (!c) return -ENOMEM;
    t->dir[t->n++] = c;
    return 0;
}

long ktab_len(struct ktab *t) { return t->n * t->per; }

char *ktab_entry(struct ktab *t, long c, long k) { return (char *)t->dir[c] + k * t->esize; }

char *ktab_at(struct ktab *t, long i) { return ktab_entry(t, i / t->per, i % t->per); }

/* n frames from frames_alloc, given back */
void frames_release(void *addr, long n)
{
    for (long k = 0; k < n; k++) frame_unref(V2P(addr) / PAGE + k);
}
