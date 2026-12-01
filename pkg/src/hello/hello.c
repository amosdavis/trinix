/* hello - the smallest package (pkg/recipes/hello.recipe): it says
 * hello, and with an argument whom to. */
#include <stdio.h>

int main(int argc, char **argv)
{
    printf("hello, %s\n", argc > 1 ? argv[1] : "world");
    return 0;
}
