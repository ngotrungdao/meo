#define _GNU_SOURCE
#include "../../common/package_build_internal.h"
#include "../../common/package_plan.h"
#include "native_linux_link.h"
#include "native_linux_validation.h"
#include "driver_linux_backend.h"
#include "package_linux.h"
#include "../../target/target.h"
#include "../linux/preprocess_posix.h"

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
    int (*backend)(const char *, const char *, MeoBuildProfile);
    int (*native_backend)(const char *, const char *, FILE **, LinuxNativeSnapshots **,
                          MeoBuildProfile);
    MeoBuildProfile profile;
    MeoValidateNative validate_native;
    char *stage, *header, *library, *published;
    char *debug_map_path, *debug_map_temporary;
    int library_build, committed, stage_created, source_export;
    char *source_path, *map_in_bundle;
} LinuxPackageBuild;

static int prepare_package_output(PackageBuild *build) {
    LinuxPackageBuild *host = build->host;
    NativePaths *paths = build->paths;
    host->native.headers.count = paths->header_count;
    host->native.library_count = paths->library_count;
    host->native.headers.headers = paths->headers;
    host->native.libraries = paths->libraries;
    if (host->library_build) {
        if (asprintf(&host->stage, "%s/.meo-library-XXXXXX", host->directory) < 0) {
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
        if (asprintf(&host->library, host->source_export ? "%s/%s.c" : "%s/lib%s.so", host->stage, host->source_export ? "program" : build->package->manifest.name) < 0) {
            host->library = NULL;
            fputs("cannot allocate staged library path\n", stderr);
            return 0;
        }
        if (asprintf(&host->published, host->source_export ? "%s/%s-%s.meoc" : "%s/%s-%s.meolib", host->directory,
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
    if (length > SIZE_MAX - sizeof("/.meo-c-XXXXXX.c") ||
        !(host->temporary = malloc(length + sizeof("/.meo-c-XXXXXX.c")))) {
        fputs("cannot allocate temporary build path\n", stderr);
        return 0;
    }
    sprintf(host->temporary, "%s/.meo-c-XXXXXX.c", host->directory);
    host->fd = mkstemps(host->temporary, 2);
    if (host->fd >= 0)
        host->created = 1;
    if (host->fd < 0 || fcntl(host->fd, F_SETFD, FD_CLOEXEC) ||
        !(build->generated = fdopen(host->fd, "w+b"))) {
        fputs("cannot create temporary build file\n", stderr);
        return 0;
    }
    host->fd = -1;
    if (host->source_export && host->profile == MEO_BUILD_PROFILE_DEBUG) {
        const char *leaf = strrchr(host->library, '/');
        if (!leaf || asprintf(&host->source_path, "%s%s", host->published, leaf) < 0 ||
            asprintf(&host->map_in_bundle, "%s/source.meodbg.json", host->stage) < 0) {
            fputs("cannot prepare C artifact debug paths\n", stderr);
            return 0;
        }
        build->generated_source_path = host->source_path;
    } else if (host->profile == MEO_BUILD_PROFILE_DEBUG)
        build->generated_source_path = host->temporary;
    if (!meo_write_linux_target_preamble(build->generated)) {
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
        if (host->source_export) {
            if (rename(host->temporary, host->library)) {
                fprintf(stderr, "cannot stage C artifact: %s\n", strerror(errno));
                return 0;
            }
            host->created = 0;
            if (host->map_in_bundle) {
                if (rename(host->debug_map_temporary, host->map_in_bundle)) {
                    fprintf(stderr, "cannot stage C artifact map: %s\n", strerror(errno));
                    return 0;
                }
                host->debug_map_temporary[0] = '\0';
            }
        } else if (!driver_linux_build_library(host->temporary, host->library, host->header,
                                        build->symbols, host->native.snapshots))
            return 0;
        int closed = fclose(build->symbols);
        build->symbols = NULL;
        if (closed) {
            fputs("cannot finish temporary symbol file\n", stderr);
            return 0;
        }
        int released = meo_release_linux_snapshots(host->native.snapshots);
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
            /* Source debug directives already name the final bundle. They
               cannot follow the native-library fallback to its stage name. */
            if (host->source_export || (error != ENOSYS && error != EINVAL && error != EOPNOTSUPP)) {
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
    if (host->native.snapshots) {
        if (!host->native_backend(host->temporary, host->output,
                                  &build->symbols, &host->native.snapshots, host->profile))
            return 0;
        if (host->debug_map_temporary && *host->debug_map_temporary) {
            if (rename(host->debug_map_temporary, host->debug_map_path)) {
                fprintf(stderr, "cannot publish compiler debug map: %s\n", strerror(errno));
                return 0;
            }
            host->debug_map_temporary[0] = '\0';
        }
        return 1;
    }
    int closed = fclose(build->symbols);
    build->symbols = NULL;
    if (closed) {
        fputs("cannot finish temporary symbol file\n", stderr);
        return 0;
    }
    if (!host->backend(host->temporary, host->output, host->profile))
        return 0;
    if (host->debug_map_temporary && *host->debug_map_temporary) {
        if (rename(host->debug_map_temporary, host->debug_map_path)) {
            fprintf(stderr, "cannot publish compiler debug map: %s\n", strerror(errno));
            return 0;
        }
        host->debug_map_temporary[0] = '\0';
    }
    return 1;
}

int meo_build_linux_package(int locked, int update, const char *target, unsigned disabled_features,
                            int (*backend)(const char *, const char *, MeoBuildProfile),
                            int (*native_backend)(const char *, const char *, FILE **,
                                                  LinuxNativeSnapshots **, MeoBuildProfile),
                            int (*validate_native)(void *, FILE *, FILE *, FILE *),
                            int report, MeoBuildProfile profile,
                            const MeoPackageBuildOverride *override) {
    Graph graph = {0};
    NativePaths paths = {0};
    LinuxPackageBuild host = {0};
    PackageBuild compilation = {0};
    MeoPackageRequest request = {locked, 0, update, disabled_features, profile};
    MeoPackagePlan plan = {0};
    PackagePath *root = NULL;
    char *cwd = NULL, *build = NULL, *output = NULL, *lock_path = NULL, *output_dir = NULL;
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
    if (length > SIZE_MAX - sizeof("/.meo-build.lock") ||
        !(lock_path = malloc(length + sizeof("/.meo-build.lock")))) {
        fputs("cannot allocate package lock path\n", stderr);
        goto cleanup;
    }
    sprintf(lock_path, "%s/.meo-build.lock", build);
    lock = open(lock_path, O_RDWR | O_CREAT | O_CLOEXEC | O_NOFOLLOW, 0666);
    if (lock < 0 || fstat(lock, &info) || !S_ISREG(info.st_mode) || flock(lock, LOCK_EX | LOCK_NB)) {
        fprintf(stderr, "cannot lock package build: %s\n", strerror(errno));
        goto cleanup;
    }
    Package *package = package_prepare_build(&graph, root, update, target != NULL, locked);
    if (!package)
        goto cleanup;
    if (override && override->entry)
        package->manifest.entry = override->entry;
    if (!meo_package_plan_init(&plan, &request, package->manifest.kind, package->manifest.name)) {
        fputs("cannot prepare package build plan\n", stderr);
        goto cleanup;
    }
    if (!package_test_plan(&plan, override))
        goto cleanup;
    if (plan.update) {
        status = 0;
        goto cleanup;
    }
    if (!meo_package_plan_artifact(&plan, package->manifest.source_artifact))
        goto cleanup;
    output_dir = plan.profile == MEO_BUILD_PROFILE_DEBUG ? package_join_utf8(build, "debug") : build;
    if (!output_dir) {
        fputs("cannot prepare debug build directory\n", stderr);
        goto cleanup;
    }
    if (plan.profile == MEO_BUILD_PROFILE_DEBUG && mkdir(output_dir, 0777) && errno != EEXIST) {
        fprintf(stderr, "cannot prepare debug build directory: %s\n", strerror(errno));
        goto cleanup;
    }
    if (stat(output_dir, &info) || !S_ISDIR(info.st_mode)) {
        fputs("debug build path must be a directory\n", stderr);
        goto cleanup;
    }
    PackagePath *name = package_path_from_utf8(plan.output_name);
    output = name ? package_join(output_dir, name) : NULL;
    free(name);
    if (!output) {
        fputs("cannot prepare executable path\n", stderr);
        goto cleanup;
    }
    if (plan.profile == MEO_BUILD_PROFILE_DEBUG) {
        if (asprintf(&host.debug_map_path, "%s.meodbg.json", output) < 0 ||
            asprintf(&host.debug_map_temporary, "%s/.meodbg-XXXXXX.json", output_dir) < 0) {
            fputs("cannot prepare compiler debug map path\n", stderr);
            goto cleanup;
        }
        int map_fd = mkstemps(host.debug_map_temporary, 5);
        if (map_fd < 0 || fcntl(map_fd, F_SETFD, FD_CLOEXEC) || fchmod(map_fd, 0644)) {
            if (map_fd >= 0)
                close(map_fd);
            fputs("cannot create compiler debug map\n", stderr);
            goto cleanup;
        }
        compilation.debug_map = fdopen(map_fd, "w+b");
        if (!compilation.debug_map) {
            close(map_fd);
            fputs("cannot open compiler debug map stream\n", stderr);
            goto cleanup;
        }
    }
    host.directory = output_dir;
    host.output = output;
    host.backend = backend;
    host.native_backend = native_backend;
    host.profile = plan.profile;
    host.validate_native = validate_native;
    host.library_build = plan.library_build;
    host.source_export = package->manifest.source_artifact;
    graph.target = meo_adapter_target();
    graph.preprocess = package_preprocess_native;
    graph.unit_mode = plan.library_build ? MEO_UNIT_LIBRARY_IR :
                      plan.profile == MEO_BUILD_PROFILE_DEBUG ? MEO_UNIT_DEBUG_IR : MEO_UNIT_IR;
    compilation.graph = &graph;
    compilation.package = package;
    compilation.extra_sources = override ? override->extra_sources : NULL;
    compilation.extra_source_count = override ? override->extra_source_count : 0;
    compilation.paths = &paths;
    compilation.disabled_features = plan.disabled_features;
    compilation.allow_non_entry_main = override ? override->allow_non_entry_main : 0;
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
    if (!meo_release_linux_snapshots(host.native.snapshots))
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
        if (host.map_in_bundle && unlink(host.map_in_bundle) && errno != ENOENT) {
            fputs("cannot remove staged C artifact map\n", stderr);
            status = 1;
        }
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
    if (compilation.debug_map) {
        fclose(compilation.debug_map);
        compilation.debug_map = NULL;
    }
    if (host.debug_map_temporary && *host.debug_map_temporary &&
        unlink(host.debug_map_temporary) && errno != ENOENT) {
        fprintf(stderr, "cannot remove temporary compiler debug map: %s\n", strerror(errno));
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
    if (!package_free_native_paths(&paths)) status = 1;
    free(host.source_path);
    free(host.map_in_bundle);
    free(host.temporary);
    free(host.stage);
    free(host.header);
    free(host.library);
    free(host.published);
    free(host.debug_map_temporary);
    free(host.debug_map_path);
    free(lock_path);
    free(output);
    if (output_dir != build)
        free(output_dir);
    free(build);
    free(root);
    free(cwd);
    return status;
}

int meo_linux_test_build(const MeoPackageBuildOverride *override) {
    return meo_build_linux_package(0, 0, NULL, 0, driver_linux_build_executable,
                                   driver_linux_build_native_executable,
                                   meo_validate_linux_native_build, 0,
                                   MEO_BUILD_PROFILE_NORMAL, override);
}
