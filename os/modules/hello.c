/* hello - the smallest kernel module: it greets on load and on unload,
 * and calls back into the kernel (kprintf, frames_free) by name */
#include "kernel.h"

long mod_init(void)
{
    kprintf("hello: loaded; %ld frames free\n", frames_free());
    return 0;
}

long mod_exit(void)
{
    kprintf("hello: goodbye\n");
    return 0;
}
