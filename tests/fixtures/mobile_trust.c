/* Inspect installed provider setup without resolving a host, connecting or
   scheduling work. A missing native provider must leave no channel behind. */
#define MEO_TLS_AUDIT
#include <stdbool.h>
#include "tls/native/common.h"
#ifdef __APPLE__
#include "tls/native/macos/provider.h"
#else
#include "tls/native/linux/provider.h"
#endif
#include "tls/native/channel.h"

int main(void) {
    const char *paths[] = {"", "/meo-no-such-directory/roots.pem"};
    for (unsigned i = 0; i < 2; ++i) {
        uint8_t *handle = meoTlsCreate("example.invalid", 443, true, paths[i]);
        if (!handle) return 1;
        MeoTlsOwner *owner = (MeoTlsOwner *)handle;
        int ok = owner->secure && !strcmp(owner->ca, paths[i]);
#ifdef __APPLE__
        if (i && tlsMacRoots(owner->channel, paths[i])) ok = 0;
#else
        /* Probe only provider initialization. tlsExecute would dial first. */
        int result = tlsInit(owner, owner->channel);
#ifdef __ANDROID__
        if (result != -7 || owner->channel->lib) ok = 0;
#else
        if (i ? result != -160 : !owner->channel->ssl) ok = 0;
#endif
#endif
        meoTlsFree(handle);
        if (!ok || tlsActive || tlsAcquired != i + 1 || tlsReleased != tlsAcquired ||
            tlsOpened || tlsClosed || tlsStarted || tlsFinished) return 2;
    }
#ifdef __ANDROID__
    puts("OpenSSL 3 unavailable, two channels released");
#else
    puts("offline trust options, two channels released");
#endif
    return 0;
}
