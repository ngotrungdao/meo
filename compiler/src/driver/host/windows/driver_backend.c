#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "driver_internal.h"
#include "native_headers.h"
#include "clang_backend.h"
#include "wide_format.h"
#include "../../toolchain/tcc_windows.h"
#include "../../native/pe-x64/native_pe.h"

int driver_save_c(FILE *generated, const wchar_t *path) {
    char bytes[8192];
    size_t count;
    int ok = 1;
    FILE *file = _wfopen(path, L"wb");
    if (!file)
        return 0;
    rewind(generated);
    while ((count = fread(bytes, 1, sizeof(bytes), generated)) != 0) {
        if (fwrite(bytes, 1, count, file) != count) {
            ok = 0;
            break;
        }
    }
    if (ferror(generated))
        ok = 0;
    if (fclose(file))
        ok = 0;
    return ok;
}

int driver_save_source_output(void *context, FILE *generated) {
    WindowsSourceOutput *output = context;
    if (driver_save_c(generated, output->destination))
        return 1;
    fputs("could not save the generated C file\n", stderr);
    return 0;
}

int driver_link_source_output(void *context) {
    WindowsSourceOutput *output = context;
    int built = output->native->clang_native ?
        (output->native->snapshots ?
         vo4_clang_build_native_executable(output->generated, output->executable, output->native->snapshots) :
         vo4_clang_build_executable(output->generated, output->executable)) :
        driver_build_executable_with_native(output->destination, output->executable,
                                            output->native->snapshots, output->generated, 0);
    if (built)
        return 1;
    fputs("C backend failed to build the executable. The generated C file was retained.\n", stderr);
    return 0;
}

int driver_build_executable_with_native(const wchar_t *c_path, const wchar_t *exe_path,
                                        Vo4NativeSnapshots *snapshots, FILE *generated, int clang) {
    if (clang)
        return vo4_clang_build_executable(generated, exe_path);
    static wchar_t backend[32768];
    static wchar_t command[32768];
    wchar_t directory[MAX_PATH], input[MAX_PATH], binary[MAX_PATH], replacement[MAX_PATH] = L"";
    wchar_t destination[32768];
    const wchar_t *input_leaf, *binary_leaf;
    wchar_t *leaf;
    DWORD length;
    Vo4WindowsCToolchain toolchain;
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child;
    DWORD status = 1;
    int ok = 0;
    if (!vo4_windows_c_toolchain(&toolchain, backend, sizeof(backend) / sizeof(*backend)))
        return 0;
    length = GetTempPathW(MAX_PATH, directory);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(directory, L"voc", 0, input))
        return 0;
    if (!GetTempFileNameW(directory, L"vox", 0, binary)) {
        DeleteFileW(input);
        return 0;
    }
    input_leaf = wcsrchr(input, L'\\') + 1;
    binary_leaf = wcsrchr(binary, L'\\') + 1;
    if (!CopyFileW(c_path, input, FALSE))
        goto cleanup;
    if (!vo4_windows_executable_command(&toolchain, command, sizeof(command) / sizeof(*command),
            input_leaf, binary_leaf, snapshots ? vo4_snapshot_arguments(snapshots) : NULL,
            snapshots ? vo4_snapshot_count(snapshots) : 0,
            snapshots ? vo4_native_runtime_arguments(snapshots) : NULL, snapshots != NULL))
        goto command_too_long;
    startup.cb = sizeof(startup);
    if (!CreateProcessW(backend, command, NULL, NULL, FALSE, 0, NULL, directory, &startup, &child)) {
        fprintf(stderr, "could not start bundled TCC (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    if (status != 0 || (snapshots && !vo4_verify_native_link(snapshots, binary)))
        goto cleanup;
    length = GetFullPathNameW(exe_path, 32768, destination, NULL);
    if (!length || length >= 32768 || !(leaf = wcsrchr(destination, L'\\')))
        goto cleanup;
    if (leaf == destination + 2 && destination[1] == L':')
        leaf[1] = 0;
    else
        *leaf = 0;
    if (!GetTempFileNameW(destination, L"vob", 0, replacement) ||
        !CopyFileW(binary, replacement, FALSE) ||
        !MoveFileExW(replacement, exe_path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fprintf(stderr, "could not save executable (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    ok = 1;
    goto cleanup;
command_too_long:
    fputs("native linker command exceeds the Windows command-line limit\n", stderr);
cleanup:
    DeleteFileW(input);
    DeleteFileW(binary);
    if (*replacement)
        DeleteFileW(replacement);
    return ok;
}

static int isolate_library_exports(const wchar_t *path, const wchar_t *header_path) {
    FILE *header = _wfopen(header_path, L"rb"), *library = NULL;
    NativeSymbol *symbols = NULL;
    unsigned char *data = NULL;
    long length = -1;
    int ok = 0;
    if (!header || !native_read_library_exports(header, &symbols))
        goto cleanup;
    if (fclose(header)) {
        header = NULL;
        goto cleanup;
    }
    header = NULL;
    library = _wfopen(path, L"r+b");
    if (library && !fseek(library, 0, SEEK_END) && (length = ftell(library)) >= 0 &&
        !fseek(library, 0, SEEK_SET) && (data = malloc(length ? (size_t)length : 1)) &&
        fread(data, 1, (size_t)length, library) == (size_t)length &&
        native_isolate_dll_exports(data, (size_t)length, symbols) &&
        !fseek(library, 0, SEEK_SET) && fwrite(data, 1, (size_t)length, library) == (size_t)length)
        ok = 1;
cleanup:
    if (header && fclose(header))
        ok = 0;
    if (library && fclose(library))
        ok = 0;
    free(data);
    native_free_symbols(symbols);
    if (!ok)
        fputs("could not isolate standalone DLL exports\n", stderr);
    return ok;
}

int driver_build_library(const wchar_t *c_path, const wchar_t *dll_path, const wchar_t *header,
                         Vo4NativeSnapshots *snapshots) {
    wchar_t backend[32768], command[32768], temporary[MAX_PATH], directory[MAX_PATH] = L"";
    wchar_t input[MAX_PATH] = L"", binary[MAX_PATH] = L"", definitions[MAX_PATH] = L"";
    Vo4WindowsCToolchain toolchain;
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child;
    DWORD status = 1;
    int ok = 0, reserved = 0, created = 0;
    DWORD length = GetTempPathW(MAX_PATH, temporary);
    if (!vo4_windows_c_toolchain(&toolchain, backend, sizeof(backend) / sizeof(*backend)) ||
        !length || length >= MAX_PATH || !GetTempFileNameW(temporary, L"vld", 0, directory)) {
        fputs("cannot prepare shared library backend files\n", stderr);
        goto cleanup;
    }
    reserved = 1;
    if (!DeleteFileW(directory)) {
        fputs("cannot release temporary library path\n", stderr);
        goto cleanup;
    }
    reserved = 0;
    if (!CreateDirectoryW(directory, NULL)) {
        fputs("cannot create temporary library directory\n", stderr);
        goto cleanup;
    }
    created = 1;
    if (!GetTempFileNameW(directory, L"voc", 0, input) ||
        vo4_wide_format(binary, MAX_PATH, L"%ls\\library.dll", directory) < 0 ||
        vo4_wide_format(definitions, MAX_PATH, L"%ls\\library.def", directory) < 0 ||
        !CopyFileW(c_path, input, FALSE)) {
        fputs("cannot prepare shared library backend files\n", stderr);
        goto cleanup;
    }
    const wchar_t *directory_leaf = wcsrchr(directory, L'\\') + 1;
    const wchar_t *input_leaf = wcsrchr(input, L'\\') + 1;
    const wchar_t *binary_leaf = wcsrchr(binary, L'\\') + 1;
    int written = vo4_wide_format(command, sizeof(command) / sizeof(*command),
        L"\"%ls\" %ls -shared -DVO4_LIBRARY_RUNTIME -Wl,--dynamicbase %ls-o \"%ls\\%ls\" -x c \"%ls\\%ls\"",
        toolchain.executable, toolchain.c_standard, snapshots ? L"-nostdlib " : L"",
        directory_leaf, binary_leaf, directory_leaf, input_leaf);
    if (written < 0 || (size_t)written >= sizeof(command) / sizeof(*command)) {
        fputs("shared library backend command is too long\n", stderr);
        goto cleanup;
    }
    if (snapshots) {
        size_t used = (size_t)written, capacity = sizeof(command) / sizeof(*command);
        const wchar_t **libraries = vo4_snapshot_arguments(snapshots);
        const wchar_t **runtime = vo4_native_runtime_arguments(snapshots);
        int added = vo4_wide_format(command + used, capacity - used, L" -x none");
        if (added < 0 || (size_t)added >= capacity - used)
            goto command_too_long;
        used += (size_t)added;
        for (size_t i = 0; i < vo4_snapshot_count(snapshots); ++i) {
            added = vo4_wide_format(command + used, capacity - used, L" \"%ls\"", libraries[i]);
            if (added < 0 || (size_t)added >= capacity - used)
                goto command_too_long;
            used += (size_t)added;
        }
        added = vo4_wide_format(command + used, capacity - used, L" \"%ls\" \"%ls\" \"%ls\" \"%ls\"",
                            runtime[VO4_WINDOWS_RUNTIME_DLLCRT1],
                            runtime[VO4_WINDOWS_RUNTIME_LIBTCC1],
                            runtime[VO4_WINDOWS_RUNTIME_MSVCRT],
                            runtime[VO4_WINDOWS_RUNTIME_KERNEL32]);
        if (added < 0 || (size_t)added >= capacity - used)
            goto command_too_long;
    }
    startup.cb = sizeof(startup);
    if (!CreateProcessW(backend, command, NULL, NULL, FALSE, 0, NULL, temporary, &startup, &child)) {
        fprintf(stderr, "could not start bundled TCC (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    if (WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(child.hProcess, &status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    if (status) {
        fprintf(stderr, "C backend failed to build the DLL (exit %lu)\n", status);
        goto cleanup;
    }
    if (snapshots && (!vo4_verify_native_link(snapshots, binary) ||
                      !isolate_library_exports(binary, header)))
        goto cleanup;
    if (!CopyFileW(binary, dll_path, TRUE)) {
        fprintf(stderr, "could not stage DLL (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    ok = 1;
    goto cleanup;
command_too_long:
    fputs("shared library backend command is too long\n", stderr);
cleanup:
    if (*input && !DeleteFileW(input) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "cannot remove temporary library input (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    if (*binary && !DeleteFileW(binary) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "cannot remove temporary library output (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    if (*definitions && !DeleteFileW(definitions) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "cannot remove temporary library definitions (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    if (created && !RemoveDirectoryW(directory)) {
        fprintf(stderr, "cannot remove temporary library directory (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    if (reserved && !DeleteFileW(directory) && GetLastError() != ERROR_FILE_NOT_FOUND) {
        fprintf(stderr, "cannot remove temporary library reservation (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
    return ok;
}

int driver_validate_native_output(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    NativeValidation *native = context;
    int has_native;
    enum { CAPACITY = 32768 };
    wchar_t *paths = calloc((size_t)CAPACITY * 3, sizeof(*paths));
    Vo4WindowsClang toolchain;
    if (!paths) {
        fputs("could not allocate Clang toolchain paths\n", stderr);
        return 0;
    }
    int headers_ok = vo4_windows_clang_toolchain(&toolchain, paths, paths + CAPACITY,
                                                 paths + CAPACITY * 2, CAPACITY) &&
                     vo4_validate_clang_native_headers(declarations, symbols, generated, native->generated,
                                                        native->headers, native->header_count, &has_native,
                                                        &toolchain, &native->header_guard);
    if (!headers_ok)
        fputs("Clang native header validation failed\n", stderr);
    free(paths);
    if (!headers_ok)
        return 0;
    native->clang_native = 1;
    const wchar_t **libraries = native->libraries;
    size_t library_count = native->library_count;
    if (library_count) {
        if (!vo4_snapshot_clang_native_libraries(libraries, library_count, &native->snapshots))
            return 0;
        libraries = vo4_snapshot_paths(native->snapshots);
        library_count = vo4_snapshot_count(native->snapshots);
        int clang_supported = vo4_clang_native_snapshots_supported(native->snapshots);
        if (clang_supported < 0)
            return 0;
        if (!clang_supported) {
            native->clang_native = 0;
            if (!vo4_validate_native_libraries(symbols, libraries, library_count,
                                               has_native && (!native->emit_only || native->library_count),
                                               native->snapshots) ||
                (!native->emit_only &&
                 !vo4_prepare_native_runtime(native->snapshots, symbols, native->library)))
                return 0;
            return 1;
        }
    }
    if (!vo4_validate_clang_native_libraries(symbols, libraries, library_count,
                                             has_native && (!native->emit_only || native->library_count),
                                             native->snapshots))
        return 0;
    return 1;
}

int driver_build_native_package(const wchar_t *c_path, const wchar_t *exe_path,
                                FILE *generated, FILE *declarations, FILE *symbols,
                                const wchar_t **headers, size_t header_count,
                                const wchar_t **libraries, size_t library_count) {
    NativeValidation native = {c_path, headers, header_count, libraries, library_count, 0, NULL, NULL, 0, 0};
    int ok = driver_validate_native_output(&native, generated, declarations, symbols);
    int built = ok && (native.clang_native ?
        (native.snapshots ? vo4_clang_build_native_executable(generated, exe_path, native.snapshots) :
         vo4_clang_build_executable(generated, exe_path)) :
        driver_build_executable_with_native(c_path, exe_path, native.snapshots, generated, 0));
    if (ok && !built) {
        fputs("backend failed to build package\n", stderr);
        ok = 0;
    }
    if (!vo4_release_native_snapshots(native.snapshots))
        ok = 0;
    if (!vo4_release_native_header_guard(native.header_guard))
        ok = 0;
    return ok;
}
