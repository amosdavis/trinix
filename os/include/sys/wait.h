#ifndef _SYS_WAIT_H
#define _SYS_WAIT_H
/* POSIX status: exit code << 8, or the signal number (| 0200 when a
 * core was dumped). libc converts the kernel's form (os/lib/unix.c). */
int wait(int *status);
#define WNOHANG 1
#define WUNTRACED 2
int waitpid(int pid, int *status, int options);
#define WTERMSIG(s) ((s) % 128)
#define WIFEXITED(s) (WTERMSIG(s) == 0)
#define WEXITSTATUS(s) ((s) / 256 % 256)
#define WIFSIGNALED(s) (WTERMSIG(s) != 0 && WTERMSIG(s) != 127)
#define WCOREDUMP(s) ((s) / 128 % 2)
#define WIFSTOPPED(s) (WTERMSIG(s) == 127)
#define WSTOPSIG(s) WEXITSTATUS(s)
#define WIFCONTINUED(s) 0
#endif
