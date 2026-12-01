/* sigtest - handlers, restart of blocking calls, SIGALRM, SIGCHLD,
 * SIGPIPE default, kill(0), ignore */
#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>

static volatile int got_usr1, got_alarm, got_chld;
static void on_usr1(int s) { got_usr1 += s; }
static void on_alarm(int s) { got_alarm = 1; }
static void on_chld(int s) { got_chld++; }

int main(void)
{
    signal(SIGUSR1, on_usr1);
    raise(SIGUSR1);
    printf("usr1 handled: %d\n", got_usr1);

    signal(SIGALRM, on_alarm);
    alarm(1);
    pause();
    printf("alarm: %d\n", got_alarm);

    signal(SIGCHLD, on_chld);
    int pid = fork();
    if (pid == 0) _exit(5);
    int st;
    wait(&st);
    printf("child status %d, sigchld %d\n", WIFSIGNALED(st) ? -WTERMSIG(st) : WEXITSTATUS(st), got_chld);

    /* a pipe read blocked in the kernel survives a handled signal */
    int fds[2];
    pipe(fds);
    pid = fork();
    if (pid == 0) {
        close(fds[0]);
        msleep(300);
        kill(getppid(), SIGUSR1);
        msleep(300);
        write(fds[1], "x", 1);
        _exit(0);
    }
    close(fds[1]);
    char c = 0;
    got_usr1 = 0;
    long n = read(fds[0], &c, 1);
    printf("read after signal: n=%ld c=%c usr1=%d\n", n, c, got_usr1);
    wait(&st);

    /* SIGPIPE: default action kills the writer */
    pipe(fds);
    pid = fork();
    if (pid == 0) {
        close(fds[0]);
        msleep(300);                  /* let the parent close the read end */
        write(fds[1], "y", 1);
        _exit(0);
    }
    close(fds[0]);
    close(fds[1]);
    wait(&st);
    printf("writer to closed pipe: status %d\n", WIFSIGNALED(st) ? -WTERMSIG(st) : WEXITSTATUS(st));

    /* ignored SIGINT does not kill */
    signal(SIGINT, SIG_IGN);
    raise(SIGINT);
    printf("ignored sigint ok\n");
    signal(SIGTERM, SIG_DFL);
    pid = fork();
    if (pid == 0) { for (;;) msleep(100); }
    msleep(100);
    kill(pid, SIGTERM);
    wait(&st);
    printf("terminated child status %d\n", WIFSIGNALED(st) ? -WTERMSIG(st) : WEXITSTATUS(st));
    return 0;
}
