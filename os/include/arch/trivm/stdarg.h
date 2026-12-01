/* stdarg.h for trivm (docs/ARCH.md step C2): arguments are pushed
 * right to left, one word each (64-bit values take two), so the next
 * argument always sits right above the previous one. */
typedef char *va_list;
#define __va_size(t) ((sizeof(t) + 2) / 3 * 3)
#define va_start(ap, last) ((ap) = (char *)&(last) + __va_size(last))
#define va_arg(ap, type) (*(type *)(((ap) += __va_size(type)) - __va_size(type)))
#define va_end(ap) ((ap) = 0)
#define va_copy(d, s) ((d) = (s))
