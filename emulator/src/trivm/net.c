/* The shared NIC's DMA adapter for tryte memory. */
#include "vm.h"
#include "../slirp/nic.h"

static int tx(void *machine, uint64_t a, uint8_t *dst, int len)
{
    VM *vm = ((Mach *)machine)->hart[0];
    if (a >= (uint64_t)vm->memsz || (uint64_t)len > (uint64_t)vm->memsz - a) return 0;
    for (int i = 0; i < len; i++) {
        int b = vm->mem[a + i];
        if (b < 0 || b > 255) return 0;
        dst[i] = (uint8_t)b;
    }
    return 1;
}

static int rx(void *machine, uint64_t a, const uint8_t *src, int len)
{
    VM *vm = ((Mach *)machine)->hart[0];
    if (a >= (uint64_t)vm->memsz || (uint64_t)len > (uint64_t)vm->memsz - a) return 0;
    for (int i = 0; i < len; i++) vm->mem[a + i] = src[i];
    for (uint64_t w = a / 3; w <= (a + len - 1) / 3; w++)
        __atomic_store_n(&vm->dc[w], 0, __ATOMIC_RELAXED);
    return 1;
}

static void wake(void *machine) { hart_wake(((Mach *)machine)->hart[0]); }


int net_attach(Mach *m)
{
    m->net = nic_open(m, tx, rx, wake);
    return m->net != NULL;
}

void net_detach(Mach *m) { nic_close(m->net); m->net = NULL; }
int net_poll(VM *vm) { return nic_poll(vm->m->net); }
int64_t net_read(VM *vm, int64_t a) { return nic_read(vm->m->net, (int)-a); }
void net_write(VM *vm, int64_t a, int64_t v)
{
    nic_write(vm->m->net, (int)-a, v, vm->hartid != 0);
}
