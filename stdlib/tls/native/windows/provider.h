#define SECURITY_WIN32
#include <security.h>
#include <schannel.h>
#include <wincrypt.h>

typedef struct {
    uint8_t cipher[65536], plain[16384], record[32768];
} TlsWindowsBuffers;

struct MeoTlsChannel {
    TlsSocket fd;
    HMODULE security;
    PSecurityFunctionTableW api;
    CredHandle cred;
    CtxtHandle ctx;
    int wsa, credentials, context, used, start, left;
    SecPkgContext_StreamSizes sizes;
    wchar_t name[254];
    TlsWindowsBuffers *buffers;
};
static void tlsDispose(MeoTlsChannel *c) {
    if (c->context) TLS_CHECK_DROP(c->api->DeleteSecurityContext(&c->ctx) == SEC_E_OK);
    if (c->credentials) TLS_CHECK_DROP(c->api->FreeCredentialsHandle(&c->cred) == SEC_E_OK);
    if (c->security) TLS_CHECK_DROP(FreeLibrary(c->security));
    if (c->fd != TLS_INVALID) tlsWindowsClose(c->fd);
    if (c->wsa) TLS_CHECK_DROP(WSACleanup() == 0);
    free(c->buffers);
}

/* Custom trust uses an exclusive, in-memory root store. Never import a
   caller-supplied certificate into a persistent Windows store. */
static int tlsWindowsTrust(MeoTlsChannel *c, const char *path) {
    HMODULE lib = LoadLibraryExW(L"crypt32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return 0;
    TLS_REF();
    int trusted = 0;
    HCERTSTORE store = NULL;
    HCERTCHAINENGINE engine = NULL;
    PCCERT_CONTEXT peer = NULL;
    PCCERT_CHAIN_CONTEXT chain = NULL;
    FILE *file = NULL;
    wchar_t name[4096];
    DWORD length = sizeof c->buffers->record;
#define TLS_CERT(fn) __typeof__(&fn) p##fn = (__typeof__(&fn))GetProcAddress(lib,#fn); if (!p##fn) goto cleanup
    TLS_CERT(CertOpenStore);
    TLS_CERT(CertCloseStore);
    TLS_CERT(CryptStringToBinaryA);
    TLS_CERT(CertAddEncodedCertificateToStore);
    TLS_CERT(CertCreateCertificateChainEngine);
    TLS_CERT(CertFreeCertificateChainEngine);
    TLS_CERT(CertGetCertificateChain);
    TLS_CERT(CertVerifyTimeValidity);
    TLS_CERT(CertFreeCertificateChain);
    TLS_CERT(CertVerifyCertificateChainPolicy);
    TLS_CERT(CertFreeCertificateContext);
#undef TLS_CERT
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, name, 4096)) goto cleanup;
    file = _wfopen(name, L"rb");
    if (!file) goto cleanup;
    size_t n = fread(c->buffers->plain, 1, sizeof c->buffers->plain, file);
    if (!n || !feof(file) || ferror(file) ||
        !pCryptStringToBinaryA((char *)c->buffers->plain, (DWORD)n, CRYPT_STRING_BASE64HEADER,
                               c->buffers->record, &length, NULL, NULL)) goto cleanup;
    store = pCertOpenStore(CERT_STORE_PROV_MEMORY, 0, 0, 0, NULL);
    if (store) TLS_REF();
    if (!store || !pCertAddEncodedCertificateToStore(store, X509_ASN_ENCODING, c->buffers->record, length,
                                                      CERT_STORE_ADD_NEW, NULL)) goto cleanup;
    CERT_CHAIN_ENGINE_CONFIG config = {0};
    config.cbSize = sizeof config;
    config.hExclusiveRoot = store;
    if (!pCertCreateCertificateChainEngine(&config, &engine)) goto cleanup;
    TLS_REF();
    if (c->api->QueryContextAttributesW(&c->ctx, SECPKG_ATTR_REMOTE_CERT_CONTEXT, &peer) != SEC_E_OK) goto cleanup;
    TLS_REF();
    if (pCertVerifyTimeValidity(NULL, peer->pCertInfo)) goto cleanup;
    CERT_CHAIN_PARA options = {0};
    options.cbSize = sizeof options;
    char *usage = szOID_PKIX_KP_SERVER_AUTH;
    options.RequestedUsage.Usage.cUsageIdentifier = 1;
    options.RequestedUsage.Usage.rgpszUsageIdentifier = &usage;
    if (!pCertGetCertificateChain(engine, peer, NULL, peer->hCertStore, &options,
                                   CERT_CHAIN_CACHE_ONLY_URL_RETRIEVAL, NULL, &chain)) goto cleanup;
    TLS_REF();
    SSL_EXTRA_CERT_CHAIN_POLICY_PARA ssl = {0};
    ssl.cbSize = sizeof ssl;
    ssl.dwAuthType = AUTHTYPE_SERVER;
    ssl.pwszServerName = c->name;
    CERT_CHAIN_POLICY_PARA policy = {0};
    policy.cbSize = sizeof policy;
    policy.pvExtraPolicyPara = &ssl;
    CERT_CHAIN_POLICY_STATUS result = {0};
    result.cbSize = sizeof result;
    trusted = pCertVerifyCertificateChainPolicy(CERT_CHAIN_POLICY_SSL, chain, &policy, &result) && !result.dwError;
cleanup:
    if (file) fclose(file);
    if (chain) TLS_DROP(pCertFreeCertificateChain(chain));
    if (peer) TLS_CHECK_DROP(pCertFreeCertificateContext(peer));
    if (engine) TLS_DROP(pCertFreeCertificateChainEngine(engine));
    if (store) TLS_CHECK_DROP(pCertCloseStore(store, 0));
    TLS_CHECK_DROP(FreeLibrary(lib));
    return trusted;
}

static int tlsFill(MeoTlsChannel *c, void *cancel) {
    if (c->used >= (int)sizeof c->buffers->cipher) return 0;
    int n = tlsPlain(c->fd, 1, c->buffers->cipher + c->used, (int)sizeof c->buffers->cipher - c->used, cancel);
    if (n <= 0) return 0;
    c->used += n;
    return 1;
}
static void tlsExtra(MeoTlsChannel *c, SecBuffer *buffers, int n) {
    for (int i = 0; i < n; ++i) {
        if (buffers[i].BufferType == SECBUFFER_EXTRA && buffers[i].cbBuffer <= (ULONG)c->used) {
            int extra = (int)buffers[i].cbBuffer;
            memmove(c->buffers->cipher, c->buffers->cipher + c->used - extra, extra);
            c->used = extra;
            return;
        }
    }
    c->used = 0;
}
static int tlsHandshake(MeoTlsChannel *c, void *cancel, int closing) {
    ULONG flags = ISC_REQ_SEQUENCE_DETECT | ISC_REQ_REPLAY_DETECT | ISC_REQ_CONFIDENTIALITY |
                  ISC_REQ_EXTENDED_ERROR | ISC_REQ_ALLOCATE_MEMORY | ISC_REQ_STREAM;
    while (tlsRunning(cancel)) {
        SecBuffer input[2] = {{(ULONG)c->used, SECBUFFER_TOKEN, c->buffers->cipher}, {0}};
        SecBuffer token = {0, SECBUFFER_TOKEN, NULL};
        SecBufferDesc in = {SECBUFFER_VERSION, 2, input};
        SecBufferDesc out = {SECBUFFER_VERSION, 1, &token};
        ULONG attr = 0;
        TimeStamp expiry;
        SECURITY_STATUS status = c->api->InitializeSecurityContextW(&c->cred, c->context ? &c->ctx : NULL,
            c->name, flags, 0, SECURITY_NATIVE_DREP, c->context && !closing ? &in : NULL, 0,
            &c->ctx, &out, &attr, &expiry);
        if (!c->context && (status >= 0 || SecIsValidHandle(&c->ctx))) {
            c->context = 1;
            TLS_REF();
        }
        if (token.pvBuffer) TLS_REF();
        int sent = !token.cbBuffer || tlsPlain(c->fd, 2, token.pvBuffer, token.cbBuffer, cancel) == (int)token.cbBuffer;
        if (token.pvBuffer) TLS_CHECK_DROP(c->api->FreeContextBuffer(token.pvBuffer) == SEC_E_OK);
        if (!sent) return -6;
        if (closing) return status == SEC_E_OK || status == SEC_I_CONTEXT_EXPIRED ? 0 : -6;
        if (status != SEC_E_INCOMPLETE_MESSAGE) tlsExtra(c, input, 2);
        if (status == SEC_E_OK) return 1;
        if (status != SEC_I_CONTINUE_NEEDED && status != SEC_E_INCOMPLETE_MESSAGE) return -160;
        if ((!c->used || status == SEC_E_INCOMPLETE_MESSAGE) && !tlsFill(c, cancel)) return -6;
    }
    return -6;
}
static int tlsWindowsStart(const MeoTlsOwner *o, MeoTlsChannel *c, void *cancel) {
    c->security = LoadLibraryExW(L"secur32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!c->security) return -7;
    TLS_REF();
    INIT_SECURITY_INTERFACE_W init = (INIT_SECURITY_INTERFACE_W)GetProcAddress(c->security, "InitSecurityInterfaceW");
    if (!init || !(c->api = init()) || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
            o->host, -1, c->name, 254)) return -7;
    SCHANNEL_CRED settings = {0};
    settings.dwVersion = SCHANNEL_CRED_VERSION;
    settings.dwFlags = SCH_CRED_NO_DEFAULT_CREDS | SCH_USE_STRONG_CRYPTO |
        (o->ca[0] ? SCH_CRED_MANUAL_CRED_VALIDATION : SCH_CRED_AUTO_CRED_VALIDATION);
    TimeStamp expiry;
    if (c->api->AcquireCredentialsHandleW(NULL, UNISP_NAME_W, SECPKG_CRED_OUTBOUND, NULL,
            &settings, NULL, NULL, &c->cred, &expiry) != SEC_E_OK) return -7;
    c->credentials = 1;
    TLS_REF();
    SecInvalidateHandle(&c->ctx);
    int status = tlsHandshake(c, cancel, 0);
    if (status < 0) return status;
    if (o->ca[0] && !tlsWindowsTrust(c, o->ca)) return -160;
    if (c->api->QueryContextAttributesW(&c->ctx, SECPKG_ATTR_STREAM_SIZES, &c->sizes) != SEC_E_OK) return -6;
    return 1;
}

static int tlsExecute(const MeoTlsOwner *o, MeoTlsChannel *c, uint8_t *data, void *cancel) {
    if (!o->action) {
        WSADATA info;
        if (WSAStartup(MAKEWORD(2,2), &info)) return -7;
        c->wsa = 1;
        TLS_REF();
        c->fd = tlsDial(o, cancel);
        if (c->fd == TLS_INVALID) return -6;
        return o->secure ? tlsWindowsStart(o, c, cancel) : 1;
    }
    if (!o->secure) return tlsPlain(c->fd, o->action, data, o->count, cancel);
    if (o->action == 3) {
        DWORD stop = SCHANNEL_SHUTDOWN;
        SecBuffer token = {sizeof stop, SECBUFFER_TOKEN, &stop};
        SecBufferDesc packet = {SECBUFFER_VERSION, 1, &token};
        if (c->api->ApplyControlToken(&c->ctx, &packet) != SEC_E_OK) return -6;
        return tlsHandshake(c, cancel, 1);
    }
    SecBuffer b[4] = {0};
    SecBufferDesc message = {SECBUFFER_VERSION, 4, b};
    if (o->action == 2) {
        ULONG head = c->sizes.cbHeader, tail = c->sizes.cbTrailer, n = o->count;
        if (n > c->sizes.cbMaximumMessage || (size_t)head + n + tail > sizeof c->buffers->record) return -6;
        memcpy(c->buffers->record + head, data, n);
        b[0] = (SecBuffer){head, SECBUFFER_STREAM_HEADER, c->buffers->record};
        b[1] = (SecBuffer){n, SECBUFFER_DATA, c->buffers->record + head};
        b[2] = (SecBuffer){tail, SECBUFFER_STREAM_TRAILER, c->buffers->record + head + n};
        if (c->api->EncryptMessage(&c->ctx, 0, &message, 0) != SEC_E_OK) return -6;
        int total = (int)(b[0].cbBuffer + b[1].cbBuffer + b[2].cbBuffer);
        return tlsPlain(c->fd, 2, c->buffers->record, total, cancel) == total ? o->count : -6;
    }
    while (!c->left && tlsRunning(cancel)) {
        if (!c->used && !tlsFill(c, cancel)) return -6;
        memset(b, 0, sizeof b);
        b[0] = (SecBuffer){(ULONG)c->used, SECBUFFER_DATA, c->buffers->cipher};
        SECURITY_STATUS status = c->api->DecryptMessage(&c->ctx, &message, 0, NULL);
        if (status == SEC_E_INCOMPLETE_MESSAGE) {
            if (!tlsFill(c, cancel)) return -6;
            continue;
        }
        if (status == SEC_I_CONTEXT_EXPIRED) return 0;
        if (status == SEC_I_RENEGOTIATE) {
            tlsExtra(c, b, 4);
            if (tlsHandshake(c, cancel, 0) != 1 || (o->ca[0] && !tlsWindowsTrust(c, o->ca))) return -160;
            continue;
        }
        if (status != SEC_E_OK) return -6;
        for (int i = 0; i < 4; ++i) if (b[i].BufferType == SECBUFFER_DATA && b[i].cbBuffer) {
            if (b[i].cbBuffer > sizeof c->buffers->plain || c->left) return -6;
            memcpy(c->buffers->plain, b[i].pvBuffer, b[i].cbBuffer);
            c->start = 0;
            c->left = b[i].cbBuffer;
        }
        tlsExtra(c, b, 4);
    }
    int n = c->left < o->count ? c->left : o->count;
    memcpy(data, c->buffers->plain + c->start, n);
    c->start += n;
    c->left -= n;
    return n;
}
