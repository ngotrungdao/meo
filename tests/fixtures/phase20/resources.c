#ifdef __linux__
#define _GNU_SOURCE
#endif
#include "paths/native/meo_paths.h"
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
static int reject;
#define CC_SHA256_Update(ctx, data, n) (reject ? 0 : CC_SHA256_Update(ctx, data, n))
#endif
#include "hash/native/hash.h"
#ifdef _WIN32
static NTSTATUS WINAPI broken(BCRYPT_HASH_HANDLE ctx, PUCHAR p, ULONG len, ULONG flags) {
    return -1;
}
#elif !defined(__APPLE__)
static int broken(struct evp_md_ctx_st *ctx, const void *p, size_t n) { return 0; }
#endif

int main(void) {
    unsigned char digest[65] = {0};
    uint8_t *state = meoDigestOpen();
    if (!state) return 1;
#ifdef __APPLE__
    reject = 1;
#else
    ((MeoDigest *)state)->update = broken;
#endif
    int ok = meoDigestAdd(state, "x", 1, 0, 1) < 0 && meoDigestFinish(state, digest) < 0 && !digest[0];
    meoDigestClose(state);
    if (!ok) return 2;
#ifdef __APPLE__
    reject = 0;
#endif
    state = meoDigestOpen();
    if (!state) return 3;
    ok = meoDigestAdd(state, "x", 1, 0, 1) == 0 && meoDigestFinish(state, digest) >= 0;
    meoDigestClose(state);
    if (!ok) return 4;

    uint8_t *dir = meoScratchCreate("owned", 5);
    if (!dir) return 5;
    uint8_t *other = meoScratchCreate("owned", 5);
    if (other) { meoScratchClose(other); meoScratchClose(dir); return 6; }
    FILE *f = fopen("owned/keep", "wb");
    if (!f) { meoScratchClose(dir); return 7; }
    int failed = fclose(f);
    if (!meoScratchClose(dir) || failed) return 8;
    dir = meoScratchCreate("missing/sub", 11);
    if (dir) { meoScratchClose(dir); return 9; }
    dir = meoScratchCreate("retry", 5);
    return !dir || meoScratchClose(dir);
}
