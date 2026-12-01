#ifndef _SYS_SYSMACROS_H
#define _SYS_SYSMACROS_H
#define major(d) ((d) / 256)
#define minor(d) ((d) % 256)
#define makedev(a, b) ((a) * 256 + (b))
#endif
