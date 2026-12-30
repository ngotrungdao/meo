/* Exercise SDK projection independently of Clang, the linker and the GUI. */
#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static size_t attempts, fail_at, live;
static size_t reads, fail_read, chunk_size;

/* Split the synthetic snapshots so injected failures can also occur after
   a partial read. Include the final EOF check for each file. */
static ssize_t probe_read(int fd, void *buffer, size_t size) {
    if (++reads == fail_read) {
        errno = EIO;
        return -1;
    }
    if (chunk_size && size > chunk_size) size = chunk_size;
    return read(fd, buffer, size);
}

static void *probe_alloc(void *old, size_t count, size_t size, int clear) {
    if (++attempts == fail_at || (size && count > SIZE_MAX / size)) return NULL;
    int fresh = old == NULL;
    void *p = clear ? calloc(count, size) : realloc(old, count * size);
    if (fresh && p) ++live;
    return p;
}

static void probe_free(void *p) {
    if (p && !live--) abort();
    free(p);
}

#define malloc(n) probe_alloc(NULL, 1, (n), 0)
#define calloc(n, s) probe_alloc(NULL, (n), (s), 1)
#define realloc(p, n) probe_alloc((p), 1, (n), 0)
#define free probe_free
#define read probe_read
#include "../../../../driver/host/macos/native_macos_framework.h"
#undef read
#undef free
#undef realloc
#undef calloc
#undef malloc

#define DIR "sdk/System/Library/Frameworks/"
#define FRAME "/System/Library/Frameworks/"
#define PREFIX FRAME "Panel.framework/Versions/A/"
#define EMBED PREFIX "Frameworks/Math.framework/Versions/A/libVectors.dylib"
#define LIBRARY PREFIX "Libraries/libDisplay.dylib"
#define NAME(f) FRAME #f ".framework/Versions/A/" #f
#define FILE_AT(f) DIR #f ".framework/" #f ".tbd"
#define LEAF DIR "Leaf.framework/Versions/A/Leaf.tbd"
#define OTHER_VERSION DIR "Leaf.framework/Versions/B"
#define DOC(name) "--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-macos, arm64e-macos, arm64e.x1-macos, arm64e-maccatalyst, x86_64-macos ]\n" \
                  "install-name: '" name "'\ncurrent-version: 3.2.1\ncompatibility-version: 1\n"
#define TARGET "  - targets: [ arm64-macos ]\n"
#define EDGES(names) "reexported-libraries:\n" TARGET "    libraries: [ " names " ]\n"
#define EXPORTS(symbol) "exports:\n" TARGET "    symbols: [ " symbol " ]\n"
#define END "...\n"

/* Only Leaf has a version directory on disk. The umbrella embeds Hidden
   and reaches Leaf by two independent external paths. */
static const char leaf[] = DOC(NAME(Leaf)) EXPORTS("_leaf") END;
static const char left[] = DOC(NAME(Left)) EDGES("'" NAME(Leaf) "'") EXPORTS("_left") END;
static const char right[] = DOC(NAME(Right)) EDGES("'" NAME(Leaf) "'") EXPORTS("_right") END;
static const char umbrella[] =
    DOC(NAME(Panel)) EDGES("'" NAME(Left) "', '" NAME(Right) "', '" NAME(Hidden) "'")
    "  - targets: [ arm64e-macos ]\n    libraries: [ '" NAME(Other) "' ]\n"
    EXPORTS("_panel")
    "  - targets: [ arm64e-macos ]\n    symbols: [ _different_arm_slice ]\n"
    "  - targets: [ arm64e.x1-macos, arm64e-maccatalyst ]\n    symbols: [ _x1_or_catalyst ]\n"
    "  - targets: [ x86_64-macos ]\n    symbols: [ _other_arch ]\n"
    DOC(NAME(Hidden)) EDGES("'" EMBED "', '" LIBRARY "'") EXPORTS("_hidden")
    DOC(EMBED) EXPORTS("_vector")
    DOC(LIBRARY) EXPORTS("_display") END;

static int save(const char *path, const char *body) {
    FILE *file = fopen(path, "wb");
    if (!file) return 0;
    int ok = fputs(body, file) != EOF;
    return !fclose(file) && ok;
}

static int has_symbol(const MacSdkStub *s, const char *symbol) {
    for (size_t i = 0; i < s->count; ++i)
        if (!strcmp(s->exports[i], symbol)) return 1;
    return 0;
}

static int flat(const MacSdkStub *s) {
    const char *text = (const char *)s->data;
    if (!s->name || !s->count || !s->exports || !text || strlen(text) != s->size ||
        !strstr(text, s->name) || strstr(text, "reexported-libraries:") ||
        strstr(text, "parent-umbrella:") || strstr(text, "x86_64-macos")) return 0;
    for (size_t i = 0; i < s->count; ++i)
        if (!s->exports[i] || (i && strcmp(s->exports[i-1], s->exports[i]) >= 0)) return 0;
    return 1;
}

static int real_sdk(const char *sdk) {
    const MeoFramework names[] = {{"CoreFoundation", "sdk.meo", 1}, {"AppKit", "sdk.meo", 2},
                                  {"Metal", "sdk.meo", 3}, {"CoreGraphics", "sdk.meo", 4},
                                  {"Accelerate", "sdk.meo", 5}, {"OpenGL", "sdk.meo", 6}};
    MacSdkStub output[6] = {0};
    int ok = mac_project_frameworks(sdk, names, 6, output);
    for (size_t i = 0; ok && i < 6; ++i) ok = flat(&output[i]);
    if (ok) ok = has_symbol(&output[0], "_CFStringGetTypeID") &&
                 has_symbol(&output[1], "_CFStringGetTypeID") &&
                 has_symbol(&output[3], "_CGContextFillRect") &&
                 has_symbol(&output[4], "_vDSP_vadd") && has_symbol(&output[4], "_cblas_sdot") &&
                 has_symbol(&output[5], "_glGetError") && has_symbol(&output[5], "_gluErrorString");
    for (size_t i = 0; i < 6; ++i) mac_free_sdk_stub(&output[i]);
    if (!ok || live) return 0;
    puts("PASS SDK CoreFoundation, AppKit reexports, Metal, CoreGraphics, Accelerate and OpenGL");
    return 1;
}

static int project(int success) {
    const MeoFramework names[] = {{"Panel", "widget/meo.toml", 15}, {"Leaf", "widget/meo.toml", 16}};
    MacSdkStub output[2] = {0};
    int descriptors[1024];
    for (int fd = 0; fd < 1024; ++fd) descriptors[fd] = fcntl(fd, F_GETFD);
    attempts = reads = 0;
    int result = mac_project_frameworks("sdk", names, 2, output);
    int ok = result == success && (!fail_at || attempts >= fail_at) &&
             (!fail_read || reads >= fail_read);
    if (ok && success) {
        const MacSdkStub *panel = output, *single = output + 1;
        ok = flat(single) && flat(panel) && !strcmp(single->name, NAME(Leaf)) &&
             !strcmp(panel->name, NAME(Panel)) && single->count == 1 && panel->count == 7 &&
             has_symbol(panel, "_vector") && has_symbol(panel, "_display") &&
             panel->current == 0x00030201 && panel->compatibility == 0x00010000 &&
             has_symbol(single, "_leaf") && has_symbol(panel, "_panel") && has_symbol(panel, "_left") &&
             has_symbol(panel, "_right") && has_symbol(panel, "_hidden") && has_symbol(panel, "_leaf");
    }
    for (size_t i = 0; i < 2; ++i) mac_free_sdk_stub(&output[i]);
    for (int fd = 0; fd < 1024; ++fd)
        if (fcntl(fd, F_GETFD) != descriptors[fd]) {
            fprintf(stderr, "SDK projection changed descriptor %d\n", fd);
            ok = 0;
        }
    if (!ok || live)
        fprintf(stderr, "expected %d, result %d, allocation site %zu, read site %zu, live %zu\n",
                success, result, fail_at, fail_read, live);
    return ok && !live;
}

static int exercise(void) {
    if (!save(FILE_AT(Panel), umbrella) || !save(FILE_AT(Left), left) ||
        !save(FILE_AT(Right), right) || !save(LEAF, leaf) || !project(1)) return 0;
    /* Reexporting a valid version must not mask a broken public alias. */
    if (!save(FILE_AT(Leaf), "invalid") || !project(0) || unlink(FILE_AT(Leaf))) return 0;
    /* Never guess between versions. Current alone can disambiguate the
       public root, and must agree with the version used by both parents. */
    if (mkdir(OTHER_VERSION, 0700) ||
        !save(OTHER_VERSION "/Leaf.tbd", DOC(FRAME "Leaf.framework/Versions/B/Leaf") EXPORTS("_b") END) ||
        !project(0) || symlink("B", DIR "Leaf.framework/Versions/Current") || !project(0) ||
        unlink(DIR "Leaf.framework/Versions/Current") ||
        symlink("A", DIR "Leaf.framework/Versions/Current") || !project(1) ||
        symlink("Versions/Current/Leaf.tbd", FILE_AT(Leaf))) return 0;
    chunk_size = 128;
    if (!project(1)) return 0;
    size_t sites = attempts, read_sites = reads;
    if (!sites || read_sites <= 8) return 0; /* Four files, payload and EOF plus short reads. */
    for (fail_at = 1; fail_at <= sites; ++fail_at)
        if (!project(0)) return 0;
    fail_at = 0;
    for (fail_read = 1; fail_read <= read_sites; ++fail_read)
        if (!project(0)) return 0;
    fail_read = 0;
    if (!project(1) || attempts != sites || reads != read_sites) return 0;
    chunk_size = 0;
    static const char *const bad[] = {
        DOC(NAME(Left)) EDGES("'" NAME(Panel) "'") EXPORTS("_cycle") END,
        DOC(NAME(Left)) EDGES("'" EMBED "'") EXPORTS("_outside_umbrella") END,
        DOC(NAME(Left)) EDGES("'" FRAME "Left.framework/Versions/A/Libraries/libAbsent.dylib'")
            EXPORTS("_absent_lib") END,
        DOC(NAME(Left)) EDGES("'" FRAME "Left.framework/Versions/A/Libraries/../libBad.dylib'")
            EXPORTS("_escape_lib") END,
        DOC(NAME(Left)) EDGES("'" NAME(Missing) "'") EXPORTS("_absent") END,
        DOC(NAME(Left)) EDGES("'" FRAME "../Leaf.framework/Versions/A/Leaf'") EXPORTS("_escape") END,
        DOC(NAME(Left)) EDGES("'" NAME(Hidden) "'") EXPORTS("_left")
            DOC(NAME(Hidden)) EXPORTS("_hidden") DOC(NAME(Hidden)) EXPORTS("_other") END,
        DOC(NAME(Other)) EXPORTS("_mismatch") END,
        "--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-maccatalyst ]\ninstall-name: '" NAME(Left)
            "'\nexports:\n  - targets: [ arm64-maccatalyst ]\n    symbols: [ _catalyst ]\n" END,
        "--- !tapi-tbd\ntbd-version: 4\ntargets: [ arm64-macos ]\ninstall-name: '" NAME(Left)
            "'\ncurrent-version: 3.2.256\n" EXPORTS("_bad_version") END,
        "--- !tapi-tbd\ntbd-version: 4\ntargets: [ x86_64-macos ]\ninstall-name: '" NAME(Left)
            "'\ncurrent-version: 1\nexports:\n  - targets: [ x86_64-macos ]\n    symbols: [ _intel ]\n" END,
        "--- !tapi-tbd\ntbd-version: 99\ntargets: [ arm64-macos ]\ninstall-name: '" NAME(Left)
            "'\ncurrent-version: 1\n" EXPORTS("_future") END,
    };
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i)
        if (!save(FILE_AT(Left), bad[i]) || !project(0)) {
            fprintf(stderr, "bad framework case %zu\n", i);
            return 0;
        }
    /* A shared prefix with the SDK directory is insufficient. */
    if (unlink(FILE_AT(Left)) || !save("sdk-shadow.tbd", left) ||
        symlink("../../../../../sdk-shadow.tbd", FILE_AT(Left)) || access(FILE_AT(Left), R_OK) ||
        !project(0) || unlink(FILE_AT(Left)) || !save(FILE_AT(Left), left) || !project(1)) return 0;
    printf("PASS SDK graph, %zu invalid inputs, %zu allocation failures, %zu read failures, "
           "zero live allocations and no changed descriptors\n", sizeof bad / sizeof *bad + 4,
           sites, read_sites);
    return 1;
}

int main(int argc, char **argv) {
    static const char *const dirs[] = {
        "sdk", "sdk/System", "sdk/System/Library", DIR, DIR "Panel.framework",
        DIR "Left.framework", DIR "Right.framework", DIR "Leaf.framework",
        DIR "Leaf.framework/Versions", DIR "Leaf.framework/Versions/A"
    };
    static const char *const files[] = {
        FILE_AT(Panel), FILE_AT(Left), FILE_AT(Right), FILE_AT(Leaf),
        DIR "Leaf.framework/Versions/Current", LEAF, OTHER_VERSION "/Leaf.tbd", "sdk-shadow.tbd"
    };
    char root[] = "./meo-framework-XXXXXX";
    if (argc > 2 || (argc == 2 && !real_sdk(argv[1])) || !mkdtemp(root)) return 1;
    if (chdir(root)) { rmdir(root); return 1; }
    int ok = 1;
    size_t made = 0;
    for (; made < sizeof dirs / sizeof *dirs; ++made)
        if (mkdir(dirs[made], 0700)) { ok = 0; break; }
    if (ok) ok = exercise();
    for (size_t i = 0; i < sizeof files / sizeof *files; ++i)
        if (unlink(files[i]) && errno != ENOENT) ok = 0;
    if (rmdir(OTHER_VERSION) && errno != ENOENT) ok = 0;
    while (made) if (rmdir(dirs[--made])) ok = 0;
    if (chdir("..") || rmdir(root)) ok = 0;
    return !ok;
}
