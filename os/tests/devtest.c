/* devtest - /dev/zero, /dev/random, /dev/disk, poll on pipes and timeout */
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
int main(void)
{
    char b[8];
    long w;
    int fd = open("/dev/zero", O_RDONLY);
    read(fd, b, 4);
    printf("zero: %d %d %d %d\n", b[0], b[1], b[2], b[3]);
    close(fd);
    fd = open("/dev/random", O_RDONLY);
    read(fd, b, 8);
    int ok = 1, same = 1;
    for (int i = 0; i < 8; i++) { if (b[i] < 0 || b[i] > 255) ok = 0; if (b[i] != b[0]) same = 0; }
    printf("random: in range %d, varied %d\n", ok, !same);
    close(fd);
    fd = open("/dev/disk", O_RDONLY);
    read(fd, (char *)&w, 3);
    printf("disk block 0 magic: %ld\n", w);
    close(fd);
    int p[2];
    pipe(p);
    struct pollfd pf[1];
    pf[0].fd = p[0];
    pf[0].events = POLLIN;
    long t0 = uptime();
    int n = poll(pf, 1, 300);
    long dt = uptime() - t0;
    printf("poll empty pipe: %d after %s\n", n, dt >= 250 && dt < 2000 ? "~300ms" : "wrong time");
    write(p[1], "z", 1);
    n = poll(pf, 1, 1000);
    printf("poll with data: %d revents %ld\n", n, pf[0].revents);
    if (fork() == 0) { msleep(200); write(p[1], "q", 1); _exit(0); }
    read(p[0], b, 1);
    n = poll(pf, 1, 5000);
    printf("poll woken by writer: %d\n", n);
    return 0;
}
