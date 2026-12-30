#include "../../../../driver/common/native_units.h"
_Thread_local NativeUnits meo_link_units;
#include <windows.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>

static void *allocations[128];
static unsigned calls, fail_at, live, invalid;

static void *track(void *pointer) {
    if (!pointer)
        return NULL;
    for (size_t i = 0; i < sizeof(allocations) / sizeof(*allocations); ++i) {
        if (!allocations[i]) {
            allocations[i] = pointer;
            ++live;
            return pointer;
        }
    }
    ++invalid;
    free(pointer);
    return NULL;
}

static void *probe_malloc(size_t size) {
    return ++calls == fail_at ? NULL : track(malloc(size));
}

static void *probe_calloc(size_t count, size_t size) {
    return ++calls == fail_at ? NULL : track(calloc(count, size));
}

static void *probe_realloc(void *pointer, size_t size) {
    if (++calls == fail_at)
        return NULL;
    if (!pointer)
        return track(realloc(NULL, size));
    for (size_t i = 0; i < sizeof(allocations) / sizeof(*allocations); ++i) {
        if (allocations[i] == pointer) {
            void *result = realloc(pointer, size);
            if (result)
                allocations[i] = result;
            return result;
        }
    }
    ++invalid;
    return NULL;
}

static void probe_free(void *pointer) {
    if (!pointer)
        return;
    for (size_t i = 0; i < sizeof(allocations) / sizeof(*allocations); ++i) {
        if (allocations[i] == pointer) {
            allocations[i] = NULL;
            --live;
            free(pointer);
            return;
        }
    }
    ++invalid;
}

#define malloc probe_malloc
#define calloc probe_calloc
#define realloc probe_realloc
#define free probe_free
#include "../../../../driver/common/native_symbols.c"
#include "../../../../driver/host/windows/clang_staging.c"
#include "../../../../driver/host/windows/native_headers.c"
#undef malloc
#undef calloc
#undef realloc
#undef free

static int run(FILE *declarations, FILE *symbols, FILE *generated, const wchar_t *generated_path,
               const wchar_t *header, const MeoWindowsClang *toolchain, unsigned failure, unsigned *count,
               int warmup) {
    static const char source[] = "/* MEO_NATIVE_HEADER_INCLUDES */\n"
                                 "#ifndef MEO_NATIVE_HEADERS_INCLUDED\n#error missing native headers\n#endif\n"
                                 "int main(void) { return 0; }\n";
    if (fflush(generated) || _chsize_s(_fileno(generated), 0) || fseek(generated, 0, SEEK_SET) ||
        fwrite(source, 1, sizeof(source) - 1, generated) != sizeof(source) - 1 || fflush(generated))
        return 0;
    DWORD before, after;
    calls = live = invalid = 0;
    fail_at = failure;
    if (!GetProcessHandleCount(GetCurrentProcess(), &before))
        return 0;
    int has_native = 0;
    MeoNativeHeaderGuard *guard = NULL;
    int ok = meo_validate_clang_native_headers(declarations, symbols, generated, generated_path,
                                                &header, 1, &has_native, toolchain, &guard);
    if (!meo_release_native_header_guard(guard))
        ok = 0;
    if (!GetProcessHandleCount(GetCurrentProcess(), &after))
        return 0;
    if (count)
        *count = calls;
    if (!!ok != !failure || (!failure && !has_native) || live || invalid || (!warmup && before != after)) {
        fprintf(stderr, "header allocation failure %u: ok=%d live=%u invalid=%u handles=%lu/%lu\n",
                failure, ok, live, invalid, before, after);
        return 0;
    }
    return 1;
}

int main(void) {
    const wchar_t *clang = _wgetenv(L"MEO_TEST_CLANG");
    const wchar_t *linker = _wgetenv(L"MEO_TEST_LINKER");
    const wchar_t *sysroot = _wgetenv(L"MEO_TEST_SYSROOT");
    const wchar_t *declarations_path = _wgetenv(L"MEO_TEST_DECLARATIONS");
    const wchar_t *symbols_path = _wgetenv(L"MEO_TEST_SYMBOLS");
    const wchar_t *generated_path = _wgetenv(L"MEO_TEST_GENERATED");
    const wchar_t *header = _wgetenv(L"MEO_TEST_HEADER");
    if (!clang || !linker || !sysroot || !declarations_path || !symbols_path || !generated_path || !header)
        return 2;
    FILE *declarations = _wfopen(declarations_path, L"rb");
    FILE *symbols = _wfopen(symbols_path, L"rb");
    FILE *generated = _wfopen(generated_path, L"r+b");
    int ok = declarations && symbols && generated;
    MeoWindowsClang toolchain = {clang, linker, sysroot};
    unsigned count = 0;
    for (unsigned i = 0; ok && i < 6; ++i)
        ok = run(declarations, symbols, generated, generated_path, header, &toolchain, 0, NULL, 1);
    if (ok)
        ok = run(declarations, symbols, generated, generated_path, header, &toolchain, 0, &count, 0) && count;
    for (unsigned failure = 1; ok && failure <= count; ++failure)
        ok = run(declarations, symbols, generated, generated_path, header, &toolchain, failure, NULL, 0);
    if (declarations && fclose(declarations))
        ok = 0;
    if (symbols && fclose(symbols))
        ok = 0;
    if (generated && fclose(generated))
        ok = 0;
    if (ok)
        printf("PASS Clang header validation (%u allocation failures)\n", count);
    return ok ? 0 : 1;
}
