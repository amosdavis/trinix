/* signal.c - signal handlers over the kernel's sigaction (35). The
 * trampoline __sigtramp (sys.tas) is where a handler returns to. */
#include <signal.h>
#include <unistd.h>

long _sigaction(long sig, long handler, long tramp);
void __sigtramp(void);

sighandler_t signal(int sig, sighandler_t h)
{
    long old = _sigaction(sig, (long)h, (long)__sigtramp);
    return old == -1 ? SIG_ERR : (sighandler_t)old;
}

int sigaction(int sig, struct sigaction *act, struct sigaction *old)
{
    long prev;
    if (act) prev = _sigaction(sig, (long)act->sa_handler, (long)__sigtramp);
    else {
        prev = _sigaction(sig, 0, (long)__sigtramp);    /* read: set back below */
        if (prev != -1) _sigaction(sig, prev, (long)__sigtramp);
    }
    if (prev == -1) return -1;
    if (old) { old->sa_handler = (sighandler_t)prev; old->sa_mask = 0; old->sa_flags = SA_RESTART; }
    return 0;
}

int raise(int sig) { return kill(getpid(), sig); }
int sigemptyset(sigset_t *s) { *s = 0; return 0; }
int sigaddset(sigset_t *s, int sig) { return 0; }

int killpg(int pgrp, int sig) { return kill(-pgrp, sig); }
