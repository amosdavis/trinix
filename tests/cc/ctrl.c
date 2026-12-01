#include "t.h"

int classify(int v)
{
    switch (v) {
    case 0: return 100;
    case 1:
    case 2: return 200;
    case -5: return 300;
    default: break;
    }
    return 400;
}

int main(void)
{
    int i = 0, n = 0;
    do { n += i; i++; } while (i < 5);
    show("do", n);
    n = 0;
    for (i = 0; i < 20; i++) {
        if (i % 2) continue;
        if (i > 12) break;
        n += i;
    }
    show("for", n);
    show("sw", classify(0) + classify(2) + classify(-5) + classify(9));
    i = 0;
again:
    i++;
    if (i < 7) goto again;
    show("goto", i);
    n = i > 5 ? 1 : 2;
    show("tern", n);
    n = (i = 3, i + 4);
    show("comma", n);
    int a = 10;
    a -= 3; a *= 4; a /= 2; a %= 5;
    show("ops", a);
    int b = 5;
    show("post", b++);
    show("pre", ++b);
    show("dec", b--);
    show("b", b);
    int k, cnt = 0;
    for (i = 0; i < 4; i++)
        for (k = 0; k < 4; k++) {
            switch (k) {
            case 1: cnt += 10; break;
            case 3: continue;
            default: cnt++;
            }
            cnt += 100;
        }
    show("nest", cnt);
    while (1) { if (++i > 50) break; }
    show("while1", i);
    return 0;
}
