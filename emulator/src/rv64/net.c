/* The shared NIC's DMA adapter for the RV64 machine's physical RAM. */
#include "rv64.h"
#include "../slirp/nic.h"

static int tx(void *machine, uint64_t a, uint8_t *dst, int len)
{
    uint8_t *p = rv_ram(((Machine *)machine)->hart[0], a, (uint64_t)len);
    if (!p) return 0;
    memcpy(dst, p, (size_t)len);
    return 1;
}

static int rx(void *machine, uint64_t a, const uint8_t *src, int len)
{
    uint8_t *p = rv_ram(((Machine *)machine)->hart[0], a, (uint64_t)len);
    if (!p) return 0;
    memcpy(p, src, (size_t)len);
    return 1;
}

/* the NIC's DMA goes to the machine's RAM; hart 0 takes its IRQ */
int rv_net_attach(Machine *m)
{
    m->net = nic_open(m, tx, rx, NULL);
    return m->net != NULL;
}
