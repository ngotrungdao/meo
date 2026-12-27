#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <wchar.h>
#include "clang_backend.h"
#include "../../common/source_build.h"
#include "../../common/unit_check.h"
#include "clang_staging.h"
#include "wide_format.h"
#include "native_include_args.h"
#include "../../native/pe-x64/native_pe.h"
#include "../../toolchain/clang_windows.h"

/* The response file uses UTF-16LE with a BOM. Clang runs directly, so
   shell quoting and the active ANSI codepage never apply. */
static int write_unit_response(HANDLE file, const wchar_t *text) {
    /* The bundled GNU-style driver parses backslashes as escapes even
       inside double quotes. Forward slashes work in both Clang modes. */
    while (*text) {
        wchar_t block[512];
        size_t n = 0;
        while (*text && n < sizeof(block) / sizeof(*block)) {
            block[n++] = *text == L'\\' ? L'/' : *text;
            ++text;
        }
        DWORD bytes = (DWORD)(n * sizeof(wchar_t)), written;
        if (!WriteFile(file, block, bytes, &written, NULL) || written != bytes) return 0;
    }
    return 1;
}

static int unit_response(NativeUnits units, const wchar_t *root, wchar_t *response, const wchar_t *debug) {
    if (meo_wide_format(response, 32768, L"%ls\\units.rsp", root) < 0) return 0;
    HANDLE file = CreateFileW(response, GENERIC_WRITE, 0, NULL, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        response[0] = 0;
        fprintf(stderr, "cannot create private Clang unit response file (Windows error %lu)\n",
                GetLastError());
        return 0;
    }
    int ok = write_unit_response(file, L"\ufeff");
    for (size_t i = 0; ok && i < units.count; ++i) {
        MeoUnitCheck *unit = meo_unit_check(units, i);
        const wchar_t *path = unit ? unit->ir : units.files[i];
        ok = !wcspbrk(path, L"\"\r\n") && write_unit_response(file, debug) &&
             write_unit_response(file, unit ? L"-std=c99 -x ir \"" : L"-std=c99 -x c \"") &&
             write_unit_response(file, path) && write_unit_response(file, L"\"\n");
    }
    if (!CloseHandle(file)) ok = 0;
    return ok;
}

/* Keep small commands inline. On overflow, replace only the unit list. */
static int append_c_units(wchar_t *command, size_t capacity, MeoBuildProfile profile,
                          const wchar_t *root, wchar_t *response) {
    size_t base = wcslen(command), used = base;
    const wchar_t *debug = profile == MEO_BUILD_PROFILE_DEBUG ? L"-g -O0 " : L"";
    for (size_t i = 0; i < meo_link_units.count; ++i) {
        MeoUnitCheck *check = meo_unit_check(meo_link_units, i);
        int n = meo_wide_format(command + used, capacity - used,
                                 L" %ls-std=c99 -x %ls \"%ls\"", debug,
                                 check ? L"ir" : L"c", check ? check->ir : meo_link_units.files[i]);
        if (n < 0 || used + (size_t)n >= 32767) {
            if (!unit_response(meo_link_units, root, response, debug) ||
                meo_wide_format(command + base, capacity - base, L" @\"%ls\"", response) < 0 ||
                wcslen(command) >= 32767) {
                fputs("cannot prepare Clang unit response file\n", stderr);
                return 0;
            }
            return 1;
        }
        used += (size_t)n;
    }
    return 1;
}

static int write_native_witness(const wchar_t *path, MeoNativeSnapshots *snapshots) {
    unsigned char marker[32];
    char prefix[128];
    size_t count = 0;
    NativeSymbol *symbols;
    if (!meo_windows_clang_witness_marker(marker, prefix, sizeof(prefix)) ||
        !meo_prepare_clang_witness_snapshots(snapshots, prefix, marker))
        return 0;
    symbols = meo_clang_snapshot_symbols(snapshots, &count);
    if (!symbols || !count)
        return 1;
    FILE *witness = _wfopen(path, L"wb");
    if (!witness) {
        fputs("could not create private native provider witness\n", stderr);
        return 0;
    }
    int ok = native_write_coff_witness_assembly(witness, symbols, prefix, marker);
    if (fclose(witness))
        ok = 0;
    if (!ok)
        fputs("could not write private native provider witness\n", stderr);
    return ok;
}

static int write_bytes(HANDLE output, const unsigned char *data, size_t size) {
    size_t offset = 0;
    while (offset < size) {
        DWORD chunk = size - offset > 1048576 ? 1048576 : (DWORD)(size - offset), written;
        if (!WriteFile(output, data + offset, chunk, &written, NULL) || written != chunk)
            return 0;
        offset += written;
    }
    return FlushFileBuffers(output) != 0;
}

static int rename_library_output(unsigned char **data, size_t *size, const wchar_t *name) {
    UINT codepage = GetACP();
    BOOL used_default = FALSE;
    BOOL *used = codepage == CP_UTF8 ? NULL : &used_default;
    DWORD flags = codepage == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
    int length = WideCharToMultiByte(codepage, flags, name, -1, NULL, 0, NULL, used);
    if (!length || used_default) {
        fputs("library DLL name cannot be represented in the active Windows code page\n", stderr);
        return 0;
    }
    char *encoded = malloc((size_t)length);
    if (!encoded)
        return 0;
    int ok = WideCharToMultiByte(codepage, flags, name, -1, encoded, length, NULL, used) &&
             !used_default && native_rename_dll(data, size, encoded);
    free(encoded);
    if (!ok)
        fputs("could not encode Clang DLL import name for the Windows code page\n", stderr);
    return ok;
}

static int copy_generated(FILE *input, HANDLE output) {
    unsigned char buffer[8192];
    if (fflush(input) || fseek(input, 0, SEEK_SET))
        return 0;
    size_t read;
    while ((read = fread(buffer, 1, sizeof(buffer), input)) != 0) {
        DWORD written;
        if (!WriteFile(output, buffer, (DWORD)read, &written, NULL) || written != read)
            return 0;
    }
    return !ferror(input) && FlushFileBuffers(output);
}

static int read_locked(const wchar_t *path, HANDLE *file, unsigned char **bytes, size_t *size) {
    *file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (*file == INVALID_HANDLE_VALUE)
        return 0;
    LARGE_INTEGER length;
    if (!GetFileSizeEx(*file, &length) || length.QuadPart < 0 ||
        (uint64_t)length.QuadPart > SIZE_MAX)
        return 0;
    *size = (size_t)length.QuadPart;
    *bytes = malloc(*size ? *size : 1);
    if (!*bytes)
        return 0;
    size_t offset = 0;
    while (offset < *size) {
        DWORD chunk = *size - offset > 1048576 ? 1048576 : (DWORD)(*size - offset), read;
        if (!ReadFile(*file, *bytes + offset, chunk, &read, NULL) || read != chunk)
            return 0;
        offset += read;
    }
    return 1;
}

static int remove_file(const wchar_t *path) {
    if (!*path || DeleteFileW(path) || GetLastError() == ERROR_FILE_NOT_FOUND)
        return 1;
    fprintf(stderr, "cannot remove Clang staging file (Windows error %lu)\n", GetLastError());
    return 0;
}

static int needs_winsock(const wchar_t *sysroot, wchar_t *path,
                         const unsigned char *object, size_t size, int library) {
    HANDLE file = INVALID_HANDLE_VALUE;
    unsigned char *archive = NULL;
    size_t length = 0;
    int needed = -1;
    if (meo_wide_format(path, 32768, L"%ls\\lib\\libws2_32.a", sysroot) < 0)
        return -1;
    int read_ok = read_locked(path, &file, &archive, &length);
    if (read_ok) needed = native_coff_imports(object, size, archive, length);
    free(archive);
    if (file != INVALID_HANDLE_VALUE && (!CloseHandle(file) || !read_ok))
        return -1;
    /* Preserve the former executable policy for uninspectable inputs. */
    return needed < 0 ? !library : needed;
}

static int build_output(FILE *source, FILE *header, const wchar_t *destination,
                        MeoClangStage *provided_stage, const wchar_t *library_name,
                        MeoNativeSnapshots *snapshots, MeoBuildProfile profile) {
    enum { CAPACITY = 32768, BUFFER_COUNT = 13 };
    wchar_t *buffers = calloc((size_t)CAPACITY * BUFFER_COUNT, sizeof(*buffers));
    if (!source || (!destination && !provided_stage) || !buffers) {
        free(buffers);
        fputs("could not prepare Clang output build\n", stderr);
        return 0;
    }
    wchar_t *clang_path = buffers, *linker = buffers + CAPACITY, *sysroot = buffers + CAPACITY * 2;
    wchar_t *command = buffers + CAPACITY * 3, *input = buffers + CAPACITY * 4;
    wchar_t *object = buffers + CAPACITY * 5, *binary = buffers + CAPACITY * 6;
    wchar_t *publish = buffers + CAPACITY * 7, *directory = buffers + CAPACITY * 8;
    wchar_t *leaf = buffers + CAPACITY * 9, *target = buffers + CAPACITY * 10;
    wchar_t *witness = buffers + CAPACITY * 11, *name;
    wchar_t *response = buffers + CAPACITY * 12;
    int library = header != NULL;
    MeoWindowsClang toolchain;
    MeoClangStage *stage = NULL, *destination_stage = provided_stage;
    NativeSymbol *exports = NULL;
    HANDLE staged_input = INVALID_HANDLE_VALUE;
    HANDLE checked_file = INVALID_HANDLE_VALUE, published_file = INVALID_HANDLE_VALUE;
    unsigned char *data = NULL;
    NativeSymbol *native_symbols = NULL;
    size_t native_symbol_count = 0;
    size_t size = 0;
    unsigned long status;
    int ok = 0;
    if (!provided_stage) {
        DWORD length = GetFullPathNameW(destination, 32768, directory, &name);
        if (!length || length >= 32768 || !name || !*name ||
            meo_wide_format(leaf, 32768, L"%ls", name) < 0) {
            fputs("could not resolve executable destination\n", stderr);
            goto cleanup;
        }
        *name = 0;
    }
    if ((library && !native_read_library_exports(header, &exports)) ||
        !meo_windows_clang_toolchain(&toolchain, clang_path, linker, sysroot, 32768) ||
        !meo_clang_stage_create(&stage) ||
        (!provided_stage && !meo_clang_stage_create_in(directory, &destination_stage)))
        goto cleanup;
    const wchar_t *root = meo_clang_stage_path(stage);
    const wchar_t *publish_root = meo_clang_stage_path(destination_stage);
    if (meo_wide_format(input, 32768, L"%ls\\input.c", root) < 0 ||
        meo_wide_format(object, 32768, L"%ls\\output.o", root) < 0 ||
        meo_wide_format(binary, 32768, L"%ls\\%ls", root, library ? library_name : L"output.exe") < 0 ||
        meo_wide_format(publish, 32768, L"%ls\\candidate.tmp", publish_root) < 0 ||
        (library ? meo_wide_format(target, 32768, L"%ls\\%ls", publish_root, library_name) :
         meo_wide_format(target, 32768, provided_stage ? L"%ls\\output.exe" : L"%ls", publish_root)) < 0) {
        fputs("Clang staging path is too long\n", stderr);
        goto cleanup;
    }
    if (snapshots) {
        if (meo_wide_format(witness, 32768, L"%ls\\native-witness.s", root) < 0 ||
            !write_native_witness(witness, snapshots))
            goto cleanup;
        native_symbols = meo_clang_snapshot_symbols(snapshots, &native_symbol_count);
        if (!native_symbols || (native_symbol_count && !native_symbols->name))
            goto cleanup;
    }
    if (!provided_stage) {
        name = wcsrchr(target, L'\\');
        if (!name) {
            fputs("could not resolve staged executable parent\n", stderr);
            goto cleanup;
        }
        *name = 0;
        size_t parent_length = wcslen(target);
        if (meo_wide_format(target + parent_length, 32768 - parent_length, L"\\%ls", leaf) < 0) {
            fputs("executable destination path is too long\n", stderr);
            goto cleanup;
        }
    }
    staged_input = CreateFileW(input, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW,
                               FILE_ATTRIBUTE_NORMAL, NULL);
    if (staged_input == INVALID_HANDLE_VALUE || !copy_generated(source, staged_input)) {
        fputs("could not snapshot generated C for Clang\n", stderr);
        goto cleanup;
    }
    if (!meo_windows_clang_generated_command_profile(&toolchain, command, 32768, input, object,
                                                      library, profile) ||
        !meo_windows_clang_run(clang_path, command, root, &status) || status) {
        fputs("Clang failed to compile generated C\n", stderr);
        goto cleanup;
    }
    if (!read_locked(object, &checked_file, &data, &size) ||
        /* Zero calls leave snapshot storage allocated but no list entries. */
        !native_inspect_coff_generated_object(data, size, native_symbol_count ? native_symbols : NULL, exports)) {
        fputs("could not verify Clang generated object\n", stderr);
        goto cleanup;
    }
    /* Additional native inputs may reference Winsock outside this object. */
    int opaque = meo_link_units.count || (snapshots && meo_snapshot_count(snapshots));
    int winsock = !library && opaque ? 1 : needs_winsock(toolchain.sysroot, command, data, size, library);
    if (winsock < 0) {
        fputs("cannot inspect Windows import library\n", stderr);
        goto cleanup;
    }
    free(data);
    data = NULL;
    if (!CloseHandle(checked_file)) {
        checked_file = INVALID_HANDLE_VALUE;
        fputs("could not close Clang generated object\n", stderr);
        goto cleanup;
    }
    checked_file = INVALID_HANDLE_VALUE;
    const wchar_t *witness_argument = snapshots && native_symbol_count ? witness : NULL;
    const wchar_t *const *native_arguments = snapshots ? meo_clang_snapshot_arguments(snapshots) : NULL;
    size_t native_argument_count = snapshots ? meo_snapshot_count(snapshots) : 0;
    for (MeoUnitCheck *c = meo_link_units.checks; c; c = c->next) {
        if (c->prepared) continue;
        if (meo_wide_format(command, 32768,
                L"\"%ls\" --no-default-config --target=x86_64-w64-windows-gnu --sysroot=\"%ls\" "
                L"%ls-std=c99 -S -emit-llvm -x c \"%ls\" -o \"%ls\"",
                clang_path, sysroot, profile == MEO_BUILD_PROFILE_DEBUG ? L"-g -O0 " : L"",
                meo_link_units.files[c->index], c->ir) < 0 ||
            !native_include_args(command, 32768, meo_link_units, c->dir_start, c->dir_count) ||
            !meo_windows_clang_run(clang_path, command, root, &status) || status ||
            !meo_verify_unit(c)) goto cleanup;
    }
    if (!meo_windows_clang_native_command(&toolchain, command, 32768, object, witness_argument,
                                           native_arguments, native_argument_count, binary, library, winsock) ||
        !append_c_units(command, 32768, profile, root, response) ||
        !meo_windows_clang_run(clang_path, command, root, &status) || status) {
        fputs("Clang failed to link generated output\n", stderr);
        goto cleanup;
    }
    if (!remove_file(response)) goto cleanup;
    response[0] = 0;
    if (!read_locked(binary, &checked_file, &data, &size) ||
        (library && !rename_library_output(&data, &size, library_name)) ||
        !native_inspect_executable_imports(data, size, NULL, NULL) ||
        (snapshots && !meo_verify_clang_native_image(snapshots, data, size)) ||
        (library && !native_isolate_dll_exports(data, size, exports))) {
        fputs("could not verify Clang generated output\n", stderr);
        goto cleanup;
    }
    published_file = CreateFileW(publish, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW,
                                 FILE_ATTRIBUTE_NORMAL, NULL);
    if (published_file == INVALID_HANDLE_VALUE || !write_bytes(published_file, data, size)) {
        fputs("could not stage Clang output for publication\n", stderr);
        goto cleanup;
    }
    if (!CloseHandle(published_file)) {
        published_file = INVALID_HANDLE_VALUE;
        fputs("could not close staged Clang output\n", stderr);
        goto cleanup;
    }
    published_file = INVALID_HANDLE_VALUE;
    if (!MoveFileExW(publish, target, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        fprintf(stderr, "could not publish Clang output (Windows error %lu)\n", GetLastError());
        goto cleanup;
    }
    publish[0] = 0;
    ok = 1;
cleanup:
    if (staged_input != INVALID_HANDLE_VALUE && !CloseHandle(staged_input))
        ok = 0;
    if (checked_file != INVALID_HANDLE_VALUE && !CloseHandle(checked_file))
        ok = 0;
    if (published_file != INVALID_HANDLE_VALUE && !CloseHandle(published_file))
        ok = 0;
    free(data);
    native_free_symbols(exports);
    if (!remove_file(input))
        ok = 0;
    if (!remove_file(object))
        ok = 0;
    if (!remove_file(binary))
        ok = 0;
    if (!remove_file(witness))
        ok = 0;
    if (!remove_file(response))
        ok = 0;
    if (!remove_file(publish))
        ok = 0;
    if (!provided_stage && !meo_clang_stage_release(destination_stage))
        ok = 0;
    if (!meo_clang_stage_release(stage))
        ok = 0;
    free(buffers);
    if (!ok)
        fputs("could not complete Clang output build\n", stderr);
    return ok;
}

int meo_clang_build_executable(FILE *source, const wchar_t *destination) {
    return build_output(source, NULL, destination, NULL, NULL, NULL,
                        MEO_BUILD_PROFILE_NORMAL);
}

int meo_clang_build_executable_profile(FILE *source, const wchar_t *destination,
                                      MeoBuildProfile profile) {
    return build_output(source, NULL, destination, NULL, NULL, NULL, profile);
}

int meo_clang_build_native_executable(FILE *source, const wchar_t *destination,
                                      MeoNativeSnapshots *snapshots) {
    return build_output(source, NULL, destination, NULL, NULL, snapshots,
                        MEO_BUILD_PROFILE_NORMAL);
}

int meo_clang_build_native_executable_profile(FILE *source, const wchar_t *destination,
                                             MeoNativeSnapshots *snapshots,
                                             MeoBuildProfile profile) {
    return build_output(source, NULL, destination, NULL, NULL, snapshots, profile);
}

int meo_clang_build_executable_in_stage(FILE *source, MeoClangStage *destination_stage) {
    if (!destination_stage) {
        fputs("missing private executable destination\n", stderr);
        return 0;
    }
    return build_output(source, NULL, NULL, destination_stage, NULL, NULL,
                        MEO_BUILD_PROFILE_NORMAL);
}

int meo_clang_build_executable_in_stage_profile(FILE *source, MeoClangStage *destination_stage,
                                               MeoBuildProfile profile) {
    if (!destination_stage) {
        fputs("missing private executable destination\n", stderr);
        return 0;
    }
    return build_output(source, NULL, NULL, destination_stage, NULL, NULL, profile);
}

int meo_clang_build_library_in_stage(FILE *source, FILE *header, MeoClangStage *destination_stage,
                                     const wchar_t *library_name, MeoNativeSnapshots *snapshots) {
    size_t length = library_name ? wcslen(library_name) : 0;
    if (!header || !destination_stage || length <= 4 || _wcsicmp(library_name + length - 4, L".dll")) {
        fputs("invalid private library destination, export header, or DLL name\n", stderr);
        return 0;
    }
    for (size_t i = 0; i < length; ++i) {
        if (library_name[i] < 32 || wcschr(L"\\/:*?\"<>|", library_name[i])) {
            fputs("invalid private library name\n", stderr);
            return 0;
        }
    }
    return build_output(source, header, NULL, destination_stage, library_name, snapshots,
                        MEO_BUILD_PROFILE_NORMAL);
}
