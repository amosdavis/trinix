/* sqlite3t.c - trinix build of the library: SQLite's bytes are bytes
 * (unsigned char 0..255, as zlib's in ports/gzip) and unsigned to int
 * wraps as on 32 bits (int32), on the ternary machine; the changes to
 * the amalgamation itself are under #ifdef __trivm__ (TRINIX.md) */
#ifdef __trivm__
#pragma trc byte_char
#pragma trc int32
#endif
#include "sqlite3.c"
