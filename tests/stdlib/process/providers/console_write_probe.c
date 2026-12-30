#define main sample_main
#include "program.c"
#undef main

#ifdef _WIN32
#define NULL_DEVICE "NUL"
#else
#define NULL_DEVICE "/dev/null"
#endif

int main(void) {
    int64_t progress;
    if (!freopen(NULL_DEVICE, "r", stdout)) return 2;
    if (!meo_console_write("prompt", 6, 0, NULL, &progress) || progress) return 3;
    clearerr(stdout);
    if (!freopen(NULL_DEVICE, "r", stderr)) return 6;
    if (!meo_console_write("error", 5, 1, NULL, &progress) || progress) return 7;
    clearerr(stderr);
    return sample_main();
}
