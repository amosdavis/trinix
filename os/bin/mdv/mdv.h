/* mdv.h - shared state of mdv, the documentation reader (os/bin/mdv/).
 *
 * render.c  Markdown to screen lines laid out for a width: headings,
 *           paragraphs, lists, quotes, code, rules and tables with
 *           box-drawing borders; **bold**, *emphasis*, `code`, links
 * pager.c   the program: the tty, keys, drawing, search, status line
 *
 * A screen line is an array of cells: a code point and its attributes.
 * Text comes in as the machine has it (a code point per char on trivm,
 * UTF-8 elsewhere) and goes out the same way. */

#define A_BOLD   1
#define A_DIM    2
#define A_UNDER  4
#define A_CODE   8                  /* inline code and code blocks */
#define A_HEAD   16                 /* a level-1 or level-2 heading */
#define A_LINK   32
#define A_BORDER 64                 /* table borders and rules */

struct cell { int c, a; };
struct line { struct cell *v; int n; };

extern struct line *out;            /* the rendered document */
extern long nout;

void render(char *src, long n, int width);   /* fills out/nout */
long decode(char *s, long n, int *cp);       /* the source as code points */
void putcp(int c);                           /* one code point to stdout */
