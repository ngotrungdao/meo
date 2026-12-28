#ifndef MEO_STD_RANDOM_H
#define MEO_STD_RANDOM_H
#include <stdint.h>
#ifdef _WIN32
#include <windows.h>
#include <bcrypt.h>
#elif defined(__APPLE__)
#include <stdlib.h>
#else
#include <errno.h>
#include <sys/random.h>
#endif

// The package passes private staging storage. Never retain its address.
static int64_t meoSecureFill(void *buffer, int64_t n) {
    uint8_t *out = buffer;
    if (!n) return 0;
#ifdef _WIN32
    HMODULE lib = LoadLibraryExW(L"bcrypt.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!lib) return -1;
    typedef NTSTATUS (WINAPI *Fill)(BCRYPT_ALG_HANDLE, PUCHAR, ULONG, ULONG);
    Fill fill = (Fill)GetProcAddress(lib, "BCryptGenRandom");
    int ok = fill && fill(NULL, out, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
    if (!FreeLibrary(lib)) return -1;
    return ok ? 0 : -1;
#elif defined(__APPLE__)
    arc4random_buf(out, (size_t)n);
    return 0;
#else
    while (n > 0) {
        ssize_t got = getrandom(out, (size_t)n, 0);
        if (got < 0 && errno == EINTR) continue;
        if (got <= 0) return -1;
        out += got;
        n -= got;
    }
    return 0;
#endif
}
#endif
