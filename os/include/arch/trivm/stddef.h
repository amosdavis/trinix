/* stddef.h for trivm (docs/ARCH.md step C2): size_t is signed */
typedef long size_t;
typedef long ptrdiff_t;
#define offsetof(type, m) ((long)&((type *)0)->m)
