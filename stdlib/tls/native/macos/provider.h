#include <Network/Network.h>
#include <Security/Security.h>
#include <dispatch/dispatch.h>
/* A serial queue owns state updates. No callback refers to a Meo local.
   Terminal cancellation and operation completion are separate barriers. */
struct MeoTlsChannel {
    nw_connection_t connection;
    dispatch_queue_t queue;
    dispatch_semaphore_t ready, stopped, done;
    CFArrayRef roots;
    int connected, result, eof;
};

static void tlsDispose(MeoTlsChannel *c) {
    if (c->connection) {
        nw_connection_force_cancel(c->connection);
        dispatch_semaphore_wait(c->stopped, DISPATCH_TIME_FOREVER);
        dispatch_sync(c->queue, ^{});
        nw_release(c->connection);
        TLS_CHARGE(tlsClosed, 1);
    }
    if (c->queue) TLS_DROP(dispatch_release(c->queue));
    if (c->ready) TLS_DROP(dispatch_release(c->ready));
    if (c->stopped) TLS_DROP(dispatch_release(c->stopped));
    if (c->done) TLS_DROP(dispatch_release(c->done));
    if (c->roots) TLS_DROP(CFRelease(c->roots));
}
static int tlsMacWait(MeoTlsChannel *c, dispatch_semaphore_t event, void *cancel) {
    while (dispatch_semaphore_wait(event, dispatch_time(DISPATCH_TIME_NOW, 25 * NSEC_PER_MSEC))) {
        if (!tlsRunning(cancel)) {
            nw_connection_force_cancel(c->connection);
            dispatch_semaphore_wait(event, DISPATCH_TIME_FOREVER);
            return 0;
        }
    }
    return 1;
}
static int tlsMacRoots(MeoTlsChannel *c, const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return 0;
    uint8_t bytes[16384];
    size_t n = fread(bytes, 1, sizeof bytes, file);
    int valid = feof(file) && !ferror(file);
    fclose(file);
    if (!valid || !n) return 0;
    CFDataRef data = CFDataCreate(NULL, bytes, n);
    if (!data) return 0;
    TLS_REF();
    SecExternalFormat format = kSecFormatX509Cert;
    SecExternalItemType kind = kSecItemTypeCertificate;
    OSStatus result = SecItemImport(data, NULL, &format, &kind, 0, NULL, NULL, &c->roots);
    if (c->roots) TLS_REF();
    TLS_DROP(CFRelease(data));
    return result == errSecSuccess && c->roots && CFArrayGetCount(c->roots) > 0;
}
static int tlsMacStart(const MeoTlsOwner *o, MeoTlsChannel *c, void *cancel) {
    c->queue = dispatch_queue_create("meo.transport", DISPATCH_QUEUE_SERIAL);
    c->ready = dispatch_semaphore_create(0);
    c->stopped = dispatch_semaphore_create(0);
    c->done = dispatch_semaphore_create(0);
    if (c->queue) TLS_REF();
    if (c->ready) TLS_REF();
    if (c->stopped) TLS_REF();
    if (c->done) TLS_REF();
    if (!c->queue || !c->ready || !c->stopped || !c->done) return -7;
    if (*o->ca && !tlsMacRoots(c, o->ca)) return -160;
    nw_endpoint_t endpoint = nw_endpoint_create_host(o->host, o->service);
    if (!endpoint) return -6;
    TLS_REF();
    nw_parameters_configure_protocol_block_t setup = NW_PARAMETERS_DISABLE_PROTOCOL;
    if (o->secure) setup = NW_PARAMETERS_DEFAULT_CONFIGURATION;
    nw_parameters_configure_protocol_block_t custom = ^(nw_protocol_options_t opts) {
        sec_protocol_options_t options = nw_tls_copy_sec_protocol_options(opts);
        TLS_REF();
        sec_protocol_options_set_verify_block(options, ^(sec_protocol_metadata_t metadata,
                sec_trust_t trust, sec_protocol_verify_complete_t complete) {
            SecTrustRef ref = sec_trust_copy_ref(trust);
            if (ref) TLS_REF();
            bool ok = ref && !SecTrustSetAnchorCertificates(ref, c->roots) &&
                !SecTrustSetAnchorCertificatesOnly(ref, true) && SecTrustEvaluateWithError(ref, NULL);
            if (ref) TLS_DROP(CFRelease(ref));
            complete(ok);
        }, c->queue);
        TLS_DROP(sec_release(options));
    };
    if (c->roots) setup = custom;
    nw_parameters_t params = nw_parameters_create_secure_tcp(setup, NW_PARAMETERS_DEFAULT_CONFIGURATION);
    if (params) {
        TLS_REF();
        c->connection = nw_connection_create(endpoint, params);
        if (c->connection) TLS_CHARGE(tlsOpened, 1);
        TLS_DROP(nw_release(params));
    }
    TLS_DROP(nw_release(endpoint));
    if (!c->connection) return -7;
    nw_connection_set_queue(c->connection, c->queue);
    nw_connection_set_state_changed_handler(c->connection, ^(nw_connection_state_t state, nw_error_t error) {
        if (state == nw_connection_state_cancelled) {
            dispatch_semaphore_signal(c->ready);
            dispatch_semaphore_signal(c->stopped);
        } else if (state == nw_connection_state_ready || state == nw_connection_state_failed ||
                   state == nw_connection_state_waiting) {
            if (!c->connected) c->connected = state == nw_connection_state_ready ? 1 :
                (error && nw_error_get_error_domain(error) == nw_error_domain_tls ? -160 : -6);
            dispatch_semaphore_signal(c->ready);
        }
    });
    nw_connection_start(c->connection);
    if (!tlsMacWait(c, c->ready, cancel)) return -6;
    return c->connected;
}
static int tlsExecute(const MeoTlsOwner *o, MeoTlsChannel *c, uint8_t *data, void *cancel) {
    if (!o->action) return tlsMacStart(o, c, cancel);
    if (o->action == 1) {
        if (c->eof) return 0;
        nw_connection_receive(c->connection, 1, o->count, ^(dispatch_data_t chunk,
                nw_content_context_t ctx, bool final, nw_error_t error) {
            c->result = -6;
            if (!error) {
                c->eof = final;
                if (chunk) {
                    const void *bytes = NULL;
                    size_t size = 0;
                    dispatch_data_t flat = dispatch_data_create_map(chunk, &bytes, &size);
                    if (flat) TLS_REF();
                    if (flat && size <= (size_t)o->count) {
                        if (size) memcpy(data, bytes, size);
                        c->result = (int)size;
                    }
                    if (flat) TLS_DROP(dispatch_release(flat));
                } else if (final) c->result = 0;
            }
            dispatch_semaphore_signal(c->done);
        });
    } else {
        dispatch_data_t body = NULL;
        if (o->action == 2) {
            body = dispatch_data_create(data, o->count, NULL, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
            if (!body) return -7;
            TLS_REF();
        }
        nw_connection_send(c->connection, body,
            body ? NW_CONNECTION_DEFAULT_MESSAGE_CONTEXT : NW_CONNECTION_FINAL_MESSAGE_CONTEXT,
            true, ^(nw_error_t error) {
                c->result = error ? -6 : o->count;
                dispatch_semaphore_signal(c->done);
            });
        if (body) TLS_DROP(dispatch_release(body));
    }
    return tlsMacWait(c, c->done, cancel) ? c->result : -6;
}
