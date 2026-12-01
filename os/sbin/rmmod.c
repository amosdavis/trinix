/* rmmod NAME - unload a kernel module (its mod_exit runs first) */
#include <stdio.h>
#include <trinix.h>

int main(int argc, char **argv)
{
    if (argc != 2) { fprintf(stderr, "usage: rmmod NAME\n"); return 2; }
    if (modunload(argv[1]) < 0) { perror("rmmod"); return 1; }
    return 0;
}
