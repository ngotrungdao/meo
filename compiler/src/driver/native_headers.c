#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <limits.h>
#include "native_headers.h"
#include "native_internal.h"

void native_free_symbols(NativeSymbol *symbols) {
    while (symbols) {
        NativeSymbol *next = symbols->next;
        free(symbols->name);
        free(symbols);
        symbols = next;
    }
}

int native_read_symbols(FILE *input, NativeSymbol **symbols) {
    NativeSymbol **tail = symbols;
    rewind(input);
    for (;;) {
        size_t used = 0, capacity = 128;
        char *line = malloc(capacity);
        int c;
        if (!line)
            return 0;
        while ((c = fgetc(input)) != EOF && c != '\n') {
            if (used + 1 == capacity) {
                if (capacity > SIZE_MAX / 2) {
                    free(line);
                    return 0;
                }
                capacity *= 2;
                char *grown = realloc(line, capacity);
                if (!grown) {
                    free(line);
                    return 0;
                }
                line = grown;
            }
            line[used++] = (char)c;
        }
        if (!used && c == EOF) {
            free(line);
            return !ferror(input);
        }
        line[used] = 0;
        char *called = strrchr(line, ' '), *end;
        if (!called || called == line) {
            free(line);
            return 0;
        }
        *called++ = 0;
        if ((strcmp(called, "0") && strcmp(called, "1"))) {
            free(line);
            return 0;
        }
        char *separator = strrchr(line, ' ');
        if (!separator || separator == line) {
            free(line);
            return 0;
        }
        *separator++ = 0;
        unsigned long arity = strtoul(separator, &end, 10);
        if (!*separator || *end || arity >= UINT_MAX) {
            free(line);
            return 0;
        }
        NativeSymbol *symbol = calloc(1, sizeof(*symbol));
        if (!symbol) {
            free(line);
            return 0;
        }
        symbol->name = line;
        symbol->arity = (unsigned)arity;
        symbol->called = (unsigned)(called[0] - '0');
        *tail = symbol;
        tail = &symbol->next;
    }
}

static int write_headers(FILE *output, const wchar_t **headers, size_t count) {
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
        DWORD short_length = GetShortPathNameW(full, short_path, 32768);
        const wchar_t *path = short_length && short_length < 32768 ? short_path : full;
        UINT codepage = GetACP();
        BOOL used_default = FALSE;
        DWORD flags = codepage == CP_UTF8 ? 0 : WC_NO_BEST_FIT_CHARS;
        BOOL *used = codepage == CP_UTF8 ? NULL : &used_default;
        int bytes = WideCharToMultiByte(codepage, flags, path, -1, NULL, 0, NULL, used);
        char *encoded = bytes ? malloc((size_t)bytes) : NULL;
        if (!encoded || used_default ||
            !WideCharToMultiByte(codepage, flags, path, -1, encoded, bytes, NULL, used) ||
            used_default) {
            free(encoded);
            fputs("C header path cannot be represented for the bundled TCC backend\n", stderr);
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
                       int strict, const wchar_t *diagnostics, DWORD *status) {
    wchar_t backend[32768], command[32768];
    DWORD length = GetModuleFileNameW(NULL, backend, 32768);
    if (!length || length >= 32768)
        return 0;
    wchar_t *leaf = wcsrchr(backend, L'\\');
    if (!leaf || (size_t)(leaf - backend) + 13 >= 32768)
        return 0;
    wcscpy(leaf + 1, L"tcc\\tcc.exe");
    const wchar_t *source_leaf = wcsrchr(source, L'\\');
    const wchar_t *object_leaf = wcsrchr(object, L'\\');
    if (!source_leaf || !object_leaf ||
        _swprintf_c(command, 32768, L"\"%ls\" -std=c99 %ls-c -x c \"%ls\" -o \"%ls\"",
                    backend, strict ? L"-Werror " : L"", source_leaf + 1, object_leaf + 1) < 0)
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

static int inspect_symbols(const wchar_t *path, NativeSymbol *symbols) {
    /* TCC accepts some static-inline redeclarations, so inspect its ELF object too. */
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
    size_t size = (size_t)length;
    if (memcmp(data, "\177ELF", 4) || data[4] != 2 || data[5] != 1 ||
        native_u16(data + 16) != 1 || native_u16(data + 18) != 62)
        goto cleanup;
    uint64_t table = native_u64(data + 40);
    uint16_t entry_size = native_u16(data + 58), section_count = native_u16(data + 60);
    if (entry_size < 64 || !section_count ||
        !native_in_range(size, table, (uint64_t)entry_size * section_count))
        goto cleanup;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        int found = 0, defined = 0;
        for (unsigned i = 0; i < section_count; i++) {
            const unsigned char *section = data + (size_t)table + (size_t)i * entry_size;
            if (native_u32(section + 4) != 2)
                continue;
            uint64_t offset = native_u64(section + 24), bytes = native_u64(section + 32);
            uint64_t stride = native_u64(section + 56);
            uint32_t strings_index = native_u32(section + 40);
            if (strings_index >= section_count || stride < 24 || bytes % stride ||
                !native_in_range(size, offset, bytes))
                goto cleanup;
            const unsigned char *strings = data + (size_t)table + (size_t)strings_index * entry_size;
            uint64_t strings_offset = native_u64(strings + 24), strings_size = native_u64(strings + 32);
            if (native_u32(strings + 4) != 3 || !native_in_range(size, strings_offset, strings_size))
                goto cleanup;
            for (uint64_t pos = 0; pos < bytes; pos += stride) {
                const unsigned char *entry = data + (size_t)(offset + pos);
                uint32_t name_offset = native_u32(entry);
                if (name_offset >= strings_size)
                    goto cleanup;
                const char *name = (const char *)(data + (size_t)strings_offset + name_offset);
                size_t remaining = (size_t)(strings_size - name_offset);
                if (!memchr(name, 0, remaining))
                    goto cleanup;
                if (!strcmp(name, symbol->name)) {
                    unsigned binding = entry[4] >> 4, type = entry[4] & 15;
                    if (native_u16(entry + 6) != 0)
                        defined = 1;
                    else if (binding == 1 && type == 2)
                        found = 1;
                }
            }
        }
        if (!found || defined) {
            fprintf(stderr, "C header must declare '%s' as an external function, not define it inline or locally\n",
                    symbol->name);
            goto cleanup;
        }
    }
    ok = 1;
cleanup:
    free(data);
    fclose(file);
    return ok;
}

static int close_source(FILE *file) {
    int ok = !ferror(file);
    if (fclose(file))
        ok = 0;
    return ok;
}

int vo4_validate_native_headers(FILE *declarations, FILE *symbol_file, const wchar_t *generated,
                                const wchar_t **headers, size_t header_count, int *has_native) {
    NativeSymbol *symbols = NULL;
    wchar_t directory[MAX_PATH], source[MAX_PATH] = L"", object[MAX_PATH] = L"", diagnostics[MAX_PATH] = L"";
    FILE *file = NULL;
    DWORD status = 1;
    int ok = 0;
    *has_native = 0;
    if (!native_read_symbols(symbol_file, &symbols)) {
        fputs("could not read external declaration metadata\n", stderr);
        goto cleanup;
    }
    if (!symbols && !header_count) {
        ok = 1;
        goto cleanup;
    }
    *has_native = symbols != NULL;
    if (symbols && !header_count) {
        fputs("external functions require at least one --c-header\n", stderr);
        goto cleanup;
    }
    DWORD length = GetTempPathW(MAX_PATH, directory);
    if (!length || length >= MAX_PATH || !GetTempFileNameW(directory, L"vch", 0, source) ||
        !GetTempFileNameW(directory, L"vco", 0, object) ||
        !GetTempFileNameW(directory, L"vce", 0, diagnostics)) {
        fputs("could not prepare C header validation files\n", stderr);
        goto cleanup;
    }
    file = _wfopen(source, L"wb");
    if (!file)
        goto io_error;
    fputs("#include <stdint.h>\n#include <stddef.h>\n", file);
    if (!copy_stream(declarations, file) || !write_headers(file, headers, header_count))
        goto io_error;
    if (!close_source(file)) {
        file = NULL;
        goto io_error;
    }
    file = NULL;
    if (!run_compile(directory, source, object, 1, NULL, &status) || status) {
        fputs("C header signature validation failed\n", stderr);
        goto cleanup;
    }
    if (!symbols) {
        ok = 1;
        goto cleanup;
    }
    file = _wfopen(source, L"wb");
    if (!file)
        goto io_error;
    if (!write_headers(file, headers, header_count))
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
    if (!run_compile(directory, source, object, 1, NULL, &status) || status) {
        fputs("C header declaration validation failed\n", stderr);
        goto cleanup;
    }
    if (!inspect_symbols(object, symbols)) {
        fputs("C header external linkage validation failed\n", stderr);
        goto cleanup;
    }
    /* An old-style f() is C-compatible with some prototypes but is not fixed-arity. */
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        file = _wfopen(source, L"wb");
        if (!file)
            goto io_error;
        if (!write_headers(file, headers, header_count))
            goto io_error;
        fprintf(file, "void __vo4_arity_probe(void) { (void)%s(", symbol->name);
        for (unsigned i = 0; i <= symbol->arity; i++)
            fprintf(file, "%s0", i ? ", " : "");
        fputs("); }\n", file);
        if (!close_source(file)) {
            file = NULL;
            goto io_error;
        }
        file = NULL;
        if (!run_compile(directory, source, object, 1, diagnostics, &status)) {
            fputs("could not run C header arity validation\n", stderr);
            goto cleanup;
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
    if (!run_compile(directory, generated, object, 0, NULL, &status) || status) {
        fputs("generated C compile-only validation failed\n", stderr);
        goto cleanup;
    }
    ok = 1;
    goto cleanup;
io_error:
    fputs("could not write C header validation files\n", stderr);
cleanup:
    if (file)
        fclose(file);
    if (*source)
        DeleteFileW(source);
    if (*object)
        DeleteFileW(object);
    if (*diagnostics)
        DeleteFileW(diagnostics);
    native_free_symbols(symbols);
    return ok;
}
