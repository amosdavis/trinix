#include "t.h"

typedef struct point { int x, y; } Point;
struct rect { Point a, b; char tag; int area; };
enum color { RED, GREEN = 5, BLUE };

struct node { int val; struct node *next; };
struct node pool[10];

int area(struct rect *r) { return (r->b.x - r->a.x) * (r->b.y - r->a.y); }

int main(void)
{
    Point p;
    p.x = 3; p.y = 4;
    show("p", p.x * 10 + p.y);
    struct rect r;
    r.a.x = 1; r.a.y = 2; r.b = p; r.tag = 'R';
    r.area = area(&r);
    show("area", r.area);
    show("tag", r.tag);
    struct rect r2 = r;
    r2.a.x = 0;
    show("copy", r2.a.x + r.a.x * 100 + area(&r2));
    show("enum", RED + GREEN + BLUE);
    show("arrsz", sizeof(pool) / sizeof(pool[0]));
    int i;
    for (i = 0; i < 9; i++) { pool[i].val = i; pool[i].next = &pool[i + 1]; }
    pool[9].val = 9; pool[9].next = 0;
    int s = 0;
    for (struct node *n = &pool[0]; n; n = n->next) s += n->val;
    show("list", s);
    Point pts[3] = { {1, 2}, {3, 4}, {5, 6} };
    show("pts", pts[0].x + pts[1].y + pts[2].x);
    Point *pp = pts;
    pp++;
    show("pp", pp->x);
    (pp + 1)->y = 60;
    show("pp2", pts[2].y);
    struct point q = { 7 };
    show("q", q.x + q.y);
    return 0;
}
