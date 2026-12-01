/* ttyinfo - what a terminal looks like from inside: its name and size,
 * the session and the foreground group. `ttyinfo -w` waits for SIGWINCH
 * (a resize) and prints the new size; `ttyinfo -p` tests a pty pair
 * locally (openpty, echo, ^C, UTF-8 on the master, hangup). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pty.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/wait.h>
#include <sys/select.h>

static volatile int winch;
static void on_winch(int s) { winch = s; }
static void on_any(int s)
{
    char m[32];
    int fd = open("/tmp/ttyinfo.sig", O_WRONLY | O_CREAT | O_APPEND, 0644);
    snprintf(m, sizeof m, "signal %d\n", s);
    write(fd, m, strlen(m));
    close(fd);
}

static void show(void)
{
    struct winsize ws;
    char *name = ttyname(0);
    if (ioctl(0, TIOCGWINSZ, &ws) < 0) ws.ws_row = ws.ws_col = -1;
    printf("ttyinfo: tty=%s rows=%ld cols=%ld sid=%s pgid=%d fg=%d\n", name ? name : "none",
           (long)ws.ws_row, (long)ws.ws_col, getsid(0) == getpid() ? "self" : "other",
           getpgid(0) == getpid(), tcgetpgrp(0) == getpgid(0));
    struct termios t;
    if (getenv("TTYINFO_MODES") && tcgetattr(0, &t) == 0) {
        printf("ttyinfo: iflag %ld oflag %ld cflag %ld lflag %ld cc", (long)t.c_iflag, (long)t.c_oflag,
               (long)t.c_cflag, (long)t.c_lflag);
        for (int i = 0; i < NCCS; i++) printf(" %d", (int)t.c_cc[i]);
        printf("\n");
    }
}

/* read from the master until want shows up (or a second passes) */
static int expect(int m, char *want, char *got, int n)
{
    int k = 0;
    for (int tries = 0; tries < 100 && k < n - 1; tries++) {
        long r = read(m, got + k, n - 1 - k);
        if (r > 0) k += r;
        got[k] = 0;
        if (strstr(got, want)) return 1;
        if (r <= 0) usleep(10000);
    }
    return 0;
}

static int pairtest(void)
{
    int m, s, fail = 0;
    char name[64], buf[256];
    if (openpty(&m, &s, name, 0, 0) < 0) { perror("openpty"); return 1; }
    fcntl(m, F_SETFL, fcntl(m, F_GETFL) | O_NONBLOCK);
    printf("pair: %s\n", name);
    /* canonical mode: the line comes back as echo with CR LF, and the
     * slave reads it once the newline is there */
    write(m, "ab\x7f" "c\n", 5);
    if (!expect(m, "ab\b \bc\r\n", buf, sizeof buf)) { printf("FAIL echo [%s]\n", buf); fail = 1; }
    long r = read(s, buf, sizeof buf);
    if (r != 3 || memcmp(buf, "ac\n", 3)) { printf("FAIL slave read %ld\n", r); fail = 1; }
    /* The master takes bytes. The slave uses the machine's text model. */
    char input[] = "\xc3\xa9\xd1\x80\n";
    write(m, input, sizeof input - 1);
    r = read(s, buf, sizeof buf);
#ifdef __trivm__
    char expected[] = { 0xe9, 0x440, '\n' };
    char ch[] = { 0x416, '\n', 0 };                    /* CYRILLIC CAPITAL ZHE */
    if (r != sizeof expected || memcmp(buf, expected, sizeof expected)) {
#else
    char ch[] = "\xd0\x96\n";
    if (r != sizeof input - 1 || memcmp(buf, input, sizeof input - 1)) {
#endif
        printf("FAIL utf-8 in: %ld\n", r);
        fail = 1;
    }
    expect(m, "\n", buf, sizeof buf);                /* its echo */
    write(s, ch, sizeof ch - 1);
    if (!expect(m, "\xd0\x96\r\n", buf, sizeof buf)) { printf("FAIL utf-8 out [%s]\n", buf); fail = 1; }
    /* ^C goes to the foreground group of the slave's session */
    int ready[2];
    if (pipe(ready) < 0) { perror("pipe"); return 1; }
    int pid = fork();
    if (pid < 0) { perror("fork"); return 1; }
    if (pid == 0) {
        close(m);
        close(ready[0]);
        if (login_tty(s) < 0) _exit(2);
        signal(SIGINT, SIG_DFL);
        write(ready[1], "r", 1);
        close(ready[1]);
        pause();
        _exit(0);
    }
    close(ready[1]);
    close(s);
    if (read(ready[0], buf, 1) == 1) write(m, "\x03", 1);
    close(ready[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    if (!WIFSIGNALED(st) || WTERMSIG(st) != SIGINT) { printf("FAIL ^C: status %d\n", st); fail = 1; }
    /* every slave closed: the master reads end of file */
    r = read(m, buf, sizeof buf);
    while (r > 0) r = read(m, buf, sizeof buf);
    if (r != 0) { printf("FAIL hangup read %ld errno %d\n", r, errno); fail = 1; }
    close(m);
    printf(fail ? "pair: FAIL\n" : "pair: ok\n");
    return fail;
}

int main(int argc, char **argv)
{
    if (argc > 1 && !strcmp(argv[1], "-p")) return pairtest();
    if (argc > 2 && !strcmp(argv[1], "-x")) {           /* run a command on a pty, then read it all */
        int m, s, st;
        char buf[512];
        openpty(&m, &s, 0, 0, 0);
        int pid = fork();
        if (pid == 0) {
            close(m);
            login_tty(s);
            execl("/bin/sh", "sh", "-c", argv[2], (char *)0);
            _exit(127);
        }
        close(s);
        waitpid(pid, &st, 0);
        fd_set r;
        struct timeval tv = { 0, 0 };
        FD_ZERO(&r);
        FD_SET(m, &r);
        printf("after exit: select %d\n", select(m + 1, &r, 0, 0, &tv));
        long n = read(m, buf, sizeof buf - 1);
        printf("read %ld:", n);
        for (long i = 0; i < n; i++) printf(" %d", buf[i]);
        printf("\nthen read %ld\n", (long)read(m, buf, sizeof buf));
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "-s")) {           /* note every signal, debug aid */
        for (int i = 1; i < 32; i++) if (i != SIGKILL && i != SIGSTOP) signal(i, on_any);
        printf("ttyinfo: catching\n");
        fflush(stdout);
        sleep(2);
        printf("ttyinfo: survived\n");
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "-u")) {           /* some Cyrillic, for the byte view */
#ifdef __trivm__
        char u[] = { 0x416, 0x440, 0x438, 0x442, 0x435, '\n', 0 };
#else
        char u[] = "\xd0\x96\xd1\x80\xd0\xb8\xd1\x82\xd0\xb5\n";
#endif
        fputs(u, stdout);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "-w")) {
        signal(SIGWINCH, on_winch);
        printf("ttyinfo: waiting for SIGWINCH\n");
        fflush(stdout);
        while (!winch) pause();
    }
    show();
    return 0;
}
