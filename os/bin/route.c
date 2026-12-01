/* route [add default GW | del default] - the default gateway; packets
 * to the interfaces' own subnets go there directly (os/modules/inet4.c) */
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/ioctl.h>
#include <net/if.h>
#include <arpa/inet.h>

int main(int argc, char **argv)
{
    struct ifreq r;
    struct in_addr a;
    int fd = socket(AF_INET, SOCK_DGRAM, 0);
    if (fd < 0) { perror("route: socket (is inet4 loaded?)"); return 1; }
    memset(&r, 0, sizeof r);
    if (argc == 1) {
        if (ioctl(fd, SIOCGRTGW, &r) < 0) { perror("route"); return 1; }
        printf("Destination     Gateway\n");
        a.s_addr = r.ifr_v[0];
        if (r.ifr_v[0]) printf("default         %s\n", inet_ntoa(a));
        return 0;
    }
    if (argc == 4 && !strcmp(argv[1], "add") && !strcmp(argv[2], "default") && inet_aton(argv[3], &a))
        r.ifr_v[0] = a.s_addr;
    else if (argc == 3 && !strcmp(argv[1], "del") && !strcmp(argv[2], "default"))
        r.ifr_v[0] = 0;
    else { fprintf(stderr, "usage: route [add default GW | del default]\n"); return 2; }
    if (ioctl(fd, SIOCSRTGW, &r) < 0) { perror("route"); return 1; }
    return 0;
}
