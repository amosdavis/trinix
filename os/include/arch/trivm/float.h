/* float.h for trivm (docs/ARCH.md step C2): its floating point is
 * ternary (docs/ISA.md), FLT_RADIX is 3. float: 21-trit mantissa, about 10 decimal digits; double (and long
 * double): 45 trits, about 21.5 digits. */
#define FLT_RADIX       3
#define FLT_ROUNDS      1
#define FLT_EVAL_METHOD 0
#define FLT_MANT_DIG    21
#define DBL_MANT_DIG    45
#define LDBL_MANT_DIG   45
#define FLT_DIG         9
#define DBL_DIG         20
#define LDBL_DIG        20
#define DECIMAL_DIG     23
#define FLT_DECIMAL_DIG 11
#define DBL_DECIMAL_DIG 23
#define FLT_MIN_EXP     (-363)
#define DBL_MIN_EXP     (-9840)
#define LDBL_MIN_EXP    (-9840)
#define FLT_MAX_EXP     364
#define DBL_MAX_EXP     9841
#define LDBL_MAX_EXP    9841
#define FLT_MIN_10_EXP  (-173)
#define DBL_MIN_10_EXP  (-4695)
#define LDBL_MIN_10_EXP (-4695)
#define FLT_MAX_10_EXP  173
#define DBL_MAX_10_EXP  4695
#define LDBL_MAX_10_EXP 4695
#define FLT_MAX     2.350210283672253117857416215431711832098e173f
#define DBL_MAX     1.120050748300455589790302369935438986304e4695
#define LDBL_MAX    DBL_MAX
#define FLT_MIN     1.063734601897704499589940350943258765561e-174f
#define DBL_MIN     2.232041721139380541925407693389521753189e-4696
#define LDBL_MIN    DBL_MIN
#define FLT_EPSILON 2.867971990792441313322257231240836906566e-10f
#define DBL_EPSILON 1.015464609872834454479266469210771634615e-21
#define LDBL_EPSILON DBL_EPSILON
