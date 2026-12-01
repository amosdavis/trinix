#ifndef _SYS_SELECT_H
#define _SYS_SELECT_H
/* select() over poll() (libc unix2.c). A set is a tryte per
 * descriptor, FD_SETSIZE of them. */
#include <sys/types.h>
#include <time.h>
#define FD_SETSIZE 1024
typedef struct { char fds_bits[FD_SETSIZE]; } fd_set;
#define FD_ZERO(s) __fd_zero(s)
#define FD_SET(fd, s) ((s)->fds_bits[(fd)] = 1)
#define FD_CLR(fd, s) ((s)->fds_bits[(fd)] = 0)
#define FD_ISSET(fd, s) ((s)->fds_bits[(fd)] != 0)
void __fd_zero(fd_set *s);
int select(int n, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv);
#endif
