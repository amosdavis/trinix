/* adduser NAME [PASSWORD] - create a user, a group and a home directory
 *
 * NAME is checked first: a name with ':' or a newline would write a
 * line of its own into /etc/passwd (a second root, say), and one with
 * '/' would put the home somewhere else. The password hash goes to
 * /etc/shadow; /etc/passwd gets "x". A failed write is reported, and
 * nothing is left half done when it can be helped: the shadow line
 * (mode 600) comes before the passwd line, the group after both. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <sys/stat.h>
#include <pwd.h>
#include <grp.h>

#define NAMEMAX 32

/* POSIX's portable user names: letters, digits, '.', '_', '-', not
 * starting with '-' */
static int goodname(char *s)
{
    int n = 0;
    if (!*s || *s == '-' || *s == '.') return 0;
    for (; *s; s++, n++) {
        int c = *s;
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
              c == '.' || c == '_' || c == '-'))
            return 0;
    }
    return n <= NAMEMAX;
}

/* append line to path, a file created with mode; 0, or -1 with the
 * error reported */
static int append(char *path, char *line, int mode)
{
    int fd = open(path, O_WRONLY | O_APPEND | O_CREAT, mode);
    FILE *f = fd >= 0 ? fdopen(fd, "a") : 0;
    if (fd >= 0 && !f) close(fd);
    if (!f) { perror(path); return -1; }
    fputs(line, f);
    if (ferror(f) | fclose(f)) { fprintf(stderr, "adduser: cannot write %s\n", path); return -1; }
    return 0;
}

int main(int argc, char **argv)
{
    char home[16 + NAMEMAX], hash[160], line[512];
    if (argc < 2) { fprintf(stderr, "usage: adduser name [password]\n"); return 2; }
    if (getuid() != 0) { fprintf(stderr, "adduser: must be root\n"); return 1; }
    if (!goodname(argv[1])) {
        fprintf(stderr, "adduser: bad name '%s': up to %d letters, digits, '.', '_', '-'\n", argv[1], NAMEMAX);
        return 1;
    }
    if (getpwnam(argv[1])) { fprintf(stderr, "adduser: %s exists\n", argv[1]); return 1; }
    if (getgrnam(argv[1])) { fprintf(stderr, "adduser: a group %s exists\n", argv[1]); return 1; }
    long uid = 1000;
    struct passwd *p;
    setpwent();
    while ((p = getpwent())) if (p->pw_uid >= uid) uid = p->pw_uid + 1;
    endpwent();
    long gid = uid;
    while (getgrgid(gid)) gid++;
    hash[0] = 0;
    if (argc > 2) {
        char *salt = crypt_newsalt(), *h = salt ? crypt(argv[2], salt) : 0;
        if (!h) { fprintf(stderr, "adduser: cannot hash the password\n"); return 1; }
        strcpy(hash, h);
    }
    snprintf(home, sizeof home, "/home/%s", argv[1]);
    snprintf(line, sizeof line, "%s:%s:::::::\n", argv[1], hash);
    if (append("/etc/shadow", line, 0600) < 0) return 1;  /* the hash first: never an "x" without one */
    chmod("/etc/shadow", 0600);
    snprintf(line, sizeof line, "%s:x:%ld:%ld:%s:%s:/bin/sh\n", argv[1], uid, gid, argv[1], home);
    if (append("/etc/passwd", line, 0644) < 0) return 1;
    snprintf(line, sizeof line, "%s:x:%ld:\n", argv[1], gid);
    if (append("/etc/group", line, 0644) < 0) return 1;
    if (mkdir(home, 0755) < 0) perror(home);
    else if (chown(home, (int)uid, (int)gid) < 0) perror(home);
    printf("adduser: %s uid=%ld gid=%ld home=%s\n", argv[1], uid, gid, home);
    return 0;
}
