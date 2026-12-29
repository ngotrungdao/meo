#include <dlfcn.h>
#include <signal.h>
#include <pthread.h>
/* OpenSSL 3 public ABI. Keep the module mapped for thread-local destructors. */
struct MeoTlsChannel {
    TlsSocket fd;
    void *lib, *ctx, *ssl;
    void (*freeContext)(void *), (*freeSession)(void *);
    int (*handshake)(void *), (*error)(void *, int), (*shutdownSession)(void *);
    int (*readBytes)(void *, void *, int), (*writeBytes)(void *, const void *, int);
    void (*clearErrors)(void);
    long (*verified)(const void *);
};
static void tlsDispose(MeoTlsChannel *c) {
    if (c->ssl) TLS_DROP(c->freeSession(c->ssl));
    if (c->ctx) TLS_DROP(c->freeContext(c->ctx));
    if (c->lib) TLS_CHECK_DROP(dlclose(c->lib) == 0);
    if (c->fd != TLS_INVALID) {
        if (close(c->fd) == 0) TLS_CHARGE(tlsClosed, 1);
    }
}
static int tlsInit(const MeoTlsOwner *o, MeoTlsChannel *c) {
    c->lib = dlopen("libssl.so.3", RTLD_NOW | RTLD_LOCAL | RTLD_NODELETE);
    if (!c->lib) return -7;
    TLS_REF();
    const void *(*method)(void);
    void *(*context)(const void *), *(*session)(void *);
    int (*roots)(void *), (*load)(void *, const char *, const char *);
    int (*setFd)(void *, int), (*host)(void *, const char *), (*ip)(void *, const char *);
    void *(*param)(void *);
    long (*ctrl)(void *, int, long, void *);
    void (*verify)(void *, int, void *);
#define TLS_LOAD(slot, symbol) if (!(slot = (__typeof__(slot))dlsym(c->lib, #symbol))) return -7
    TLS_LOAD(method, TLS_client_method);
    TLS_LOAD(context, SSL_CTX_new);
    TLS_LOAD(c->freeContext, SSL_CTX_free);
    TLS_LOAD(session, SSL_new);
    TLS_LOAD(c->freeSession, SSL_free);
    TLS_LOAD(verify, SSL_CTX_set_verify);
    TLS_LOAD(roots, SSL_CTX_set_default_verify_paths);
    TLS_LOAD(load, SSL_CTX_load_verify_locations);
    TLS_LOAD(ctrl, SSL_ctrl);
    TLS_LOAD(setFd, SSL_set_fd);
    TLS_LOAD(host, SSL_set1_host);
    TLS_LOAD(param, SSL_get0_param);
    TLS_LOAD(ip, X509_VERIFY_PARAM_set1_ip_asc);
    TLS_LOAD(c->verified, SSL_get_verify_result);
    TLS_LOAD(c->handshake, SSL_connect);
    TLS_LOAD(c->readBytes, SSL_read);
    TLS_LOAD(c->writeBytes, SSL_write);
    TLS_LOAD(c->shutdownSession, SSL_shutdown);
    TLS_LOAD(c->error, SSL_get_error);
    TLS_LOAD(c->clearErrors, ERR_clear_error);
#undef TLS_LOAD
    c->ctx = context(method());
    if (!c->ctx) return -7;
    TLS_REF();
    verify(c->ctx, 1, NULL);
    if ((o->ca[0] ? load(c->ctx, o->ca, NULL) : roots(c->ctx)) != 1) return -160;
    c->ssl = session(c->ctx);
    if (c->ssl) TLS_REF();
    if (!c->ssl || !setFd(c->ssl, c->fd) || !ctrl(c->ssl, 123, 0x303, NULL)) return -7;
    unsigned char addr[16];
    if (inet_pton(AF_INET, o->host, addr) || inet_pton(AF_INET6, o->host, addr)) {
        if (ip(param(c->ssl), o->host) != 1) return -160;
    } else if (host(c->ssl, o->host) != 1 || ctrl(c->ssl, 55, 0, (void *)o->host) != 1) return -160;
    return 0;
}
static int tlsPump(const MeoTlsOwner *o, MeoTlsChannel *c, uint8_t *data, void *cancel) {
    while (tlsRunning(cancel)) {
        c->clearErrors();
        int rc;
        switch (o->action) {
        case 0: rc = c->handshake(c->ssl); break;
        case 1: rc = c->readBytes(c->ssl, data, o->count); break;
        case 2: rc = c->writeBytes(c->ssl, data, o->count); break;
        default: rc = c->shutdownSession(c->ssl); if (!rc) continue; break;
        }
        if (rc > 0) return rc;
        int error = c->error(c->ssl, rc);
        if (error == 6 && o->action == 1) return 0;
        if (error != 2 && error != 3) return c->verified(c->ssl) ? -160 : -6;
        if (!tlsWait(c->fd, error == 3, cancel)) break;
    }
    return -6;
}
static int tlsExecute(const MeoTlsOwner *o, MeoTlsChannel *c, uint8_t *data, void *cancel) {
    if (!o->action) {
        c->fd = tlsDial(o, cancel);
        if (c->fd == TLS_INVALID) return -6;
        if (!o->secure) return 1;
        int result = tlsInit(o, c);
        if (result) return result;
    }
    if (!o->secure) return tlsPlain(c->fd, o->action, data, o->count, cancel);
    sigset_t block, original, pending;
    sigemptyset(&block);
    sigaddset(&block, SIGPIPE);
    if (pthread_sigmask(SIG_BLOCK, &block, &original)) return -6;
    sigpending(&pending);
    int result = tlsPump(o, c, data, cancel);
    if (!sigismember(&pending, SIGPIPE)) {
        struct timespec now = {0};
        while (sigtimedwait(&block, NULL, &now) < 0 && errno == EINTR) {}
    }
    if (pthread_sigmask(SIG_SETMASK, &original, NULL)) abort();
    return result;
}
