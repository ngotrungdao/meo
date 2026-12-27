/* Exercise the real host capture, staging and teardown paths in one process.
   Machine-specific object validation runs in the separate project matrix. */
#define _GNU_SOURCE 1
#define _DARWIN_C_SOURCE 1
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <wchar.h>
#include "host/windows/native_library_internal.h"
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "target/target.h"

static int attempt, stop, buffers, handles, maps, checked;
static int interrupted(void) {
    if (++attempt != stop)
        return 0;
    errno = EIO;
    return 1;
}
static void *track(void *p) {
    buffers += p != NULL;
    return p;
}
static void drop(void *p) {
    if (p && --buffers < 0)
        abort();
    free(p);
}
static void *grow(void *p, size_t size) {
    int fresh = !p;
    void *result = interrupted() ? NULL : realloc(p, size);
    buffers += fresh && result;
    return result;
}
static int accept(const unsigned char *p, size_t n, NativeSymbol *symbols) {
    if (n < 68 || memcmp(p, "!<arch>\n", 8) || interrupted())
        return 0;
    ++checked;
    for (; symbols; symbols = symbols->next)
        symbols->local_definitions = 1;
    return 1;
}

#ifdef _WIN32
static int inspect(const unsigned char *p, size_t n, NativeSymbol *symbols, MeoNativeLibraryInfo *info) {
    *info = (MeoNativeLibraryInfo){0};
    return accept(p, n, symbols);
}
const MeoTarget *meo_windows_clang_target(void) {
    static const MeoTarget target = {.inspect_library = inspect};
    return &target;
}
static HANDLE opened(HANDLE h) {
    handles += h && h != INVALID_HANDLE_VALUE;
    return h;
}
static int closed(HANDLE h) {
    if (!CloseHandle(h) || --handles < 0)
        abort();
    return !interrupted();
}
static void *mapped(void *p) {
    maps += p != NULL;
    return p;
}
static int unmap(const void *p) {
    if (!UnmapViewOfFile(p) || --maps < 0)
        abort();
    return 1;
}
#else
static int opened(int fd) {
    handles += fd >= 0;
    return fd;
}
static int closed(int fd) {
    if (close(fd) || --handles < 0)
        abort();
    return interrupted() ? -1 : 0;
}
static FILE *temporary(void) {
    FILE *file = interrupted() ? NULL : tmpfile();
    handles += file != NULL;
    return file;
}
static int finish(FILE *file) {
    if (fclose(file) || --handles < 0)
        abort();
    return interrupted() ? EOF : 0;
}
static void *mapped(void *p) {
    maps += p != MAP_FAILED;
    return p;
}
static int unmap(void *p, size_t n) {
    if (munmap(p, n) || --maps < 0)
        abort();
    return 0;
}
#endif

/* Report injected close errors only after the actual release. Never
   leave a real descriptor open or retry a consumed handle. */
#define malloc(n) (interrupted() ? NULL : track(malloc(n)))
#define calloc(n, w) (interrupted() ? NULL : track(calloc(n, w)))
#define realloc grow
#define free drop
#ifdef _WIN32
#define CreateFileW(...) (interrupted() ? INVALID_HANDLE_VALUE : opened(CreateFileW(__VA_ARGS__)))
#define CreateFileMappingW(...) (interrupted() ? NULL : opened(CreateFileMappingW(__VA_ARGS__)))
#define MapViewOfFile(...) (interrupted() ? NULL : mapped(MapViewOfFile(__VA_ARGS__)))
#define UnmapViewOfFile unmap
#define CloseHandle closed
#define ReadFile(...) (!interrupted() && ReadFile(__VA_ARGS__))
#define WriteFile(...) (!interrupted() && WriteFile(__VA_ARGS__))
#define FlushFileBuffers(...) (!interrupted() && FlushFileBuffers(__VA_ARGS__))
#include "host/windows/archive_capture.h"
#undef CreateFileW
#undef CloseHandle
static int exercise(void) {
    ArWindows state = {0};
    HANDLE f = CreateFileW(L"fixture.a", GENERIC_READ, FILE_SHARE_READ, NULL,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    HANDLE out = CreateFileW(L"capture.tmp", GENERIC_READ | GENERIC_WRITE, 0, NULL,
                             CREATE_NEW, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    BY_HANDLE_FILE_INFORMATION info;
    if (f == INVALID_HANDLE_VALUE || out == INVALID_HANDLE_VALUE || !GetFileInformationByHandle(f, &info))
        abort();
    int staged = 0;
    int ok = ar_windows_prepare(&state, f, L"fixture.a", &info, out, &staged);
    if (!CloseHandle(out) || !CloseHandle(f))
        abort();
    free(state.base);
    free(state.ids);
    return ok && staged;
}
#else
#define realpath(...) (interrupted() ? NULL : track(realpath(__VA_ARGS__)))
#define open(...) (interrupted() ? -1 : opened(open(__VA_ARGS__)))
#define openat(...) (interrupted() ? -1 : opened(openat(__VA_ARGS__)))
#define close closed
#define tmpfile temporary
#define fclose finish
#define read(...) (interrupted() ? -1 : read(__VA_ARGS__))
#define fwrite(...) (interrupted() ? 0 : fwrite(__VA_ARGS__))
#define fflush(...) (interrupted() ? EOF : fflush(__VA_ARGS__))
#define mmap(...) (interrupted() ? MAP_FAILED : mapped(mmap(__VA_ARGS__)))
#define munmap unmap
#include "host/posix/archive_capture.h"
#undef fclose
#undef malloc
static int exercise(void) {
    ArDirectory state = {.root = -1};
    struct stat st;
    FILE *f = fopen("fixture.a", "rb");
    if (!f || fstat(fileno(f), &st) || st.st_size <= 0)
        abort();
    size_t n = (size_t)st.st_size, view = 0;
    unsigned char *p = track(malloc(n));
    if (!p || fread(p, 1, n, f) != n || fclose(f))
        abort();
    int ok = ar_posix_prepare(&state, "fixture.a", &st, &p, &n, 0, accept, &view);
    if (!ar_posix_release(p, view) || state.root != -1)
        abort();
    free(state.members);
    return ok && view != 0;
}
#endif

static int run(int fail) {
    attempt = checked = 0;
    stop = fail;
    int ok = exercise();
    if (ok != !fail || attempt < fail || (!fail && checked != 1) || buffers || handles || maps) {
        fprintf(stderr, "failed point %d of %d, status %d, buffers %d handles %d mappings %d\n",
                fail, attempt, ok, buffers, handles, maps);
        return 0;
    }
    return 1;
}
int main(void) {
    if (!run(0))
        return 1;
    int total = attempt;
    for (int i = 1; i <= total; ++i)
        if (!run(i) || !run(0) || attempt != total)
            return 2;
    printf("PASS %d host failures with immediate repair, zero buffers, handles and mappings\n", total);
    return 0;
}
