/* inet4/udp.h - datagram sockets: UDP, and raw IP for ping (part of
 * inet4.c, included there).
 *
 * A datagram socket keeps up to NDQ received datagrams; more are
 * dropped, as UDP allows. A raw socket (root only) sends a payload of
 * its protocol (the kernel adds the IP header) and receives whole IP
 * packets, header included, as Linux's raw sockets do.
 */

#define NDG  16
#define NDQ  6
#define DGMAX 1500

struct dgram { long len, addr, port; u8 data[DGMAX]; };
static struct dpcb {
    int used, raw;
    long proto, laddr, lport, raddr, rport;
    struct socket *sock;
    int qh, qn;
    struct dgram q[NDQ];
} *dgs;                                         /* NDG of them, in frames of their own (mod_init) */
static long next_udp = 49152;

static struct dpcb *dpcb(struct socket *s) { return (struct dpcb *)s->pcb; }

static int dg_create(struct socket *s, int raw)
{
    for (int i = 0; i < NDG; i++)
        if (!dgs[i].used) {
            struct dpcb *d = &dgs[i];
            kmemset((char *)d, 0, sizeof(struct dpcb) - sizeof d->q);
            d->used = 1;
            d->raw = raw;
            d->proto = raw ? s->proto : IPPROTO_UDP;
            d->sock = s;
            s->pcb = d;
            return 0;
        }
    return -ENOBUFS;
}

static int udp_port_used(long port)
{
    for (int i = 0; i < NDG; i++) if (dgs[i].used && !dgs[i].raw && dgs[i].lport == port) return 1;
    return 0;
}

static int dg_bind(struct socket *s, long addr, long port)
{
    struct dpcb *d = dpcb(s);
    if (d->lport) return -EINVAL;
    if (!d->raw) {
        if (port && udp_port_used(port)) return -EADDRINUSE;
        if (!port) {
            for (int k = 0; k < 16384 && udp_port_used(next_udp); k++)
                next_udp = next_udp == 65535 ? 49152 : next_udp + 1;
            port = next_udp;
            next_udp = next_udp == 65535 ? 49152 : next_udp + 1;
        }
    }
    d->laddr = addr;
    d->lport = d->raw ? 1 : port;
    return 0;
}

static int dg_connect(struct socket *s, long addr, long port)
{
    struct dpcb *d = dpcb(s);
    if (!d->lport) dg_bind(s, 0, 0);
    d->raddr = addr;
    d->rport = port;
    return 0;
}

static long dg_send(struct socket *s, u8 *buf, long n, int to, long addr, long port)
{
    struct dpcb *d = dpcb(s);
    if (!to) {
        if (!d->raddr) return -EDESTADDRREQ;
        addr = d->raddr;
        port = d->rport;
    }
    if (!d->lport) dg_bind(s, 0, 0);
    long src = d->laddr && d->laddr != BCAST ? d->laddr : src_for(addr);
    if (d->raw) {
        if (n > 1480) return -EMSGSIZE;
        kmemcpy(obuf + 20, buf, n);
        return ip_send(src, addr, d->proto, n);
    }
    if (n > 1472) return -EMSGSIZE;
    if (!port) return -EINVAL;
    u8 *p = obuf + 20;
    put16(p, d->lport);
    put16(p + 2, port);
    put16(p + 4, n + 8);
    put16(p + 6, 0);
    kmemcpy(p + 8, buf, n);
    long c = net_csum_fold(net_csum(p, n + 8, pseudo(src, addr, IPPROTO_UDP, n + 8)));
    put16(p + 6, c ? c : 65535);
    long r = ip_send(src, addr, IPPROTO_UDP, n + 8);
    return r < 0 ? r : n;
}

static void dg_queue(struct dpcb *d, u8 *data, long n, long addr, long port)
{
    if (d->qn == NDQ || n > DGMAX) return;        /* full: dropped */
    struct dgram *g = &d->q[(d->qh + d->qn++) % NDQ];
    g->len = n;
    g->addr = addr;
    g->port = port;
    kmemcpy(g->data, data, n);
    sock_wakeup(d->sock);
}

static long dg_recv(struct socket *s, u8 *buf, long n, char *a, long *alen, long flags)
{
    struct dpcb *d = dpcb(s);
    if (!d->qn) return -EAGAIN;
    struct dgram *g = &d->q[d->qh];
    if (n > g->len) n = g->len;                    /* the rest of it is lost */
    kmemcpy(buf, g->data, n);
    sin_put(a, alen, g->addr, g->port);
    if (!(flags & 2)) { d->qh = (d->qh + 1) % NDQ; d->qn--; }   /* MSG_PEEK keeps it */
    return n;
}

static long dg_poll(struct socket *s) { return (dpcb(s)->qn ? POLLIN : 0) | POLLOUT; }

static void dg_close(struct socket *s)
{
    struct dpcb *d = dpcb(s);
    if (d) d->used = 0;
    s->pcb = 0;
}

static int dg_getname(struct socket *s, char *a, long *alen, int peer)
{
    struct dpcb *d = dpcb(s);
    if (peer && !d->raddr) return -ENOTCONN;
    if (peer) sin_put(a, alen, d->raddr, d->rport);
    else sin_put(a, alen, d->laddr, d->raw ? 0 : d->lport);
    return 0;
}

static void udp_input(long src, long dst, u8 *p, long n, u8 *ip)
{
    if (n < 8) return;
    long len = get16(p + 4), sport = get16(p), dport = get16(p + 2);
    if (len < 8 || len > n) return;
    if (get16(p + 6) && net_csum_fold(net_csum(p, len, pseudo(src, dst, IPPROTO_UDP, len))) != 0) return;
    struct dpcb *best = 0;
    for (int i = 0; i < NDG; i++) {
        struct dpcb *d = &dgs[i];
        if (!d->used || d->raw || d->lport != dport) continue;
        if (d->laddr && d->laddr != dst && dst != BCAST) continue;
        if (d->raddr && (d->raddr != src || d->rport != sport)) continue;
        if (!best || d->raddr) best = d;           /* a connected socket wins */
    }
    if (best) dg_queue(best, p + 8, len - 8, src, sport);
    else if (dst != BCAST) icmp_unreach(ip, 3);
}

static void raw_input(long proto, u8 *ip, long n)
{
    for (int i = 0; i < NDG; i++)
        if (dgs[i].used && dgs[i].raw && dgs[i].proto == proto)
            dg_queue(&dgs[i], ip, n, get32(ip + 12), 0);
}
