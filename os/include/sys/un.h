#ifndef _SYS_UN_H
#define _SYS_UN_H
/* Unix-domain socket addresses (docs/NET.md "Unix-domain sockets"):
 * a path in the file system, where bind() makes a socket node. */
#include <sys/socket.h>
struct sockaddr_un { sa_family_t sun_family; char sun_path[108]; };
#define SUN_LEN(su) (sizeof(sa_family_t) + strlen((su)->sun_path))
#endif
