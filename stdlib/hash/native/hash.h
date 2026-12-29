#ifndef MEO_STD_HASH_H
#define MEO_STD_HASH_H
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <CommonCrypto/CommonDigest.h>
#else
#include <dlfcn.h>
struct engine_st;
#endif

typedef struct {
    int done;
#ifdef _WIN32
    HMODULE lib;
    BCRYPT_ALG_HANDLE alg;
    BCRYPT_HASH_HANDLE ctx;
    NTSTATUS (WINAPI *close_alg)(BCRYPT_ALG_HANDLE, ULONG);
    NTSTATUS (WINAPI *destroy)(BCRYPT_HASH_HANDLE);
    NTSTATUS (WINAPI *update)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
    NTSTATUS (WINAPI *finish)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
#elif defined(__APPLE__)
    CC_SHA256_CTX ctx;
#else
    void *lib;
    struct evp_md_ctx_st *ctx;
    void (*destroy)(struct evp_md_ctx_st *);
    int (*update)(struct evp_md_ctx_st *, const void *, size_t);
    int (*finish)(struct evp_md_ctx_st *, unsigned char *, unsigned *);
#endif
} MeoDigest;

static void meoDigestClose(uint8_t *raw) {
    MeoDigest *d = (MeoDigest *)raw;
    if (!d) return;
#ifdef _WIN32
    if (d->ctx) d->destroy(d->ctx);
    if (d->alg) d->close_alg(d->alg, 0);
    if (d->lib) FreeLibrary(d->lib);
#elif !defined(__APPLE__)
    if (d->ctx) d->destroy(d->ctx);
    if (d->lib) dlclose(d->lib);
#endif
    free(d);
}

/* Protocol compatibility only. Stage the complete digest before publication. */
static int64_t meoLegacySha1(const void *data, int64_t size, int64_t offset,
                             int64_t n, void *out, int64_t capacity) {
    if (!out || capacity < 20 || offset < 0 || offset > size ||
        n < 0 || n > size - offset || n > UINT32_MAX || (!data && n)) return -1;
    const unsigned char *p = n ? (const unsigned char *)data + offset : (const unsigned char *)"";
    unsigned char sum[20];
#ifdef _WIN32
    HMODULE lib = LoadLibraryExW(L"crypt32.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return -1;
    BOOL (WINAPI *digest)(ULONG_PTR, unsigned, DWORD, const BYTE *, DWORD, BYTE *, DWORD *);
    digest = (__typeof__(digest))GetProcAddress(lib, "CryptHashCertificate");
    DWORD count = sizeof sum;
    int ok = digest && digest(0, 0x8004, 0, p, (DWORD)n, sum, &count) && count == sizeof sum;
    FreeLibrary(lib);
#elif defined(__APPLE__)
    int ok = CC_SHA1(p, (CC_LONG)n, sum) != NULL;
#else
    void *lib = dlopen("libcrypto.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return -1;
    unsigned char *(*digest)(const unsigned char *, size_t, unsigned char *);
    digest = (__typeof__(digest))dlsym(lib, "SHA1");
    int ok = digest && digest(p, (size_t)n, sum);
    dlclose(lib);
#endif
#ifdef MEO_TEST_LEGACY_DIGEST_FAILURE
    ok = 0;
#endif
    if (!ok) return -1;
    memcpy(out, sum, sizeof sum);
    return 0;
}

static uint8_t *meoDigestOpen(void) {
    MeoDigest *d = calloc(1, sizeof *d);
    if (!d) return NULL;
#ifdef _WIN32
    d->lib = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!d->lib) goto fail;
    NTSTATUS (WINAPI *open_alg)(BCRYPT_ALG_HANDLE *, LPCWSTR, LPCWSTR, ULONG);
    NTSTATUS (WINAPI *create)(BCRYPT_ALG_HANDLE, BCRYPT_HASH_HANDLE *, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
#define MEO_DIGEST_LOAD(slot, name) do { slot = (__typeof__(slot))GetProcAddress(d->lib, name); if (!slot) goto fail; } while (0)
    MEO_DIGEST_LOAD(open_alg, "BCryptOpenAlgorithmProvider");
    MEO_DIGEST_LOAD(create, "BCryptCreateHash");
    MEO_DIGEST_LOAD(d->close_alg, "BCryptCloseAlgorithmProvider");
    MEO_DIGEST_LOAD(d->destroy, "BCryptDestroyHash");
    MEO_DIGEST_LOAD(d->update, "BCryptHashData");
    MEO_DIGEST_LOAD(d->finish, "BCryptFinishHash");
#undef MEO_DIGEST_LOAD
    if (open_alg(&d->alg, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0 ||
        create(d->alg, &d->ctx, NULL, 0, NULL, 0, 0) < 0) goto fail;
#elif defined(__APPLE__)
    if (!CC_SHA256_Init(&d->ctx)) goto fail;
#else
    d->lib = dlopen("libcrypto.so.3", RTLD_NOW | RTLD_LOCAL);
    if (!d->lib) goto fail;
    struct evp_md_ctx_st *(*create)(void);
    const struct evp_md_st *(*sha)(void);
    int (*init)(struct evp_md_ctx_st *, const struct evp_md_st *, struct engine_st *);
#define MEO_DIGEST_LOAD(slot, name) do { slot = (__typeof__(slot))dlsym(d->lib, name); if (!slot) goto fail; } while (0)
    MEO_DIGEST_LOAD(create, "EVP_MD_CTX_new");
    MEO_DIGEST_LOAD(d->destroy, "EVP_MD_CTX_free");
    MEO_DIGEST_LOAD(sha, "EVP_sha256");
    MEO_DIGEST_LOAD(init, "EVP_DigestInit_ex");
    MEO_DIGEST_LOAD(d->update, "EVP_DigestUpdate");
    MEO_DIGEST_LOAD(d->finish, "EVP_DigestFinal_ex");
#undef MEO_DIGEST_LOAD
    d->ctx = create();
    if (!d->ctx || !init(d->ctx, sha(), NULL)) goto fail;
#endif
    return (uint8_t *)d;
fail:
    meoDigestClose((uint8_t *)d);
    return NULL;
}

static int64_t meoDigestAdd(void *raw, const void *data, int64_t size, int64_t offset, int64_t n) {
    MeoDigest *d = raw;
    if (!d || d->done || offset < 0 || offset > size || n < 0 || n > size-offset) return -1;
    const uint8_t *p = (const uint8_t *)data + offset;
    while (n) {
        uint32_t part = n > INT32_MAX ? INT32_MAX : (uint32_t)n;
#ifdef _WIN32
        int ok = d->update(d->ctx, (PUCHAR)p, part, 0) >= 0;
#elif defined(__APPLE__)
        int ok = CC_SHA256_Update(&d->ctx, p, part);
#else
        int ok = d->update(d->ctx, p, part);
#endif
        if (!ok) { d->done = 1; return -1; }
        n -= part;
        p += part;
    }
    return 0;
}

static int64_t meoDigestFinish(void *raw, void *out) {
    MeoDigest *d = raw;
    if (!d || d->done) return -1;
    d->done = 1;
    unsigned char sum[32];
#ifdef _WIN32
    if (d->finish(d->ctx, sum, 32, 0) < 0) return -1;
#elif defined(__APPLE__)
    if (!CC_SHA256_Final(sum, &d->ctx)) return -1;
#else
    unsigned n = 0;
    if (!d->finish(d->ctx, sum, &n) || n != 32) return -1;
#endif
    const char *hex = "0123456789abcdef";
    for (unsigned i = 0; i < 32; i++) {
        ((char *)out)[2*i] = hex[sum[i] >> 4];
        ((char *)out)[2*i+1] = hex[sum[i] & 15];
    }
    return 0;
}

static int64_t meoCrc32(const void *data, int64_t size, int64_t offset, int64_t n) {
    if (offset < 0 || offset > size || n < 0 || n > size-offset) return -1;
    uint32_t crc = UINT32_MAX;
    for (int64_t i = 0; i < n; ++i) {
        crc ^= ((const uint8_t *)data)[offset+i];
        for (int j = 0; j < 8; ++j) crc = (crc >> 1) ^ ((crc & 1) ? 0xedb88320u : 0);
    }
    return ~crc;
}
#endif
