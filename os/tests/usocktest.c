/* usocktest - unix-domain sockets (AF_UNIX, docs/NET.md "Unix-domain
 * sockets") for the os suite: socketpair, names in the file system,
 * listen/connect/accept between processes, the wakeups of the restart
 * model, full buffers, datagrams, credentials, refusals, and no frames
 * lost. Each step prints one line; waits are for events, never time. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <signal.h>
#include <poll.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>

static char *P = "/tmp/us.sock", *Q = "/tmp/us.dg1", *R = "/tmp/us.dg2";

static char *en(int e)
{
    return e == EAGAIN ? "EAGAIN" : e == EPIPE ? "EPIPE" : e == ECONNREFUSED ? "ECONNREFUSED" :
           e == EADDRINUSE ? "EADDRINUSE" : e == ENOENT ? "ENOENT" : e == ENXIO ? "ENXIO" :
           e == EACCES ? "EACCES" : e == ENOTCONN ? "ENOTCONN" : e == EMSGSIZE ? "EMSGSIZE" :
           e == EISCONN ? "EISCONN" : e == ENOBUFS ? "ENOBUFS" : e == EPROTOTYPE ? "EPROTOTYPE" : "other";
}

static socklen_t addr(struct sockaddr_un *a, char *path)
{
    memset(a, 0, sizeof *a);
    a->sun_family = AF_UNIX;
    strcpy(a->sun_path, path);
    return (socklen_t)(sizeof(sa_family_t) + strlen(path) + 1);
}

static int sock_at(int type, char *path, int doconnect)
{
    struct sockaddr_un a;
    socklen_t n = addr(&a, path);
    int fd = socket(AF_UNIX, type, 0);
    if (fd < 0) return -1;
    if ((doconnect ? connect(fd, (struct sockaddr *)&a, n) : bind(fd, (struct sockaddr *)&a, n)) < 0) {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
    return fd;
}

static long free_pages(void)
{
    char b[32];
    int fd = open("/proc/sys/vm/free_pages", O_RDONLY);
    long n = fd < 0 ? -1 : read(fd, b, sizeof b - 1);
    if (fd >= 0) close(fd);
    if (n <= 0) return -1;
    b[n] = 0;
    return atol(b);
}

/* wait until pid sleeps (blocked in a call): the state is the event */
static void wait_asleep(int pid)
{
    char name[64], b[512];
    snprintf(name, sizeof name, "/proc/%d/status", pid);
    for (;;) {
        int fd = open(name, O_RDONLY);
        long n = fd < 0 ? 0 : read(fd, b, sizeof b - 1);
        if (fd >= 0) close(fd);
        if (n > 0) { b[n] = 0; if (strstr(b, "S (sleeping)")) return; }
        usleep(10000);
    }
}

/* one of everything, then all closed: a listener with clients queued
 * and data in their buffers, an accepted connection, pairs */
static void cycle(void)
{
    int sv[2];
    char b[16];
    unlink(P);
    int l = sock_at(SOCK_STREAM, P, 0);
    listen(l, 4);
    int c1 = sock_at(SOCK_STREAM, P, 1), c2 = sock_at(SOCK_STREAM, P, 1), c3 = sock_at(SOCK_STREAM, P, 1);
    write(c1, "x", 1);
    write(c3, "y", 1);
    int a = accept(l, 0, 0);
    write(a, "z", 1);
    close(l);
    close(c1); close(c2);
    read(c3, b, sizeof b);
    close(a); close(c3);
    unlink(P);
    socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
    write(sv[0], "abc", 3);
    close(sv[1]); close(sv[0]);
    socketpair(AF_UNIX, SOCK_DGRAM, 0, sv);
    write(sv[1], "abc", 3);
    close(sv[0]); close(sv[1]);
}

int main(int argc, char **argv)
{
    int sv[2], st;
    char buf[64];
    signal(SIGPIPE, SIG_IGN);
    /* across a reboot: "keep" binds /tmp/keep.sock and exits, "stale"
     * (after the boot) finds the node, a name no socket holds */
    if (argc > 1 && !strcmp(argv[1], "keep")) {
        unlink("/tmp/keep.sock");
        printf("keep: %s\n", sock_at(SOCK_STREAM, "/tmp/keep.sock", 0) < 0 ? en(errno) : "bound");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "stale")) {
        struct stat sb;
        printf("stale node: %s\n", stat("/tmp/keep.sock", &sb) == 0 && S_ISSOCK(sb.st_mode) ? "a socket" : "missing");
        printf("stale connect: %s\n", sock_at(SOCK_STREAM, "/tmp/keep.sock", 1) < 0 ? en(errno) : "connected");
        printf("stale unlink: %s\n", unlink("/tmp/keep.sock") == 0 ? "ok" : en(errno));
        return 0;
    }
    unlink(P); unlink(Q); unlink(R);

    /* 1. a socketpair carries text and, as a pipe, any char */
    if (socketpair(AF_UNIX, SOCK_STREAM, 0, sv) < 0) { printf("socketpair: %s\n", en(errno)); return 1; }
    char t[6];
    t[0] = 'h'; t[1] = 'i'; t[2] = 0; t[3] = (char)200; t[4] = (char)-5; t[5] = (char)'\n';
#ifdef __trivm__
    t[3] = (char)9000;                           /* a tryte that is no byte */
#endif
    write(sv[0], t, 6);
    long n = read(sv[1], buf, sizeof buf);
    printf("pair: %ld chars, %s\n", n, n == 6 && !memcmp(buf, t, 6) ? "same" : "different");
    write(sv[1], "back", 4);
    n = read(sv[0], buf, sizeof buf);
    printf("pair back: %.*s\n", (int)n, buf);

    /* 2. the end: end of file for the reader, EPIPE for the writer */
    close(sv[0]);
    printf("read after the peer closed: %ld\n", read(sv[1], buf, sizeof buf));
    printf("write after the peer closed: %s\n", write(sv[1], "x", 1) < 0 ? en(errno) : "written");
    close(sv[1]);

    /* 3. a name in the file system */
    int l = sock_at(SOCK_STREAM, P, 0);
    struct stat sb;
    printf("bind: %s, node %s\n", l < 0 ? en(errno) : "ok", stat(P, &sb) == 0 && S_ISSOCK(sb.st_mode) ? "is a socket" : "missing");
    printf("open of the node: %s\n", open(P, O_RDONLY) < 0 ? en(errno) : "opened");
    int l2 = sock_at(SOCK_STREAM, P, 0);
    printf("bind again: %s\n", l2 < 0 ? en(errno) : "ok");
    printf("connect before listen: %s\n", sock_at(SOCK_STREAM, P, 1) < 0 ? en(errno) : "connected");
    listen(l, 2);

    /* 4. connect wakes the listener asleep in accept; data wakes a reader */
    int pid = fork();
    if (pid == 0) {
        wait_asleep(getppid());                  /* the parent waits in accept */
        int c = sock_at(SOCK_STREAM, P, 1);
        if (c < 0) _exit(10);
        struct sockaddr_un pa;
        socklen_t pn = sizeof pa;
        getpeername(c, (struct sockaddr *)&pa, &pn);
        struct ucred cr;
        socklen_t cn = sizeof cr;
        getsockopt(c, SOL_SOCKET, SO_PEERCRED, &cr, &cn);
        wait_asleep(getppid());                  /* now in read */
        char m[80];
        sprintf(m, "from the client: peer %s, peer pid %s", pa.sun_path, cr.pid == getppid() ? "the server" : "wrong");
        write(c, m, strlen(m));
        char x[8];
        read(c, x, sizeof x);                    /* until the server closes */
        _exit(0);
    }
    int a = accept(l, 0, 0);
    struct ucred cr;
    socklen_t cn = sizeof cr;
    getsockopt(a, SOL_SOCKET, SO_PEERCRED, &cr, &cn);
    printf("accept: %s, peer pid %s, uid %ld\n", a < 0 ? en(errno) : "ok", cr.pid == pid ? "the client" : "wrong", (long)cr.uid);
    n = read(a, buf, sizeof buf - 1);
    printf("%.*s\n", (int)n, buf);
    struct sockaddr_un na;
    socklen_t nn = sizeof na;
    getsockname(a, (struct sockaddr *)&na, &nn);
    printf("accepted socket's name: %s\n", na.sun_path);
    close(a);
    waitpid(pid, &st, 0);
    printf("client exit %d\n", WEXITSTATUS(st));

    /* 5. a full buffer makes the writer wait until the reader drains it */
    socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
    long total = 200000;
    pid = fork();
    if (pid == 0) {
        close(sv[1]);
        char big[1000];
        memset(big, 'z', sizeof big);
        for (long done = 0; done < total; done += 1000) if (write(sv[0], big, 1000) != 1000) _exit(1);
        _exit(0);
    }
    close(sv[0]);
    wait_asleep(pid);                            /* the writer is blocked: the buffer is full */
    long got = 0;
    while ((n = read(sv[1], buf, sizeof buf)) > 0) got += n;
    waitpid(pid, &st, 0);
    printf("full buffer: %ld chars through, writer exit %d\n", got, WEXITSTATUS(st));
    close(sv[1]);

    /* 6. nonblocking accept, poll, and refusal when the backlog is full */
    fcntl(l, F_SETFL, O_NONBLOCK);
    printf("accept with none waiting: %s\n", accept(l, 0, 0) < 0 ? en(errno) : "accepted");
    int c1 = sock_at(SOCK_STREAM, P, 1), c2 = sock_at(SOCK_STREAM, P, 1);
    int c3 = sock_at(SOCK_STREAM, P, 1);
    printf("third connect over a backlog of 2: %s\n", c3 < 0 ? en(errno) : "connected");
    struct pollfd pf;
    pf.fd = l; pf.events = POLLIN; pf.revents = 0;
    poll(&pf, 1, 0);
    printf("poll on the listener: %s\n", pf.revents & POLLIN ? "readable" : "not readable");
    write(c1, "queued", 6);                      /* before any accept */
    close(l);                                    /* the queued ones see the end */
    printf("queued client after the listener closed: read %ld\n", read(c2, buf, sizeof buf));
    close(c1);
    close(c2);
    printf("connect after the server closed: %s\n", sock_at(SOCK_STREAM, P, 1) < 0 ? en(errno) : "connected");
    unlink(P);
    printf("connect after unlink: %s\n", sock_at(SOCK_STREAM, P, 1) < 0 ? en(errno) : "connected");

    /* 7. datagrams: boundaries kept, the sender's name given */
    int d1 = sock_at(SOCK_DGRAM, Q, 0), d2 = sock_at(SOCK_DGRAM, R, 0);
    struct sockaddr_un to, from;
    socklen_t tn = addr(&to, R), fn = sizeof from;
    sendto(d1, "one", 3, 0, (struct sockaddr *)&to, tn);
    sendto(d1, "second", 6, 0, (struct sockaddr *)&to, tn);
    n = recvfrom(d2, buf, sizeof buf, 0, (struct sockaddr *)&from, &fn);
    printf("datagram: %.*s from %s\n", (int)n, buf, from.sun_path);
    n = recv(d2, buf, sizeof buf, 0);
    printf("datagram: %.*s\n", (int)n, buf);
    printf("stream connect to a datagram name: %s\n", sock_at(SOCK_STREAM, R, 1) < 0 ? en(errno) : "connected");
    close(d1); close(d2);
    unlink(Q); unlink(R);
    socketpair(AF_UNIX, SOCK_DGRAM, 0, sv);
    write(sv[0], "a", 1); write(sv[0], "bc", 2);
    n = read(sv[1], buf, sizeof buf);
    printf("datagram pair: %ld then", n);
    n = read(sv[1], buf, sizeof buf);
    printf(" %ld\n", n);
    close(sv[0]); close(sv[1]);

    /* 8. permissions: a node without write permission refuses others */
    l = sock_at(SOCK_STREAM, P, 0);
    listen(l, 1);
    chmod(P, 0700);
    pid = fork();
    if (pid == 0) {
        setgid(1000);
        setuid(1000);
        _exit(sock_at(SOCK_STREAM, P, 1) < 0 && errno == EACCES ? 0 : 1);
    }
    waitpid(pid, &st, 0);
    printf("connect by another user to a 0700 node: %s\n", WEXITSTATUS(st) == 0 ? "EACCES" : "allowed");
    close(l);
    unlink(P);

    /* 9. nothing kept: after a warm-up (the tables grow once, for
     * good), cycles of every kind give all their frames back */
    cycle();
    long frames0 = free_pages();
    for (int k = 0; k < 3; k++) cycle();
    printf("frames %s\n", free_pages() == frames0 ? "all back" : "lost");
    printf("usocktest done\n");
    return 0;
}
