#define _DARWIN_C_SOURCE 1
#define _XOPEN_SOURCE 700
#include "../../common/package_build_internal.h"
#include "package_macos.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

typedef struct {
    MacNativeValidation native;
    const char *directory, *output;
    char *temporary;
    int fd, created;
    int (*backend)(const char *, const char *, MacNativeValidation *);
} MacPackageBuild;

static int prepare_package_output(PackageBuild *build) {
    MacPackageBuild *host = build->host;
    host->native.headers.headers = build->paths->headers;
    host->native.headers.count = build->paths->header_count;
    host->native.libraries = build->paths->libraries;
    host->native.library_count = build->paths->library_count;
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
    build->validate_native = vo4_validate_macos_native_build;
    build->native_context = &host->native;
    return 1;
}

static int finish_package_output(PackageBuild *build) {
    MacPackageBuild *host = build->host;
    int closed = fclose(build->symbols);
    build->symbols = NULL;
    if (closed) {
        fputs("cannot finish temporary symbol file\n", stderr);
        return 0;
    }
    return host->backend(host->temporary, host->output, &host->native);
}

int vo4_build_macos_package(int locked, int update, const char *target, unsigned disabled_features,
                            int allow_unsafe_snapshots,
                            int (*backend)(const char *, const char *, MacNativeValidation *)) {
    Graph graph = {0};
    NativePaths paths = {0};
    MacPackageBuild host = {0};
    PackageBuild compilation = {0};
    PackagePath *root = NULL;
    char *cwd = NULL, *build = NULL, *output = NULL, *lock_path = NULL;
    int lock = -1, status = 1, committed = 0;
    host.fd = -1;
    host.native.allow_unsafe_snapshots = allow_unsafe_snapshots;
    cwd = getcwd(NULL, 0);
    root = cwd ? package_path_from_utf8(cwd) : NULL;
    build = root ? package_join_utf8(root, "build") : NULL;
    if (!build || (mkdir(build, 0777) && errno != EEXIST)) {
        fputs("cannot prepare package build directory\n", stderr);
        goto cleanup;
    }
    struct stat info;
    if (stat(build, &info) || !S_ISDIR(info.st_mode)) {
        fputs("package build path must be a directory\n", stderr);
        goto cleanup;
    }
    lock_path = package_join_utf8(build, ".vo4-build.lock");
    if (!lock_path) {
        fputs("cannot allocate package lock path\n", stderr);
        goto cleanup;
    }
    lock = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0666);
    if (lock < 0 || fstat(lock, &info) || !S_ISREG(info.st_mode) || flock(lock, LOCK_EX | LOCK_NB)) {
        fprintf(stderr, "cannot lock package build: %s\n", strerror(errno));
        goto cleanup;
    }
    Package *package = package_prepare_build(&graph, root, update, target != NULL, locked);
    if (!package)
        goto cleanup;
    if (update) {
        status = 0;
        goto cleanup;
    }
    if (!strcmp(package->manifest.kind, "library")) {
        fputs("standalone library packages are not yet supported on macOS\n", stderr);
        goto cleanup;
    }
    output = package_join_utf8(build, package->manifest.name);
    if (!output) {
        fputs("cannot prepare executable path\n", stderr);
        goto cleanup;
    }
    host.directory = build;
    host.output = output;
    host.backend = backend;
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
        fputs("built package but could not report success\n", stderr);
        goto cleanup;
    }
    status = 0;
cleanup:
    if (!vo4_release_macos_snapshots(host.native.snapshots))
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
    package_free_native_paths(&paths);
    free(host.temporary);
    free(lock_path);
    free(output);
    free(build);
    free(root);
    free(cwd);
    return status;
}
