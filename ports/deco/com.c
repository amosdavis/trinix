#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <sys/wait.h>
#include "deco.h"
#include "dir.h"
#include "env.h"
#include "scr.h"

#define SWAP(a, b)      \
    {                   \
        register int t; \
        t = a;          \
        a = b;          \
        b = t;          \
    }

#define HISTSZ 16 /* length of history */

char command[CMDLEN]; /* command string */

static char *history[HISTSZ]; /* previous executed commands */
static int hpos;              /* history pointer */
static char *prompt;
#ifdef __trinix__
static int atprompt; /* the normal screen ends in our prompt (left by ^O) */
#endif

static struct {
    char *command;
    int pid;
} job[HISTSZ]; /* background jobs */

static int insname(char *name);
static void erasecmd(int plen);
static int mycmd(int scr);
static int mycmd2(int scr);
static char *getpar(char *s);
static int esclen(char *str);
static void putescstr(char *str, int maxlen);
static void wresccmd(char *str, int n);
static void wrescchar(int c);
static void wrescback(int c);
static int inputcmd(int plen);

#ifdef __trinix__
/* trinix: the prompt as sh's PS1 shows it: user@host:dir# (~ for the
 * home directory, $ for other users than root) */
char *cmdprompt(void)
{
    static char buf[300];
    char *d = cur->cwd, *h = home;
    size_t hl = h ? strlen(h) : 0;
    int n;

    if (hl > 1 && !strncmp(d, h, hl) && (d[hl] == '/' || !d[hl]))
        n = snprintf(buf, sizeof buf, "%s@%s:~%s%c ", user ? user : "?", machine ? machine : "trinix", d + hl,
                     uid ? '$' : '#');
    else
        n = snprintf(buf, sizeof buf, "%s@%s:%s%c ", user ? user : "?", machine ? machine : "trinix", d,
                     uid ? '$' : '#');
    if (n > COLS / 2) /* a long path: its tail */
        snprintf(buf, sizeof buf, "%s@%s:%s%c ", user ? user : "?", machine ? machine : "trinix", cur->shortcwd,
                 uid ? '$' : '#');
    return (buf);
}
#endif

void drawcmd()
{
    int c;
    CURSOR cursor;

#ifdef __trinix__
    if (H == LINES - 7 && strlen(cmdprompt()) + esclen(command) > COLS - 1) {
#else
    if (H == LINES - 7 && strlen(cur->shortcwd) + 3 + esclen(command) > COLS - 1) {
#endif
        fullscreen(0, 0);
        draw();
    }
    for (c = H + 5; c < LINES - 1; ++c) {
        VMove(c, 0);
        VClearLine();
    }
#ifdef __trinix__
    VSetNormal();
    VMPutString(H + 5, 0, cmdprompt());
#else
    VSetDim();
    VMPutString(H + 5, 0, cur->shortcwd);
    VSetBold();
    VPutString(" > ");
    VSetNormal();
#endif
    cursor = VGetCursor();
    putescstr(command, 0);
    if ((c = command[cpos])) {
        VSetCursor(cursor);
        command[cpos] = 0;
        putescstr(command, 0);
        command[cpos] = c;
    }
}

static int insname(char *name)
{
    register char *s;

    for (s = name; *s; ++s) {
        switch (*s) {
        case ' ':
        case '\\':
        case '?':
        case '*':
        case '|':
        case '&':
        case '[':
        case ']':
        case '(':
        case ')':
        case '$':
        case '\'':
        case '"':
        case '<':
        case '>':
        case ';':
        case '`':
        case '!':
            inscmd('\\');
        }
        inscmd(*s);
        if (cpos > CMDLEN - 2)
            return (0);
    }
    inscmd(' ');
    return (1);
}

void namecmd()
{
    register int i, savepos;

    if (command[cpos])
        return;
    savepos = cpos;
    if (tagged()) {
        for (i = 0; i < cur->num; ++i)
            if (cur->cat[i].tag && !insname(cur->cat[i].name))
                goto fail;
    } else if (!insname(cur->cat[cur->curfile].name)) {
    fail:
        command[cpos = savepos] = 0;
        return;
    }
}

void inscmd(int key)
{
    register int k;

    for (k = cpos; command[k]; ++k)
        SWAP(key, command[k]);
    if (k < CMDLEN - 1) {
        command[k]     = key;
        command[k + 1] = 0;
    }
    rightcmd();
}

void delcmd()
{
    register int k;

    if (!command[cpos])
        return;
    for (k = cpos + 1; command[k]; ++k)
        command[k - 1] = command[k];
    command[k - 1] = 0;
}

void homecmd()
{
    cpos = 0;
}

void endcmd()
{
    while (command[cpos])
        ++cpos;
}

void rightcmd()
{
    if (command[cpos]) {
        ++cpos;
        if (cpos >= CMDLEN)
            cpos = CMDLEN - 1;
    }
}

void leftcmd()
{
    if (--cpos < 0)
        cpos = 0;
}

void upcmd()
{
    while (cpos > 0 && command[--cpos] == ' ')
        ;
    if (cpos <= 0)
        return;
    while (cpos > 0 && command[--cpos] != ' ')
        ;
    if (command[cpos] == ' ')
        ++cpos;
}

void downcmd()
{
    while (command[cpos] && command[++cpos] == ' ')
        ;
    if (!command[cpos])
        return;
    while (command[cpos] && command[++cpos] != ' ')
        ;
    if (command[cpos] == ' ')
        --cpos;
}

void nextcmd()
{
    if (hpos <= 0) {
        hpos              = -1;
        command[cpos = 0] = 0;
        return;
    }
    --hpos;
    strcpy(command, history[hpos]);
    for (cpos = 0; command[cpos]; ++cpos)
        ;
}

void prevcmd()
{
    command[cpos = 0] = 0;
    if (!history[0])
        return;
    if (hpos >= HISTSZ)
        return;
    if (hpos >= 0 && !history[hpos])
        return;
    ++hpos;
    if (hpos >= HISTSZ)
        return;
    if (!history[hpos])
        return;
    strcpy(command, history[hpos]);
    for (cpos = 0; command[cpos]; ++cpos)
        ;
}

void histcmd() /* store command in history */
{
    register int n;

    /* find repeated command */
    for (n = 0; n < HISTSZ && history[n]; ++n) {
        if (*history[n] == *command && !strcmp(history[n], command)) {
            register int k;
            char *p;

            p = history[n];
            for (k = n; k > 0; --k)
                history[k] = history[k - 1];
            history[0] = p;
            return;
        }
    }

    /* forget oldest command */
    if (history[HISTSZ - 1]) {
        free(history[HISTSZ - 1]);
        history[HISTSZ - 1] = 0;
    }
    /* shift the rest */
    for (n = 0; history[n]; ++n)
        ;
    while (--n >= 0)
        history[n + 1] = history[n];

    /* create copy of command */
    history[0] = mdup(command);
}

void jobcmd(int pid, char *cmd) /* store command in job list */
{
    register int n;

    /* forget oldest command */
    if (job[HISTSZ - 1].command) {
        free(job[HISTSZ - 1].command);
        job[HISTSZ - 1].command = 0;
    }
    /* shift the rest */
    for (n = 0; job[n].command; ++n)
        continue;
    while (--n >= 0)
        job[n + 1] = job[n];

    /* create copy of command */
    job[0].command = mdup(cmd);
    job[0].pid     = pid;
}

void outprompt()
{
    write(1, prompt, (unsigned)strlen(prompt));
}

#ifdef __trinix__
/* the normal screen, as mc's ^O shows it: the commands run so far and
 * their output, a prompt under them; commands typed there run there.
 * ^O (or an empty line, F10, ^C) goes back to the panels. */
void shellscreen(int bell)
{
    char pr[256], buf[256];
    int again = atprompt && !bell, got;
    sprintf(buf, bell ? "\7%s" : "%s", cmdprompt());  /* the bell: a command has ended */
    VExpandString(buf, pr);
    TtySet(); /* keys raw, the screen still the normal one */
    command[cpos = 0] = 0;
    atprompt = 0;
    for (;;) {
        /* back at the prompt ^O left: the terminal put the cursor after
         * it, so it is not written again */
        prompt = again ? "" : pr;
        again = 0;
        got = inputcmd(strlen(cmdprompt()));
        prompt = pr;
        if (!got) atprompt = 1; /* ^O and the like: the prompt stays */
        if (!got || !command[0])
            break;
        histcmd();
        hpos = -1;
        if (mycmd(0) || mycmd2(0)) {
            sprintf(buf, "\7%s", cmdprompt());
            VExpandString(buf, pr);
        } else {
            TtyReset();
            syscmd(command);
            TtySet();
        }
    }
    command[cpos = 0] = 0;
    cmdreg = 0;
    visualwin = 1;
    VReopen(); /* back to the panels' screen */
    VClear();
    setdir(cur == &left ? &right : &left, 0);
    setdir(cur, 0);
}
#endif

void execmd(int hit, int savhist)
{
    char pr[256];
    char buf[256];

    /* run command */
    if (savhist)
        histcmd();  /* save it in history */
    hpos = -1;      /* reset history pointer */
    if (mycmd(1)) { /* exec built in commands */
        command[cpos = 0] = 0;
        return;
    }
    VClear();  /* clear screen */
    endcmd();  /* move cursor to the end of command */
    drawcmd(); /* draw comand */
    VSync();
    VRestore();          /* restore terminal */
#ifdef __trinix__
    {
        /* the commands' screen keeps what ran: the prompt and the command,
         * then its output (deco drew the line on the panels' screen) */
        char ps[256], pe[512];
        if (!atprompt) {
            snprintf(ps, sizeof ps, "%s", cmdprompt());
            VExpandString(ps, pe);
            write(1, pe, strlen(pe));
        }
        write(1, command, strlen(command));
        write(1, "\n", 1);
        atprompt = 0;
    }
#else
    write(1, "\n", 1);   /* new line */
#endif
    if (!mycmd2(1))      /* exec built in commands */
        syscmd(command); /* execute command */
#ifdef __trinix__
    if (hit) {
        shellscreen(1); /* the output stays in sight, under it a prompt */
        return;
    }
#endif
    if (hit) {
#ifdef __trinix__
        sprintf(buf, "\7%s", cmdprompt());
#else
        sprintf(buf, "\7\1%s\3 > \2", cur->shortcwd);
#endif
        VExpandString(buf, pr);
        prompt = pr;
        VReopen();
        command[cpos = 0] = 0;
        for (;;) {
#ifdef __trinix__
            if (!inputcmd(strlen(cmdprompt())) || !command[0])
#else
            if (!inputcmd(strlen(cur->shortcwd) + 3) || !command[0])
#endif
                break;
            histcmd();
            hpos = -1;
            if (mycmd(0) || mycmd2(0)) {
#ifdef __trinix__
                sprintf(buf, "\7%s", cmdprompt());
#else
                sprintf(buf, "\7\1%s\3 > \2", cur->shortcwd);
#endif
                VExpandString(buf, pr);
            } else {
                VRestore();
                syscmd(command);
                VReopen();
            }
        }
    } else {
        VReopen();
        command[cpos = 0] = 0;
    }
    VClear();
    if (visualwin) {
        setdir(cur == &left ? &right : &left, 0);
        setdir(cur, 0);
    }
}

static int inputcmd(int plen)
{
    register int c;
    char cc;

    outprompt();
    command[cpos = 0] = 0;
    for (;;) {
        c = KeyGet();
        if (ISTEXT(c)) {
            if (cpos || c != ' ') {
                inscmd(c);
                cc = c;
                write(1, &cc, 1);
            }
            continue;
        }
        switch (c) {
        default:
            write(1, "\7", 1);
            continue;
        case cntrl('V'): /* quote next char */
            c = quote();
            inscmd(c);
            wrescchar(c);
            continue;
        case cntrl('K'):
        case cntrl('I'):
            KeyUnget(c);
            visualwin = 1;
            cmdreg    = 0;
            return (0);
        case cntrl('C'):
        case cntrl('B'):
        case meta('A'):
        case meta('B'):
        case meta('G'):
        case meta('I'):
        case meta('J'):
            KeyUnget(c);
        case cntrl('P'):
        case cntrl('O'):
            cmdreg    = 1;
            visualwin = 0;
            return (0);
        case cntrl('M'):
        case cntrl('J'):
            cmdreg    = 0;
            visualwin = 1;
            write(1, "\r\n", 2);
            hpos = -1; /* reset history pointer */
            return (1);
        case meta('u'): /* up */
        case cntrl('E'):
            erasecmd(plen);
            prevcmd();
            if (cpos)
                wresccmd(command, cpos);
            continue;
        case meta('d'): /* down */
        case cntrl('X'):
            erasecmd(plen);
            nextcmd();
            if (cpos)
                wresccmd(command, cpos);
            continue;
        case cntrl('Y'):
            erasecmd(plen);
            continue;
        case meta('b'): /* backspace */
            if (cpos) {
                wrescback(command[cpos - 1]);
                leftcmd();
                delcmd();
            }
            continue;
        }
    }
}

static void erasecmd(int plen)
{
    if (plen + esclen(command) >= COLS) {
        write(1, "\r\n", 2);
        write(1, prompt, (unsigned)strlen(prompt));
    } else
        while (--cpos >= 0)
            wrescback(command[cpos]);
    command[cpos = 0] = 0;
}

static int mycmd(int scr)
{
    /* Execute built in commands which print nothing:
     *      cd,
     *      chdir           - chdir to $HOME
     *      cd dirname,
     *      chdir dirname   - chdir to dirname
     *      exit            - quit from deco
     * Return 1 if executed one of these else return 0.
     */

    if (strbcmp(command, "cd") || strbcmp(command, "chdir")) {
        char dir[MAXPATHLEN];

        getpar(dir);
        if (!dir[0])
            setdir(cur, home);
        else if (!strcmp(dir, cur->cwd))
            setdir(cur, 0);
        else if (chdir(dir) < 0)
            if (scr)
                error("Cannot chdir to %s", dir);
            else
                outerr("Cannot chdir to %s\n", dir);
        else
            setdir(cur, ".");
        return (1);
    }
    if (strbcmp(command, "exit")) {
        quitdeco();
        return (1);
    }
    return (0);
}

/* ARGSUSED */
static int mycmd2(int scr)
{
    /* Execute built in commands wqhich print something:
     *      set,
     *      setenv          - set global variable
     *      unset,
     *      unsetenv        - unset global variable
     *      env,
     *      printenv        - print list of global variables
     *      pwd             - print current directory name
     * Return 1 if executed one of these, else return 0.
     */

    if (strbcmp(command, "env") || strbcmp(command, "printenv")) {
        register char **p;
    printenv:
        for (p = EnvVector; p && *p; ++p) {
            write(1, *p, (unsigned)strlen(*p));
            write(1, "\r\n", 2);
        }
        return (1);
    }
    if (strbcmp(command, "pwd")) {
        write(1, cur->cwd, (unsigned)strlen(cur->cwd));
        write(1, "\r\n", 2);
        return (1);
    }
    if (strbcmp(command, "set") || strbcmp(command, "setenv")) {
        char dir[100];
        char *v;

        v = getpar(dir);
        if (!dir[0])
            goto printenv;
        EnvPut(dir, v);
        return (1);
    }
    if (strbcmp(command, "unset") || strbcmp(command, "unsetenv")) {
        char dir[100];

        getpar(dir);
        if (!dir[0])
            goto printenv;
        EnvDelete(dir);
        return (1);
    }
    return (0);
}

static char *getpar(char *s)
{
    register char *p;

    *s = 0;
    p  = command;
    while (*p && *p != ' ') /* skip command name */
        ++p;
    while (*p && *p == ' ') /* skip spaces */
        ++p;
    if (!*p) /* return if no parameters */
        return (0);
    while (*p && *p != ' ') /* copy parameter # 1 */
        *s++ = *p++;
    *s = 0;
    if (*p == ' ')
        ++p;
    return (p); /* address of next parameter */
}

static void jobmenu()
{
    register int ch, nh;
    int n, histwid, histrow, histcol, status = 0;
    BOX *box, *curbox;
    char buf[256], buf2[256];

    /* Remove finished background jobs from the list. */
    for (n = 0; n < HISTSZ && job[n].command; ++n)
        if (kill(job[n].pid, 0) < 0) {
            free(job[n].command);
            job[n].command = 0;
            for (ch = n + 1; ch < HISTSZ && job[ch].command; ++ch)
                job[ch - 1] = job[ch];
            job[ch - 1].command = 0;
        }
    histwid = 1;
    for (nh = 0; nh < HISTSZ && job[nh].command; ++nh)
        if ((n = esclen(job[nh].command)) > histwid)
            histwid = n;
    if (!nh) {
        error("No background jobs");
        return;
    }
    histwid += 2 + 7;
    if (histwid < 20)
        histwid = 20;
    else if (histwid > 70)
        histwid = 70;
    histrow = (LINES - nh) / 2;
    histcol = (COLS - 1 - histwid) / 2;

    box = VGetBox(histrow - 2, histcol - 4, nh + 4, histwid + 8);
    VSetDim();
    VStandOut();
    VFillBox(histrow - 2, histcol - 4, nh + 4, histwid + 8, ' ');
    VDrawBox(histrow - 1, histcol - 1, nh + 2, histwid + 2);
    mvcaddstr(histrow - 1, COLS / 2, " Jobs ");

    for (ch = 0; ch < nh; ++ch) {
        sprintf(buf, "[%d]", job[nh - ch - 1].pid);
        VMove(histrow + ch, histcol + 1 + 6 - strlen(buf));
        VPutString(buf);
        VMove(histrow + ch, histcol + 1 + 7);
        putescstr(job[nh - ch - 1].command, histwid - 1);
    }

    VSetNormal();
    VStandEnd();
    ch = 0;
    for (;;) {
        curbox = VGetBox(histrow + nh - ch - 1, histcol, 1, histwid);
        VPrintBox(curbox);
        hidecursor();
        VSync();
        n = KeyGet();
        VUngetBox(curbox);
        VFreeBox(curbox);
        switch (n) {
        default:
            VBeep();
            continue;
        case cntrl(']'): /* redraw screen */
            VRedraw();
            continue;
        case cntrl('C'):
        case cntrl('['):
        case meta('J'): /* f0 */
            ch = -1;
            break;
        case meta('d'): /* down */
            if (--ch < 0)
                ch = nh - 1;
            continue;
        case meta('u'): /* up */
            if (++ch >= nh)
                ch = 0;
            continue;
        }
        break;
    }
    VUngetBox(box);
    VFreeBox(box);
    if (ch < 0)
        return;

    VClear(); /* clear screen */
    VMove(LINES - 1, 0);
    VSync();
    VRestore(); /* restore terminal */
    sprintf(buf, "\1[%d]\2 %s\n", job[ch].pid, job[ch].command);
    VExpandString(buf, buf2);
    write(1, buf2, strlen(buf2));

    /* Put the job into foreground. */
    signal(SIGCHLD, SIG_IGN);
    tcsetpgrp(2, job[ch].pid);
    killpg(job[ch].pid, SIGCONT);

    /* Wait fo the job. */
    waitpid(job[ch].pid, &status, WUNTRACED);

    /* Get back the terminal. */
    tcsetpgrp(2, main_pid);
    signal(SIGCHLD, sigchild);

    if (WIFSTOPPED(status)) {
        /* Job stopped, let it run in background. */
        killpg(job[ch].pid, SIGCONT);
        TtyReset();
    } else {
        /* Job finished, remove it from the history. */
        free(job[ch].command);
        job[ch].command = 0;
        for (n = ch + 1; n < HISTSZ && job[n].command; ++n)
            job[n - 1] = job[n];
        job[n - 1].command = 0;
    }

    TtyReset();
    VReopen();
    VClear();
    if (visualwin) {
        setdir(cur == &left ? &right : &left, 0);
        setdir(cur, 0);
    }
}

void histmenu()
{
    register int ch, nh;
    int n, histwid, histrow, histcol, execit = 0;
    BOX *box, *curbox;

    histwid = 1;
    for (nh = 0; nh < HISTSZ && history[nh]; ++nh)
        if ((n = esclen(history[nh])) > histwid)
            histwid = n;
    if (!nh) {
        error("History is empty");
        return;
    }
    histwid += 2;
    if (histwid < 20)
        histwid = 20;
    else if (histwid > 70)
        histwid = 70;
    histrow = (LINES - nh) / 2;
    histcol = (COLS - 1 - histwid) / 2;

    box = VGetBox(histrow - 2, histcol - 4, nh + 4, histwid + 8);
    VSetDim();
    VStandOut();
    VFillBox(histrow - 2, histcol - 4, nh + 4, histwid + 8, ' ');
    VDrawBox(histrow - 1, histcol - 1, nh + 2, histwid + 2);
    mvcaddstr(histrow - 1, COLS / 2, " History ");
    if (job[0].command)
        mvcaddstr(histrow + nh + 1, COLS / 2, " ^B - Jobs ");

    for (ch = 0; ch < nh; ++ch) {
        VMove(histrow + ch, histcol + 1);
        putescstr(history[nh - ch - 1], histwid - 1);
    }

    VSetNormal();
    VStandEnd();
    ch = 0;
    for (;;) {
        curbox = VGetBox(histrow + nh - ch - 1, histcol, 1, histwid);
        VPrintBox(curbox);
        hidecursor();
        VSync();
        n = KeyGet();
        VUngetBox(curbox);
        VFreeBox(curbox);
        switch (n) {
        default:
            VBeep();
            continue;
        case cntrl(']'): /* redraw screen */
            VRedraw();
            continue;
        case cntrl('J'):
            execit = 0;
            break;
        case cntrl('M'):
            execit = 1;
            break;
        case cntrl('C'):
        case cntrl('['):
        case meta('J'): /* f0 */
            ch = -1;
            break;
        case cntrl('B'): /* jobs */
            VUngetBox(box);
            VFreeBox(box);
            jobmenu();
            return;
        case meta('d'): /* down */
            if (--ch < 0)
                ch = nh - 1;
            continue;
        case meta('u'): /* up */
            if (++ch >= nh)
                ch = 0;
            continue;
        }
        break;
    }
    if (ch >= 0) {
        /* execute command from history */
        strcpy(command, history[ch]);
        cpos = strlen(command);
        if (command[0] && execit)
            execmd(1, 1);
    }
    VUngetBox(box);
    VFreeBox(box);
}

static int esclen(char *str)
{
    register int c, count;

    for (count = 0; (c = CH(*str)); ++count, ++str)
        if (c < ' ' || c == 0177)
            ++count;
        else if (ISC1(c))
            count += 3;
    return (count);
}

static void putescstr(char *str, int maxlen)
{
    register int c;

    if (maxlen <= 0)
        maxlen = 9999;
    for (; (c = CH(*str)); ++str)
        if (c < ' ' || c == 0177) {
            maxlen -= 2;
            if (maxlen < 0)
                break;
            VPutChar('^');
            VPutChar(c ^ '@');
        } else if (ISC1(c)) {
            maxlen -= 4;
            if (maxlen < 0)
                break;
            VPutChar('\\');
            VPutChar(c >> 6 | '0');
            VPutChar((c >> 3 & 7) | '0');
            VPutChar((c & 7) | '0');
        } else {
            maxlen -= 1;
            if (maxlen < 0)
                break;
            VPutChar(c);
        }
}

static void wresccmd(char *str, int n)
{
    char buf[CMDLEN * 2];
    register char *p;
    register int c;

    for (p = buf; --n >= 0; ++str) {
        c = CH(*str);
        if (c < ' ' || c == 0177) {
            *p++ = '^';
            *p++ = c ^ '@';
        } else if (ISC1(c)) {
            *p++ = '\\';
            *p++ = c >> 6 | '0';
            *p++ = (c >> 3 & 7) | '0';
            *p++ = (c & 7) | '0';
        } else
            *p++ = c;
    }
    write(1, buf, (unsigned)(p - buf));
}

static void wrescchar(int c)
{
    char buf[8];
    register char *p;

    p = buf;
    c = CH(c);
    if (c < ' ' || c == 0177) {
        *p++ = '^';
        *p++ = c ^ '@';
    } else if (ISC1(c)) {
        *p++ = '\\';
        *p++ = c >> 6 | '0';
        *p++ = (c >> 3 & 7) | '0';
        *p++ = (c & 7) | '0';
    } else
        *p++ = c;
    write(1, buf, (unsigned)(p - buf));
}

static void wrescback(int c)
{
    c = CH(c);
    if (c < ' ' || c == 0177)
        write(1, "\b\b  \b\b", 6);
    else if (ISC1(c))
        write(1, "\b\b\b\b    \b\b\b\b", 12);
    else
        write(1, "\b \b", 3);
}
