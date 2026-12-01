/* mount [-o remount,ro|remount,rw /] - list the mounted file systems,
 * or remount the root read-only or read-write. Installed as umount too:
 * `umount /` remounts it read-only (the root cannot be detached). */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/mount.h>

static int list(void)
{
    FILE *f = fopen("/proc/mounts", "r");
    char ln[256], dev[64], dir[128], type[32], opt[64];
    if (!f) { perror("/proc/mounts"); return 1; }
    while (fgets(ln, sizeof ln, f))
        if (sscanf(ln, "%s %s %s %s", dev, dir, type, opt) == 4)
            printf("%s on %s type %s (%s)\n", dev, dir, type, opt);
    fclose(f);
    return 0;
}

static int doit(char *dir, int ro)
{
    if (strcmp(dir, "/")) {
        fprintf(stderr, "mount: %s: only / can be remounted (proc is always mounted)\n", dir);
        return 1;
    }
    if (remount(dir, ro) < 0) { perror(ro ? "remount read-only" : "remount read-write"); return 1; }
    return 0;
}

int main(int argc, char **argv)
{
    char *name = strrchr(argv[0], '/');
    name = name ? name + 1 : argv[0];
    if (!strcmp(name, "umount")) {
        if (argc != 2) { fprintf(stderr, "usage: umount /\n"); return 2; }
        return doit(argv[1], 1);
    }
    if (argc == 1) return list();
    if (argc == 4 && !strcmp(argv[1], "-o")) {
        if (!strcmp(argv[2], "remount,ro") || !strcmp(argv[2], "ro,remount")) return doit(argv[3], 1);
        if (!strcmp(argv[2], "remount,rw") || !strcmp(argv[2], "rw,remount")) return doit(argv[3], 0);
    }
    fprintf(stderr, "usage: mount [-o remount,ro|remount,rw /]\n");
    return 2;
}
