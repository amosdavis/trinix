/* osdef.h - the declarations screen expects from the system. Upstream
 * generates this with osdef.sh and a C preprocessor; trinix's copy is
 * written by hand and takes them from libc's headers: termcap,
 * crypt (in <pwd.h> on trinix), openpty; index, rindex and bcmp come
 * with <string.h>. An implicit declaration would make a pointer an int,
 * which loses its upper half on a 64-bit machine. */
#include <termcap.h>
#include <pwd.h>
#include <pty.h>
