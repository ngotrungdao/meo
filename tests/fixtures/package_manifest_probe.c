#include "common/package_manifest.h"
#include "standard_packages.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "package_allocations.h"

static int allocation_sweep(const char *text, int valid) {
    int total = 0;
    for (int failure = 0;; failure++) {
        calls = 0;
        fail_at = failure;
        invalid_free = 0;
        toml_result_t parsed = toml_parse(text, (int)strlen(text));
        int ok = parsed.ok;
        toml_free(parsed);
        if (live || invalid_free || (failure == 0 && ok != valid) ||
            (failure != 0 && ok)) {
            fprintf(stderr, "TOML allocation failure %d: ok=%d live=%d invalid=%d\n",
                    failure, ok, live, invalid_free);
            return 0;
        }
        if (!failure)
            total = calls;
        else if (failure == total)
            return 1;
        if (!total)
            return 1;
    }
}

static int accepts(const char *text, int expected) {
    Vo4Manifest manifest;
    int result = vo4_parse_manifest(&manifest, "test.toml", text, (int)strlen(text));
    if (result)
        vo4_free_manifest(&manifest);
    if (result != expected) {
        fprintf(stderr, "manifest acceptance mismatch: expected %d, got %d\n", expected, result);
        return 0;
    }
    return 1;
}

static int standard_packages(const char *root) {
    const char *unknown[] = {"", "std", "Console", "std.console", "builtin.net",
                             "net.extra", "../net", "Text", "collections"};
    for (size_t i = 0; i < sizeof unknown / sizeof *unknown; ++i)
        if (standard_package_named(unknown[i]) != STD_PACKAGE_COUNT)
            return 0;
    for (unsigned i = 0; i < STD_PACKAGE_COUNT; ++i) {
        const char *name = standard_package_names[i];
        char path[4096], text[4096];
        int n = snprintf(path, sizeof path, "%s/%s/vo4.toml", root, name);
        if (n < 0 || (size_t)n >= sizeof path || standard_package_named(name) != i)
            return 0;
        FILE *file = fopen(path, "rb");
        if (!file) {
            perror(path);
            return 0;
        }
        size_t length = fread(text, 1, sizeof text, file);
        int ok = length < sizeof text && !ferror(file);
        if (fclose(file) || !ok)
            return 0;
        text[length] = '\0';
        Vo4Manifest manifest;
        if (!vo4_parse_manifest(&manifest, path, text, (int)length))
            return 0;
        ok = !strcmp(manifest.name, name) && !strcmp(manifest.kind, "library") &&
             manifest.stdlib_revision == VO4_STDLIB_REVISION;
        vo4_free_manifest(&manifest);
        if (!ok || live || invalid_free || !allocation_sweep(text, 1))
            return 0;
        fail_at = 0;
    }
    puts("PASS standard package names, library manifests and allocation cleanup");
    return 1;
}

int main(int argc, char **argv) {
    const char *valid =
        "[package]\nname = 'shop'\nkind = 'application'\n"
        "version = '0.1.0'\nentry = 'src/shop/main.vo4'\n"
        "[dependencies.geometry]\npath = '../geometry'\n";
    const char *inline_valid =
        "[package]\nname = 'lib'\nkind = 'library'\n"
        "[dependencies]\nother = { path = '../other' }\n";
    const char *native_valid =
        "[package]\nname = 'lib'\nkind = 'library'\n"
        "[native]\nheaders = ['include/api.h']\nlibraries = ['lib/api.a']\n";
    const char *git_valid[] = {
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\n"
        "lib = { git = 'https://example.test/lib.git', tag = 'v1.0', subdir = 'packages/lib' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\n"
        "lib = { git = 'ssh://git@example.test/lib.git', rev = '0123456789abcdef0123456789abcdef01234567' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\n"
        "lib = { git = 'git@example.test:org/lib.git', tag = 'v1' }\n"
    };
    const char *bad[] = {
        "[package]\nname='bad'\nkind='application'\nstdlib_revision=1\n",
        "[package]\nname='bad'\nkind='library'\nstdlib_revision='1'\n",
        "[package]\nname='bad'\nkind='library'\nstdlib_revision=0\n",
        "[package]\nname='bad'\nkind='library'\nstdlib_revision=-1\n",
        "native = 1\n[package]\nname = 'bad'\nkind = 'application'\n",
        "[package]\nname = 'bad'\nkind = 'application'\n[native]\nheaders = 'api.h'\n",
        "[package]\nname = 'bad'\nkind = 'application'\n[native]\nlibraries = ['']\n",
        "[package]\nname = 'bad'\nkind = 'application'\n[native]\nheaders = [42]\n",
        "[package]\nname = 'bad'\nkind = 'application'\n[native]\nheaders = [\"api\\u0000.h\"]\n",
        "[package]\nname = 'bad'\nkind = 'application'\n[native]\nunknown = []\n",
        "[package]\nname = 'bad'\nkind = 'application'\nunknown = 1\n",
        "[package]\nname = 'bad'\nkind = 'library'\nentry = 'src/bad/main.vo4'\n",
        "[package]\nname = 'bad'\nkind = 7\n",
        "[package]\nname = 'bad'\nkind = 'application'\n[dependencies]\nx = { path = '' }\n",
        "[package]\nname = 'bad'\nkind = 'application'\n[dependencies]\nx = { path = '../x', typo = 1 }\n",
        "[package]\nname = 'bad'\nkind = 'application'\nname = 'again'\n",
        "[package]\nname = \"bad\\u0000name\"\nkind = 'application'\n",
        "[package]\nname = 'bad\xff'\nkind = 'application'\n",
        "[package]\nname = '\xc0\xaf'\nkind = 'application'\n",
        "[package]\nname = '\xed\xa0\x80'\nkind = 'application'\n",
        "[package]\nname = '\xf4\x90\x80\x80'\nkind = 'application'\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'https://example.test/lib.git' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'https://example.test/lib.git', tag = 'v1', rev = '0123456789abcdef0123456789abcdef01234567' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { path = '../lib', git = 'https://example.test/lib.git', tag = 'v1' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'https://token@example.test/lib.git', tag = 'v1' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'https://example.test/lib.git?token=secret', tag = 'v1' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'file:///local/lib.git', tag = 'v1' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'ext::malicious', tag = 'v1' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'C:/local/lib', tag = 'v1' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'https://example.test/lib.git', rev = 'abc' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'https://example.test/lib.git', tag = '-bad' }\n",
        "[package]\nname = 'app'\nkind = 'application'\n[dependencies]\nlib = { git = 'https://example.test/lib.git', tag = 'v1', subdir = '/escape' }\n"
    };
    if (!accepts(valid, 1) || !accepts(inline_valid, 1) || !accepts(native_valid, 1))
        return 1;
    for (size_t i = 0; i < sizeof(git_valid) / sizeof(*git_valid); i++)
        if (!accepts(git_valid[i], 1))
            return 1;
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++)
        if (!accepts(bad[i], 0))
            return 1;
    toml_option_t options = toml_default_option();
    options.mem_realloc = tracked_realloc;
    options.mem_free = tracked_free;
    toml_set_option(options);
    if (!standard_packages(argc > 1 ? argv[1] : "stdlib"))
        return 1;
    const char *allocation_cases[] = {
        "root = [{ a = [1, { b = [2, 3] }] }, { c = 4 }]\n",
        "root = [{ a = [1, { b = [2, 3] }] }, { c = 4 }\n",
        "root = { a = [1, 2], a = { b = [3] } }\n",
        "root = [1]\nroot.child = { x = [2] }\n",
        "root = { a = [1, { b = [2, 3] }] }\nroot = [4]\n"
    };
    for (size_t i = 0; i < sizeof(allocation_cases) / sizeof(*allocation_cases); i++)
        if (!allocation_sweep(allocation_cases[i], i == 0))
            return 1;
    toml_set_option(toml_default_option());
    puts("PASS package manifest schema");
    return 0;
}
