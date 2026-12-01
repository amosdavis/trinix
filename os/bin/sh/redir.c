/* Apply redirections in order and restore the shell's descriptors. */
#include "sh.h"
#include <sys/stat.h>

struct saved_fd {
    int fd, copy, flags;
    struct saved_fd *next;
};

static struct redir_scope *active;

/* Shell bookkeeping descriptors are not part of the command's FD table. */
static struct saved_fd *backup(int fd)
{
    for (struct redir_scope *s = active; s; s = s->outer)
        for (struct saved_fd *p = s->saved; p; p = p->next)
            if (p->copy == fd) return p;
    return 0;
}

static int hold(int fd)
{
    int copy;
    long min = 3;
    for (;;) {
        copy = fcntl(fd, F_DUPFD, min);
        if (copy < 0) return -1;
        int used = 0;
        for (struct redir_scope *s = active; s && !used; s = s->outer)
            for (struct saved_fd *p = s->saved; p; p = p->next)
                if (p->fd == copy) { used = 1; break; }
        if (!used) break;
        close(copy);
        min = (long)copy + 1;
    }
    if (fcntl(copy, F_SETFD, (long)FD_CLOEXEC) == 0) return copy;
    int e = errno;
    close(copy);
    errno = e;
    return -1;
}

static int hide_backup(int fd)
{
    struct saved_fd *s = backup(fd);
    if (!s) return 0;
    int copy = hold(fd);
    if (copy < 0) return -1;
    close(fd);
    s->copy = copy;
    return 0;
}

static int remember(struct redir_scope *scope, int fd)
{
    for (struct saved_fd *p = scope->saved; p; p = p->next)
        if (p->fd == fd) return 0;
    int flags = fcntl(fd, F_GETFD);
    int copy = -1;
    if (flags >= 0) {
        copy = hold(fd);
        if (copy < 0) return -1;
    } else if (errno != EBADF) return -1;
    struct saved_fd *s = xmalloc(sizeof *s);
    s->fd = fd;
    s->copy = copy;
    s->flags = flags;
    s->next = scope->saved;
    scope->saved = s;
    return 0;
}

/* The private directory keeps the file isolated on trinix too, where
 * open does not implement O_EXCL (and openat's atbase is one-shot, so a
 * creating openat cannot work). Unlink the file before using its FD. */
static int herefile(char *body)
{
    char path[] = "/tmp/.sh.XXXXXX";
    if (!mkdtemp(path)) return -1;
    char file[sizeof path + 8];
    snprintf(file, sizeof file, "%s/body", path);
    struct stat named;
    int fd = -1;
    if (lstat(path, &named) == 0 && S_ISDIR(named.st_mode) &&
        named.st_uid == geteuid() && !(named.st_mode & 077)) {
        fd = open(file, O_RDWR | O_CREAT, 0600);
        if (fd >= 0 && unlink(file) < 0) { close(fd); fd = -1; }
    } else errno = EACCES;
    int e = errno;
    rmdir(path);
    if (fd < 0) { errno = e; return -1; }
    long n = strlen(body), at = 0;
    while (at < n) {
        long k = write(fd, body + at, n - at);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) {
            e = k < 0 ? errno : EIO;
            close(fd);
            errno = e;
            return -1;
        }
        at += k;
    }
    if (lseek(fd, 0, SEEK_SET) >= 0) return fd;
    e = errno;
    close(fd);
    errno = e;
    return -1;
}

static int redirect(struct redir *r)
{
    int here = r->kind == R_HEREDOC;
    char *w = here ? (r->quoted ? xstrdup_(r->word) : expand_heredoc(r->word))
                   : expand_one(r->word);
    if (!w) return -1;
    int fd = -1, ok = 0;
    if (r->kind == R_DUPOUT || r->kind == R_DUPIN) {
        if (!strcmp(w, "-")) {
            ok = close(r->fd) == 0 || errno == EBADF;
        } else {
            int src = fd_number(w);
            if (src < 0 || backup(src)) errno = EBADF;
            else ok = dup2(src, r->fd) >= 0;
        }
    } else {
        if (here) fd = herefile(w);
        else {
            int flags = r->kind == R_IN ? O_RDONLY : r->kind == R_OUT ? O_WRONLY | O_CREAT | O_TRUNC :
                        r->kind == R_INOUT ? O_RDWR | O_CREAT : O_WRONLY | O_CREAT | O_APPEND;
            fd = open(w, flags, 0666);
        }
        if (fd >= 0) {
            ok = fd == r->fd || dup2(fd, r->fd) >= 0;
            int e = errno;
            if (fd != r->fd) close(fd);
            errno = e;
        }
    }
    if (!ok) sh_error("%s: %s", here ? "here-document" : w, strerror(errno));
    free(w);
    return ok ? 0 : -1;
}

int redir_begin(struct redir_scope *s, struct redir *r)
{
    s->saved = 0;
    s->outer = active;
    active = s;
    if (r) { fflush(stdout); fflush(stderr); }
    for (; r; r = r->next) {
        if (hide_backup(r->fd) < 0 || remember(s, r->fd) < 0) {
            sh_error("redirection: %s", strerror(errno), 0);
            return -1;
        }
        if (redirect(r) < 0) return -1;
    }
    return 0;
}

void redir_end(struct redir_scope *s, int keep)
{
    if (s->saved) { fflush(stdout); fflush(stderr); }
    while (s->saved) {
        struct saved_fd *p = s->saved;
        s->saved = p->next;
        if (!keep) {
            if (p->copy < 0) close(p->fd);
            else if (dup2(p->copy, p->fd) >= 0) fcntl(p->fd, F_SETFD, (long)p->flags);
        }
        if (p->copy >= 0) close(p->copy);
        free(p);
    }
    active = s->outer;
}

int fd_number(char *s)
{
    int n = 0;
    if (!*s) return -1;
    for (; *s; s++) {
        if (*s < '0' || *s > '9' || n > (2147483647 - (*s - '0')) / 10) return -1;
        n = 10 * n + *s - '0';
    }
    return n;
}

int redir_child(struct redir *r)
{
    /* The child won't return to any of the enclosing scopes. */
    for (struct redir_scope *s = active; s; s = s->outer)
        for (struct saved_fd *p = s->saved; p; p = p->next)
            if (p->copy >= 0) close(p->copy);
    active = 0;
    for (; r; r = r->next) if (redirect(r) < 0) return -1;
    return 0;
}
