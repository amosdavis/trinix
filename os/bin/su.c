/* su [-] [user] [-c command] - run a shell as another user (setuid root) */
#include <stdio.h>
#include <syslog.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <pwd.h>
static int askpass(char *buf, int n)
{
    struct termios old, t;
    int tty = tcgetattr(0, &old) == 0;
    fprintf(stderr, "Password: ");
    if (tty) { t = old; t.c_lflag &= ~ECHO; tcsetattr(0, TCSANOW, &t); }
    char *r = fgets(buf, n, stdin);
    if (tty) { tcsetattr(0, TCSANOW, &old); fprintf(stderr, "\n"); }
    if (!r) return -1;
    char *nl = strchr(buf, '\n');
    if (nl) *nl = 0;
    return 0;
}
int main(int argc, char **argv)
{
    int login = 0, i = 1;
    char *user = "root", *cmd = 0, pass[128];
    for (; i < argc; i++) {
        if (!strcmp(argv[i], "-") || !strcmp(argv[i], "-l")) login = 1;
        else if (!strcmp(argv[i], "-c") && i + 1 < argc) cmd = argv[++i];
        else user = argv[i];
    }
    struct passwd *p = getpwnam(user);
    if (!p) { fprintf(stderr, "su: unknown user %s\n", user); return 1; }
    if (getuid() != 0 && p->pw_passwd[0]) {
        if (askpass(pass, sizeof pass) < 0 || strcmp(crypt(pass, p->pw_passwd), p->pw_passwd)) {
            openlog("su", LOG_PID, LOG_AUTH);
            syslog(LOG_WARNING, "authentication failure: uid %d to %s", (int)getuid(), user);
            msleep(500);
            fprintf(stderr, "su: authentication failure\n");
            return 1;
        }
    }
    openlog("su", LOG_PID, LOG_AUTH);
    syslog(LOG_NOTICE, "uid %d became %s", (int)getuid(), user);
    if (setgid(p->pw_gid) < 0 || setuid(p->pw_uid) < 0) { perror("su"); return 1; }
    setenv("HOME", p->pw_dir, 1);
    setenv("USER", p->pw_name, 1);
    setenv("LOGNAME", p->pw_name, 1);
    if (login && chdir(p->pw_dir) < 0) chdir("/");
    char *sh = p->pw_shell[0] ? p->pw_shell : "/bin/sh";
    char *av[4];
    av[0] = login ? "-sh" : "sh";
    if (cmd) { av[1] = "-c"; av[2] = cmd; av[3] = 0; } else av[1] = 0;
    execv(sh, av);
    perror(sh);
    return 1;
}
