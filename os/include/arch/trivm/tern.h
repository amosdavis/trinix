/* tern.h for trivm (docs/ARCH.md step C3): one instruction each, the
 * builtins of docs/TOOLCHAIN.md */
#define t_sum(x) __tsum(x)
#define t_dot(a, b) __tdot(a, b)
#define t_mul(a, b) __tmul(a, b)
#define t_min(a, b) __tmin(a, b)
#define t_max(a, b) __tmax(a, b)
#define t_shl(x, n) __tshl(x, n)
#define t_ext(x, pos, len) __text(x, pos, len)
#define t_ins(x, v, pos, len) __tins(x, v, pos, len)
