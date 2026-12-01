/* id [user] - print user and group ids */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <pwd.h>
#include <grp.h>
static char *gname(long gid) { struct group *g = getgrgid(gid); return g ? g->gr_name : "?"; }
int main(int argc, char **argv)
{
    long uid = getuid(), gid = getgid(), euid = geteuid();
    char name[64];
    if (argc > 1) {
        struct passwd *p = getpwnam(argv[1]);
        if (!p) { fprintf(stderr, "id: %s: no such user\n", argv[1]); return 1; }
        uid = euid = p->pw_uid;
        gid = p->pw_gid;
    }
    struct passwd *p = getpwuid(uid);
    strcpy(name, p ? p->pw_name : "?");
    printf("uid=%ld(%s) gid=%ld(%s)", uid, name, gid, gname(gid));
    if (euid != uid) { p = getpwuid(euid); printf(" euid=%ld(%s)", euid, p ? p->pw_name : "?"); }
    printf("\n");
    return 0;
}
