/* signal.c - POSIX-style signals.
 *
 * A pending signal is acted on when the process is about to return to
 * user mode (trap() calls deliver_signals). A user handler runs on the
 * user stack: the kernel saves the trap frame there, pushes the signal
 * number as the handler's argument and points lr at the trampoline the
 * C library registered (it executes TRAP 36, sigreturn). Interrupted
 * blocking calls restart, because their pc still points at the TRAP.
 */
#include "kernel.h"

static int default_ignore(int sig) { return sig == SIGCHLD || sig == SIGCONT || sig == SIGWINCH; }

/* a signal for a process goes to one of its threads: the leader while
 * it runs, else the first thread that stays */
static struct proc *sig_target(struct proc *p)
{
    struct tgroup *g = p->tg;
    struct proc *lead = find_pid(p->pid);
    if (lead && lead->tg == g && lead->state != P_ZOMBIE && !lead->tkill) return lead;
    for (int i = 0; i < NPROC; i++)
        if (proc[i].tg == g && proc[i].state != P_ZOMBIE && proc[i].state != P_UNUSED && !proc[i].tkill)
            return &proc[i];
    return p;
}

void send_sig(struct proc *p, int sig)
{
    if (sig <= 0 || sig >= NSIG || p->state == P_UNUSED || !p->tg) return;
    p = sig_target(p);
    if (p->state == P_ZOMBIE) return;
    if (sig != SIGKILL && p->tg->sighand[sig] == SIG_IGN_K) return;
    if (sig != SIGKILL && p->tg->sighand[sig] == SIG_DFL_K && default_ignore(sig)) return;
    if (p->pid == 1 && p->tg->sighand[sig] == SIG_DFL_K) return;   /* init survives */
    p->sigpend[sig] = 1;
    if (sig == SIGKILL) p->killed = SIGKILL;
    if (p->state == P_SLEEPING) {
        p->state = P_RUNNABLE;
        p->wake = 0;
    }
}

int do_kill(int pid, int sig)
{
    if (sig < 0 || sig >= NSIG) return -EINVAL;
    if (pid > 0) {
        struct proc *p = find_pid(pid);
        if (!p || (p->state == P_ZOMBIE && !p->tg)) return -ESRCH;   /* a leader gone, threads left: alive */
        if (p->pid == 1 && sig == SIGKILL) return -EPERM;
        if (cur->uid != 0 && p->ruid != cur->ruid) return -EPERM;
        if (sig) send_sig(p, sig);
        return 0;
    }
    int pgid = pid == 0 ? cur->pgid : -pid, n = 0;
    for (int i = 0; i < NPROC; i++) {
        struct proc *p = &proc[i];
        if (p->state == P_UNUSED || p->state == P_ZOMBIE || p->pid == 1) continue;
        if (pid == -1 ? p == cur : p->pgid != pgid) continue;
        if (cur->uid != 0 && p->ruid != cur->ruid) continue;
        if (sig) send_sig(p, sig);
        n++;
    }
    return n ? 0 : -ESRCH;
}

void kill_pgrp(int pgid, int sig) { do_kill(-pgid, sig); }

/* act on one pending signal; returns 1 when the process exited */
int deliver_signals(void)
{
    struct proc *p = cur;
    for (int sig = 1; sig < NSIG; sig++) {
        if (!p->sigpend[sig]) continue;
        p->sigpend[sig] = 0;
        long h = sig == SIGKILL ? SIG_DFL_K : p->tg->sighand[sig];
        if (h == SIG_IGN_K) continue;
        if (h == SIG_DFL_K) {
            if (default_ignore(sig) || p->pid == 1) continue;
            if (sig_core(sig)) {
                char *core = core_dump(sig, 0, 0);
                if (core) {
                    kprintf("%s[%d]: signal %d, core dumped to %s\n", p->name, p->pid, sig, core);
                    do_exit(-(sig + 128));            /* +128: core dumped */
                    return 1;
                }
            }
            do_exit(-sig);
            return 1;
        }
        if (arch_sig_push(p, (int)sig, h) < 0) {        /* mtrap.c */
            kprintf("%s[%d]: bad stack for signal %d\n", p->name, p->pid, sig);
            do_exit(-SIGSEGV);
            return 1;
        }
        arch_pt_load(p->tg->pt);
        return 0;
    }
    return 0;
}

int sig_pending(struct proc *p)
{
    for (int sig = 1; sig < NSIG; sig++) if (p->sigpend[sig]) return 1;
    return 0;
}

/* sigaction(sig, handler, trampoline) -> previous handler */
long sys_sigaction(long sig, long handler, long tramp)
{
    if (sig <= 0 || sig >= NSIG || sig == SIGKILL || sig == SIGSTOP) return -EINVAL;
    long old = cur->tg->sighand[sig];
    cur->tg->sighand[sig] = handler;
    if (handler != SIG_DFL_K && handler != SIG_IGN_K) cur->tg->sigtramp = tramp;
    return old;
}

/* sigreturn: the registers the handler interrupted (mtrap.c) */
long sys_sigreturn(void)
{
    if (arch_sig_pop(cur) < 0) do_exit(-SIGSEGV);
    return 0;
}

void sig_exec_reset(struct proc *p)
{
    for (int s = 0; s < NSIG; s++)
        if (p->tg->sighand[s] != SIG_IGN_K) p->tg->sighand[s] = SIG_DFL_K;
}
