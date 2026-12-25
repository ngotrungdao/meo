#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "native_internal.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

int native_needs_struct_headers(FILE *declarations, int *needed) {
    char line[80];
    *needed = 0;
    if (fflush(declarations) || fseek(declarations, 0, SEEK_SET))
        return 0;
    if (fgets(line, sizeof(line), declarations))
        *needed = !strcmp(line, "#define MEO_NEEDS_NATIVE_STRUCT_HEADERS 1\n");
    return !ferror(declarations);
}

int native_inject_struct_headers_into(FILE *generated, FILE *staged,
                                      int (*write_headers)(FILE *, const void *), const void *context) {
    char buffer[4096];
    int found = 0;
    if (!generated || !staged || !write_headers ||
        fflush(generated) || fseek(generated, 0, SEEK_SET))
        return 0;
    while (fgets(buffer, sizeof(buffer), generated)) {
        if (!strcmp(buffer, "/* MEO_NATIVE_HEADER_INCLUDES */\n")) {
            if (found || !write_headers(staged, context) ||
                fputs("#define MEO_NATIVE_HEADERS_INCLUDED 1\n", staged) == EOF)
                return 0;
            found = 1;
        } else if (fputs(buffer, staged) == EOF) {
            return 0;
        }
    }
    if (!found || ferror(generated) || fflush(staged) || fseek(staged, 0, SEEK_SET) ||
        fseek(generated, 0, SEEK_SET))
        return 0;
    size_t count;
    while ((count = fread(buffer, 1, sizeof(buffer), staged)) != 0)
        if (fwrite(buffer, 1, count, generated) != count)
            return 0;
    return !ferror(staged) && !fflush(generated);
}

int native_inject_struct_headers(FILE *generated, int (*write_headers)(FILE *, const void *), const void *context) {
    int ok;
    FILE *staged = NULL;
#ifdef _WIN32
    wchar_t directory[MAX_PATH], path[MAX_PATH] = L"";
    DWORD length = GetTempPathW(MAX_PATH, directory);
    if (length && length < MAX_PATH && GetTempFileNameW(directory, L"vcs", 0, path))
        staged = _wfopen(path, L"w+b");
#else
    staged = tmpfile();
#endif
    ok = native_inject_struct_headers_into(generated, staged, write_headers, context);
    if (staged && fclose(staged))
        ok = 0;
#ifdef _WIN32
    if (*path && !DeleteFileW(path)) {
        fprintf(stderr, "cannot remove temporary C struct file (Windows error %lu)\n", GetLastError());
        ok = 0;
    }
#endif
    return ok;
}

int native_matches_symbol(NativeSymbol *symbols, const char *name) {
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (!strcmp(symbol->name, name))
            return 1;
    return 0;
}

int native_record_definition(NativeSymbol *symbols, const char *name, int function) {
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (strcmp(symbol->name, name))
            continue;
        if (!function) {
            fprintf(stderr, "native symbol '%s' is not a function definition\n", name);
            return 0;
        }
        if (++symbol->local_definitions > 1) {
            fprintf(stderr, "native library has multiple definitions of '%s'\n", name);
            return 0;
        }
    }
    return 1;
}

void native_free_symbols(NativeSymbol *symbols) {
    while (symbols) {
        NativeSymbol *next = symbols->next;
        free(symbols->name);
        free(symbols);
        symbols = next;
    }
}

int native_read_library_exports(FILE *input, NativeSymbol **symbols) {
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
            return !ferror(input) && *symbols != NULL;
        }
        line[used] = 0;
        char *name = NULL;
        if (!strncmp(line, "meo_status ", 11))
            name = line + 11;
        else if (!strncmp(line, "uint32_t ", 9))
            name = line + 9;
        if (name) {
            char *end = strchr(name, '(');
            if (!end || strncmp(name, "meo_p", 5)) {
                free(line);
                return 0;
            }
            *end = 0;
            for (char *p = name; *p; ++p)
                if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                      (*p >= '0' && *p <= '9') || *p == '_')) {
                    free(line);
                    return 0;
                }
            if (native_matches_symbol(*symbols, name)) {
                free(line);
                return 0;
            }
            NativeSymbol *symbol = calloc(1, sizeof(*symbol));
            size_t length = strlen(name) + 1;
            if (symbol)
                symbol->name = malloc(length);
            if (!symbol || !symbol->name) {
                free(symbol);
                free(line);
                return 0;
            }
            memcpy(symbol->name, name, length);
            *tail = symbol;
            tail = &symbol->next;
        }
        free(line);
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
        if (strcmp(called, "0") && strcmp(called, "1")) {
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
