/* uptime - " 19:31:02 up 2:05, 4 processes, load average: 0.15, 0.03, 0.01" */
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>

int main(void)
{
    char buf[100], up[40], la[3][16];
    long ms = uptime(), s = ms / 1000, procs = 0;
    time_t now = time(0);
    int fd, n;
    strftime(buf, sizeof buf, "%H:%M:%S", localtime(&now));
    if (s >= 86400) snprintf(up, sizeof up, "%ld day%s, %ld:%02ld", s / 86400, s >= 172800 ? "s" : "",
                             s % 86400 / 3600, s % 3600 / 60);
    else if (s >= 3600) snprintf(up, sizeof up, "%ld:%02ld", s / 3600, s % 3600 / 60);
    else if (s >= 60) snprintf(up, sizeof up, "%ld min", s / 60);
    else snprintf(up, sizeof up, "%ld s", s);
    strcpy(la[0], "?");
    strcpy(la[1], "?");
    strcpy(la[2], "?");
    fd = open("/proc/loadavg", O_RDONLY);
    if (fd >= 0) {
        char t[80], *slash;
        n = (int)read(fd, t, sizeof t - 1);
        close(fd);
        if (n > 0) {
            t[n] = 0;
            sscanf(t, "%s %s %s", la[0], la[1], la[2]);
            if ((slash = strchr(t, '/'))) procs = atol(slash + 1);
        }
    }
    printf(" %s up %s, %ld process%s, load average: %s, %s, %s\n", buf, up, procs,
           procs == 1 ? "" : "es", la[0], la[1], la[2]);
    return 0;
}
