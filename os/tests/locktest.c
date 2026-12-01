/* locktest - POSIX record locks (fcntl F_GETLK/F_SETLK/F_SETLKW,
 * docs/OS.md "Record locks") between processes, for the os suite.
 * Each step prints one line; waits are for events (a process seen
 * sleeping in /proc, a pipe), never for time. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/wait.h>

static char *path = "/tmp/locktest.dat";

static int lk(int fd, int cmd, int type, long start, long len)
{
    struct flock fl;
    fl.l_type = (short)type;
    fl.l_whence = SEEK_SET;
    fl.l_start = start;
    fl.l_len = len;
    fl.l_pid = 0;
    return fcntl(fd, cmd, &fl);
}

/* what F_GETLK says about a write lock on [start, start+len) */
static void getlk(int fd, long start, long len, char *what)
{
    struct flock fl;
    fl.l_type = F_WRLCK;
    fl.l_whence = SEEK_SET;
    fl.l_start = start;
    fl.l_len = len;
    fl.l_pid = 0;
    if (fcntl(fd, F_GETLK, &fl) < 0) { printf("%s: getlk error %d\n", what, errno); return; }
    if (fl.l_type == F_UNLCK) printf("%s: free\n", what);
    else printf("%s: %s %ld+%ld held by %s\n", what, fl.l_type == F_WRLCK ? "write" : "read",
                fl.l_start, fl.l_len, fl.l_pid == getppid() ? "parent" : "other");
}

/* wait until process pid sleeps (blocked in the kernel) */
static void wait_sleeping(int pid)
{
    char name[64], buf[512];
    snprintf(name, sizeof name, "/proc/%d/status", pid);
    for (;;) {
        int fd = open(name, O_RDONLY);
        if (fd < 0) return;
        long n = read(fd, buf, sizeof buf - 1);
        close(fd);
        if (n > 0) { buf[n] = 0; if (strstr(buf, "S (sleeping)")) return; }
        usleep(10000);                  /* look again soon: the state is the event */
    }
}

static int child(void (*fn)(void))
{
    int pid = fork();
    if (pid == 0) { fn(); fflush(stdout); _exit(0); }
    return pid;
}

static void reap(int pid) { int st; waitpid(pid, &st, 0); }

/* 1. a conflict: the child meets the parent's write lock */
static void c_conflict(void)
{
    int fd = open(path, O_RDWR);
    printf("setlk on a held range: %s\n", lk(fd, F_SETLK, F_WRLCK, 5, 10) < 0 && errno == EAGAIN ? "EAGAIN" : "granted");
    getlk(fd, 5, 10, "getlk 5+10");
    printf("read lock beside it: %s\n", lk(fd, F_SETLK, F_RDLCK, 20, 10) == 0 ? "granted" : "refused");
}

/* 2. F_SETLKW waits until the parent unlocks */
static void c_wait(void)
{
    int fd = open(path, O_RDWR);
    int r = lk(fd, F_SETLKW, F_WRLCK, 0, 10);
    printf("setlkw after the unlock: %s\n", r == 0 ? "granted" : "refused");
}

/* 3. split: the parent's read lock with a hole in it */
static void c_split(void)
{
    int fd = open(path, O_RDWR);
    getlk(fd, 40, 20, "getlk in the hole");
    getlk(fd, 0, 100, "getlk over it all");
    getlk(fd, 60, 0, "getlk to the end");
}

/* 4. release on close of any descriptor of the file */
static void c_free(void)
{
    int fd = open(path, O_RDWR);
    getlk(fd, 0, 0, "getlk whole file");
}

/* 5. a lock held at exit goes with the process */
static void c_hold_exit(void)
{
    int fd = open(path, O_RDWR);
    lk(fd, F_SETLK, F_WRLCK, 0, 0);
}

/* 6. deadlock: the child holds byte 1 and waits for byte 0 */
static int dpipe[2];
static void c_deadlock(void)
{
    int fd = open(path, O_RDWR);
    lk(fd, F_SETLK, F_WRLCK, 1, 1);
    write(dpipe[1], "x", 1);
    int r = lk(fd, F_SETLKW, F_WRLCK, 0, 1);
    printf("child setlkw byte 0: %s\n", r == 0 ? "granted" : errno == EDEADLK ? "EDEADLK" : "error");
}

int main(void)
{
    setvbuf(stdout, 0, _IONBF, 0);
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) { perror(path); return 1; }
    char data[100];
    memset(data, 'x', sizeof data);
    write(fd, data, sizeof data);

    printf("parent write lock 0+10: %s\n", lk(fd, F_SETLK, F_WRLCK, 0, 10) == 0 ? "granted" : "refused");
    reap(child(c_conflict));

    int pid = child(c_wait);
    wait_sleeping(pid);
    printf("child waits; parent unlocks\n");
    lk(fd, F_SETLK, F_UNLCK, 0, 10);
    reap(pid);

    lk(fd, F_SETLK, F_RDLCK, 0, 100);
    lk(fd, F_SETLK, F_UNLCK, 40, 20);
    reap(child(c_split));
    lk(fd, F_SETLK, F_UNLCK, 0, 0);

    int fd2 = open(path, O_RDONLY);
    lk(fd, F_SETLK, F_WRLCK, 0, 10);
    close(fd2);                                 /* another descriptor of the same file */
    reap(child(c_free));

    reap(child(c_hold_exit));
    printf("after the holder exited: %s\n", lk(fd, F_SETLK, F_WRLCK, 0, 0) == 0 ? "granted" : "refused");
    lk(fd, F_SETLK, F_UNLCK, 0, 0);

    pipe(dpipe);
    lk(fd, F_SETLK, F_WRLCK, 0, 1);
    pid = child(c_deadlock);
    char c;
    read(dpipe[0], &c, 1);
    wait_sleeping(pid);
    int r = lk(fd, F_SETLKW, F_WRLCK, 1, 1);
    printf("parent setlkw byte 1: %s\n", r == 0 ? "granted" : errno == EDEADLK ? "EDEADLK" : "error");
    lk(fd, F_SETLK, F_UNLCK, 0, 0);
    reap(pid);

    printf("bad type: %s\n", lk(fd, F_SETLK, 9, 0, 1) < 0 && errno == EINVAL ? "EINVAL" : "accepted");
    int ro = open(path, O_RDONLY);
    printf("write lock on a read-only descriptor: %s\n", lk(ro, F_SETLK, F_WRLCK, 0, 1) < 0 && errno == EBADF ? "EBADF" : "granted");
    unlink(path);
    printf("locktest done\n");
    return 0;
}
