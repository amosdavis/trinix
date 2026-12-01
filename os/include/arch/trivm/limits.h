/* limits.h for trivm (docs/ARCH.md step C2): char = 9 trits, int =
 * long = 27 trits, balanced; unsigned int and long wrap at 2^32 */
#define CHAR_BIT 9
#define CHAR_MAX 9841
#define CHAR_MIN (-9841)
#define INT_MAX 3812798742493L
#define INT_MIN (-3812798742493L)
#define LONG_MAX INT_MAX
#define LONG_MIN INT_MIN
#define SCHAR_MAX 9841
#define SCHAR_MIN (-9841)
#define UCHAR_MAX 19682
#define SHRT_MAX 32767
#define SHRT_MIN (-32768)
#define USHRT_MAX 65535
#define UINT_MAX 4294967295U
#define ULONG_MAX 4294967295UL
#define LLONG_MAX 9223372036854775807LL
#define LLONG_MIN (-9223372036854775807LL - 1)
#define ULLONG_MAX 18446744073709551615ULL
#define SSIZE_MAX 3812798742493L
