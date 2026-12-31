#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <stdint.h>
#include <limits.h>
#include "../../common/package_build_internal.h"
#include "../../common/package_plan.h"
#include "../../toolchain/clang_windows.h"
#include "../../target/target.h"
#include "driver_internal.h"
#include "clang_backend.h"
#include "clang_temp.h"
#include "wide_format.h"

#include "native_include_args.h"
int package_preprocess_native(const wchar_t *input, const wchar_t *output,
                              NativeUnits units, size_t first, size_t count, NativeMode mode) {
    wchar_t *buf = calloc(4 * 32768, sizeof *buf);
    if (!buf) return 0;
    MeoWindowsClang tool;
    unsigned long status;
    wchar_t *command = buf + 3 * 32768;
    const wchar_t *action = mode == MEO_INLINE_ADAPTER ? L"-E -dI" :
                            mode == MEO_UNIT_DEBUG_IR ? L"-g -O0 -S -emit-llvm" : L"-S -emit-llvm";
    int ok = meo_windows_clang_toolchain(&tool, buf, buf + 32768, buf + 65536, 32768) &&
        meo_wide_format(command, 32768,
            L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
            L"-std=c99 %ls -x c \"%ls\" -o \"%ls\"", tool.executable, tool.sysroot, action, input, output) >= 0 &&
        native_include_args(command, 32768, units, first, count) &&
        meo_windows_clang_run(tool.executable, command, NULL, &status) && !status;
    free(buf);
    return ok;
}

PackagePath *package_stdlib_path(void) {
    wchar_t root[32768];
    return meo_windows_compiler_directory(root, 32768) ? package_join(root, L"stdlib") : NULL;
}

static int reserved_output_name(const wchar_t *name) {
    if (!_wcsicmp(name, L"CON") || !_wcsicmp(name, L"PRN") ||
        !_wcsicmp(name, L"AUX") || !_wcsicmp(name, L"NUL"))
        return 1;
    return wcslen(name) == 4 &&
           (!_wcsnicmp(name, L"COM", 3) || !_wcsnicmp(name, L"LPT", 3)) &&
           ((name[3] >= L'1' && name[3] <= L'9') ||
            name[3] == 0x00b9 || name[3] == 0x00b2 || name[3] == 0x00b3);
}

typedef struct {
    MeoBuildNativePackage build;
    const wchar_t *c_path, *exe_path;
    NativePaths *paths;
    MeoClangStage *clang_stage;
    MeoBuildProfile profile;
} PackageNativeBuild;

static int validate_and_build(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    PackageNativeBuild *build = context;
    if (build->clang_stage) {
        NativeValidation native = {build->c_path, build->paths->headers, build->paths->header_count,
                                   build->paths->libraries, build->paths->library_count, 0, NULL, NULL, 0, 0};
        int ok = driver_validate_native_output(&native, generated, declarations, symbols);
        if (ok)
            ok = meo_clang_build_executable_in_stage_profile(generated, build->clang_stage,
                                                             build->profile);
        if (!meo_release_native_snapshots(native.snapshots))
            ok = 0;
        if (!meo_release_native_header_guard(native.header_guard))
            ok = 0;
        return ok;
    }
    return build->build(build->c_path, build->exe_path, generated, declarations, symbols,
                        build->paths->headers, build->paths->header_count,
                        build->paths->libraries, build->paths->library_count, build->profile);
}

typedef struct {
    const wchar_t *directory, *output;
    wchar_t temp_c[MAX_PATH], temp_exe[32768], temp_declarations[MAX_PATH], temp_symbols[MAX_PATH];
    wchar_t debug_map_temp[MAX_PATH], debug_map_path[32768];
    char *generated_source_path;
    PackageNativeBuild native;
    WindowsClangSourceFiles clang_files;
    NativeValidation library_native;
    char *display;
    wchar_t stage[MAX_PATH], *header, *library, *published;
    int committed, library_build, stage_created, stage_reserved, clang_app, source_export;
    MeoBuildProfile profile;
} WindowsPackageBuild;

static int prepare_package_output(PackageBuild *build) {
    WindowsPackageBuild *host = build->host;
    wchar_t temp_dir[MAX_PATH];
    int native_free = !build->paths->header_count && !build->paths->library_count;
    host->clang_app = !host->library_build && native_free;
    if (host->library_build) {
        if (!GetTempFileNameW(host->directory, L"vol", 0, host->stage)) {
            fputs("cannot reserve staged library path\n", stderr);
            return 0;
        }
        host->stage_reserved = 1;
        if (!DeleteFileW(host->stage)) {
            fprintf(stderr, "cannot release staged library path (Windows error %lu)\n", GetLastError());
            return 0;
        }
        host->stage_reserved = 0;
        if (!CreateDirectoryW(host->stage, NULL)) {
            fprintf(stderr, "cannot create staged library directory (Windows error %lu)\n", GetLastError());
            host->stage[0] = 0;
            return 0;
        }
        host->stage_created = 1;
        const wchar_t *stage_path = host->stage;
        wchar_t *name = package_wide(build->package->manifest.name);
        size_t length = name ? wcslen(name) : 0;
        wchar_t *leaf = name && length < SIZE_MAX / sizeof(*leaf) - 16 ?
                        malloc((length + 16) * sizeof(*leaf)) : NULL;
        if (leaf) {
            if (meo_wide_format(leaf, length + 16, L"%ls.h", name) >= 0)
                host->header = package_join(stage_path, leaf);
            if (meo_wide_format(leaf, length + 16, host->source_export ? L"%ls.c" : L"%ls.dll", host->source_export ? L"program" : name) >= 0)
                host->library = package_join(stage_path, leaf);
        }
        const wchar_t *stage_leaf = wcsrchr(stage_path, L'\\');
        size_t stage_length = stage_leaf ? wcslen(stage_leaf + 1) : 0;
        wchar_t *bundle = name && stage_length && length <= SIZE_MAX / sizeof(*bundle) - stage_length - 10 ?
                          malloc((length + stage_length + 10) * sizeof(*bundle)) : NULL;
        if (bundle) {
            if (meo_wide_format(bundle, length + stage_length + 10,
                                host->source_export ? L"%ls-%ls.meoc" : L"%ls-%ls.meolib", name, stage_leaf + 1) >= 0)
                host->published = package_join(host->directory, bundle);
        }
        free(bundle);
        free(leaf);
        free(name);
        if (!host->header || !host->library || !host->published ||
            !(build->library_header = _wfopen(host->header, L"wb"))) {
            fputs("cannot prepare staged library output\n", stderr);
            return 0;
        }
    }
    if (host->clang_app || host->library_build) {
        int opened = driver_windows_open_clang_source_files(&host->clang_files);
        build->generated = host->clang_files.streams[0];
        build->declarations = host->clang_files.streams[1];
        build->symbols = host->clang_files.streams[2];
        host->native.c_path = host->clang_files.paths[0];
        if (!opened || (host->clang_app &&
            (!meo_clang_stage_create_in(host->directory, &host->native.clang_stage) ||
             meo_wide_format(host->temp_exe, 32768, L"%ls\\output.exe",
                             meo_clang_stage_path(host->native.clang_stage)) < 0)) ||
            (host->library_build && !meo_clang_stage_create_in(host->directory, &host->native.clang_stage))) {
            fputs("cannot create secure package build files\n", stderr);
            return 0;
        }
    } else {
        DWORD temp_length = GetTempPathW(MAX_PATH, temp_dir);
        if (!temp_length || temp_length >= MAX_PATH ||
            !GetTempFileNameW(temp_dir, L"voc", 0, host->temp_c) ||
            !GetTempFileNameW(temp_dir, L"vod", 0, host->temp_declarations) ||
            !GetTempFileNameW(temp_dir, L"vos", 0, host->temp_symbols) ||
            !GetTempFileNameW(host->directory, L"vox", 0, host->temp_exe) ||
            !(build->generated = _wfopen(host->temp_c, L"w+b")) ||
            !(build->declarations = _wfopen(host->temp_declarations, L"w+b")) ||
            !(build->symbols = _wfopen(host->temp_symbols, L"w+b"))) {
            fputs("cannot create temporary build files\n", stderr);
            return 0;
        }
        host->native.c_path = host->temp_c;
    }
    host->native.exe_path = host->temp_exe;
    host->native.paths = build->paths;
    if (host->profile == MEO_BUILD_PROFILE_DEBUG && host->source_export) {
        const wchar_t *leaf = wcsrchr(host->library, L'\\');
        wchar_t final_source[32768];
        if (!leaf || meo_wide_format(final_source, 32768, L"%ls%ls", host->published, leaf) < 0 ||
            !(host->generated_source_path = package_utf8(final_source))) {
            fputs("cannot allocate C artifact debug source path\n", stderr);
            return 0;
        }
        build->generated_source_path = host->generated_source_path;
    } else if (host->profile == MEO_BUILD_PROFILE_DEBUG && !host->library_build) {
        host->generated_source_path = package_utf8(host->clang_app
                                                   ? host->clang_files.paths[0] : host->temp_c);
        if (!host->generated_source_path) {
            fputs("cannot allocate compiler debug generated path\n", stderr);
            return 0;
        }
        build->generated_source_path = host->generated_source_path;
    }
    if (host->library_build) {
        host->library_native.generated = host->library_build ? host->clang_files.paths[0] : host->temp_c;
        host->library_native.headers = build->paths->headers;
        host->library_native.header_count = build->paths->header_count;
        host->library_native.libraries = build->paths->libraries;
        host->library_native.library_count = build->paths->library_count;
        host->library_native.library = 1;
        build->validate_native = driver_validate_native_output;
        build->native_context = &host->library_native;
    } else {
        build->validate_native = validate_and_build;
        build->native_context = &host->native;
    }
    return 1;
}

static int finish_package_output(PackageBuild *build) {
    WindowsPackageBuild *host = build->host;
    int closed = fclose(build->symbols);
    build->symbols = NULL;
    if (closed) {
        fputs("cannot finish temporary symbol file\n", stderr);
        return 0;
    }
    if (host->clang_app) {
        host->clang_files.streams[0] = build->generated;
        host->clang_files.streams[1] = build->declarations;
        host->clang_files.streams[2] = NULL;
        if (!driver_windows_close_clang_source_files(&host->clang_files))
            return 0;
    }
    if (host->library_build) {
        host->display = package_utf8(host->published);
        if (!host->display) {
            fputs("cannot display library bundle path\n", stderr);
            return 0;
        }
        if (host->source_export) {
            const wchar_t *source = wcsrchr(host->library, L'\\');
            const wchar_t *header = wcsrchr(host->header, L'\\');
            const wchar_t *bundle = wcsrchr(host->published, L'\\');
            const wchar_t *files[3] = {source ? source + 1 : NULL, header ? header + 1 : NULL, L"source.meodbg.json"};
            const wchar_t *inputs[3] = {host->clang_files.paths[0], host->header, host->debug_map_temp};
            size_t count = host->profile == MEO_BUILD_PROFILE_DEBUG ? 3 : 2;
            wchar_t staged[32768];
            host->clang_files.streams[0] = build->generated;
            host->clang_files.streams[1] = build->declarations;
            host->clang_files.streams[2] = NULL;
            if (!source || !header || !bundle)
                return 0;
            for (size_t i = 0; i < count; ++i) {
                if (meo_wide_format(staged, 32768, L"%ls\\%ls", meo_clang_stage_path(host->native.clang_stage), files[i]) < 0 ||
                    !CopyFileW(inputs[i], staged, TRUE)) {
                    fputs("cannot stage C artifact inputs\n", stderr);
                    return 0;
                }
            }
            if (!driver_windows_close_clang_source_files(&host->clang_files))
                return 0;
            int ok = meo_clang_stage_publish(host->native.clang_stage, bundle + 1, files, count);
            host->committed = meo_clang_stage_is_published(host->native.clang_stage);
            return ok;
        }
        if (!host->library_native.snapshots || host->library_native.clang_native) {
            FILE *generated = _wfopen(host->clang_files.paths[0], L"rb");
            FILE *header = _wfopen(host->header, L"rb");
            const wchar_t *dll_name = wcsrchr(host->library, L'\\');
            const wchar_t *header_name = wcsrchr(host->header, L'\\');
            const wchar_t *bundle_name = wcsrchr(host->published, L'\\');
            int ok = generated && header && dll_name && header_name && bundle_name &&
                     (!host->library_native.snapshots ||
                      meo_check_native_library_names(host->library_native.snapshots, host->library)) &&
                     meo_clang_build_library_in_stage(generated, header, host->native.clang_stage, dll_name + 1,
                                                      host->library_native.snapshots);
            if (generated && fclose(generated))
                ok = 0;
            if (header && fclose(header))
                ok = 0;
            host->clang_files.streams[0] = build->generated;
            host->clang_files.streams[1] = build->declarations;
            host->clang_files.streams[2] = NULL;
            if (!driver_windows_close_clang_source_files(&host->clang_files))
                ok = 0;
            wchar_t staged_header[32768];
            if (ok && (meo_wide_format(staged_header, 32768, L"%ls\\%ls",
                                       meo_clang_stage_path(host->native.clang_stage), header_name + 1) < 0 ||
                       !CopyFileW(host->header, staged_header, TRUE))) {
                fputs("could not stage Clang library header for publication\n", stderr);
                ok = 0;
            }
            if (!meo_release_native_snapshots(host->library_native.snapshots))
                ok = 0;
            host->library_native.snapshots = NULL;
            if (!meo_release_native_header_guard(host->library_native.header_guard))
                ok = 0;
            host->library_native.header_guard = NULL;
            if (!ok) {
                fputs("cannot build secure Clang library output\n", stderr);
                return 0;
            }
            const wchar_t *files[] = {header_name + 1, dll_name + 1};
            ok = meo_clang_stage_publish(host->native.clang_stage, bundle_name + 1, files, 2);
            host->committed = meo_clang_stage_is_published(host->native.clang_stage);
            return ok;
        }
        fputs("Clang cannot build this library package with its native providers\n", stderr);
        return 0;
    }
    host->display = package_utf8(host->output);
    if (!host->display) {
        fputs("cannot display executable path\n", stderr);
        return 0;
    }
    const wchar_t *destination = host->output;
    wchar_t final_path[32768];
    if (host->clang_app) {
        const wchar_t *leaf = wcsrchr(host->output, L'\\');
        if (!leaf || meo_wide_format(final_path, 32768, L"%ls",
                                     meo_clang_stage_path(host->native.clang_stage)) < 0) {
            fputs("cannot resolve secure package destination\n", stderr);
            return 0;
        }
        wchar_t *stage_leaf = wcsrchr(final_path, L'\\');
        if (!stage_leaf || meo_wide_format(stage_leaf, 32768 - (size_t)(stage_leaf - final_path),
                                           L"%ls", leaf) < 0) {
            fputs("cannot resolve secure package destination\n", stderr);
            return 0;
        }
        destination = final_path;
    }
    DWORD replace_error = ERROR_SUCCESS;
    for (int attempt = 0; attempt < 40; ++attempt) {
        if (MoveFileExW(host->temp_exe, destination, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            replace_error = ERROR_SUCCESS;
            break;
        }
        replace_error = GetLastError();
        if (replace_error != ERROR_ACCESS_DENIED && replace_error != ERROR_SHARING_VIOLATION)
            break;
        /* A just-exited child can keep its image open briefly after wait returns. */
        if (attempt + 1 < 40)
            Sleep(25);
    }
    if (replace_error != ERROR_SUCCESS) {
        fprintf(stderr, "cannot replace package executable (Windows error %lu)\n", replace_error);
        return 0;
    }
    host->temp_exe[0] = 0;
    if (host->debug_map_temp[0]) {
        if (!MoveFileExW(host->debug_map_temp, host->debug_map_path,
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            fprintf(stderr, "cannot publish compiler debug map (Windows error %lu)\n", GetLastError());
            return 0;
        }
        host->debug_map_temp[0] = 0;
    }
    host->committed = 1;
    return 1;
}

int meo_build_package(MeoBuildNativePackage build_native,
                      int locked, int offline, int update, const wchar_t *target,
                      unsigned disabled_features, int report, MeoBuildProfile profile,
                      const MeoPackageBuildOverride *override) {
    Graph graph = {0};
    NativePaths native_paths = {0};
    int status = 1;
    wchar_t cwd[32768];
    wchar_t *root = NULL, *build = NULL, *lock_path = NULL, *output = NULL, *name = NULL;
    wchar_t *output_dir = NULL;
    HANDLE lock = INVALID_HANDLE_VALUE;
    WindowsPackageBuild host = {0};
    PackageBuild compilation = {0};
    MeoPackageRequest request = {locked, offline, update, disabled_features, profile};
    MeoPackagePlan plan = {0};
    (void)offline;
    DWORD n = GetCurrentDirectoryW(32768, cwd);
    if (!n || n >= 32768 || !(root = package_canonical(cwd, 1)) ||
        !(build = package_join(root, L"build")) || !(lock_path = package_join(build, L".meo-build.lock"))) {
        fputs("cannot prepare package build directory\n", stderr);
        goto cleanup;
    }
    if (!CreateDirectoryW(build, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
        fprintf(stderr, "cannot create build directory (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    lock = CreateFileW(lock_path, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS,
                       FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (lock == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "cannot lock package build (another build may be running; Windows error %lu)\n",
                GetLastError());
        goto cleanup;
    }
    Package *p = package_prepare_build(&graph, root, update, target != NULL, locked);
    if (!p)
        goto cleanup;
    if (override && override->entry)
        p->manifest.entry = override->entry;
    if (!meo_package_plan_init(&plan, &request, p->manifest.kind, p->manifest.name)) {
        fputs("cannot prepare package build plan\n", stderr);
        goto cleanup;
    }
    if (!package_test_plan(&plan, override))
        goto cleanup;
    if (plan.update) {
        status = 0;
        goto cleanup;
    }
    if (!meo_package_plan_artifact(&plan, p->manifest.source_artifact))
        goto cleanup;
    output_dir = plan.profile == MEO_BUILD_PROFILE_DEBUG ? package_join(build, L"debug") : build;
    if (!output_dir) {
        fputs("cannot prepare debug build directory\n", stderr);
        goto cleanup;
    }
    if (plan.profile == MEO_BUILD_PROFILE_DEBUG) {
        if (!CreateDirectoryW(output_dir, NULL) && GetLastError() != ERROR_ALREADY_EXISTS) {
            fprintf(stderr, "cannot create debug build directory (Windows error %lu)\n", GetLastError());
            goto cleanup;
        }
        DWORD attributes = GetFileAttributesW(output_dir);
        if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            fputs("debug build path must be a directory\n", stderr);
            goto cleanup;
        }
    }
    host.library_build = plan.library_build;
    host.source_export = p->manifest.source_artifact;
    host.profile = plan.profile;
    name = package_wide(plan.output_name);
    if (!name || reserved_output_name(name)) {
        fprintf(stderr, "%s: package name cannot be used as an executable name on Windows\n",
                p->manifest_path);
        goto cleanup;
    }
    wchar_t *suffix = package_wide(meo_current_target()->executable_suffix);
    size_t name_length = wcslen(name), suffix_length = suffix ? wcslen(suffix) : 0;
    wchar_t *exe_name = suffix && suffix_length < SIZE_MAX / sizeof(*exe_name) &&
                        name_length <= SIZE_MAX / sizeof(*exe_name) - suffix_length - 1
        ? malloc((name_length + suffix_length + 1) * sizeof(*exe_name)) : NULL;
    if (exe_name) {
        wcscpy(exe_name, name);
        wcscat(exe_name, suffix);
        output = package_join(output_dir, exe_name);
    }
    free(exe_name);
    free(suffix);
    if (!output) {
        fputs("cannot prepare executable path\n", stderr);
        goto cleanup;
    }
    if (plan.profile == MEO_BUILD_PROFILE_DEBUG) {
        wchar_t map_base[32768];
        if (meo_wide_format(map_base, 32768, L"%ls", output) < 0) {
            fputs("cannot resolve compiler debug map path\n", stderr);
            goto cleanup;
        }
        size_t map_base_length = wcslen(map_base);
        if (map_base_length > 4 && !_wcsicmp(map_base + map_base_length - 4, L".exe"))
            map_base[map_base_length - 4] = 0;
        if (meo_wide_format(host.debug_map_path, 32768, L"%ls.meodbg.json", map_base) < 0 ||
            !GetTempFileNameW(output_dir, L"vom", 0, host.debug_map_temp) ||
            !(compilation.debug_map = _wfopen(host.debug_map_temp, L"w+b"))) {
            fputs("cannot create compiler debug map\n", stderr);
            goto cleanup;
        }
    }
    WIN32_FIND_DATAW existing;
    if (!host.library_build) {
        HANDLE found = FindFirstFileW(output, &existing);
        if (found != INVALID_HANDLE_VALUE) {
            const wchar_t *leaf = wcsrchr(output, L'\\');
            int conflict = (existing.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) ||
                           !leaf || wcscmp(leaf + 1, existing.cFileName);
            FindClose(found);
            if (conflict) {
                fprintf(stderr, "%s: executable name conflicts with an existing filesystem entry\n",
                        p->manifest_path);
                goto cleanup;
            }
        } else if (GetLastError() != ERROR_FILE_NOT_FOUND) {
            fprintf(stderr, "%s: cannot check executable destination (Windows error %lu)\n",
                    p->manifest_path, GetLastError());
            goto cleanup;
        }
    }
    host.directory = output_dir;
    host.output = output;
    host.native.build = build_native;
    host.native.profile = plan.profile;
    graph.target = "windows-x86_64";
    graph.preprocess = package_preprocess_native;
    graph.unit_mode = plan.profile == MEO_BUILD_PROFILE_DEBUG ? MEO_UNIT_DEBUG_IR : MEO_UNIT_IR;
    compilation.graph = &graph;
    compilation.package = p;
    compilation.extra_sources = override ? override->extra_sources : NULL;
    compilation.extra_source_count = override ? override->extra_source_count : 0;
    compilation.paths = &native_paths;
    compilation.disabled_features = plan.disabled_features;
    compilation.allow_non_entry_main = override ? override->allow_non_entry_main : 0;
    compilation.host = &host;
    compilation.prepare = prepare_package_output;
    compilation.finish = finish_package_output;
    if (!package_run_build(&compilation))
        goto cleanup;
    if (report && (puts(host.display) == EOF || fflush(stdout))) {
        fputs("built package but could not print its path\n", stderr);
        goto cleanup;
    }
    status = 0;
cleanup:
    if (!meo_release_native_snapshots(host.library_native.snapshots))
        status = 1;
    if (!meo_release_native_header_guard(host.library_native.header_guard))
        status = 1;
    if (host.clang_app || host.library_build) {
        host.clang_files.streams[0] = compilation.generated;
        host.clang_files.streams[1] = compilation.declarations;
        host.clang_files.streams[2] = compilation.symbols;
        compilation.generated = compilation.declarations = compilation.symbols = NULL;
        if (!driver_windows_close_clang_source_files(&host.clang_files))
            status = 1;
    }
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
    if (compilation.debug_map) {
        fclose(compilation.debug_map);
        compilation.debug_map = NULL;
    }
    if (host.stage_created) {
        if (host.library && !DeleteFileW(host.library) && GetLastError() != ERROR_FILE_NOT_FOUND) {
            fprintf(stderr, "cannot remove staged library (Windows error %lu)\n", GetLastError());
            status = 1;
        }
        if (host.header && !DeleteFileW(host.header) && GetLastError() != ERROR_FILE_NOT_FOUND) {
            fprintf(stderr, "cannot remove staged header (Windows error %lu)\n", GetLastError());
            status = 1;
        }
        if (!RemoveDirectoryW(host.stage)) {
            fprintf(stderr, "cannot remove staged library directory (Windows error %lu)\n", GetLastError());
            status = 1;
        }
    }
    if (host.stage_reserved && !DeleteFileW(host.stage) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "cannot remove reserved library path (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (host.library_build && host.native.clang_stage &&
        !meo_clang_stage_is_published(host.native.clang_stage)) {
        wchar_t map_file[32768];
        if (host.source_export && host.profile == MEO_BUILD_PROFILE_DEBUG &&
            (meo_wide_format(map_file, 32768, L"%ls\\source.meodbg.json", meo_clang_stage_path(host.native.clang_stage)) < 0 ||
             (!DeleteFileW(map_file) && GetLastError() != ERROR_FILE_NOT_FOUND))) {
            fputs("cannot remove staged C artifact map\n", stderr);
            status = 1;
        }
        const wchar_t *paths[] = {host.header, host.library};
        wchar_t staged[32768];
        for (size_t i = 0; i < 2; ++i) {
            const wchar_t *leaf = paths[i] ? wcsrchr(paths[i], L'\\') : NULL;
            if (leaf && (meo_wide_format(staged, 32768, L"%ls%ls",
                                         meo_clang_stage_path(host.native.clang_stage), leaf) < 0 ||
                         (!DeleteFileW(staged) && GetLastError() != ERROR_FILE_NOT_FOUND))) {
                fprintf(stderr, "cannot remove private library file (Windows error %lu)\n", GetLastError());
                status = 1;
            }
        }
    }
    if (*host.temp_c && !DeleteFileW(host.temp_c)) {
        fprintf(stderr, "cannot remove temporary C file (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (*host.temp_declarations && !DeleteFileW(host.temp_declarations)) {
        fprintf(stderr, "cannot remove temporary declaration file (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (*host.temp_symbols && !DeleteFileW(host.temp_symbols)) {
        fprintf(stderr, "cannot remove temporary symbol file (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (*host.temp_exe && !DeleteFileW(host.temp_exe) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "cannot remove temporary executable (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (host.debug_map_temp[0] && !DeleteFileW(host.debug_map_temp) &&
        GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "cannot remove temporary compiler debug map (Windows error %lu)\n", GetLastError());
        status = 1;
    }
    if (!meo_clang_stage_release(host.native.clang_stage))
        status = 1;
    if (status && !host.committed && host.library_build) {
        fputs("library build failed; previous bundles preserved\n", stderr);
    } else if (status && !host.committed && output && GetFileAttributesW(output) != INVALID_FILE_ATTRIBUTES) {
        char *previous = package_utf8(output);
        fprintf(stderr, "previous executable preserved: %s\n", previous ? previous : "<path>");
        free(previous);
    } else if (status && !host.committed) {
        fputs("no executable was replaced by this build\n", stderr);
    }
    if (lock != INVALID_HANDLE_VALUE)
        CloseHandle(lock);
    free(host.display);
    free(host.header);
    free(host.library);
    free(host.published);
    free(host.generated_source_path);
    free(name);
    free(output);
    if (output_dir != build)
        free(output_dir);
    free(lock_path);
    free(build);
    free(root);
    if (!package_free_native_paths(&native_paths)) status = 1;
    package_free_graph(&graph);
    return status;
}

int meo_windows_test_build(const MeoPackageBuildOverride *override) {
    return meo_build_package(driver_build_native_package, 0, 0, 0, NULL, 0, 0,
                             MEO_BUILD_PROFILE_NORMAL, override);
}
