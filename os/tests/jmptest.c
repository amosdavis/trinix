/* jmptest - setjmp/longjmp across frames that keep locals in the
 * callee-saved registers (tools/trc/regs.c): after the longjmp, the
 * caller's register variables must hold their values again. */
#include <stdio.h>
#include <setjmp.h>

static jmp_buf env;

static long deep(long n)
{
    long a = n * 3, b = n * 5, c = 0;
    for (long i = 0; i < 10; i++) { a += i; b -= i; c += a ^ b; }
    if (n == 0) longjmp(env, 7);
    return deep(n - 1) + a + b + c;
}

static long run(void)
{
    int r = setjmp(env);
    if (r) return r;
    return deep(5);
}

int main(void)
{
    long x = 11, y = 22, z = 0;
    for (long i = 0; i < 5; i++) { x += i; y += x; z += y; }
    long r = run();
    for (long i = 0; i < 5; i++) { x += i; y += x; z += y; }
    if (r == 7 && x == 31 && y == 222 && z == 1145) printf("jmptest ok\n");
    else printf("jmptest FAIL r=%ld x=%ld y=%ld z=%ld\n", r, x, y, z);
    return 0;
}
