#ifndef _PTY_H
#define _PTY_H
/* pseudo-terminals (docs/OS.md "Pseudo-terminals"): openpty finds a
 * free master /dev/ptyN and opens it and its slave /dev/pts/N */
#include <termios.h>
#include <sys/ioctl.h>
int openpty(int *master, int *slave, char *name, const struct termios *t, const struct winsize *ws);
int login_tty(int fd);
#endif
