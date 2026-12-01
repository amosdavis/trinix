#ifndef _NETINET_IP_H
#define _NETINET_IP_H
/* names for setsockopt(IPPROTO_IP, IP_TOS); inet4.ko sends every
 * packet with TOS 0 and refuses the option */
#include <netinet/in.h>
#define IP_TOS 1
#define IPTOS_LOWDELAY 0x10
#define IPTOS_THROUGHPUT 0x08
#define IPTOS_DSCP_AF21 0x48
#define IPTOS_DSCP_CS1 0x20
#endif
