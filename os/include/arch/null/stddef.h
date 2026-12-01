/* stddef.h for the null machine (tests/arch/clang.sh, docs/ARCH.md step
 * C2): the compiler's own types */
typedef __SIZE_TYPE__ size_t;
typedef __PTRDIFF_TYPE__ ptrdiff_t;
#define offsetof(type, m) __builtin_offsetof(type, m)
