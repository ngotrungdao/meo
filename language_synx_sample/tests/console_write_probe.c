#define main sample_main
#include "program.c"
#undef main

int main(void) {
    const char invalid[] = {'a', (char)0xff};
    VoConsoleResult encoding = vo_console_write((VoString){invalid, sizeof(invalid), 0}, 0);
    if (!encoding.operation || strcmp(encoding.operation, "encoding") ||
        encoding.code || encoding.offset != 1)
        return 4;
    if (!freopen("NUL", "r", stdout))
        return 2;
    VoConsoleResult result = vo_console_write(vo_string_literal("prompt"), 0);
    if (!result.operation || strcmp(result.operation, "write") || !result.code || result.offset != -1)
        return 3;
    clearerr(stdout);
    encoding = vo_console_write((VoString){invalid, sizeof(invalid), 0}, 1);
    if (!encoding.operation || strcmp(encoding.operation, "encoding") ||
        encoding.code || encoding.offset != 1)
        return 5;
    if (!freopen("NUL", "r", stderr))
        return 6;
    result = vo_console_write(vo_string_literal("error"), 1);
    if (!result.operation || strcmp(result.operation, "writeError") || !result.code || result.offset != -1)
        return 7;
    clearerr(stderr);
    return sample_main();
}
