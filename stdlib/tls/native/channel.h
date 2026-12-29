#ifdef MEO_TLS_AUDIT
static unsigned tlsAcquired, tlsReleased, tlsActive, tlsPeak;
#endif
static void meoTlsFree(uint8_t *handle) {
    MeoTlsOwner *o = (MeoTlsOwner *)handle;
    if (!o) return;
    if (o->channel) {
        tlsDispose(o->channel);
        free(o->channel);
#ifdef MEO_TLS_AUDIT
        ++tlsReleased;
        if (!tlsActive--) abort();
#endif
    }
    free(o);
}
static uint8_t *meoTlsCreate(const char *host, int64_t port, _Bool secure, const char *ca) {
    if (!host || !*host || strlen(host) > 253 || !ca || strlen(ca) > 4095 || port < 1 || port > 65535) return NULL;
    MeoTlsOwner *o = calloc(1, sizeof *o);
    if (!o) return NULL;
    strcpy(o->host, host);
    strcpy(o->ca, ca);
    snprintf(o->service, sizeof o->service, "%d", (int)port);
    o->secure = secure;
    o->channel = calloc(1, sizeof *o->channel);
    if (!o->channel) { free(o); return NULL; }
#ifndef __APPLE__
    o->channel->fd = TLS_INVALID;
#endif
#ifdef _WIN32
    if (secure) {
        o->channel->buffers = calloc(1, sizeof *o->channel->buffers);
        if (!o->channel->buffers) { free(o->channel); free(o); return NULL; }
    }
#endif
#ifdef MEO_TLS_AUDIT
    ++tlsAcquired;
    if (++tlsActive > tlsPeak) tlsPeak = tlsActive;
#endif
    return (uint8_t *)o;
}
static int64_t meoTlsPrepare(void *p, int64_t action, int64_t count) {
    MeoTlsOwner *o = p;
    if (!o || action < 0 || action > 3 || count < 1 || count > 16384) return -6;
    o->action = (int)action;
    o->count = (int)count;
    return 0;
}
static int64_t meoTlsWork(uint8_t *data, int64_t n, const uint8_t *handle, void *cancel) {
    const MeoTlsOwner *o = (const MeoTlsOwner *)handle;
    if (!o || o->count != n || !tlsRunning(cancel)) return -6;
    TLS_CHARGE(tlsStarted, 1);
    TLS_CHARGE(tlsBorrowed, n);
    int64_t result = tlsExecute(o, o->channel, data, cancel);
    TLS_CHARGE(tlsReturned, n);
    TLS_CHARGE(tlsFinished, 1);
    return result;
}
#undef TLS_CHARGE
#undef TLS_REF
#undef TLS_DROP
#undef TLS_CHECK_DROP
