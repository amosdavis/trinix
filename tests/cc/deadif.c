/* an if whose test is a constant: the branch that never runs is
 * dropped, so what only it calls need not exist (the link would fail) */
#include "t.h"
#define HAS(x) (sizeof(#x) == 1u)
extern void not_linked(void);
extern long not_linked2(long);
static long calls;
static void f(void) { calls++; }

int main(void)
{
    long n = 0;
    if (sizeof(long) == 1) not_linked();
    if (HAS(FEATURE)) { not_linked(); n = not_linked2(3); }
    else f();
    if (1) f(); else not_linked();
    if (0) {
        long k;
        for (k = 0; k < 3; k++) not_linked();
    }
    switch (n) {
    case 0:
        if (0) {
    case 5:
            n = 7;              /* reachable through case 5: kept */
        }
        break;
    }
    show("calls", calls);
    show("n", n);
    if (sizeof(int) >= 1) show("kept", 1);
    return 0;
}
