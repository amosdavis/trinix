/* df [-h] [-i] [path ...] - free space on the mounted file systems.
 * Sizes are in file system blocks (2187 trytes on trivm, 4096 bytes on
 * a binary machine); -h shows trytes or bytes with k/M suffixes (kT,
 * MT; kB, MB), -i inodes instead of blocks. */
#include <stdio.h>
#include <string.h>
#include <sys/statvfs.h>

#ifdef __trivm__
#define U "T"
#define BLKS "2187T-blks"
#else
#define U "B"
#define BLKS "4096B-blks"
#endif

static int human, inodes;

static void size(char *out, unsigned long blocks, unsigned long bsize)
{
    double t = (double)blocks * bsize;
    if (!human) { sprintf(out, "%lu", blocks); return; }
    if (t >= 1e6) sprintf(out, "%.1fM" U, t / 1e6);
    else if (t >= 1e3) sprintf(out, "%.1fk" U, t / 1e3);
    else sprintf(out, "%.0f" U, t);
}

static void line(char *fs, char *mnt)
{
    struct statvfs st;
    char a[32], b[32], c[32];
    if (statvfs(mnt, &st) < 0) { perror(mnt); return; }
    if (!strcmp(fs, "proc")) { printf("%-12s %9s %9s %9s %5s %s\n", fs, "0", "0", "0", "-", mnt); return; }
    unsigned long total = inodes ? st.f_files : st.f_blocks;
    unsigned long avail = inodes ? st.f_ffree : st.f_bavail;
    unsigned long used = total - avail;
    if (inodes) { sprintf(a, "%lu", total); sprintf(b, "%lu", used); sprintf(c, "%lu", avail); }
    else { size(a, total, st.f_bsize); size(b, used, st.f_bsize); size(c, avail, st.f_bsize); }
    printf("%-12s %9s %9s %9s %4lu%% %s\n", fs, a, b, c, total ? (used * 100 + total - 1) / total : 0, mnt);
}

int main(int argc, char **argv)
{
    int i, paths = 0;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-h")) human = 1;
        else if (!strcmp(argv[i], "-i")) inodes = 1;
        else if (argv[i][0] == '-') { fprintf(stderr, "usage: df [-h] [-i] [path ...]\n"); return 2; }
        else paths++;
    }
    printf("%-12s %9s %9s %9s %5s %s\n", "Filesystem", inodes ? "Inodes" : human ? "Size" : BLKS,
           inodes ? "IUsed" : "Used", inodes ? "IFree" : "Avail", inodes ? "IUse%" : "Use%", "Mounted on");
    if (paths) {
        for (i = 1; i < argc; i++) if (argv[i][0] != '-') line(strncmp(argv[i], "/proc", 5) ? "/dev/disk" : "proc", argv[i]);
        return 0;
    }
    FILE *f = fopen("/proc/mounts", "r");
    char dev[64], mnt[128], ln[256];
    if (!f) { line("/dev/disk", "/"); return 0; }
    while (fgets(ln, sizeof ln, f))
        if (sscanf(ln, "%s %s", dev, mnt) == 2) line(dev, mnt);
    fclose(f);
    return 0;
}
