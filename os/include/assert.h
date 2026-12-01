/* assert.h - C11 7.2: with NDEBUG defined where it is included, assert
 * does nothing (and, as the standard asks, each inclusion decides
 * again, so there is no include guard around the macro) */
#ifndef _ASSERT_H
#define _ASSERT_H
void __assert_fail(char *expr, char *file, int line);
#endif
#undef assert
#ifdef NDEBUG
#define assert(e) ((void)0)
#else
#define assert(e) ((e) ? (void)0 : __assert_fail(#e, __FILE__, __LINE__))
#endif
