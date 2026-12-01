/* pager.h - shared state and prototypes of more/less (os/bin/more/).
 *
 * main.c   options, the tty, keys and the command loop (the program)
 * input.c  the input buffer: expansion, row indexing, loading
 * screen.c the frame: window size, drawing, attributes, help, status
 * search.c pattern input, forward and backward search, match lookup
 */
#include <termios.h>
#include <poll.h>

/* key() results past 255: parsed escape sequences (less only) */
enum { K_UP = 256, K_DOWN, K_RIGHT, K_LEFT, K_PGUP, K_PGDN, K_HOME, K_END };

extern struct termios saved;
extern int tty, active, rows, cols, input, ended, help, ioerr, isreg;
extern int lessmode, nums, chop, icase, searched, lastdir;
extern long hscroll, length, capacity, column, count, rowcap, top, shown;
extern long consumed, size, matchpos, patlen;
extern char *text, *attr, *message, pattern[256];
extern long *offsets, *starts, *rowln;

void restore(void);
void *grow(void *p, long n);
int control(int c);
void index_rows(int full);
void load(void);
void fill(long want);
int key(void);
void draw(char *name);
void safe(char *s, int limit);
int open_input(char *name);
int copy(int fd);
int follow(char *name);
void runsearch(long begin, int dir);
void search(int prompt, int dir);
long nextin(long from, long to);
