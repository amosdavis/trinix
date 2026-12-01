/* terncrypt.c - os/lib/crypt.c for tests/arch/tern.sh, with its crypt
 * renamed: the host's <unistd.h> declares a crypt of its own. */
#include <unistd.h>
#define crypt trinix_crypt
#define crypt_newsalt trinix_crypt_newsalt
#include "../../os/lib/crypt.c"
