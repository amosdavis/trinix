/* shutdown [-r|-h|-p] [code] - power off or reboot, through init (which
 * runs /etc/rc.shutdown and stops every process first). Installed as
 * halt, poweroff and reboot too. `code` is the emulator's exit status.
 * Only root may do it. */
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stdio.h>
#include <fcntl.h>
#include <signal.h>

int main(int argc, char **argv)
{
    char *name = strrchr(argv[0], '/'), buf[16];
    int code = 0, reboot = 0, i;
    name = name ? name + 1 : argv[0];
    if (!strcmp(name, "reboot")) reboot = 1;
    for (i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-r")) reboot = 1;
        else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "-p") || !strcmp(argv[i], "-P")) ;
        else if (argv[i][0] == '-' && strcmp(argv[i], "now")) {
            fprintf(stderr, "usage: %s [-r|-h|-p] [code]\n", name);
            return 2;
        } else if (strcmp(argv[i], "now")) code = atoi(argv[i]);
    }
    if (geteuid() != 0) {
        fprintf(stderr, "%s: permission denied: only root can %s this machine\n", name,
                reboot ? "reboot" : "power off");
        return 1;
    }
    fflush(stdout);
    int fd = open("/proc/sys/kernel/poweroff_code", O_WRONLY);
    if (fd >= 0) {
        snprintf(buf, sizeof buf, "%d\n", code);
        write(fd, buf, strlen(buf));
        close(fd);
    }
    if (kill(1, reboot ? SIGUSR2 : SIGUSR1) == 0) {
        for (;;) pause();                     /* init ends us with the rest */
    }
    /* no init to ask: power off directly */
    if (poweroff(reboot ? 254 : code) < 0) { perror(name); return 1; }
    return 0;
}
