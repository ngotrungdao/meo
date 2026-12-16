#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <limits.h>
#include "native_headers.h"
#include "clang_staging.h"
#include "wide_format.h"
#include "../../toolchain/tcc_windows.h"
#include "../../target/target.h"
#include "../../common/native_internal.h"

static int write_headers(FILE *output, const wchar_t **headers, size_t count, int clang) {
    for (size_t i = 0; i < count; i++) {
        wchar_t full[32768], short_path[32768];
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
        DWORD short_length = clang ? 0 : GetShortPathNameW(full, short_path, 32768);
        const wchar_t *path = short_length && short_length < 32768 ? short_path : full;
        UINT codepage = clang ? CP_UTF8 : GetACP();
        BOOL used_default = FALSE;
        DWORD flags = clang ? WC_ERR_INVALID_CHARS : codepage == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
        BOOL *used = codepage == CP_UTF8 ? NULL : &used_default;
        int bytes = WideCharToMultiByte(codepage, flags, path, -1, NULL, 0, NULL, used);
        char *encoded = bytes ? malloc((size_t)bytes) : NULL;
        if (!encoded || used_default ||
            !WideCharToMultiByte(codepage, flags, path, -1, encoded, bytes, NULL, used) ||
            used_default) {
            free(encoded);
            fputs("C header path cannot be represented for the C backend\n", stderr);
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
    int clang;
} StructHeaders;

static int write_struct_headers(FILE *output, const void *context) {
    const StructHeaders *headers = context;
    return fputs("#pragma pack(push)\n", output) != EOF &&
           write_headers(output, headers->headers, headers->count, headers->clang) &&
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
                       int strict, const wchar_t *diagnostics, DWORD *status,
                       const Vo4WindowsClang *clang, int verify_arity) {
    wchar_t backend[32768], command[32768];
    Vo4WindowsCToolchain toolchain;
    if (clang) {
        int command_ok = verify_arity ?
            vo4_windows_clang_header_arity_command(clang, command, 32768, source, object) :
            vo4_windows_clang_header_command(clang, command, 32768, source, object, strict);
        return command_ok && vo4_windows_clang_run(clang->executable, command, directory, status);
    }
    if (!vo4_windows_c_toolchain(&toolchain, backend, 32768))
        return 0;
    const wchar_t *source_leaf = wcsrchr(source, L'\\');
    const wchar_t *object_leaf = wcsrchr(object, L'\\');
    if (!source_leaf || !object_leaf ||
        !vo4_windows_header_command(&toolchain, command, 32768, source_leaf + 1, object_leaf + 1, strict))
        return 0;
    STARTUPINFOW startup = {0};
    PROCESS_INFORMATION child;
    HANDLE captured_output = INVALID_HANDLE_VALUE;
    startup.cb = sizeof(startup);
    if (diagnostics) {
        SECURITY_ATTRIBUTES attributes = {sizeof(attributes), NULL, TRUE};
        captured_output = CreateFileW(diagnostics, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                     &attributes, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (captured_output == INVALID_HANDLE_VALUE)
            return 0;
        startup.dwFlags = STARTF_USESTDHANDLES;
        startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        startup.hStdOutput = captured_output;
        startup.hStdError = captured_output;
    }
    int ok = CreateProcessW(backend, command, NULL, NULL, diagnostics != NULL, 0, NULL,
                            directory, &startup, &child) != 0;
    if (captured_output != INVALID_HANDLE_VALUE)
        CloseHandle(captured_output);
    if (!ok)
        return 0;
    ok = WaitForSingleObject(child.hProcess, INFINITE) == WAIT_OBJECT_0 &&
         GetExitCodeProcess(child.hProcess, status);
    CloseHandle(child.hThread);
    CloseHandle(child.hProcess);
    return ok;
}

static int expected_arity_error(const wchar_t *path) {
    FILE *file = _wfopen(path, L"rb");
    char buffer[8192];
    if (!file)
        return 0;
    size_t count = fread(buffer, 1, sizeof(buffer) - 1, file);
    int ok = !ferror(file);
    if (fclose(file))
        ok = 0;
    buffer[count] = 0;
    return ok && strstr(buffer, "error: too many arguments to function") != NULL;
}

static int inspect_symbols(const wchar_t *path, NativeSymbol *symbols, const Vo4Target *target) {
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
    ok = target->inspect_object(data, (size_t)length, symbols, VO4_OBJECT_HEADER);
cleanup:
    free(data);
    if (fclose(file))
        ok = 0;
    return ok;
}

static int close_source(FILE *file) {
    int ok = !ferror(file);
    if (fclose(file))
        ok = 0;
    return ok;
}

static int validate_native_headers(FILE *declarations, FILE *symbol_file, FILE *generated_file,
                                   const wchar_t *generated, const wchar_t **headers, size_t header_count,
                                   int *has_native, const Vo4WindowsClang *clang) {
    NativeSymbol *symbols = NULL;
    enum { PATH_CAPACITY = 32768, PATH_COUNT = 5 };
    wchar_t *paths = NULL, *directory = NULL, *source = NULL, *object = NULL, *diagnostics = NULL, *scratch = NULL;
    Vo4ClangStage *stage = NULL;
    FILE *file = NULL;
    DWORD status = 1;
    int ok = 0, needs_struct_headers = 0;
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
    diagnostics = paths + PATH_CAPACITY * 3;
    scratch = paths + PATH_CAPACITY * 4;
    if (clang) {
        if (!vo4_clang_stage_create(&stage) ||
            vo4_wide_format(directory, PATH_CAPACITY, L"%ls", vo4_clang_stage_path(stage)) < 0 ||
            vo4_wide_format(source, PATH_CAPACITY, L"%ls\\header.c", directory) < 0 ||
            vo4_wide_format(object, PATH_CAPACITY, L"%ls\\header.o", directory) < 0 ||
            vo4_wide_format(scratch, PATH_CAPACITY, L"%ls\\struct.c", directory) < 0) {
            fputs("could not prepare private C header validation files\n", stderr);
            goto cleanup;
        }
    } else {
        DWORD length = GetTempPathW(MAX_PATH, directory);
        if (!length || length >= MAX_PATH || !GetTempFileNameW(directory, L"vch", 0, source) ||
            !GetTempFileNameW(directory, L"vco", 0, object) ||
            !GetTempFileNameW(directory, L"vce", 0, diagnostics)) {
            fputs("could not prepare C header validation files\n", stderr);
            goto cleanup;
        }
    }
    StructHeaders struct_headers = {headers, header_count, clang != NULL};
    if (needs_struct_headers) {
        int injected;
        if (clang) {
            file = _wfopen(scratch, L"w+b");
            injected = file && native_inject_struct_headers_into(generated_file, file,
                                                                  write_struct_headers, &struct_headers);
            if (file && fclose(file))
                injected = 0;
            file = NULL;
        } else {
            injected = native_inject_struct_headers(generated_file, write_struct_headers, &struct_headers);
        }
        if (!injected) {
            fputs("could not include C struct headers in generated C\n", stderr);
            goto cleanup;
        }
    }
    file = _wfopen(source, L"wb");
    if (!file)
        goto io_error;
    fputs("#include <stdint.h>\n#include <stddef.h>\n", file);
    if (!copy_stream(declarations, file) ||
        !(needs_struct_headers ? write_struct_headers(file, &struct_headers) :
                                 write_headers(file, headers, header_count, clang != NULL)) ||
        (needs_struct_headers &&
         (fputs("#define VO4_NATIVE_STRUCT_CHECKS 1\n", file) == EOF ||
          !copy_stream(declarations, file))))
        goto io_error;
    if (!close_source(file)) {
        file = NULL;
        goto io_error;
    }
    file = NULL;
    if (!run_compile(directory, source, object, 1, NULL, &status, clang, 0) || status) {
        fputs("C header signature validation failed\n", stderr);
        goto cleanup;
    }
    if (!symbols) {
        if (needs_struct_headers)
            goto validate_generated;
        ok = 1;
        goto cleanup;
    }
    file = _wfopen(source, L"wb");
    if (!file)
        goto io_error;
    if (!write_headers(file, headers, header_count, clang != NULL))
        goto io_error;
    unsigned reference = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        fprintf(file, "#ifdef %s\n#error external symbol must not be a macro\n#endif\n"
                      "void *__vo4_native_ref_%u = (void *)&%s;\n",
                symbol->name, reference++, symbol->name);
    if (!close_source(file)) {
        file = NULL;
        goto io_error;
    }
    file = NULL;
    if (!run_compile(directory, source, object, 1, NULL, &status, clang, 0) || status) {
        fputs("C header declaration validation failed\n", stderr);
        goto cleanup;
    }
    if (!inspect_symbols(object, symbols, clang ? vo4_windows_clang_target() : vo4_current_target())) {
        fputs("C header external linkage validation failed\n", stderr);
        goto cleanup;
    }
    /* An old-style f() is C-compatible with some prototypes but is not fixed-arity. */
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        file = _wfopen(source, L"wb");
        if (!file)
            goto io_error;
        if (!write_headers(file, headers, header_count, clang != NULL))
            goto io_error;
        fprintf(file, "void __vo4_arity_probe(void) { (void)%s(", symbol->name);
        for (unsigned i = 0; i <= symbol->arity; i++)
            fprintf(file, "%s0", i ? ", " : "");
        fputs(clang ? "); } // vo4arity-error {{too many arguments to function}}\n" : "); }\n", file);
        if (!close_source(file)) {
            file = NULL;
            goto io_error;
        }
        file = NULL;
        if (!run_compile(directory, source, object, 1, clang ? NULL : diagnostics, &status, clang, clang != NULL)) {
            fputs("could not run C header arity validation\n", stderr);
            goto cleanup;
        }
        if (clang) {
            if (status) {
                fprintf(stderr, "C header function '%s' must have a fixed-arity prototype"
                                " and pass arity validation\n", symbol->name);
                goto cleanup;
            }
            continue;
        }
        if (!status) {
            fprintf(stderr, "C header function '%s' must have a fixed-arity prototype\n", symbol->name);
            goto cleanup;
        }
        if (status != 1 || !expected_arity_error(diagnostics)) {
            fprintf(stderr, "could not validate the C header arity of '%s'\n", symbol->name);
            goto cleanup;
        }
    }
validate_generated:
    if (!run_compile(directory, generated, object, 0, NULL, &status, clang, 0) || status) {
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
    const wchar_t *temporary[] = {source, object, diagnostics, scratch};
    for (size_t i = 0; i < sizeof(temporary) / sizeof(*temporary); ++i) {
        if (temporary[i] && *temporary[i] && !DeleteFileW(temporary[i]) &&
            GetLastError() != ERROR_FILE_NOT_FOUND) {
            fprintf(stderr, "could not remove C header validation file (Windows error %lu)\n", GetLastError());
            ok = 0;
        }
    }
    if (!vo4_clang_stage_release(stage))
        ok = 0;
    free(paths);
    native_free_symbols(symbols);
    return ok;
}

int vo4_validate_native_headers(FILE *declarations, FILE *symbols, FILE *generated_file, const wchar_t *generated,
                                const wchar_t **headers, size_t header_count, int *has_native) {
    return validate_native_headers(declarations, symbols, generated_file, generated, headers, header_count,
                                   has_native, NULL);
}

int vo4_validate_clang_native_headers(FILE *declarations, FILE *symbols, FILE *generated_file,
                                      const wchar_t *generated, const wchar_t **headers, size_t header_count,
                                      int *has_native, const Vo4WindowsClang *toolchain) {
    if (!toolchain) {
        fputs("missing Clang toolchain for C header validation\n", stderr);
        return 0;
    }
    return validate_native_headers(declarations, symbols, generated_file, generated, headers, header_count,
                                   has_native, toolchain);
}
