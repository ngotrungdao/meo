#define _GNU_SOURCE
#include "../../common/package_build_internal.h"
#include "../../common/package_plan.h"
#include "native_linux_link.h"
#include "driver_linux_backend.h"
#include "package_linux.h"
#include "../../target/target.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

typedef struct {
    LinuxNativeValidation native;
    const char *directory, *output;
    char *temporary;
    int fd, created;
    int (*backend)(const char *, const char *);
    int (*native_backend)(const char *, const char *, FILE **, LinuxNativeSnapshots **);
    Vo4ValidateNative validate_native;
    char *stage, *header, *library, *published;
    int library_build, committed, stage_created;
} LinuxPackageBuild;

static int prepare_package_output(PackageBuild *build) {
    LinuxPackageBuild *host = build->host;
    NativePaths *paths = build->paths;
    host->native.headers.count = paths->header_count;
    host->native.library_count = paths->library_count;
    host->native.headers.headers = paths->headers;
    host->native.libraries = paths->libraries;
    if (host->library_build) {
        if (asprintf(&host->stage, "%s/.vo4-library-XXXXXX", host->directory) < 0) {
            host->stage = NULL;
            fputs("cannot allocate staged library path\n", stderr);
            return 0;
        }
        if (!mkdtemp(host->stage)) {
            fputs("cannot create staged library directory\n", stderr);
            return 0;
        }
        host->stage_created = 1;
        if (asprintf(&host->header, "%s/%s.h", host->stage, build->package->manifest.name) < 0) {
            host->header = NULL;
            fputs("cannot allocate staged header path\n", stderr);
            return 0;
        }
        if (asprintf(&host->library, "%s/lib%s.so", host->stage, build->package->manifest.name) < 0) {
            host->library = NULL;
            fputs("cannot allocate staged library path\n", stderr);
            return 0;
        }
        if (asprintf(&host->published, "%s/%s-%s.vo4lib", host->directory,
                     build->package->manifest.name, host->stage + strlen(host->stage) - 6) < 0) {
            host->published = NULL;
            fputs("cannot allocate published library path\n", stderr);
            return 0;
        }
        if (!(build->library_header = fopen(host->header, "wb"))) {
            fputs("cannot prepare staged library output\n", stderr);
            return 0;
        }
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
    if (!vo4_write_linux_target_preamble(build->generated)) {
        fputs("cannot write target preamble\n", stderr);
        return 0;
    }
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
    if (host->library_build) {
        if (!driver_linux_build_library(host->temporary, host->library, host->header,
                                        build->symbols, host->native.snapshots))
            return 0;
        int closed = fclose(build->symbols);
        build->symbols = NULL;
        if (closed) {
            fputs("cannot finish temporary symbol file\n", stderr);
            return 0;
        }
        int released = vo4_release_linux_snapshots(host->native.snapshots);
        host->native.snapshots = NULL;
        if (!released)
            return 0;
        mode_t mask = umask(0);
        umask(mask);
        if (chmod(host->stage, 0777 & ~mask)) {
            fprintf(stderr, "cannot set library bundle permissions: %s\n", strerror(errno));
            return 0;
        }
        if (syscall(SYS_renameat2, AT_FDCWD, host->stage, AT_FDCWD, host->published, 1)) {
            int error = errno;
            if (error != ENOSYS && error != EINVAL && error != EOPNOTSUPP) {
                fprintf(stderr, "cannot publish library bundle: %s\n", strerror(error));
                return 0;
            }
            /* The unique directory is complete and can be reported without renaming. */
            char *path = strdup(host->stage);
            if (!path) {
                fputs("cannot allocate published library path\n", stderr);
                return 0;
            }
            free(host->published);
            host->published = path;
        }
        host->committed = 1;
        return 1;
    }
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
                            int (*validate_native)(void *, FILE *, FILE *, FILE *),
                            int report) {
    Graph graph = {0};
    NativePaths paths = {0};
    LinuxPackageBuild host = {0};
    PackageBuild compilation = {0};
    Vo4PackageRequest request = {locked, 0, update, disabled_features};
    Vo4PackagePlan plan = {0};
    PackagePath *root = NULL;
    char *cwd = NULL, *build = NULL, *output = NULL, *lock_path = NULL;
    int lock = -1, status = 1, committed = 0;
    host.fd = -1;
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
    Package *package = package_prepare_build(&graph, root, update, target != NULL, locked);
    if (!package)
        goto cleanup;
    if (!vo4_package_plan_init(&plan, &request, package->manifest.kind, package->manifest.name)) {
        fputs("cannot prepare package build plan\n", stderr);
        goto cleanup;
    }
    if (plan.update) {
        status = 0;
        goto cleanup;
    }
    PackagePath *name = package_path_from_utf8(plan.output_name);
    output = name ? package_join(build, name) : NULL;
    free(name);
    if (!output) {
        fputs("cannot prepare executable path\n", stderr);
        goto cleanup;
    }
    host.directory = build;
    host.output = output;
    host.backend = backend;
    host.native_backend = native_backend;
    host.validate_native = validate_native;
    host.library_build = plan.library_build;
    graph.target = vo4_adapter_target();
    compilation.graph = &graph;
    compilation.package = package;
    compilation.paths = &paths;
    compilation.disabled_features = plan.disabled_features;
    compilation.host = &host;
    compilation.prepare = prepare_package_output;
    compilation.finish = finish_package_output;
    if (!package_run_build(&compilation))
        goto cleanup;
    committed = 1;
    if (report && (printf("%s\n", host.library_build ? host.published : output) < 0 || fflush(stdout))) {
        fputs("built package but could not report success\n", stderr);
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
    if (compilation.library_header && fclose(compilation.library_header)) {
        fputs("cannot close generated library header\n", stderr);
        status = 1;
    }
    if (host.stage_created && !host.committed) {
        if (host.library && unlink(host.library) && errno != ENOENT) {
            fprintf(stderr, "cannot remove staged library: %s\n", strerror(errno));
            status = 1;
        }
        if (host.header && unlink(host.header) && errno != ENOENT) {
            fprintf(stderr, "cannot remove staged header: %s\n", strerror(errno));
            status = 1;
        }
        if (rmdir(host.stage) && errno != ENOENT) {
            fprintf(stderr, "cannot remove staged library directory: %s\n", strerror(errno));
            status = 1;
        }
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
        fputs(host.library_build ? "library build failed; previous bundles preserved\n" :
              "package build failed; previous executable preserved\n", stderr);
    package_free_graph(&graph);
    package_free_native_paths(&paths);
    free(host.temporary);
    free(host.stage);
    free(host.header);
    free(host.library);
    free(host.published);
    free(lock_path);
    free(output);
    free(build);
    free(root);
    free(cwd);
    return status;
}
