#include "compiler.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int package;
static Vo4Source input;

static const void *resolve(void *context, const void *requester, const char *name) {
    (void)context; (void)requester; (void)name;
    return NULL;
}

static int load(void *context, const void *owner, const char *name,
                const Vo4Source **sources, size_t *count) {
    (void)context;
    if (owner != &package ||
        (strcmp(name, "exports") && strcmp(name, "structexports")))
        return 0;
    *sources = &input;
    *count = 1;
    return 1;
}

static int validate(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context; (void)generated;
    return !fflush(declarations) && !fflush(symbols) &&
           ftell(declarations) == 0 && ftell(symbols) == 0;
}

int main(int argc, char **argv) {
    if (argc != 6 && argc != 7)
        return 2;
    FILE *source = fopen(argv[1], "rb");
    FILE *generated = fopen(argv[2], "wb");
    FILE *header = fopen(argv[3], "wb");
    FILE *declarations = fopen(argv[4], "w+b");
    FILE *symbols = fopen(argv[5], "w+b");
    if (!source || !generated || !header || !declarations || !symbols)
        return 2;
    if (fseek(source, 0, SEEK_END))
        return 2;
    long length = ftell(source);
    if (length < 0 || fseek(source, 0, SEEK_SET))
        return 2;
    char *text = malloc((size_t)length + 1);
    if (!text || fread(text, 1, (size_t)length, source) != (size_t)length)
        return 2;
    text[length] = 0;
    input.path = argc == 7 ? argv[6] : "exports\\exports.vo4";
    input.text = text;
    int ok = vo4_generate_scoped_native_library_with_options(&input, 1, generated, &package,
              resolve, load, NULL, declarations, symbols, header, validate, NULL, 0);
    if (fclose(source) || fclose(generated) || fclose(header) ||
        fclose(declarations) || fclose(symbols))
        ok = 0;
    free(text);
    return ok ? 0 : 1;
}
