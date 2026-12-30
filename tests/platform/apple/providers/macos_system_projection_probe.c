/* Run with an SDK path. The temporary synthetic SDK needs no child files. */
#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static unsigned attempts, fail_at, live;

static void *probe_malloc(size_t n) {
    if (++attempts == fail_at) return NULL;
    void *p = malloc(n);
    if (p) ++live;
    return p;
}

static void probe_free(void *p) {
    if (p && !live--) abort();
    free(p);
}

static int lookup_failure;
static int probe_lstat(const char *path, struct stat *info) {
    if (!lookup_failure)
        return lstat(path, info);
    errno = EIO;
    return -1;
}

#define lstat probe_lstat
#define malloc probe_malloc
#define free probe_free
#include "../../../../driver/host/macos/native_macos_system.h"
#undef free
#undef malloc
#undef lstat

#define DOCUMENT "--- !tapi-tbd\ntbd-version: 4\ntargets: [ x86_64-macos, arm64e-macos ]\n"
#define TARGET "  - targets: [ arm64e-macos ]\n"
#define CHILD "'/usr/lib/system/libfixture.dylib'"
static const char valid[] =
    DOCUMENT "install-name: '/usr/lib/libSystem.B.dylib'\ncurrent-version: 42.1.2\n"
    "compatibility-version: 1.2\nreexported-libraries:\n" TARGET "    libraries: [ " CHILD " ]\n"
    "exports:\n  - targets: [ x86_64-macos ]\n    symbols: [ _intel_only ]\n"
    TARGET "    symbols: [ _first, \n                       '_open$NOCANCEL' ]\n"
    DOCUMENT "install-name: " CHILD "\nparent-umbrella:\n" TARGET "    umbrella: System\n"
    "exports:\n" TARGET "    symbols: [ _second ]\n    weak-symbols: [ _weak ]\n"
    "reexports:\n" TARGET "    symbols: [ _third ]\n...\n";

static int save_fixture(const char *path, const char *pattern, const char *replacement) {
    const char *p = strstr(valid, pattern);
    FILE *f = fopen(path, "wb");
    if (!f) return 0;
    int ok = p && fprintf(f, "%.*s%s%s", (int)(p - valid), valid, replacement,
                           p + strlen(pattern)) > 0;
    return !fclose(f) && ok;
}

static int check(const char *sdk, int fixture, int expect_success) {
    MacSdkStub table = {0};
    int result = meo_macos_system_stub(sdk, "system.meo", &table);
    unsigned char *output = table.data;
    size_t length = table.size;
    if (!result) return !expect_success && !live && !output && !length;
    const char *s = (const char *)output;
    int ok = expect_success && s && strlen(s) == length && !strstr(s, "reexport") &&
             !strstr(s, "/usr/lib/system/") && !strchr(s, '$') && !strstr(s, "arm64e-macos") &&
             !strstr(s, "x86_64-macos") && strstr(s, "targets: [ arm64-macos ]") &&
             (fixture ? (strstr(s, "current-version: 42.1.2\ncompatibility-version: 1.2\n") &&
                         strstr(s, "symbols: [ _first, _second, _third ]\n")) :
                        (strstr(s, "_memcpy,") && strstr(s, "_malloc,") && strstr(s, "_getpid,")));
    if (fixture && ok)
        ok = !strcmp(table.name, "/usr/lib/libSystem.B.dylib") &&
             table.current == 0x002a0102 && table.compatibility == 0x00010200;
    if (!fixture && ok) printf("SDK projection %zu bytes\n", length);
    mac_free_sdk_stub(&table);
    return ok && !live;
}

int main(int argc, char **argv) {
    char root[] = "./meo-tapi-XXXXXX", usr[64], lib[64], file[96];
    int ok = 0, made_usr = 0, made_lib = 0;
    if (argc > 2 || (argc == 2 && !check(argv[1], 0, 1)) || !mkdtemp(root)) return 1;
    snprintf(usr, sizeof usr, "%s/usr", root);
    snprintf(lib, sizeof lib, "%s/usr/lib", root);
    snprintf(file, sizeof file, "%s/usr/lib/libSystem.tbd", root);
    char versioned[96];
    snprintf(versioned, sizeof versioned, "%s/usr/lib/libSystem.B.tbd", root);
    if (mkdir(usr, 0700)) goto done;
    made_usr = 1;
    if (mkdir(lib, 0700)) goto done;
    made_lib = 1;
    if (!save_fixture(versioned, "", "") || !check(root, 1, 1) ||
        symlink("missing.tbd", file) || !check(root, 1, 0) || unlink(file) ||
        symlink("libSystem.B.tbd", file) || !check(root, 1, 1) || unlink(file) ||
        !save_fixture(file, "", "")) goto done;
    /* A readable alias must not hide a failed metadata check. */
    lookup_failure = 1;
    if (!check(root, 1, 0)) goto done;
    lookup_failure = 0;
    if (!check(root, 1, 1)) goto done;
    /* 26.5 advertises arm64e. 27.2 also carries x1 metadata. Neither
       x1-only symbols nor Catalyst entries may leak into the Mac slice. */
    if (!save_fixture(file, "x86_64-macos, arm64e-macos ]",
                      "x86_64-macos, arm64e-macos, arm64e.x1-macos, arm64e-maccatalyst ]") ||
        !check(root, 1, 1) ||
        !save_fixture(file, "x86_64-macos, arm64e-macos ]",
                      "x86_64-macos, arm64e.x1-macos, arm64e-maccatalyst ]") ||
        !check(root, 1, 0) || !save_fixture(file, "", "")) goto done;
    attempts = 0;
    if (!check(root, 1, 1)) goto done;
    unsigned calls = attempts;
    for (fail_at = 1; fail_at <= calls; ++fail_at) {
        attempts = 0;
        if (!check(root, 1, 0)) goto done;
    }
    fail_at = 0;
    static const char *const bad[][2] = {
        {"libSystem.B", "other"}, {"tbd-version: 4", "tbd-version: 5"},
        {"42.1.2", "1.999.1"}, {"arm64e-macos ]", "arm64e-maccatalyst ]"},
        {"libraries: [ " CHILD, "libraries: [ " CHILD ", " CHILD},
        {"install-name: " CHILD, "install-name: '/usr/lib/system/libother.dylib'"},
        {"parent-umbrella:", "reexported-libraries:\n" TARGET "    libraries: [ " CHILD " ]\nparent-umbrella:"},
        {"_second", "_first"}, {"_second", "_code: _bad"}, {"_third", "_third,"},
        {"reexports:", "unknown:"}, {"...\n", ""}, {"...\n", "...\n" DOCUMENT},
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (!save_fixture(file, bad[i][0], bad[i][1]) || !check(root, 1, 0)) goto done;
    ok = save_fixture(file, "", "") && check(root, 1, 1);
    if (ok) printf("PASS versioned libSystem, SDK slices, %zu malformed stubs, %u allocation failures, zero live allocations\n",
                   sizeof bad / sizeof *bad, calls);
done:
    if (made_lib && unlink(file)) ok = 0;
    if (made_lib && unlink(versioned)) ok = 0;
    if (made_lib && rmdir(lib)) ok = 0;
    if (made_usr && rmdir(usr)) ok = 0;
    if (rmdir(root)) ok = 0;
    return !ok;
}
