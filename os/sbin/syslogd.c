/* syslogd [-l LEVEL] [-o FILE] [-s SIZE] [-n COUNT] - local system log, with one datagram per record.
 * Runs in the foreground for rc.d. SIGHUP reopens, SIGUSR1 rotates. */
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#define SYSLOG_NAMES
#include <syslog.h>
#include <time.h>
#include <unistd.h>
#include <dirent.h>

#define LOGFILE "/var/log/messages"
#define LOCKFILE "/var/run/syslogd.lock"

static volatile sig_atomic_t stopping, reopening, rotating;
static int level = LOG_NOTICE, keep = 4;
static long limit = 1000000, size, retry_at;

static void on_signal(int sig)
{
    if (sig == SIGHUP) reopening = 1;
    else if (sig == SIGUSR1) rotating = 1;
    else stopping = 1;
}

static int open_regular(char *path, int flags)
{
    struct stat st;
    if (lstat(path, &st) == 0) {
        if (!S_ISREG(st.st_mode)) { errno = EINVAL; return -1; }
    } else if (errno != ENOENT) return -1;
    int fd = open(path, O_WRONLY | O_CREAT | O_NONBLOCK | flags, 0600);
    if (fd < 0) return -1;
    if (fstat(fd, &st) < 0 || !S_ISREG(st.st_mode)) {
        close(fd);
        errno = EINVAL;
        return -1;
    }
    return fd;
}

/* Keep the current path intact until the replacement is ready. The
 * hard link preserves the previous generation across the final rename. */
static int rotate(char *path, int fd)
{
    struct stat current, named;
    if (fstat(fd, &current) < 0 || lstat(path, &named) < 0) return -1;
    if (current.st_dev != named.st_dev || current.st_ino != named.st_ino) {
        errno = EBUSY;
        return -1;
    }
    char dir[256], tmp[256], from[256], to[256];
    char *slash = strrchr(path, '/');
    int prefix = slash ? (int)(slash + 1 - path) : 0;
    if (snprintf(dir, sizeof dir, "%.*s.syslog.XXXXXX", prefix, path) >= sizeof dir - 5) {
        errno = ENAMETOOLONG;
        return -1;
    }
    if (!mkdtemp(dir)) return -1;
    snprintf(tmp, sizeof tmp, "%s/log", dir);
    int next = open_regular(tmp, O_APPEND);
    if (next < 0) goto fail;
    for (int i = keep; i > 1; i--) {
        snprintf(from, sizeof from, "%s.%d", path, i - 1);
        snprintf(to, sizeof to, "%s.%d", path, i);
        if (rename(from, to) < 0 && errno != ENOENT) goto fail;
    }
    snprintf(to, sizeof to, "%s.1", path);
    if (unlink(to) < 0 && errno != ENOENT) goto fail;
    if (link(path, to) < 0) goto fail;
    if (rename(tmp, path) < 0) {
        int e = errno;
        /* TFS can fail after removing the destination. Keep the
         * archive even if restoring the live name also fails. */
        if (lstat(path, &named) < 0 && errno == ENOENT) link(to, path);
        errno = e;
        goto fail;
    }
    rmdir(dir);
    return next;
fail:
    {
        int e = errno;
        if (next >= 0) close(next);
        unlink(tmp);
        rmdir(dir);
        errno = e;
        return -1;
    }
}

/* What a rotation cut short leaves (it holds the lock, so none is in
 * progress): its .syslog.XXXXXX directory, and an archive .1 that is
 * still the live log itself (a crash between link and rename). The
 * live name keeps those records either way. */
static void tidy(char *path)
{
    char dir[256], name[300], one[300];
    char *slash = strrchr(path, '/');
    if (!slash) strcpy(dir, ".");
    else if (slash == path) strcpy(dir, "/");
    else snprintf(dir, sizeof dir, "%.*s", (int)(slash - path), path);
    DIR *d = opendir(dir);
    struct dirent *e;
    while (d && (e = readdir(d))) {
        if (strncmp(e->d_name, ".syslog.", 8)) continue;
        snprintf(name, sizeof name, "%s/%s/log", dir, e->d_name);
        unlink(name);
        snprintf(name, sizeof name, "%s/%s", dir, e->d_name);
        rmdir(name);
    }
    if (d) closedir(d);
    struct stat a, b;
    snprintf(one, sizeof one, "%s.1", path);
    if (stat(path, &a) == 0 && stat(one, &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino)
        unlink(one);
}

static long number(char *arg, long max)
{
    if (!*arg) return -1;
    long n = 0;
    for (; *arg; arg++) {
        if (*arg < '0' || *arg > '9') return -1;
        n = n * 10 + *arg - '0';
        if (n > max) return -1;
    }
    return n;
}

static void switch_log(int *out, int next)
{
    struct stat st;
    if (*out >= 0) close(*out);
    *out = next;
    size = fstat(next, &st) == 0 ? st.st_size : 0;
    retry_at = 0;
}

static void roll(char *path, int *out, time_t now)
{
    int next = rotate(path, *out);
    if (next < 0) { perror("syslogd: rotate"); retry_at = now + 60; }
    else switch_log(out, next);
}

static int local_socket(int probe)
{
    struct sockaddr_un sa;
    struct stat st;
    int fd = socket(AF_UNIX, SOCK_DGRAM | SOCK_NONBLOCK, 0);
    if (fd < 0) return -1;
    memset(&sa, 0, sizeof sa);
    sa.sun_family = AF_UNIX;
    strcpy(sa.sun_path, _PATH_LOG);
    socklen_t len = SUN_LEN(&sa);
    struct sockaddr *addr = (struct sockaddr *)&sa;
    if (probe) {
        int r = connect(fd, addr, len);
        close(fd);
        return r;
    }
    /* Only remove a stale socket. The lock serializes our own starts. */
    if (lstat(_PATH_LOG, &st) == 0 && S_ISSOCK(st.st_mode)) {
        if (connect(fd, addr, len) < 0 && errno == ECONNREFUSED &&
            unlink(_PATH_LOG) < 0) goto fail;
    }
    mode_t saved = umask(0111);          /* all users may submit records */
    int r = bind(fd, addr, len);
    umask(saved);
    if (r == 0) return fd;
fail:
    {
        int e = errno;
        close(fd);
        errno = e;
        return -1;
    }
}

/* Replace controls (including embedded newlines) so one sender cannot
 * inject extra log lines. Trim line endings used by text clients. */
static int record(char *path, int *fd, char *msg, long n)
{
    char stamp[32], line[2200];
    int pri = LOG_USER | LOG_NOTICE;
    if (msg[0] == '<') {
        int k = 1, p = 0;
        while (k < n && k <= 3 && msg[k] >= '0' && msg[k] <= '9')
            p = p * 10 + msg[k++] - '0';
        if (k > 1 && k < n && msg[k] == '>' && p <= (LOG_LOCAL7 | LOG_PRIMASK)) {
            pri = p;
            msg += k + 1;
            n -= k + 1;
        }
    }
    if ((pri & LOG_PRIMASK) > level) return 0;
    while (n && (msg[n - 1] == '\r' || msg[n - 1] == '\n')) n--;
    for (long i = 0; i < n; i++)
        if ((unsigned char)msg[i] < 32 || msg[i] == 127) msg[i] = ' ';
    msg[n] = 0;

    time_t now = time(0);
    struct tm tm;
    if (!gmtime_r(&now, &tm) || !strftime(stamp, sizeof stamp, "%FT%TZ", &tm))
        strcpy(stamp, "-");
    long len = snprintf(line, sizeof line, "%s <%d> %s\n", stamp, pri, msg);
    if (limit && size && len > limit - size && now >= retry_at)
        roll(path, fd, now);
    for (long i = 0; i < len;) {
        long k = write(*fd, line + i, len - i);
        if (k < 0 && errno == EINTR) continue;
        if (k <= 0) return -1;
        i += k;
        size += k;
    }
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 2 && !strcmp(argv[1], "-c")) return local_socket(1) < 0;
    char *path = LOGFILE;
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "-o") && i + 1 < argc) path = argv[++i];
        else if (!strcmp(argv[i], "-s") && i + 1 < argc &&
                 (limit = number(argv[i + 1], 1000000000)) >= 0) i++;
        else if (!strcmp(argv[i], "-n") && i + 1 < argc &&
                 (keep = (int)number(argv[i + 1], 9)) > 0) i++;
        else if (!strcmp(argv[i], "-l") && i + 1 < argc) {
            char *name = argv[++i];
            int j = 0;
            while (prioritynames[j].c_name && strcmp(name, prioritynames[j].c_name)) j++;
            level = prioritynames[j].c_val;
            if (level >= 0 && level <= LOG_DEBUG) continue;
            fprintf(stderr, "syslogd: unknown level %s\n", name);
            return 2;
        } else {
            fprintf(stderr, "usage: syslogd [-l LEVEL] [-o FILE] [-s SIZE] [-n COUNT] | -c\n");
            return 2;
        }
    }
    char *base = strrchr(path, '/');
    base = base ? base + 1 : path;
    if (strlen(path) > 253 || strlen(base) > 21) {
        fprintf(stderr, "syslogd: log path is too long for rotation\n");
        return 2;
    }
    int lock = open_regular(LOCKFILE, 0);
    struct flock lk;
    memset(&lk, 0, sizeof lk);
    lk.l_type = F_WRLCK;
    lk.l_whence = SEEK_SET;
    if (lock < 0 || fcntl(lock, F_SETLK, &lk) < 0) { perror(LOCKFILE); return 1; }
    tidy(path);
    int out = -1, initial = open_regular(path, O_APPEND);
    if (initial < 0) { perror(path); return 1; }
    switch_log(&out, initial);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGUSR1, on_signal);
    int sock = local_socket(0);
    if (sock < 0) { perror(_PATH_LOG); return 1; }
    int status = 0, failing = 0;
    while (!stopping) {
        if (reopening) {
            reopening = 0;
            int next = open_regular(path, O_APPEND);
            if (next < 0) perror(path);
            else switch_log(&out, next);
        }
        if (rotating) {
            rotating = 0;
            if (size) roll(path, &out, time(0));
        }
        struct pollfd p = { sock, POLLIN, 0 };
        /* Bound the wait if a signal arrives just before poll. */
        int r = poll(&p, 1, 1000);
        if (r == 0 || (r < 0 && errno == EINTR)) continue;
        if (r < 0) { perror("syslogd: poll"); status = 1; break; }
        char msg[2048];
        long n = recv(sock, msg, sizeof msg - 1, 0);
        if (n < 0 && (errno == EINTR || errno == EAGAIN)) continue;
        if (n < 0) { perror("syslogd: recv"); status = 1; break; }
        /* a failed write (a full disk) loses that record, not the
         * daemon: it is reported once, and again after a success */
        if (n && record(path, &out, msg, n) < 0) {
            if (!failing) perror(path);
            failing = 1;
        } else if (n) failing = 0;
    }
    unlink(_PATH_LOG);                        /* no new senders; then what is queued */
    for (;;) {
        char msg[2048];
        long n = recv(sock, msg, sizeof msg - 1, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        record(path, &out, msg, n);
    }
    close(sock);
    close(out);
    close(lock);
    return status;
}
