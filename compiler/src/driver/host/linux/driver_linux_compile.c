#include "driver_linux_backend.h"
#include "driver_linux_sources.h"
#include "driver_linux_temp.h"
#include "native_linux_validation.h"
#include "../../common/source_build.h"
#include "../../target/target.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

int driver_linux_compile_sources(const char **inputs, size_t count, const char **headers, size_t header_count,
                                 const char **libraries, size_t library_count, const char *destination,
                                 int emit_only, unsigned disabled_features) {
    int status = 1;
    LinuxNativeValidation native = {{headers, header_count}, libraries, library_count, NULL};
    Vo4Source *sources = NULL;
    LinuxProjectSources project = {0};
    char *c_path = NULL, *exe_path = NULL;
    LinuxSourceFiles files = {0};
    if (!driver_linux_prepare_sources(inputs, count, &sources, &project))
        goto cleanup;
    c_path = with_extension(inputs[0], ".c");
    exe_path = emit_only ? NULL : with_extension(inputs[0], vo4_current_target()->executable_suffix);
    int files_open = driver_linux_open_source_files(&files);
    if (!project.root || !c_path || (!emit_only && !exe_path) || !files_open) {
        fputs("could not prepare compiler output\n", stderr);
        goto cleanup;
    }
    if (!vo4_write_linux_target_preamble(files.generated)) {
        fputs("could not write target preamble\n", stderr);
        goto cleanup;
    }
    if (!destination)
        destination = c_path;
    LinuxSourceOutput output = {destination, exe_path, &files.symbols, &native};
    Vo4SourceBuild build = {sources, count, files.generated, files.declarations, files.symbols,
                            emit_only, disabled_features, driver_linux_load_module, &project,
                            emit_only ? vo4_validate_linux_native_emit :
                                (header_count || library_count ? vo4_validate_linux_native_build : vo4_reject_linux_native),
                            &native,
                            driver_linux_save_source_output, driver_linux_link_source_output, &output};
    build.target = vo4_adapter_target();
    build.headers = &native.headers.headers;
    build.header_count = &native.headers.count;
    build.libraries = &native.libraries;
    build.library_count = &native.library_count;
    build.adapter_validator = emit_only ? vo4_validate_linux_native_emit : vo4_validate_linux_native_build;
    if (driver_run_source_build(&build))
        status = 0;
cleanup:
    if (!vo4_release_linux_snapshots(native.snapshots))
        status = 1;
    if (!driver_linux_close_source_files(&files))
        status = 1;
    if (sources)
        driver_linux_release_sources(sources, count);
    driver_linux_release_project_sources(&project);
    free(c_path);
    free(exe_path);
    return status;
}
