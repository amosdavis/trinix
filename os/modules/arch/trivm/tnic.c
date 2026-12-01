/* The loadable driver for the ternary machine. */
#include "kernel.h"
#include "net.h"

#define NIC(k) (*(volatile long *)(-(k)))
#define NIC_DMA(p) V2P(p)
#include "../../tnic.h"

long mod_init(void)
{
    long r = tnic_init();
    if (r == -ENODEV) kprintf("tnic: no NIC (start trivm with -n)\n");
    return r;
}

long mod_exit(void)
{
    NIC(NET_RXCTL) = 0;                         /* disarm: rxbuf goes away */
    irq_register(IRQ_NET, 0);
    netdev_unregister(&dev);
    return 0;
}
