#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "native_internal.h"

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
        if (!strncmp(line, "vo4_status ", 11))
            name = line + 11;
        else if (!strncmp(line, "uint32_t ", 9))
            name = line + 9;
        if (name) {
            char *end = strchr(name, '(');
            if (!end || strncmp(name, "vo4_p", 5)) {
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
