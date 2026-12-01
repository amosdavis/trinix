/* sysproc.c - more process calls: descriptor flags, sessions, ids.
 *
 *   65 fcntl(fd, cmd, arg)       F_DUPFD, F_GETFD/F_SETFD (FD_CLOEXEC),
 *                                F_GETFL/F_SETFL (O_NONBLOCK, O_APPEND),
 *                                F_GETLK/F_SETLK/F_SETLKW (flock.c)
 *   66 setsid()                  a new session and process group, no terminal
 *   67 getsid(pid)
 *   68 setresuid(r, e, s)        -1 leaves one as it is
 *   69 setresgid(r, e, s)
 *   70 corelimit(on)             RLIMIT_CORE as on/off; -1 asks
 *   76 rlimit(res, new, old)     getrlimit/setrlimit (fd.c)
 */
#include "kernel.h"
#include "net.h"

#define F_DUPFD 0
#define F_GETFD 1
#define F_SETFD 2
#define F_GETFL 3
#define F_SETFL 4
#define O_APPEND 1024
#define O_NONBLOCK 2048


static long sys_fcntl(long fd, long cmd, long arg)
{
    struct file *f = fd_get(cur->tg, fd);
    if (!f) return -EBADF;
    switch (cmd) {
    case F_DUPFD:
    {
        if (arg < 0 || arg >= cur->tg->nofile_cur) return -EINVAL;
        long r = fd_alloc_from(f, arg);
        if (r >= 0) file_dup(f);
        return r;
    }
    case F_GETFD: return cur->tg->cloexec[fd] ? 1 : 0;
    case F_SETFD: cur->tg->cloexec[fd] = arg % 2 != 0; return 0;
    case F_GETFL: {
        long fl = f->readable && f->writable ? 2 : f->writable ? 1 : 0;
        int nb = f->type == FD_SOCKET ? f->sock->nonblock : f->nonblock;
        if (nb) fl += O_NONBLOCK;
        if (f->append) fl += O_APPEND;
        return fl;
    }
    case 5: case 6: case 7:           /* F_GETLK, F_SETLK, F_SETLKW */
        return flock_fcntl(f, cmd, arg);
    case F_SETFL:
        f->nonblock = (arg / O_NONBLOCK) % 2 != 0;
        if (f->type == FD_SOCKET) f->sock->nonblock = f->nonblock;
        f->append = (arg / O_APPEND) % 2 != 0;
        return 0;
    }
    return -EINVAL;
}

/* the caller leads a new session and process group, without a
 * controlling terminal; not for a process group leader */
static long sys_setsid(void)
{
    for (int i = 0; i < NPROC; i++)
        if (proc[i].state != P_UNUSED && proc[i].pgid == cur->pid) return -EPERM;
    cur->sid = cur->pid;
    cur->pgid = cur->pid;
    cur->ctty = -1;
    return cur->pid;
}

/* may an unprivileged process take id v, given its real, effective
 * and saved ids? */
static int may(long v, int r, int e, int s) { return v == -1 || v == r || v == e || v == s; }

static long sys_setresuid(long r, long e, long s)
{
    if (cur->uid != 0 && !(may(r, cur->ruid, cur->uid, cur->suid) &&
                           may(e, cur->ruid, cur->uid, cur->suid) &&
                           may(s, cur->ruid, cur->uid, cur->suid))) return -EPERM;
    if (r != -1) cur->ruid = (int)r;
    if (e != -1) cur->uid = (int)e;
    if (s != -1) cur->suid = (int)s;
    return 0;
}

static long sys_setresgid(long r, long e, long s)
{
    if (cur->uid != 0 && !(may(r, cur->rgid, cur->gid, cur->sgid) &&
                           may(e, cur->rgid, cur->gid, cur->sgid) &&
                           may(s, cur->rgid, cur->gid, cur->sgid))) return -EPERM;
    if (r != -1) cur->rgid = (int)r;
    if (e != -1) cur->gid = (int)e;
    if (s != -1) cur->sgid = (int)s;
    return 0;
}

long sys_proc2(long num, long a1, long a2, long a3)
{
    switch (num) {
    case 65: return sys_fcntl(a1, a2, a3);
    case 66: return sys_setsid();
    case 67: {
        struct proc *p = a1 ? find_pid(a1) : cur;
        return p ? p->sid : -ESRCH;
    }
    case 68: return sys_setresuid(a1, a2, a3);
    case 69: return sys_setresgid(a1, a2, a3);
    case 70: {
        long old = !cur->nocore;
        if (a1 >= 0) cur->nocore = a1 == 0;
        return old;
    }
    case 76: return sys_rlimit(a1, a2, a3);
    }
    return -ENOSYS;
}
