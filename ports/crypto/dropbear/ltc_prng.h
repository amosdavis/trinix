#ifndef DROPBEAR_LTC_PRNG_H_DROPBEAR
#define DROPBEAR_LTC_PRNG_H_DROPBEAR

#ifdef __trinix__
#include "options.h"
#include "tomcrypt.h"
#else
#include "includes.h"
#endif

#if DROPBEAR_LTC_PRNG

extern const struct ltc_prng_descriptor dropbear_prng_desc;

#endif /* DROPBEAR_LTC_PRNG */

#endif /* DROPBEAR_LTC_PRNG_H_DROPBEAR */
