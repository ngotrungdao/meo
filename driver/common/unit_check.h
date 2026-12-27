#ifndef MEO_UNIT_CHECK_H
#define MEO_UNIT_CHECK_H
#include "native_units.h"
#include <stdio.h>
#include <string.h>

/* Inspect the same textual LLVM module that Clang will consume for linking.
   A C declaration does not claim a symbol. Only public definitions do.
   The C binding names accepted by Meo are plain identifiers. */
static inline int meo_unit_symbol(char *line, const char *names, MeoNativeImport *imports) {
    char *symbol;
    if (!names && !imports) return 1;
    int reference = !strncmp(line, "declare ", 8);
    if (reference) {
        if (!imports) return 1;
        symbol = strchr(line, '@');
        if (!symbol || !strchr(symbol, '(')) return 0;
    } else if (!strncmp(line, "define ", 7)) {
        if (!strncmp(line + 7, "internal ", 9) || !strncmp(line + 7, "private ", 8) ||
            !strncmp(line + 7, "available_externally ", 21)) return 1;
        symbol = strchr(line, '@');
        if (!symbol) return 0;
    } else if (*line == '@') {
        char *rhs = strstr(line, " = ");
        if (!rhs) return 0;
        rhs += 3;
        if (!strncmp(rhs, "external ", 9) || !strncmp(rhs, "extern_weak ", 12) ||
            !strncmp(rhs, "internal ", 9) || !strncmp(rhs, "private ", 8) ||
            !strncmp(rhs, "available_externally ", 21)) return 1;
        symbol = line;
    } else return 1;
    ++symbol;
    size_t length = strcspn(symbol, "( ");
    /* Clang emits an IR declaration for an actual external reference,
       including a function address. Unused header prototypes disappear. */
    for (MeoNativeImport *f = imports; f; f = f->next) {
        if (!f->linked || strlen(f->name) != length || memcmp(symbol, f->name, length)) continue;
        if (!reference) {
            fprintf(stderr, "%s:%d:%zu: native.units cannot define linked binding '%s'\n",
                    f->path, f->line, f->column, f->name);
            return 0;
        }
        if (f->unit_import) *f->unit_import = 1;
    }
    if (reference) return 1;
    for (const char *p = names; p && *p; p += strlen(p) + 1)
        if (strlen(p) == length && !memcmp(symbol, p, length)) {
            fprintf(stderr, "native.units: another package defines source binding '%s'\n", p);
            return 0;
        }
    return 1;
}

static inline int meo_inspect_unit(const MeoUnitCheck *check, MeoNativeImport *imports) {
#ifdef _WIN32
    FILE *file = _wfopen(check->ir, L"rb");
#else
    FILE *file = fopen(check->ir, "rb");
#endif
    if (!file) return 0;
    char line[4096];
    int first = 1, seen = 0, ok = 1;
    while (ok && fgets(line, sizeof line, file)) {
        if (first) {
            if (!strncmp(line, "target triple = ", 16)) seen = 1;
            ok = meo_unit_symbol(line, check->reserved, imports);
        }
        first = strchr(line, '\n') != NULL;
    }
    if (ferror(file) || !seen) ok = 0;
    if (fclose(file)) ok = 0;
    if (!ok) fprintf(stderr, "cannot verify native unit %zu ownership\n", check->index + 1);
    return ok;
}

static inline int meo_verify_unit(const MeoUnitCheck *check) {
    return meo_inspect_unit(check, NULL);
}

static inline MeoUnitCheck *meo_unit_check(NativeUnits units, size_t i) {
    for (MeoUnitCheck *c = units.checks; c; c = c->next)
        if (c->index == i) return c;
    return NULL;
}
#endif
