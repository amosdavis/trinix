/* tls.h - a TLS 1.3 client for trinix on the crypto port (TRINIX.md).
 *
 *   struct tls_ca *ca = tls_ca_new();
 *   tls_ca_load(ca, "/etc/ssl/certs/ca-certificates.crt");
 *   struct tls *t = tls_new(&io, ca, "example.com", 1);
 *   if (tls_handshake(t) < 0) ... t->err
 *   tls_write(t, buf, n); n = tls_read(t, buf, sizeof buf);
 *   tls_close(t);
 *
 * X25519 key exchange, TLS_CHACHA20_POLY1305_SHA256 and
 * TLS_AES_128_GCM_SHA256, server certificates checked against the CA
 * set (RSA PKCS#1 v1.5 and PSS, ECDSA P-256/P-384, Ed25519; names, dates,
 * basic constraints, key usage). The bytes go through io, which the
 * caller provides (plain sockets in tlsget.c, Tryton's sockets in
 * tytls.c). */
#ifndef TLS_H
#define TLS_H
#ifdef __trivm__
#pragma trc byte_char
#endif

struct tls_io {
    void *arg;
    long (*recv)(void *arg, unsigned char *buf, long n);       /* > 0, 0 at the end, < 0 an error */
    long (*send)(void *arg, const unsigned char *buf, long n); /* > 0, < 0 an error */
};

/* what went wrong */
enum { TLS_OK, TLS_EIO, TLS_EEOF, TLS_EPROTO, TLS_EALERT, TLS_EVERIFY, TLS_ECLOSED };
struct tls_err {
    int kind;
    int code;                   /* EVERIFY: OpenSSL's verify code; EALERT: the alert */
    char reason[48];            /* OpenSSL's reason name: CERTIFICATE_VERIFY_FAILED, ... */
    char msg[200];              /* EVERIFY: the verify message */
};

struct tls_ca;
struct tls_ca *tls_ca_new(void);
long tls_ca_load(struct tls_ca *ca, const char *path);     /* certificates added, or -1 */
long tls_ca_count(struct tls_ca *ca);
void tls_ca_free(struct tls_ca *ca);

struct tls;
struct tls *tls_new(struct tls_io *io, struct tls_ca *ca, const char *host, int verify);
int tls_handshake(struct tls *t);                           /* 0, or -1: tls_error() */
long tls_read(struct tls *t, unsigned char *buf, long n);   /* > 0, 0 at the end, -1 */
long tls_write(struct tls *t, const unsigned char *buf, long n);   /* n, or -1 */
void tls_close(struct tls *t);                              /* sends close_notify */
void tls_free(struct tls *t);                               /* t and its buffers (0: nothing) */
struct tls_err *tls_error(struct tls *t);
const char *tls_suite(struct tls *t);                       /* "TLS_AES_128_GCM_SHA256" */
void tls_offer(struct tls *t, int suite);                   /* offer only this suite (0x1301, 0x1303) */

/* the random source: the crypto port's genrandom() */
void tls_random(unsigned char *buf, long n);

#endif
