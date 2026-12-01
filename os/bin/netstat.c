/* netstat - the Internet sockets (SIOCGSOCKTAB on any socket) */
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <arpa/inet.h>

static char *states[] = { "CLOSED", "LISTEN", "SYN_SENT", "SYN_RECV", "ESTABLISHED", "FIN_WAIT1",
                          "FIN_WAIT2", "CLOSE_WAIT", "CLOSING", "LAST_ACK", "TIME_WAIT" };

static char *ep(long addr, long port, char *b)
{
    struct in_addr a;
    a.s_addr = addr;
    if (port) sprintf(b, "%s:%ld", addr ? inet_ntoa(a) : "*", port);
    else sprintf(b, "%s:*", addr ? inet_ntoa(a) : "*");
    return b;
}

int main(void)
{
    struct ifreq r;
    char l[32], f[32];
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) { perror("netstat: socket (is inet4 loaded?)"); return 1; }
    printf("Proto Recv-Q Send-Q Local Address          Foreign Address        State\n");
    for (long i = 0;; i++) {
        memset(&r, 0, sizeof r);
        r.ifr_v[0] = i;
        if (ioctl(fd, SIOCGSOCKTAB, &r) < 0) { if (i == 0) perror("netstat"); break; }
        long *v = r.ifr_v;
        if (!v[0]) continue;
        printf("%-5s %6ld %6ld %-22s %-22s %s\n", v[0] == 6 ? "tcp" : v[0] == 17 ? "udp" : "raw",
               v[6], v[7], ep(v[2], v[3], l), ep(v[4], v[5], f), v[0] == 6 ? states[v[1]] : "");
    }
    return 0;
}
