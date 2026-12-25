#include <stdlib.h>

#if defined(_WIN32)
#include <windows.h>
#define probe_exit ExitProcess
#else
#include <unistd.h>
#define probe_exit _exit
#endif

static unsigned live;

static void *tracked_malloc(size_t size) {
    void *result = malloc(size);
    if (result)
        live++;
    return result;
}

static void tracked_free(void *pointer) {
    if (pointer)
        live--;
    free(pointer);
}

static void check_cleanup(void) {
    if (live)
        probe_exit(98);
}

#define malloc tracked_malloc
#define free tracked_free
#define main meo_cstring_sample_main
#include "program.c"
#undef main
#undef free
#undef malloc

int main(void) {
    static const char invalid[] = {'a', 0, 'b'};
    if (atexit(check_cleanup))
        return 99;
    MeoString owned = meo_native_cstring(meo_string_literal("owned"));
    MeoOwner owner;
    meo_track_text(&owner, &owned);
    meo_native_cstring((MeoString){invalid, sizeof(invalid), 0});
    return 42;
}
