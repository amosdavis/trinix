/* passwd [user] - change a password (setuid root; root may name a user) */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <termios.h>
#include <time.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <pwd.h>
static int ask(char *prompt, char *buf, int n)
{
    struct termios old, t;
    int tty = tcgetattr(0, &old) == 0;
    fprintf(stderr, "%s", prompt);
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
    char old[128], p1[128], p2[128], target[64], line[512];
    struct passwd *p = getpwuid(getuid());
    if (argc > 1) {
        if (getuid() != 0) { fprintf(stderr, "passwd: only root may change another user's password\n"); return 1; }
        p = getpwnam(argv[1]);
    }
    if (!p) { fprintf(stderr, "passwd: unknown user\n"); return 1; }
    strcpy(target, p->pw_name);
    if (getuid() != 0 && p->pw_passwd[0]) {
        if (ask("Current password: ", old, sizeof old) < 0 || strcmp(crypt(old, p->pw_passwd), p->pw_passwd)) {
            fprintf(stderr, "passwd: authentication failure\n");
            return 1;
        }
    }
    if (ask("New password: ", p1, sizeof p1) < 0 || ask("Retype new password: ", p2, sizeof p2) < 0) return 1;
    if (strcmp(p1, p2)) { fprintf(stderr, "passwd: passwords do not match\n"); return 1; }
    char hash[160], *salt = 0, *h = "";                 /* an empty password: no hash */
    if (p1[0] && (!(salt = crypt_newsalt()) || !(h = crypt(p1, salt)))) {
        fprintf(stderr, "passwd: cannot hash the password\n");
        return 1;
    }
    strcpy(hash, h);
    /* the hash goes to /etc/shadow (root only) first, so that a failure
     * between the two files never leaves passwd saying "x" with no hash
     * behind it */
    int n = (int)strlen(target);
    FILE *in = fopen("/etc/shadow", "r"), *out;
    /* shadow.new holds the hashes: born 600, and a loose leftover file
     * is tightened before it sees a byte */
    int fd = open("/etc/shadow.new", O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) fchmod(fd, 0600);
    out = fd >= 0 ? fdopen(fd, "w") : 0;
    if (fd >= 0 && !out) close(fd);
    if (!out) { perror("/etc/shadow"); return 1; }
    int done = 0;
    while (in && fgets(line, sizeof line, in)) {
        if (!strncmp(line, target, n) && line[n] == ':') {
            char *rest = strchr(line + n + 1, ':');
            fprintf(out, "%s:%s%s", target, hash, rest ? rest : ":::::::\n");
            done = 1;
        } else fputs(line, out);
    }
    if (in) fclose(in);
    if (!done) fprintf(out, "%s:%s:::::::\n", target, hash);
    fclose(out);
    if (rename("/etc/shadow.new", "/etc/shadow") < 0) { perror("rename"); return 1; }
    chmod("/etc/shadow", 0600);
    /* then an "x" in /etc/passwd: an old inline hash there goes away */
    in = fopen("/etc/passwd", "r");
    out = fopen("/etc/passwd.new", "w");
    if (!in || !out) { perror("/etc/passwd"); return 1; }
    while (fgets(line, sizeof line, in)) {
        if (!strncmp(line, target, n) && line[n] == ':') {
            char *rest = strchr(line + n + 1, ':');
            fprintf(out, "%s:x%s", target, rest ? rest : ":\n");
        } else fputs(line, out);
    }
    fclose(in);
    fclose(out);
    if (rename("/etc/passwd.new", "/etc/passwd") < 0) { perror("rename"); return 1; }
    chmod("/etc/passwd", 0644);
    printf("passwd: password for %s updated\n", target);
    return 0;
}
