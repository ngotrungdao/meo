#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <wctype.h>
#include <limits.h>
#include "native_headers.h"
#include "clang_staging.h"
#include "wide_format.h"
#include "../../common/native_internal.h"
#include "../../target/target.h"

typedef struct {
    wchar_t *path;
    HANDLE handle;
    int directory;
} NativeHeaderLock;

struct MeoNativeHeaderGuard {
    NativeHeaderLock *locks;
    size_t count, capacity;
};

typedef struct {
    wchar_t **paths;
    size_t count, capacity;
} NativeHeaderDependencies;

static int same_path(const wchar_t *left, const wchar_t *right) {
    return CompareStringOrdinal(left, -1, right, -1, TRUE) == CSTR_EQUAL;
}

static int normalize_path(const wchar_t *path, wchar_t *full, size_t capacity) {
    DWORD length = GetFullPathNameW(path, (DWORD)capacity, full, NULL);
    return length && length < capacity;
}

static int append_dependency(NativeHeaderDependencies *dependencies, const wchar_t *path) {
    wchar_t full[32768];
    if (!normalize_path(path, full, sizeof(full) / sizeof(*full)))
        return 0;
    for (size_t i = 0; i < dependencies->count; ++i)
        if (same_path(full, dependencies->paths[i]))
            return 1;
    if (dependencies->count == dependencies->capacity) {
        size_t capacity = dependencies->capacity ? dependencies->capacity * 2 : 16;
        if (capacity < dependencies->capacity || capacity > SIZE_MAX / sizeof(*dependencies->paths))
            return 0;
        wchar_t **paths = realloc(dependencies->paths, capacity * sizeof(*paths));
        if (!paths)
            return 0;
        dependencies->paths = paths;
        dependencies->capacity = capacity;
    }
    size_t length = wcslen(full) + 1;
    if (length > SIZE_MAX / sizeof(*full))
        return 0;
    dependencies->paths[dependencies->count] = malloc(length * sizeof(*full));
    if (!dependencies->paths[dependencies->count])
        return 0;
    memcpy(dependencies->paths[dependencies->count], full, length * sizeof(*full));
    ++dependencies->count;
    return 1;
}

static void release_dependencies(NativeHeaderDependencies *dependencies) {
    for (size_t i = 0; i < dependencies->count; ++i)
        free(dependencies->paths[i]);
    free(dependencies->paths);
    memset(dependencies, 0, sizeof(*dependencies));
}

static int append_make_token(NativeHeaderDependencies *dependencies, const char *token, size_t length) {
    if (!length || length > INT_MAX)
        return 0;
    int wide_length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, token, (int)length, NULL, 0);
    wchar_t *wide = wide_length ? malloc(((size_t)wide_length + 1) * sizeof(*wide)) : NULL;
    if (!wide || !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, token, (int)length,
                                      wide, wide_length)) {
        free(wide);
        return 0;
    }
    wide[wide_length] = 0;
    int ok = append_dependency(dependencies, wide);
    free(wide);
    return ok;
}

static int parse_dependency_file(const wchar_t *path, NativeHeaderDependencies *dependencies) {
    FILE *file = _wfopen(path, L"rb");
    char *data = NULL;
    long length = -1;
    int ok = 0;
    if (!file)
        return 0;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 0 ||
        fseek(file, 0, SEEK_SET) || (uint64_t)length >= SIZE_MAX)
        goto cleanup;
    data = malloc((size_t)length + 1);
    if (!data || fread(data, 1, (size_t)length, file) != (size_t)length)
        goto cleanup;
    data[length] = 0;
    size_t start = 0, end = (size_t)length;
    while (start < end && data[start] != ':')
        ++start;
    if (start == end)
        goto cleanup;
    ++start;
    char *token = malloc(end - start + 1);
    if (!token)
        goto cleanup;
    size_t token_length = 0;
    for (size_t i = start; i <= end; ++i) {
        char ch = i < end ? data[i] : ' ';
        if (ch == '\\' && i + 1 < end) {
            char next = data[i + 1];
            if (next == '\n' || next == '\r') {
                ++i;
                if (next == '\r' && i + 1 < end && data[i + 1] == '\n')
                    ++i;
                continue;
            }
            if (next == ' ' || next == '\t' || next == '#' || next == ':') {
                token[token_length++] = next;
                ++i;
                continue;
            }
            token[token_length++] = ch;
            continue;
        }
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') {
            if (token_length && !append_make_token(dependencies, token, token_length)) {
                free(token);
                goto cleanup;
            }
            token_length = 0;
        } else {
            token[token_length++] = ch;
        }
    }
    free(token);
    ok = 1;
cleanup:
    free(data);
    if (fclose(file))
        ok = 0;
    return ok;
}

static int run_dependencies(const MeoWindowsClang *clang, const wchar_t *directory,
                            const wchar_t *source, const wchar_t *depfile) {
    wchar_t command[32768];
    unsigned long status;
    if (!meo_windows_clang_dependencies_command(clang, command, 32768, source, depfile) ||
        !meo_windows_clang_run(clang->executable, command, directory, &status))
        return 0;
    return status == 0;
}

static int path_within(const wchar_t *path, const wchar_t *directory) {
    size_t length = wcslen(directory);
    return wcslen(path) >= length && !_wcsnicmp(path, directory, length) &&
           (path[length] == 0 || path[length] == L'\\' || path[length] == L'/');
}

static int toolchain_path(const wchar_t *path, const MeoWindowsClang *clang) {
    wchar_t sysroot[32768], llvm_root[32768], executable[32768];
    if (!normalize_path(clang->sysroot, sysroot, 32768) ||
        !normalize_path(clang->executable, executable, 32768))
        return 0;
    wchar_t *leaf = wcsrchr(executable, L'\\');
    if (!leaf)
        return 0;
    *leaf = 0;
    leaf = wcsrchr(executable, L'\\');
    if (!leaf)
        return 0;
    *leaf = 0;
    if (meo_wide_format(llvm_root, 32768, L"%ls", executable) < 0)
        return 0;
    return path_within(path, sysroot) || path_within(path, llvm_root);
}

static int collect_header_dependencies(const MeoWindowsClang *clang, const wchar_t *directory,
                                       const wchar_t *source, const wchar_t *generated,
                                       const wchar_t *depfile, const wchar_t **headers,
                                       size_t header_count, NativeHeaderDependencies *result) {
    NativeHeaderDependencies all = {0};
    int ok = 0;
    for (size_t i = 0; i < header_count; ++i)
        if (!append_dependency(result, headers[i]))
            goto cleanup;
    const wchar_t *sources[] = {source, generated};
    for (size_t i = 0; i < sizeof(sources) / sizeof(*sources); ++i) {
        if (!run_dependencies(clang, directory, sources[i], depfile) ||
            !parse_dependency_file(depfile, &all))
            goto cleanup;
    }
    for (size_t i = 0; i < all.count; ++i) {
        if (same_path(all.paths[i], source) || same_path(all.paths[i], generated) ||
            toolchain_path(all.paths[i], clang))
            continue;
        if (!append_dependency(result, all.paths[i]))
            goto cleanup;
    }
    ok = 1;
cleanup:
    release_dependencies(&all);
    return ok;
}

static int guard_has_path(const MeoNativeHeaderGuard *guard, const wchar_t *path, int directory) {
    for (size_t i = 0; i < guard->count; ++i)
        if (guard->locks[i].directory == directory && same_path(path, guard->locks[i].path))
            return 1;
    return 0;
}

static int guard_lock_path(MeoNativeHeaderGuard *guard, const wchar_t *path, int directory) {
    if (guard_has_path(guard, path, directory))
        return 1;
    if (guard->count == guard->capacity) {
        size_t capacity = guard->capacity ? guard->capacity * 2 : 32;
        if (capacity < guard->capacity || capacity > SIZE_MAX / sizeof(*guard->locks))
            return 0;
        NativeHeaderLock *locks = realloc(guard->locks, capacity * sizeof(*locks));
        if (!locks)
            return 0;
        guard->locks = locks;
        guard->capacity = capacity;
    }
    HANDLE handle = CreateFileW(path, directory ? FILE_READ_ATTRIBUTES : GENERIC_READ,
                                directory ? FILE_SHARE_READ | FILE_SHARE_WRITE : FILE_SHARE_READ,
                                NULL, OPEN_EXISTING,
                                (directory ? FILE_FLAG_BACKUP_SEMANTICS : 0) | FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (handle == INVALID_HANDLE_VALUE) {
        fprintf(stderr, "could not lock native header %s '%ls' (Windows error %lu)\n",
                directory ? "directory" : "file", path, GetLastError());
        return 0;
    }
    FILE_ATTRIBUTE_TAG_INFO info;
    if (!GetFileInformationByHandleEx(handle, FileAttributeTagInfo, &info, sizeof(info)) ||
        (info.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) ||
        (!!(info.FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != directory)) {
        fprintf(stderr, "native header dependency path is a reparse point or wrong file type: '%ls'\n", path);
        if (!CloseHandle(handle))
            fprintf(stderr, "could not close rejected native header dependency (Windows error %lu)\n", GetLastError());
        return 0;
    }
    size_t length = wcslen(path) + 1;
    wchar_t *copy = length <= SIZE_MAX / sizeof(*copy) ? malloc(length * sizeof(*copy)) : NULL;
    if (!copy) {
        CloseHandle(handle);
        return 0;
    }
    memcpy(copy, path, length * sizeof(*copy));
    guard->locks[guard->count++] = (NativeHeaderLock){copy, handle, directory};
    return 1;
}

static size_t native_header_path_root_length(const wchar_t *path) {
    size_t length = wcslen(path);
    if (length >= 4 && path[0] == L'\\' && path[1] == L'\\' &&
        path[2] == L'?' && path[3] == L'\\') {
        if (length >= 8 && !_wcsnicmp(path + 4, L"UNC\\", 4)) {
            if (length < 9)
                return 0;
            const wchar_t *server_end = wcschr(path + 8, L'\\');
            const wchar_t *share_end = server_end ? wcschr(server_end + 1, L'\\') : NULL;
            return share_end ? (size_t)(share_end + 1 - path) : 0;
        }
        if (length >= 7 && iswalpha(path[4]) && path[5] == L':' && path[6] == L'\\')
            return 7;
        return 0;
    }
    if (length >= 2 && path[0] == L'\\' && path[1] == L'\\') {
        const wchar_t *server_end = wcschr(path + 2, L'\\');
        const wchar_t *share_end = server_end ? wcschr(server_end + 1, L'\\') : NULL;
        return share_end ? (size_t)(share_end + 1 - path) : 0;
    }
    return length >= 3 && iswalpha(path[0]) && path[1] == L':' && path[2] == L'\\' ? 3 : 0;
}

static int guard_lock_parent_directories(MeoNativeHeaderGuard *guard, const wchar_t *path) {
    wchar_t full[32768];
    if (!normalize_path(path, full, 32768))
        return 0;
    size_t length = wcslen(full), root = native_header_path_root_length(full);
    if (!root || root > length) {
        fprintf(stderr, "unsupported native header dependency path '%ls'\n", full);
        return 0;
    }
    for (size_t i = root; i < length; ++i) {
        if (full[i] != L'\\' && full[i] != L'/')
            continue;
        wchar_t saved = full[i];
        full[i] = 0;
        int ok = guard_lock_path(guard, full, 1);
        full[i] = saved;
        if (!ok) {
            fprintf(stderr, "could not lock native header dependency directory '%ls'\n", full);
            return 0;
        }
    }
    return 1;
}

static int guard_header_dependencies(MeoNativeHeaderGuard **result,
                                    const MeoWindowsClang *clang, const wchar_t *directory,
                                    const wchar_t *source, const wchar_t *generated,
                                    const wchar_t *depfile, const wchar_t **headers,
                                    size_t header_count) {
    NativeHeaderDependencies dependencies = {0};
    MeoNativeHeaderGuard *guard = calloc(1, sizeof(*guard));
    int ok = 0;
    if (!guard)
        return 0;
    if (!collect_header_dependencies(clang, directory, source, generated, depfile,
                                     headers, header_count, &dependencies)) {
        fputs("could not enumerate native header dependencies\n", stderr);
        goto cleanup;
    }
    for (size_t i = 0; i < dependencies.count; ++i)
        if (!guard_lock_parent_directories(guard, dependencies.paths[i]))
            goto lock_error;
    for (size_t i = 0; i < dependencies.count; ++i)
        if (!guard_lock_path(guard, dependencies.paths[i], 0))
            goto lock_error;
    NativeHeaderDependencies verify = {0};
    if (!collect_header_dependencies(clang, directory, source, generated, depfile,
                                     headers, header_count, &verify)) {
        release_dependencies(&verify);
        fputs("could not verify locked native header dependencies\n", stderr);
        goto cleanup;
    }
    for (size_t i = 0; i < verify.count; ++i)
        if (!guard_has_path(guard, verify.paths[i], 0)) {
            release_dependencies(&verify);
            fputs("native header dependencies changed while locking them\n", stderr);
            goto cleanup;
        }
    release_dependencies(&verify);
    *result = guard;
    guard = NULL;
    ok = 1;
    goto cleanup;
lock_error:
    fputs("could not lock supplied native headers and their dependencies\n", stderr);
cleanup:
    release_dependencies(&dependencies);
    if (guard)
        meo_release_native_header_guard(guard);
    return ok;
}

int meo_release_native_header_guard(MeoNativeHeaderGuard *guard) {
    if (!guard)
        return 1;
    int ok = 1;
    for (size_t i = guard->count; i > 0; --i) {
        NativeHeaderLock *lock = &guard->locks[i - 1];
        if (!CloseHandle(lock->handle)) {
            fprintf(stderr, "could not release native header lock (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
        free(lock->path);
    }
    free(guard->locks);
    free(guard);
    return ok;
}

static int write_headers(FILE *output, const wchar_t **headers, size_t count) {
    for (size_t i = 0; i < count; i++) {
        wchar_t full[32768];
        DWORD length = GetFullPathNameW(headers[i], 32768, full, NULL);
        if (!length || length >= 32768) {
            fputs("could not resolve C header path\n", stderr);
            return 0;
        }
        DWORD attributes = GetFileAttributesW(full);
        if (attributes == INVALID_FILE_ATTRIBUTES || (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
            fputs("could not read supplied C header\n", stderr);
            return 0;
        }
        int bytes = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, full, -1, NULL, 0, NULL, NULL);
        char *encoded = bytes ? malloc((size_t)bytes) : NULL;
        if (!encoded ||
            !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, full, -1, encoded, bytes, NULL, NULL)) {
            free(encoded);
            fputs("C header path cannot be represented as UTF-8\n", stderr);
            return 0;
        }
        for (const unsigned char *p = (const unsigned char *)encoded; *p; p++)
            if (*p < 32 || *p == '"') {
                free(encoded);
                fputs("unsupported character in C header path\n", stderr);
                return 0;
            }
        fprintf(output, "#include \"%s\"\n", encoded);
        free(encoded);
    }
    return !ferror(output);
}

typedef struct {
    const wchar_t **headers;
    size_t count;
} StructHeaders;

static int write_struct_headers(FILE *output, const void *context) {
    const StructHeaders *headers = context;
    return fputs("#pragma pack(push)\n", output) != EOF &&
           write_headers(output, headers->headers, headers->count) &&
           fputs("#pragma pack(pop)\n", output) != EOF;
}

static int copy_stream(FILE *input, FILE *output) {
    char buffer[4096];
    size_t count;
    rewind(input);
    while ((count = fread(buffer, 1, sizeof(buffer), input)) != 0)
        if (fwrite(buffer, 1, count, output) != count)
            return 0;
    return !ferror(input) && !ferror(output);
}

static int run_compile(const wchar_t *directory, const wchar_t *source, const wchar_t *object,
                       int strict, DWORD *status,
                       const MeoWindowsClang *clang, int verify_arity) {
    wchar_t command[32768];
    int command_ok = verify_arity ?
        meo_windows_clang_header_arity_command(clang, command, 32768, source, object) :
        meo_windows_clang_header_command(clang, command, 32768, source, object, strict);
    return command_ok &&
           meo_windows_clang_run(clang->executable, command, directory, status);
}

static int inspect_symbols(const wchar_t *path, NativeSymbol *symbols, const MeoTarget *target) {
    FILE *file = _wfopen(path, L"rb");
    unsigned char *data = NULL;
    int ok = 0;
    long length;
    if (!file)
        return 0;
    if (fseek(file, 0, SEEK_END) || (length = ftell(file)) < 64 || fseek(file, 0, SEEK_SET))
        goto cleanup;
    data = malloc((size_t)length);
    if (!data || fread(data, 1, (size_t)length, file) != (size_t)length)
        goto cleanup;
    ok = target->inspect_object(data, (size_t)length, symbols, MEO_OBJECT_HEADER);
cleanup:
    free(data);
    if (fclose(file))
        ok = 0;
    return ok;
}

/* A scanner can briefly hold a just-compiled scratch file open. Only
   retry sharing violations on our staging files, never on user headers. */
static int retry_staging_file(DWORD error, unsigned attempt) {
    if (error != ERROR_SHARING_VIOLATION || attempt >= 6)
        return 0;
    Sleep(5u << attempt);
    return 1;
}

static FILE *open_source(const wchar_t *path) {
    for (unsigned attempt = 0;; ++attempt) {
        FILE *file = _wfopen(path, L"wb");
        if (file || !retry_staging_file(_doserrno, attempt))
            return file;
    }
}

static int remove_validation_file(const wchar_t *path) {
    if (!path || !*path)
        return 1;
    for (unsigned attempt = 0;; ++attempt) {
        if (DeleteFileW(path))
            return 1;
        DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND)
            return 1;
        if (!retry_staging_file(error, attempt)) {
            fprintf(stderr, "could not remove C header validation file (Windows error %lu)\n", error);
            return 0;
        }
    }
}

static int close_source(FILE *file) {
    int ok = !ferror(file);
    if (fclose(file))
        ok = 0;
    return ok;
}

static int validate_native_headers(FILE *declarations, FILE *symbol_file, FILE *generated_file,
                                   const wchar_t *generated, const wchar_t **headers, size_t header_count,
                                   int *has_native, const MeoWindowsClang *clang,
                                   MeoNativeHeaderGuard **guard_result) {
    NativeSymbol *symbols = NULL;
    enum { PATH_CAPACITY = 32768, PATH_COUNT = 5 };
    wchar_t *paths = NULL, *directory = NULL, *source = NULL, *object = NULL;
    wchar_t *scratch = NULL, *depfile = NULL;
    MeoClangStage *stage = NULL;
    MeoNativeHeaderGuard *header_guard = NULL;
    FILE *file = NULL;
    DWORD status = 1;
    int ok = 0, needs_struct_headers = 0;
    if (guard_result)
        *guard_result = NULL;
    *has_native = 0;
    if (!native_needs_struct_headers(declarations, &needs_struct_headers)) {
        fputs("could not inspect C struct declarations\n", stderr);
        goto cleanup;
    }
    if (!native_read_symbols(symbol_file, &symbols)) {
        fputs("could not read external declaration metadata\n", stderr);
        goto cleanup;
    }
    if (!symbols && !needs_struct_headers && !header_count) {
        ok = 1;
        goto cleanup;
    }
    *has_native = symbols != NULL;
    if ((symbols || needs_struct_headers) && !header_count) {
        fputs("external functions require at least one --c-header\n", stderr);
        goto cleanup;
    }
    paths = calloc((size_t)PATH_CAPACITY * PATH_COUNT, sizeof(*paths));
    if (!paths) {
        fputs("could not allocate C header validation paths\n", stderr);
        goto cleanup;
    }
    directory = paths;
    source = paths + PATH_CAPACITY;
    object = paths + PATH_CAPACITY * 2;
    scratch = paths + PATH_CAPACITY * 3;
    depfile = paths + PATH_CAPACITY * 4;
    if (!meo_clang_stage_create(&stage) ||
        meo_wide_format(directory, PATH_CAPACITY, L"%ls", meo_clang_stage_path(stage)) < 0 ||
        meo_wide_format(source, PATH_CAPACITY, L"%ls\\header.c", directory) < 0 ||
        meo_wide_format(object, PATH_CAPACITY, L"%ls\\header.o", directory) < 0 ||
        meo_wide_format(scratch, PATH_CAPACITY, L"%ls\\struct.c", directory) < 0 ||
        meo_wide_format(depfile, PATH_CAPACITY, L"%ls\\headers.d", directory) < 0) {
        fputs("could not prepare private C header validation files\n", stderr);
        goto cleanup;
    }
    StructHeaders struct_headers = {headers, header_count};
    if (needs_struct_headers) {
        file = _wfopen(scratch, L"w+b");
        int injected = file && native_inject_struct_headers_into(generated_file, file,
                                                                  write_struct_headers, &struct_headers);
        if (file && fclose(file))
            injected = 0;
        file = NULL;
        if (!injected) {
            fputs("could not include C struct headers in generated C\n", stderr);
            goto cleanup;
        }
    }
    file = open_source(source);
    if (!file)
        goto io_error;
    fputs("#include <stdint.h>\n#include <stddef.h>\n", file);
    if (!copy_stream(declarations, file) ||
        !(needs_struct_headers ? write_struct_headers(file, &struct_headers) :
                                 write_headers(file, headers, header_count)) ||
        (needs_struct_headers &&
         (fputs("#define MEO_NATIVE_STRUCT_CHECKS 1\n", file) == EOF ||
          !copy_stream(declarations, file))))
        goto io_error;
    if (!close_source(file)) {
        file = NULL;
        goto io_error;
    }
    file = NULL;
    if (fflush(generated_file) ||
        !guard_header_dependencies(&header_guard, clang, directory, source, generated,
                                   depfile, headers, header_count))
        goto cleanup;
    if (!run_compile(directory, source, object, 1, &status, clang, 0) || status) {
        fputs("C header signature validation failed\n", stderr);
        goto cleanup;
    }
    if (!symbols) {
        if (needs_struct_headers)
            goto validate_generated;
        ok = 1;
        goto cleanup;
    }
    file = open_source(source);
    if (!file)
        goto io_error;
    if (!write_headers(file, headers, header_count))
        goto io_error;
    unsigned reference = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        fprintf(file, "#ifdef %s\n#error external symbol must not be a macro\n#endif\n"
                      "void *__meo_native_ref_%u = (void *)&%s;\n",
                symbol->name, reference++, symbol->name);
    if (!close_source(file)) {
        file = NULL;
        goto io_error;
    }
    file = NULL;
    if (!run_compile(directory, source, object, 1, &status, clang, 0) || status) {
        fputs("C header declaration validation failed\n", stderr);
        goto cleanup;
    }
    if (!inspect_symbols(object, symbols, meo_windows_clang_target())) {
        fputs("C header external linkage validation failed\n", stderr);
        goto cleanup;
    }
    /* An old-style f() is C-compatible with some prototypes but is not fixed-arity. */
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        file = open_source(source);
        if (!file)
            goto io_error;
        if (!write_headers(file, headers, header_count))
            goto io_error;
        fprintf(file, "void __meo_arity_probe(void) { (void)%s(", symbol->name);
        for (unsigned i = 0; i <= symbol->arity; i++)
            fprintf(file, "%s0", i ? ", " : "");
        fputs("); } // meoarity-error {{too many arguments to function}}\n", file);
        if (!close_source(file)) {
            file = NULL;
            goto io_error;
        }
        file = NULL;
        if (!run_compile(directory, source, object, 1, &status, clang, 1)) {
            fputs("could not run C header arity validation\n", stderr);
            goto cleanup;
        }
        if (status) {
            fprintf(stderr, "C header function '%s' must have a fixed-arity prototype"
                            " and pass arity validation\n", symbol->name);
            goto cleanup;
        }
    }
validate_generated:
    if (!run_compile(directory, generated, object, 0, &status, clang, 0) || status) {
        fputs("generated C compile-only validation failed\n", stderr);
        goto cleanup;
    }
    ok = 1;
    goto cleanup;
io_error:
    fputs("could not write C header validation files\n", stderr);
cleanup:
    if (file && fclose(file)) {
        fputs("could not close C header validation file\n", stderr);
        ok = 0;
    }
    const wchar_t *temporary[] = {source, object, scratch, depfile};
    for (size_t i = 0; i < sizeof(temporary) / sizeof(*temporary); ++i)
        if (!remove_validation_file(temporary[i]))
            ok = 0;
    if (!meo_clang_stage_release(stage))
        ok = 0;
    if (ok && guard_result) {
        *guard_result = header_guard;
        header_guard = NULL;
    }
    if (header_guard && !meo_release_native_header_guard(header_guard))
        ok = 0;
    free(paths);
    native_free_symbols(symbols);
    return ok;
}

int meo_validate_clang_native_headers(FILE *declarations, FILE *symbols, FILE *generated_file,
                                      const wchar_t *generated, const wchar_t **headers, size_t header_count,
                                      int *has_native, const MeoWindowsClang *toolchain,
                                      MeoNativeHeaderGuard **guard) {
    if (!toolchain || !guard) {
        fputs("missing Clang toolchain for C header validation\n", stderr);
        return 0;
    }
    return validate_native_headers(declarations, symbols, generated_file, generated, headers, header_count,
                                   has_native, toolchain, guard);
}
