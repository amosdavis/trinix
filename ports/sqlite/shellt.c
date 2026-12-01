/* shellt.c - trinix build of the sqlite3 shell (shell.c, as upstream
 * ships it), with the library's byte_char (sqlite3t.c) */
#ifdef __trivm__
#pragma trc byte_char
#pragma trc int32
#endif
#include "shell.c"
