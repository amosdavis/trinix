/* dmesg [-c|-C] - print the kernel log (/proc/kmsg); -c prints then
 * clears it, -C only clears it (root). */
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/klog.h>

int main(int argc, char **argv)
{
    int clear = 0, show = 1;
    char buf[729];
    long n;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-c")) clear = 1;
        else if (!strcmp(argv[i], "-C")) { clear = 1; show = 0; }
        else { fprintf(stderr, "usage: dmesg [-c|-C]\n"); return 2; }
    }
    if (show) {
        int fd = open("/proc/kmsg", O_RDONLY);
        if (fd < 0) { perror("dmesg: /proc/kmsg"); return 1; }
        while ((n = read(fd, buf, sizeof buf)) > 0) write(1, buf, n);
        close(fd);
    }
    if (clear && klogctl(KLOG_CLEAR, 0, 0) < 0) { perror("dmesg: clear"); return 1; }
    return 0;
}
