#ifndef _POLL_H
#define _POLL_H
#define POLLIN 1
#define POLLPRI 2
#define POLLOUT 4
#define POLLERR 8
#define POLLHUP 16
#define POLLNVAL 32
typedef long nfds_t;
struct pollfd { long fd; long events, revents; };
int poll(struct pollfd *fds, nfds_t n, int timeout);
#endif
