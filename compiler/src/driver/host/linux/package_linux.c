#define _GNU_SOURCE
#include "../../common/package_build_internal.h"
#include "native_linux_link.h"
#include "package_linux.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

int vo4_build_linux_package(int locked, int update, const char *target, unsigned disabled_features,
                            int (*backend)(const char *, const char *),
                            int (*native_backend)(const char *, const char *, FILE **,
                                                  LinuxNativeSnapshots **),
                            int (*validate_native)(void *, FILE *, FILE *, FILE *)) {
    Graph graph = {0};
    NativePaths paths = {0};
    LinuxNativeValidation native = {0};
    wchar_t *wide_root = NULL, *wide_build = NULL, *wide_output = NULL;
    char *cwd = NULL, *build = NULL, *output = NULL, *lock_path = NULL, *temporary = NULL;
    FILE *generated = NULL, *declarations = NULL, *symbols = NULL;
    int lock = -1, fd = -1, created = 0, status = 1, committed = 0;
    const Vo4Source *entry = NULL;
    size_t entry_count = 0;
    cwd = getcwd(NULL, 0);
    wide_root = cwd ? package_wide(cwd) : NULL;
    wide_build = wide_root ? package_join(wide_root, L"build") : NULL;
    build = wide_build ? package_utf8(wide_build) : NULL;
    if (!build || (mkdir(build, 0777) && errno != EEXIST)) {
        fputs("cannot prepare package build directory\n", stderr);
        goto cleanup;
    }
    struct stat info;
    if (stat(build, &info) || !S_ISDIR(info.st_mode)) {
        fputs("package build path must be a directory\n", stderr);
        goto cleanup;
    }
    size_t length = strlen(build);
    if (length > SIZE_MAX - sizeof("/.vo4-build.lock") ||
        !(lock_path = malloc(length + sizeof("/.vo4-build.lock")))) {
        fputs("cannot allocate package lock path\n", stderr);
        goto cleanup;
    }
    sprintf(lock_path, "%s/.vo4-build.lock", build);
    lock = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0666);
    if (lock < 0 || fstat(lock, &info) || !S_ISREG(info.st_mode) || flock(lock, LOCK_EX | LOCK_NB)) {
        fprintf(stderr, "cannot lock package build: %s\n", strerror(errno));
        goto cleanup;
    }
    Package *package = package_load(&graph, wide_root);
    if (!package)
        goto cleanup;
    if (strcmp(package->manifest.kind, "application")) {
        fprintf(stderr, "%s: standalone library builds are not supported\n", package->manifest_path);
        goto cleanup;
    }
    if (!package_check_collisions(&graph))
        goto cleanup;
    if (update && target) {
        fputs("targeted dependency updates are not yet supported\n", stderr);
        goto cleanup;
    }
    if (!package_local_lock(&graph, package, update, locked))
        goto cleanup;
    if (update) {
        status = 0;
        goto cleanup;
    }
    if (!package_collect_native_paths(&graph, package, &paths))
        goto cleanup;
    native.headers.count = paths.header_count;
    native.library_count = paths.library_count;
    native.headers.headers = package_utf8_paths(paths.headers, paths.header_count);
    native.libraries = package_utf8_paths(paths.libraries, paths.library_count);
    if ((paths.header_count && !native.headers.headers) ||
        (paths.library_count && !native.libraries)) {
        fputs("cannot prepare package native paths\n", stderr);
        goto cleanup;
    }
    wchar_t *name = package_wide(package->manifest.name);
    wide_output = name ? package_join(wide_build, name) : NULL;
    free(name);
    output = wide_output ? package_utf8(wide_output) : NULL;
    if (!output || !package_entry_sources(&graph, package, &entry, &entry_count)) {
        if (!output)
            fputs("cannot prepare executable path\n", stderr);
        goto cleanup;
    }
    if (length > SIZE_MAX - sizeof("/.vo4-c-XXXXXX.c") ||
        !(temporary = malloc(length + sizeof("/.vo4-c-XXXXXX.c")))) {
        fputs("cannot allocate temporary build path\n", stderr);
        goto cleanup;
    }
    sprintf(temporary, "%s/.vo4-c-XXXXXX.c", build);
    fd = mkstemps(temporary, 2);
    if (fd >= 0)
        created = 1;
    if (fd < 0 || fcntl(fd, F_SETFD, FD_CLOEXEC) || !(generated = fdopen(fd, "w+b"))) {
        fputs("cannot create temporary build file\n", stderr);
        goto cleanup;
    }
    fd = -1;
    declarations = tmpfile();
    symbols = tmpfile();
    if (!declarations || !symbols || fcntl(fileno(declarations), F_SETFD, FD_CLOEXEC) ||
        fcntl(fileno(symbols), F_SETFD, FD_CLOEXEC)) {
        fputs("cannot prepare compiler output\n", stderr);
        goto cleanup;
    }
    if (!vo4_generate_scoped_native_project_with_options(entry, entry_count, generated, 1, package,
            package_resolve_module, package_load_module, &graph, declarations, symbols,
            validate_native, &native, disabled_features))
        goto cleanup;
    if (fclose(generated)) {
        generated = NULL;
        fputs("cannot finish generated C file\n", stderr);
        goto cleanup;
    }
    generated = NULL;
    if (fclose(declarations)) {
        declarations = NULL;
        fputs("cannot finish temporary declaration file\n", stderr);
        goto cleanup;
    }
    declarations = NULL;
    if (native.snapshots) {
        if (!native_backend(temporary, output, &symbols, &native.snapshots))
            goto cleanup;
    } else {
        if (fclose(symbols)) {
            symbols = NULL;
            fputs("cannot finish temporary symbol file\n", stderr);
            goto cleanup;
        }
        symbols = NULL;
        if (!backend(temporary, output))
            goto cleanup;
    }
    committed = 1;
    if (printf("%s\n", output) < 0 || fflush(stdout)) {
        fputs("built executable but could not report success\n", stderr);
        goto cleanup;
    }
    status = 0;
cleanup:
    if (!vo4_release_linux_snapshots(native.snapshots))
        status = 1;
    if (generated && fclose(generated))
        fputs("cannot close generated C file\n", stderr);
    if (declarations && fclose(declarations))
        fputs("cannot close temporary declaration file\n", stderr);
    if (symbols && fclose(symbols))
        fputs("cannot close temporary symbol file\n", stderr);
    if (fd >= 0 && close(fd))
        fputs("cannot close temporary build descriptor\n", stderr);
    if (created && unlink(temporary)) {
        fprintf(stderr, "cannot remove temporary build file: %s\n", strerror(errno));
        status = 1;
    }
    if (lock >= 0 && close(lock)) {
        fputs("cannot close package lock\n", stderr);
        status = 1;
    }
    if (status && !committed && !update)
        fputs("package build failed; previous executable preserved\n", stderr);
    package_free_graph(&graph);
    package_free_utf8_paths(native.headers.headers, native.headers.count);
    package_free_utf8_paths(native.libraries, native.library_count);
    package_free_native_paths(&paths);
    free(temporary);
    free(lock_path);
    free(output);
    free(build);
    free(wide_output);
    free(wide_build);
    free(wide_root);
    free(cwd);
    return status;
}
