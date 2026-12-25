#include "driver_internal.h"
#include "driver_windows_temp.h"
#include "clang_temp.h"
#include "../../common/source_build.h"
#include "../../target/target.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

static wchar_t *with_extension(const wchar_t *path, const char *extension) {
    size_t base = wcslen(path) - 4;
    int suffix = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, extension, -1, NULL, 0);
    if (!suffix || base > SIZE_MAX / sizeof(wchar_t) - (size_t)suffix)
        return NULL;
    wchar_t *result = malloc((base + (size_t)suffix) * sizeof(*result));
    if (result) {
        memcpy(result, path, base * sizeof(*result));
        if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, extension, -1, result + base, suffix)) {
            free(result);
            return NULL;
        }
    }
    return result;
}

int driver_compile_sources(const wchar_t **inputs, size_t count, const wchar_t **headers, size_t header_count,
                           const wchar_t **libraries, size_t library_count, const wchar_t *destination,
                           int emit_only, unsigned disabled_features) {
    int status = 1;
    wchar_t *c_path = NULL, *exe_path = NULL;
    MeoSource *sources = NULL;
    ProjectSources project = {0};
    WindowsSourceFiles files = {0};
    WindowsClangSourceFiles clang_files = {0};
    int clang = 1;
    if (!driver_prepare_sources(inputs, count, &sources, &project))
        goto cleanup;
    c_path = with_extension(inputs[0], ".c");
    exe_path = emit_only ? NULL : with_extension(inputs[0], meo_current_target()->executable_suffix);
    int files_open = clang ? driver_windows_open_clang_source_files(&clang_files) :
                             driver_windows_open_source_files(&files);
    FILE *generated = clang ? clang_files.streams[0] : files.generated;
    FILE *declarations = clang ? clang_files.streams[1] : files.declarations;
    FILE *symbols = clang ? clang_files.streams[2] : files.symbols;
    const wchar_t *generated_path = clang ? clang_files.paths[0] : files.generated_path;
    if (!destination)
        destination = c_path;
    if (!files_open || !destination || (!emit_only && !exe_path)) {
        fprintf(stderr, "%s: could not prepare compiler output\n", sources[0].path);
    } else {
        NativeValidation native = {generated_path, headers, header_count,
                                   libraries, library_count, emit_only, NULL, NULL, 0, 0};
        WindowsSourceOutput output = {destination, exe_path, &native, generated};
        MeoSourceBuild build = {sources, count, generated, declarations, symbols,
                                emit_only, disabled_features, driver_load_project_module, &project,
                                driver_validate_native_output, &native, driver_save_source_output,
                                driver_link_source_output, &output};
        build.target = "windows-x86_64";
        build.headers = &native.headers;
        build.header_count = &native.header_count;
        build.libraries = &native.libraries;
        build.library_count = &native.library_count;
        if (driver_run_source_build(&build))
            status = 0;
        if (!meo_release_native_snapshots(native.snapshots))
            status = 1;
        if (!meo_release_native_header_guard(native.header_guard))
            status = 1;
    }
cleanup:
    if (!(clang ? driver_windows_close_clang_source_files(&clang_files) :
                  driver_windows_close_source_files(&files)))
        status = 1;
    if (sources)
        driver_release_sources(sources, count);
    driver_release_project_sources(&project);
    free(c_path);
    free(exe_path);
    return status;
}
