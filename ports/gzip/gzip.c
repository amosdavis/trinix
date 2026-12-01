/* gzip - compress files in the gzip format (RFC 1952), with zlib.
 *
 *   gzip [-cdfhklnNqtvV1-9] [file...]     gunzip = gzip -d, zcat = gzip -dc
 *
 * trinix files are trytes, the gzip format is bytes: what gets
 * compressed is the byte view of the file (<tbytes.h>): text is its
 * UTF-8, so a text file's .gz is the one a binary machine would make;
 * negative trytes take 4-byte sequences no text uses. A .gz file itself
 * holds one byte (0..255) per tryte. Written for trinix (see TRINIX.md).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <time.h>
#include <utime.h>
#include <errno.h>
#include <sys/stat.h>
#include <tbytes.h>
#include "zlib.h"

#define CHUNK 2187                          /* compressed data, bytes */
#define VBUF 19683                          /* uncompressed data, trytes */

static int decomp, tostdout, force, keep, list, noname = 0, savename = 0, quiet, test, verbose;
static int level = 6, status;
static char *prog = "gzip";
static long tot_in, tot_out;                /* of the last file, bytes */

static void warn(char *file, char *msg)
{
    if (!quiet) fprintf(stderr, "%s: %s: %s\n", prog, file, msg);
}

static void fail(char *file, char *msg)
{
    fprintf(stderr, "%s: %s: %s\n", prog, file, msg);
    status = 1;
}

static void usage(void)
{
    fprintf(stderr, "usage: %s [-cdfhklnNqtvV1-9] [file...]\n", prog);
    exit(1);
}

static void help(void)
{
    printf("usage: %s [-cdfhklnNqtvV1-9] [file...]\n"
           "  -c  write to standard output, keep the files\n"
           "  -d  decompress (gunzip)       -t  test the compressed files\n"
           "  -f  force: overwrite, compress links and terminals\n"
           "  -k  keep the input files      -l  list sizes and names\n"
           "  -n  do not save or restore the name and time\n"
           "  -N  save or restore the name and time (the default saves them)\n"
           "  -q  quiet                     -v  verbose\n"
           "  -1 .. -9  fast .. best compression (default 6)\n"
           "trinix files are trytes; their byte view is compressed (see <tbytes.h>).\n", prog);
    exit(0);
}

/* The byte view (<tbytes.h>), done here in big blocks with plain read
 * and write: tb_read and tb_write work a tryte at a time, and stdout
 * is line buffered, which costs more than inflate itself. The bytes
 * are the same: a tryte v >= 0 is the UTF-8 of v, v < 0 the 4-byte
 * sequence of 0x10000 - v; a byte that starts no valid sequence is a
 * tryte of its own value, and a sequence cut at the end of the stream
 * is written byte by byte. */
static char vbuf[VBUF];                     /* trytes read or to write */
static long vpos, vlen;                     /* reading: vbuf[vpos..vlen) */
static unsigned char cut[8];                /* writing: a sequence not yet whole */
static int ncut;

static int write_all(int fd, char *p, long n)
{
    while (n > 0) {
        long k = write(fd, p, n);
        if (k <= 0) return -1;
        p += k;
        n -= k;
    }
    return 0;
}

/* up to n bytes (n >= 4) of the byte view of fd: 0 at the end, -1 on error */
static long read_view(int fd, unsigned char *b, long n)
{
#ifndef __trivm__
    return read(fd, b, n);                   /* a byte machine: the view is the file */
#endif
    char *p = (char *)b, *end = p + n;       /* char: no mod-256 wrap on a store */
    char *t = vbuf + vpos, *tend = vbuf + vlen, *lim;
    long c, k;
    while (end - p >= 4) {
        if (t == tend) {
            k = read(fd, vbuf, VBUF);
            if (k < 0) return -1;
            if (k == 0) break;
            t = vbuf;
            tend = vbuf + k;
        }
        k = (end - p) / 4;                    /* trytes that surely fit */
        lim = tend - t < k ? tend : t + k;
        while (t < lim) {
            while (lim - t >= 4) {                /* ASCII, four per round */
                if (t[0] >= 128 || t[0] < 0) break;
                p[0] = t[0];
                if (t[1] >= 128 || t[1] < 0) { t += 1; p += 1; break; }
                p[1] = t[1];
                if (t[2] >= 128 || t[2] < 0) { t += 2; p += 2; break; }
                p[2] = t[2];
                if (t[3] >= 128 || t[3] < 0) { t += 3; p += 3; break; }
                p[3] = t[3];
                t += 4;
                p += 4;
            }
            if (t == lim) break;
            c = *t++;
            if (c < 128 && c >= 0) *p++ = c;
            else if (c >= 0) {
                if (c < 2048) {                 /* two bytes: Cyrillic, Greek... */
                    p[0] = 0xC0 + c / 64;
                    p[1] = 0x80 + c % 64;
                    p += 2;
                } else {                        /* three */
                    p[0] = 0xE0 + c / 4096;
                    p[1] = 0x80 + c / 64 % 64;
                    p[2] = 0x80 + c % 64;
                    p += 3;
                }
            } else {                            /* four: 0x10000 - c, below 0x40000 */
                c = 0x10000 - c;
                p[0] = 0xF0;
                p[1] = 0x80 + c / 4096 % 64;
                p[2] = 0x80 + c / 64 % 64;
                p[3] = 0x80 + c % 64;
                p += 4;
            }
        }
    }
    vpos = t - vbuf;
    vlen = tend - vbuf;
    return p - (char *)b;
}

/* the sequence at b (n bytes): its length and *t; 0 when it might go on
 * past n; -1 when b[0] starts no valid sequence (as in tbytes.c) */
static int seq(const unsigned char *b, long n, long *t)
{
    int c = b[0], len, i;
    long v;
    if (c < 0x80) { *t = c; return 1; }
    if (c >= 0xC2 && c < 0xE0) { len = 2; v = c - 0xC0; }
    else if (c >= 0xE0 && c < 0xF0) { len = 3; v = c - 0xE0; }
    else if (c == 0xF0) { len = 4; v = 0; }
    else return -1;
    for (i = 1; i < len; i++) {
        if (i >= n) return 0;
        if (b[i] < 0x80 || b[i] > 0xBF) return -1;
        v = v * 64 + b[i] - 0x80;
    }
    if (len == 3 && (v < 0x800 || v > 9841)) return -1;   /* overlong, no tryte */
    if (len == 4) {
        if (v <= 0x10000 || v > 0x10000 + 9841) return -1;
        v = 0x10000 - v;
    }
    *t = v;
    return len;
}

/* write vbuf up to o in whole disk blocks (BUFSIZ, a multiple of 3):
 * the kernel then copies words and fills each block once. The rest
 * moves to the front; returns where the buffer goes on, 0 on error. */
static char *flush_view(int fd, char *o)
{
    long n = o - vbuf, k = n - n % BUFSIZ;
    if (write_all(fd, vbuf, k) < 0) return 0;
    memcpy(vbuf, vbuf + k, n - k);
    return vbuf + (n - k);
}

/* n bytes as trytes to fd (buffered in vbuf; write_end flushes) */
static int write_view(int fd, const unsigned char *b, long n)
{
    const unsigned char *p = b, *end = b + n, *lim;
    char *o = vbuf + vlen, *oend = vbuf + VBUF;
    long t;
    int len;
#ifndef __trivm__
    (void)p; (void)end; (void)lim; (void)t; (void)len; (void)oend;
    return write_all(fd, (char *)b, n);      /* a byte machine: the view is the file */
#endif
    if (oend - o < 8) {
        if ((o = flush_view(fd, o)) == 0) return -1;
    }
    if (ncut) {                               /* finish the cut sequence first */
        unsigned char tmp[8];
        int m = ncut, k = 0, pos = 0;
        memcpy(tmp, cut, m);
        while (k < 4 && k < n) { tmp[m + k] = b[k]; k++; }
        ncut = 0;
        while (pos < m) {
            int have = m + k - pos < 4 ? m + k - pos : 4;
            len = seq(tmp + pos, have, &t);
            if (len == 0) {                   /* still cut: b is all in tmp */
                ncut = m + k - pos;
                memcpy(cut, tmp + pos, ncut);
                vlen = o - vbuf;
                return 0;
            }
            if (len < 0) { t = tmp[pos]; len = 1; }
            *o++ = (char)t;
            pos += len;
        }
        p = b + (pos - m);
    }
    while (p < end) {
        if (oend - o < 8) {
            if ((o = flush_view(fd, o)) == 0) return -1;
        }
        lim = end - p < oend - o ? end : p + (oend - o);
        while (lim - p >= 4) {                /* ASCII, four per round */
            if (p[0] >= 0x80) break;
            o[0] = p[0];
            if (p[1] >= 0x80) { p += 1; o += 1; break; }
            o[1] = p[1];
            if (p[2] >= 0x80) { p += 2; o += 2; break; }
            o[2] = p[2];
            if (p[3] >= 0x80) { p += 3; o += 3; break; }
            o[3] = p[3];
            p += 4;
            o += 4;
        }
        while (p < lim && *p < 0x80) *o++ = (char)*p++;   /* ASCII */
        if (p == lim) continue;
        long r = end - p;
        if (r >= 4) {                         /* whole valid sequences inline */
            long b1 = p[1] - 0x80, b2 = p[2] - 0x80, b3 = p[3] - 0x80;
            t = p[0];
            if (t >= 0xC2 && t < 0xE0) {
                if (b1 >= 0 && b1 < 64) {
                    *o++ = (char)((t - 0xC0) * 64 + b1);
                    p += 2;
                    continue;
                }
            } else if (t >= 0xE0 && t < 0xF0) {
                if (b1 >= 0 && b1 < 64 && b2 >= 0 && b2 < 64) {
                    t = (t - 0xE0) * 4096 + b1 * 64 + b2;
                    if (t >= 0x800 && t <= 9841) {
                        *o++ = (char)t;
                        p += 3;
                        continue;
                    }
                }
            } else if (t == 0xF0) {
                if (b1 >= 0 && b1 < 64 && b2 >= 0 && b2 < 64 && b3 >= 0 && b3 < 64) {
                    t = b1 * 4096 + b2 * 64 + b3;
                    if (t > 0x10000 && t <= 0x10000 + 9841) {
                        *o++ = (char)(0x10000 - t);
                        p += 4;
                        continue;
                    }
                }
            }
        }
        len = seq(p, r < 4 ? r : 4, &t);
        if (len == 0) {                       /* cut by the end of b */
            ncut = (int)r;
            memcpy(cut, p, ncut);
            break;
        }
        if (len < 0) { t = *p; len = 1; }
        *o++ = (char)t;
        p += len;
    }
    vlen = o - vbuf;
    return 0;
}

/* the end: what is buffered, and a cut sequence byte by byte */
static int write_end(int fd, int whole)
{
    char c[8];
    int i, r = write_all(fd, vbuf, vlen);
    vlen = 0;
    if (whole) {
        for (i = 0; i < ncut; i++) c[i] = (char)cut[i];
        if (r == 0) r = write_all(fd, c, ncut);
    }
    ncut = 0;
    return r;
}

/* the input file (trytes) -> deflate -> the output (bytes) */
static int compress_stream(FILE *in, FILE *out, char *name, long mtime)
{
    static unsigned char ib[VBUF], ob[VBUF];
    unsigned char hname[256];
    gz_header h;
    z_stream z;
    int flush, ret, ifd = fileno(in), ofd = fileno(out);
    vpos = vlen = 0;
    fflush(out);
    memset(&z, 0, sizeof z);
    memset(&h, 0, sizeof h);
    if (deflateInit2(&z, level, Z_DEFLATED, 31, 8, Z_DEFAULT_STRATEGY) != Z_OK) return -1;
    if (!noname && name) {                       /* name and time in the header */
        long k = 0;
        for (char *p = name; *p && k < 250; p++) {
            unsigned char e[4];
            int m = tb_encode(*p, e);
            for (int i = 0; i < m && k < 250; i++) hname[k++] = e[i];
        }
        hname[k] = 0;
        h.name = hname;
        h.time = mtime;
    }
    h.os = 3;                                    /* "Unix" */
    deflateSetHeader(&z, &h);
    do {
        long n = read_view(ifd, ib, VBUF);
        if (n < 0) { deflateEnd(&z); return -1; }
        flush = n == 0 ? Z_FINISH : Z_NO_FLUSH;
        z.next_in = ib;
        z.avail_in = (unsigned)n;
        do {
            z.next_out = ob;
            z.avail_out = VBUF;
            ret = deflate(&z, flush);
            long have = VBUF - z.avail_out;
            if (have && write_all(ofd, (char *)ob, have) < 0) { deflateEnd(&z); return -1; }
        } while (z.avail_out == 0);
    } while (flush != Z_FINISH);
    tot_in = z.total_in;
    tot_out = z.total_out;
    deflateEnd(&z);
    return ret == Z_STREAM_END ? 0 : -1;
}

/* bytes -> inflate -> trytes; members follow one another. out may be 0
 * (test). Returns 0, or -1 with *why set. */
static int decompress_stream(FILE *in, FILE *out, char **why, char *oname, long *mtime)
{
    static unsigned char ob[VBUF];
    unsigned char ib[CHUNK], hname[256];
    gz_header h;
    z_stream z;
    int ret = Z_OK, members = 0, ofd = out ? fileno(out) : -1;
    long n = 0;
    vlen = 0;
    ncut = 0;
    if (out) fflush(out);
    memset(&z, 0, sizeof z);
    tot_in = tot_out = 0;
    if (inflateInit2(&z, 31) != Z_OK) { *why = "out of memory"; return -1; }
    for (;;) {
        memset(&h, 0, sizeof h);
        h.name = hname;
        h.name_max = sizeof hname - 1;
        hname[0] = 0;
        inflateGetHeader(&z, &h);
        do {
            if (z.avail_in == 0) {
                n = (long)fread(ib, 1, CHUNK, in);
                if (ferror(in)) { *why = "read error"; goto bad; }
                z.next_in = ib;
                z.avail_in = (unsigned)n;
                if (n == 0) {
                    if (members) goto done;      /* clean end after a member */
                    *why = "unexpected end of file";
                    goto bad;
                }
            }
            for (int i = 0; i < (int)z.avail_in; i++)          /* bytes, not trytes */
                if (z.next_in[i] > 255 || z.next_in[i] < 0) { *why = "not in gzip format"; goto bad; }
            do {
                z.next_out = ob;
                z.avail_out = VBUF;
                ret = inflate(&z, Z_NO_FLUSH);
                if (ret == Z_NEED_DICT || ret == Z_DATA_ERROR || ret == Z_MEM_ERROR) {
                    *why = z.msg ? z.msg : "invalid compressed data";
                    if (!members && z.total_in < 2) *why = "not in gzip format";
                    goto bad;
                }
                long have = VBUF - z.avail_out;
                if (out && have && write_view(ofd, ob, have) < 0) { *why = "write error"; goto bad; }
            } while (z.avail_out == 0 && ret != Z_STREAM_END);
        } while (ret != Z_STREAM_END);
        members++;
        tot_in += z.total_in;
        tot_out += z.total_out;
        if (members == 1) {
            if (oname && h.done > 0 && hname[0]) {
                long k = 0;
                for (long i = 0; hname[i] && k < 250; i++) oname[k++] = (char)hname[i];
                oname[k] = 0;
            }
            if (mtime) *mtime = h.time;
        }
        /* more input: another member, or trailing zeros / garbage */
        if (z.avail_in == 0) {
            n = (long)fread(ib, 1, CHUNK, in);
            z.next_in = ib;
            z.avail_in = (unsigned)n;
            if (n == 0) break;
        }
        if (z.next_in[0] != 0x1f) {
            warn("input", "trailing garbage ignored");
            if (!status) status = 2;
            break;
        }
        inflateReset(&z);
    }
done:
    inflateEnd(&z);
    if (out && write_end(ofd, 1) < 0) { *why = "write error"; return -1; }
    return 0;
bad:
    inflateEnd(&z);
    if (out) write_end(ofd, 0);               /* what was decoded, as before */
    return -1;
}

static int has_suffix(char *name)
{
    long n = (long)strlen(name);
    if (n > 3 && !strcmp(name + n - 3, ".gz")) return 3;
    if (n > 4 && !strcmp(name + n - 4, ".tgz")) return 4;
    if (n > 2 && !strcmp(name + n - 2, ".z")) return 2;
    return 0;
}

static void ratio(char *file, long in, long out, char *target)
{
    long r = in ? (in - out) * 1000 / in : 0;      /* tenths of a percent */
    if (verbose) {
        fprintf(stderr, "%s:\t%s%ld.%ld%%", file, r < 0 ? "-" : "", (r < 0 ? -r : r) / 10, (r < 0 ? -r : r) % 10);
        if (target) fprintf(stderr, " -- %s %s", keep || tostdout ? "created" : "replaced with", target);
        fputc('\n', stderr);
    }
}

static void copy_meta(char *from, char *to, long mtime)
{
    struct stat sb;
    struct utimbuf u;
    if (stat(from, &sb) < 0) return;
    chmod(to, sb.st_mode & 07777);
    u.actime = sb.st_atime;
    u.modtime = mtime >= 0 ? mtime : sb.st_mtime;
    utime(to, &u);
}

static void do_list(char *file, FILE *in)
{
    static int header;
    char *why = "";
    long mtime = 0;
    char oname[256] = "";
    if (decompress_stream(in, 0, &why, oname, &mtime) < 0) { fail(file, why); return; }
    if (!header++) printf("%10s %10s  ratio  uncompressed_name\n", "compressed", "uncompressed");
    long r = tot_out ? (tot_out - tot_in) * 1000 / tot_out : 0;
    char name[256];
    snprintf(name, sizeof name, "%s", file);
    long n = (long)strlen(name), k = has_suffix(name);
    if (k) name[n - k] = 0;
    printf("%10ld %10ld %4ld.%ld%%  %s\n", tot_in, tot_out, r / 10, (r < 0 ? -r : r) % 10, name);
}

static void do_file(char *file)
{
    struct stat sb;
    char target[300], oname[256] = "";
    char *why = "";
    long mtime = -1;
    FILE *in, *out;
    int stdio_in = !strcmp(file, "-");
    if (stdio_in) {
        in = stdin;
        if (!decomp && !test && !list && !force && isatty(1)) {
            fprintf(stderr, "%s: compressed data not written to a terminal (use -f to force)\n", prog);
            status = 1;
            return;
        }
        if ((decomp || test || list) && !force && isatty(0)) {
            fprintf(stderr, "%s: compressed data not read from a terminal (use -f to force)\n", prog);
            status = 1;
            return;
        }
        if (list) { do_list("stdin", in); return; }
        if (decomp || test) {
            if (decompress_stream(in, test ? 0 : stdout, &why, 0, 0) < 0) fail("stdin", why);
        } else if (compress_stream(in, stdout, 0, 0) < 0) fail("stdin", "compression failed");
        else ratio("stdin", tot_in, tot_out, 0);
        fflush(stdout);
        return;
    }
    if (lstat(file, &sb) < 0) { fail(file, strerror(errno)); return; }
    if (S_ISDIR(sb.st_mode)) { warn(file, "is a directory -- ignored"); if (!status) status = 2; return; }
    if (!S_ISREG(sb.st_mode) && !force) { warn(file, "not a regular file -- ignored"); if (!status) status = 2; return; }
    in = fopen(file, "r");
    if (!in) { fail(file, strerror(errno)); return; }
    if (list) { do_list(file, in); fclose(in); return; }
    if (test) {
        if (decompress_stream(in, 0, &why, 0, 0) < 0) fail(file, why);
        else if (verbose) fprintf(stderr, "%s:\tOK\n", file);
        fclose(in);
        return;
    }
    long n = (long)strlen(file), k = has_suffix(file);
    if (decomp) {
        if (!k && !tostdout) { warn(file, "unknown suffix -- ignored"); if (!status) status = 2; fclose(in); return; }
        snprintf(target, sizeof target, "%.*s%s", (int)(n - k), file, k == 4 ? ".tar" : "");
    } else {
        if (k && !tostdout && !force) { warn(file, "already has a .gz suffix -- unchanged"); if (!status) status = 2; fclose(in); return; }
        snprintf(target, sizeof target, "%s.gz", file);
    }
    if (tostdout) out = stdout;
    else {
        if (!force && access(target, F_OK) == 0) {
            fprintf(stderr, "%s: %s already exists (use -f to overwrite)\n", prog, target);
            status = 1;
            fclose(in);
            return;
        }
        out = fopen(target, "w");
        if (!out) { fail(target, strerror(errno)); fclose(in); return; }
    }
    int bad;
    if (decomp) {
        bad = decompress_stream(in, out, &why, savename ? oname : 0, &mtime) < 0;
    } else {
        char *base = strrchr(file, '/');
        bad = compress_stream(in, out, base ? base + 1 : file, sb.st_mtime) < 0;
        why = "compression failed";
    }
    fclose(in);
    if (tostdout) { fflush(stdout); if (bad) fail(file, why); return; }
    if (fclose(out) != 0) bad = 1, why = "write error";
    if (bad) { fail(file, why); unlink(target); return; }
    if (decomp && savename && oname[0] && !strchr(oname, '/')) {   /* -N: the stored name */
        char dir[300], named[600];
        char *slash = strrchr(target, '/');
        snprintf(dir, sizeof dir, "%.*s", slash ? (int)(slash - target + 1) : 0, target);
        snprintf(named, sizeof named, "%s%s", dir, oname);
        if (strcmp(named, target) && rename(target, named) == 0) snprintf(target, sizeof target, "%s", named);
    }
    copy_meta(file, target, decomp && savename ? mtime : -1);
    if (decomp) ratio(file, tot_out, tot_in, target);
    else ratio(file, tot_in, tot_out, target);
    if (!keep) unlink(file);
}

int main(int argc, char **argv)
{
    int i, files = 0;
    char *base = strrchr(argv[0], '/');
    base = base ? base + 1 : argv[0];
    if (!strcmp(base, "gunzip")) { prog = "gunzip"; decomp = 1; }
    if (!strcmp(base, "zcat")) { prog = "zcat"; decomp = 1; tostdout = 1; }
    for (i = 1; i < argc; i++) {
        char *a = argv[i];
        if (!strcmp(a, "--")) { i++; break; }
        if (a[0] != '-' || !a[1]) break;
        if (a[1] == '-') {
            if (!strcmp(a, "--stdout") || !strcmp(a, "--to-stdout")) tostdout = 1;
            else if (!strcmp(a, "--decompress") || !strcmp(a, "--uncompress")) decomp = 1;
            else if (!strcmp(a, "--force")) force = 1;
            else if (!strcmp(a, "--keep")) keep = 1;
            else if (!strcmp(a, "--list")) list = 1;
            else if (!strcmp(a, "--test")) test = 1;
            else if (!strcmp(a, "--quiet")) quiet = 1;
            else if (!strcmp(a, "--verbose")) verbose = 1;
            else if (!strcmp(a, "--fast")) level = 1;
            else if (!strcmp(a, "--best")) level = 9;
            else if (!strcmp(a, "--no-name")) noname = 1, savename = 0;
            else if (!strcmp(a, "--name")) noname = 0, savename = 1;
            else if (!strcmp(a, "--help")) help();
            else if (!strcmp(a, "--version")) { printf("%s (trinix) with zlib %s\n", prog, zlibVersion()); return 0; }
            else usage();
            continue;
        }
        for (char *p = a + 1; *p; p++) {
            switch (*p) {
            case 'c': tostdout = 1; break;
            case 'd': decomp = 1; break;
            case 'f': force = 1; break;
            case 'h': help(); break;
            case 'k': keep = 1; break;
            case 'l': list = 1; break;
            case 'n': noname = 1; savename = 0; break;
            case 'N': noname = 0; savename = 1; break;
            case 'q': quiet = 1; break;
            case 't': test = 1; break;
            case 'v': verbose = 1; break;
            case 'V': printf("%s (trinix) with zlib %s\n", prog, zlibVersion()); return 0;
            default:
                if (*p >= '1' && *p <= '9') level = *p - '0';
                else usage();
            }
        }
    }
    if (tostdout) keep = 1;
    for (; i < argc; i++, files++) do_file(argv[i]);
    if (!files) do_file("-");
    return status;
}
