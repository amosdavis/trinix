/* bio.c - block buffer cache. Write-through: bwrite() hits the disk at
 * once, so the file system is consistent whenever the kernel is idle. */
#include "kernel.h"

static struct buf bufs[NBUF];
static long lru_clock;

/* blocks by number: hash chains, so a hit costs a few probes rather
 * than a pass over every buffer; a miss looks for the least recently
 * used free buffer */
#define NHASH 61
static struct buf *hash[NHASH];

static long hslot(long blockno) { long h = blockno % NHASH; return h < 0 ? h + NHASH : h; }

static void unhash(struct buf *b)
{
    struct buf **pp = &hash[hslot(b->blockno)];
    while (*pp && *pp != b) pp = &(*pp)->hnext;
    if (*pp) *pp = b->hnext;
    b->hnext = 0;
}

long getword(char *p) { return *(long *)p; }
void putword(char *p, long v) { *(long *)p = v; }

static void disk(long op, struct buf *b)
{
    if (arch_disk_io(op, b->blockno, b->data) != 0) {
        kprintf("disk error on block %ld\n", b->blockno);
        panic("disk");
    }
}

struct buf *bread(long blockno)
{
    BKL_HELD("bread");
    for (struct buf *b = hash[hslot(blockno)]; b; b = b->hnext)
        if (b->blockno == blockno) {
            b->ref++;
            b->lru = ++lru_clock;
            return b;
        }
    struct buf *victim = 0;
    for (int i = 0; i < NBUF; i++) {
        struct buf *b = &bufs[i];
        if (b->ref == 0 && (!victim || !b->valid || (victim->valid && b->lru < victim->lru))) victim = b;
        if (victim && !victim->valid) break;
    }
    if (!victim) panic("out of buffers");
    if (victim->valid) unhash(victim);
    victim->blockno = blockno;
    victim->valid = 1;
    victim->ref = 1;
    victim->lru = ++lru_clock;
    victim->hnext = hash[hslot(blockno)];
    hash[hslot(blockno)] = victim;
    disk(DISK_READ, victim);
    return victim;
}

void bwrite(struct buf *b) { disk(DISK_WRITE, b); }

void brelse(struct buf *b)
{
    if (b->ref <= 0) panic("brelse");
    b->ref--;
}
