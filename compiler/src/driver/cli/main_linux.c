#define _XOPEN_SOURCE 700
#include "compiler.h"
#include "../host/linux/driver_linux_backend.h"
#include "../host/linux/driver_linux_sources.h"
#include "../host/linux/native_linux_headers.h"
#include "../host/linux/native_linux_libraries.h"
#include "../host/linux/native_linux_link.h"
#include "../host/linux/native_linux_validation.h"
#include "../host/linux/package_linux.h"
#include "../target/target.h"
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static char *with_extension(const char *path, const char *extension) {
    size_t base = strlen(path) - 4, suffix = strlen(extension);
    if (base > SIZE_MAX - suffix - 1)
        return NULL;
    char *result = malloc(base + suffix + 1);
    if (result) {
        memcpy(result, path, base);
        memcpy(result + base, extension, suffix + 1);
    }
    return result;
}

int main(int argc, char **argv) {
    int emit_only = 0, count = 0, status = 1;
    unsigned disabled = 0;
    if (argc > 1 && (!strcmp(argv[1], "build") || !strcmp(argv[1], "update"))) {
        int update = !strcmp(argv[1], "update"), locked = 0, offline = 0;
        const char *target = NULL;
        for (int i = 2; i < argc; ++i) {
            if (!update && !strcmp(argv[i], "--locked") && !locked)
                locked = 1;
            else if (!update && !strcmp(argv[i], "--offline") && !offline)
                offline = 1;
            else if (!update && !strcmp(argv[i], "--no-weak-sets") && !(disabled & VO4_DISABLE_WEAK_SETS))
                disabled |= VO4_DISABLE_WEAK_SETS;
            else if (!update && !strcmp(argv[i], "--no-weak-map-keys") && !(disabled & VO4_DISABLE_WEAK_MAP_KEYS))
                disabled |= VO4_DISABLE_WEAK_MAP_KEYS;
            else if (update && !target && argv[i][0] != '-')
                target = argv[i];
            else {
                fputs("usage: vo4c build [--locked] [--offline] [--no-weak-sets] [--no-weak-map-keys]\n"
                      "       vo4c update [dependency.path]\n", stderr);
                return 2;
            }
        }
        return vo4_build_linux_package(locked, update, target, disabled, driver_linux_build_executable,
                                       driver_linux_build_native_executable, vo4_validate_linux_native_build);
    }
    const char **inputs = calloc((size_t)argc, sizeof(*inputs));
    const char **headers = calloc((size_t)argc, sizeof(*headers));
    const char **libraries = calloc((size_t)argc, sizeof(*libraries));
    LinuxNativeValidation native = {{headers, 0}, libraries, 0, NULL};
    Vo4Source *sources = NULL;
    LinuxProjectSources project = {0};
    char *c_path = NULL, *exe_path = NULL;
    const char *destination = NULL;
    FILE *generated = NULL, *declarations = NULL, *symbols = NULL;
    if (!inputs || !headers || !libraries) {
        fputs("could not allocate compiler arguments\n", stderr);
        goto cleanup;
    }
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--emit-c") && !emit_only)
            emit_only = 1;
        else if (!strcmp(argv[i], "--no-weak-sets") && !(disabled & VO4_DISABLE_WEAK_SETS))
            disabled |= VO4_DISABLE_WEAK_SETS;
        else if (!strcmp(argv[i], "--no-weak-map-keys") && !(disabled & VO4_DISABLE_WEAK_MAP_KEYS))
            disabled |= VO4_DISABLE_WEAK_MAP_KEYS;
        else if (!strcmp(argv[i], "build") || !strcmp(argv[i], "update")) {
            fputs("package commands must be the first argument\n", stderr);
            goto cleanup;
        } else if (!strcmp(argv[i], "--c-header")) {
            if (++i == argc)
                goto usage;
            headers[native.headers.count++] = argv[i];
        } else if (!strcmp(argv[i], "--native-lib")) {
            if (++i == argc)
                goto usage;
            libraries[native.library_count++] = argv[i];
        } else if (argv[i][0] == '-')
            goto usage;
        else
            inputs[count++] = argv[i];
    }
    if (emit_only && count > 1 && driver_linux_has_extension(inputs[count - 1], ".c"))
        destination = inputs[--count];
    if (!count)
        goto usage;
    for (int i = 0; i < count; ++i)
        if (!driver_linux_has_extension(inputs[i], ".vo4"))
            goto usage;
    sources = calloc((size_t)count, sizeof(*sources));
    if (!sources) {
        fputs("could not allocate input list\n", stderr);
        goto cleanup;
    }
    for (int i = 0; i < count; ++i) {
        sources[i].path = realpath(inputs[i], NULL);
        sources[i].text = sources[i].path ? driver_linux_read_source(sources[i].path) : NULL;
        if (!sources[i].path || !sources[i].text) {
            fprintf(stderr, "%s: could not read source\n", inputs[i]);
            goto cleanup;
        }
    }
    project.root = strdup(sources[0].path);
    if (project.root) {
        char *end = strrchr(project.root, '/');
        if (end) {
            *end = 0;
            end = strrchr(project.root, '/');
            if (end)
                end[end == project.root ? 1 : 0] = 0;
        }
    }
    c_path = with_extension(inputs[0], ".c");
    exe_path = emit_only ? NULL : with_extension(inputs[0], vo4_current_target()->executable_suffix);
    generated = tmpfile();
    declarations = tmpfile();
    symbols = tmpfile();
    if (!project.root || !c_path || (!emit_only && !exe_path) ||
        !generated || !declarations || !symbols ||
        fcntl(fileno(generated), F_SETFD, FD_CLOEXEC) ||
        fcntl(fileno(declarations), F_SETFD, FD_CLOEXEC) ||
        fcntl(fileno(symbols), F_SETFD, FD_CLOEXEC)) {
        fputs("could not prepare compiler output\n", stderr);
        goto cleanup;
    }
    if (!destination)
        destination = c_path;
    if (vo4_generate_native_project_with_options(sources, (size_t)count, generated, !emit_only,
            driver_linux_load_module, &project, declarations, symbols,
            emit_only ? vo4_validate_linux_native_emit :
                (native.headers.count || native.library_count ? vo4_validate_linux_native_build : vo4_reject_linux_native),
            (emit_only || native.headers.count || native.library_count) ? &native : NULL, disabled) &&
        driver_linux_save_generated(generated, destination) &&
        (emit_only || (native.snapshots
                           ? driver_linux_build_native_executable(destination, exe_path, &symbols, &native.snapshots)
                           : driver_linux_build_executable(destination, exe_path))))
        status = 0;
    goto cleanup;
usage:
    fputs("usage: vo4c [--emit-c] [--c-header path] [--native-lib path] [--no-weak-sets] [--no-weak-map-keys] source.vo4 [more.vo4 ...] [output.c]\n", stderr);
    status = 2;
cleanup:
    if (!vo4_release_linux_snapshots(native.snapshots))
        status = 1;
    if (generated)
        fclose(generated);
    if (declarations)
        fclose(declarations);
    if (symbols)
        fclose(symbols);
    if (sources)
        driver_linux_release_sources(sources, (size_t)count);
    while (project.loaded) {
        LinuxLoadedModule *next = project.loaded->next;
        driver_linux_release_sources(project.loaded->sources, project.loaded->count);
        free(project.loaded);
        project.loaded = next;
    }
    free(project.root);
    free(c_path);
    free(exe_path);
    free(libraries);
    free(headers);
    free(inputs);
    return status;
}
