/* nologin - the shell of accounts nobody logs in to (httpd): says so
 * and fails, as the BSDs' nologin(8). */
#include <stdio.h>

int main(void)
{
    fprintf(stderr, "This account is currently not available.\n");
    return 1;
}
