/* termcap.h - terminal capabilities from /etc/termcap (os/lib/termcap.c) */
#ifndef _TERMCAP_H
#define _TERMCAP_H
extern char PC, *BC, *UP;
extern short ospeed;
int tgetent(char *bp, char *name);
int tgetnum(char *id);
int tgetflag(char *id);
char *tgetstr(char *id, char **area);
char *tgoto(char *cm, int col, int row);
int tputs(char *str, int affcnt, int (*outc)(int));
#endif
