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

typedef struct {
    LinuxNativeValidation native;
    const char *directory, *output;
    char *temporary;
    int fd, created;
    int (*backend)(const char *, const char *);
    int (*native_backend)(const char *, const char *, FILE **, LinuxNativeSnapshots **);
    Vo4ValidateNative validate_native;
} LinuxPackageBuild;

static int prepare_package_output(PackageBuild *build) {
    LinuxPackageBuild *host = build->host;
    NativePaths *paths = build->paths;
    host->native.headers.count = paths->header_count;
    host->native.library_count = paths->library_count;
    host->native.headers.headers = package_utf8_paths(paths->headers, paths->header_count);
    host->native.libraries = package_utf8_paths(paths->libraries, paths->library_count);
    if ((paths->header_count && !host->native.headers.headers) ||
        (paths->library_count && !host->native.libraries)) {
        fputs("cannot prepare package native paths\n", stderr);
        return 0;
    }
    size_t length = strlen(host->directory);
    if (length > SIZE_MAX - sizeof("/.vo4-c-XXXXXX.c") ||
        !(host->temporary = malloc(length + sizeof("/.vo4-c-XXXXXX.c")))) {
        fputs("cannot allocate temporary build path\n", stderr);
        return 0;
    }
    sprintf(host->temporary, "%s/.vo4-c-XXXXXX.c", host->directory);
    host->fd = mkstemps(host->temporary, 2);
    if (host->fd >= 0)
        host->created = 1;
    if (host->fd < 0 || fcntl(host->fd, F_SETFD, FD_CLOEXEC) ||
        !(build->generated = fdopen(host->fd, "w+b"))) {
        fputs("cannot create temporary build file\n", stderr);
        return 0;
    }
    host->fd = -1;
    build->declarations = tmpfile();
    build->symbols = tmpfile();
    if (!build->declarations || !build->symbols ||
        fcntl(fileno(build->declarations), F_SETFD, FD_CLOEXEC) ||
        fcntl(fileno(build->symbols), F_SETFD, FD_CLOEXEC)) {
        fputs("cannot prepare compiler output\n", stderr);
        return 0;
    }
    build->validate_native = host->validate_native;
    build->native_context = &host->native;
    return 1;
}

static int finish_package_output(PackageBuild *build) {
    LinuxPackageBuild *host = build->host;
    if (host->native.snapshots)
        return host->native_backend(host->temporary, host->output,
                                    &build->symbols, &host->native.snapshots);
    int closed = fclose(build->symbols);
    build->symbols = NULL;
    if (closed) {
        fputs("cannot finish temporary symbol file\n", stderr);
        return 0;
    }
    return host->backend(host->temporary, host->output);
}

int vo4_build_linux_package(int locked, int update, const char *target, unsigned disabled_features,
                            int (*backend)(const char *, const char *),
                            int (*native_backend)(const char *, const char *, FILE **,
                                                  LinuxNativeSnapshots **),
                            int (*validate_native)(void *, FILE *, FILE *, FILE *)) {
    Graph graph = {0};
    NativePaths paths = {0};
    LinuxPackageBuild host = {0};
    PackageBuild compilation = {0};
    wchar_t *wide_root = NULL, *wide_build = NULL, *wide_output = NULL;
    char *cwd = NULL, *build = NULL, *output = NULL, *lock_path = NULL;
    int lock = -1, status = 1, committed = 0;
    host.fd = -1;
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
    Package *package = package_prepare_build(&graph, wide_root, update, target != NULL, locked);
    if (!package)
        goto cleanup;
    if (update) {
        status = 0;
        goto cleanup;
    }
    wchar_t *name = package_wide(package->manifest.name);
    wide_output = name ? package_join(wide_build, name) : NULL;
    free(name);
    output = wide_output ? package_utf8(wide_output) : NULL;
    if (!output) {
        fputs("cannot prepare executable path\n", stderr);
        goto cleanup;
    }
    host.directory = build;
    host.output = output;
    host.backend = backend;
    host.native_backend = native_backend;
    host.validate_native = validate_native;
    compilation.graph = &graph;
    compilation.package = package;
    compilation.paths = &paths;
    compilation.disabled_features = disabled_features;
    compilation.host = &host;
    compilation.prepare = prepare_package_output;
    compilation.finish = finish_package_output;
    if (!package_run_build(&compilation))
        goto cleanup;
    committed = 1;
    if (printf("%s\n", output) < 0 || fflush(stdout)) {
        fputs("built executable but could not report success\n", stderr);
        goto cleanup;
    }
    status = 0;
cleanup:
    if (!vo4_release_linux_snapshots(host.native.snapshots))
        status = 1;
    if (compilation.generated && fclose(compilation.generated)) {
        fputs("cannot close generated C file\n", stderr);
        status = 1;
    }
    if (compilation.declarations && fclose(compilation.declarations)) {
        fputs("cannot close temporary declaration file\n", stderr);
        status = 1;
    }
    if (compilation.symbols && fclose(compilation.symbols)) {
        fputs("cannot close temporary symbol file\n", stderr);
        status = 1;
    }
    if (host.fd >= 0 && close(host.fd)) {
        fputs("cannot close temporary build descriptor\n", stderr);
        status = 1;
    }
    if (host.created && unlink(host.temporary)) {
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
    package_free_utf8_paths(host.native.headers.headers, host.native.headers.count);
    package_free_utf8_paths(host.native.libraries, host.native.library_count);
    package_free_native_paths(&paths);
    free(host.temporary);
    free(lock_path);
    free(output);
    free(build);
    free(wide_output);
    free(wide_build);
    free(wide_root);
    free(cwd);
    return status;
}
