/* LibTomCrypt, modular cryptographic library -- Tom St Denis
 *
 * LibTomCrypt is a library that provides various cryptographic
 * algorithms in a highly modular and flexible manner.
 *
 * The library is free for all purposes without any express
 * guarantee it works.
 */
#include "tomcrypt.h"
#ifndef __trinix__
#include "dbhelpers.h"
#endif

/**
   @file zeromem.c
   Zero a block of memory, Tom St Denis
*/

/**
   Zero a block of memory
   @param out    The destination of the area to zero
   @param outlen The length of the area to zero (octets)
*/
void zeromem(volatile void *out, size_t outlen)
{
#ifdef __trinix__
   /* dropbear's m_burn (dbhelpers.c) without dropbear: memset through a
    * volatile pointer */
   volatile void *p = out;
   XMEMSET((void*)p, 0, outlen);
#else
   m_burn((void*)out, outlen);
#endif
}

/* ref:         $Format:%D$ */
/* git commit:  $Format:%H$ */
/* commit time: $Format:%ai$ */
