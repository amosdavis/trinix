/* fsstress - create and remove directories and files many times; the
 * file system must not run out of inodes or blocks (729 inodes). */
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>
int main(void)
{
    char d[64], f[64];
    for (int i = 0; i < 1000; i++) {
        snprintf(d, sizeof d, "/tmp/stress%d", i % 7);
        snprintf(f, sizeof f, "%s/file", d);
        if (mkdir(d, 0777) < 0) { printf("fsstress: mkdir failed at %d\n", i); return 1; }
        int fd = open(f, O_WRONLY | O_CREAT, 0666);
        if (fd < 0) { printf("fsstress: create failed at %d\n", i); return 1; }
        write(fd, "0123456789", 10);
        close(fd);
        if (unlink(f) < 0 || rmdir(d) < 0) { printf("fsstress: remove failed at %d\n", i); return 1; }
    }
    printf("fsstress ok\n");
    return 0;
}
