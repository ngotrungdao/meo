#include "core/compiler_internal.h"
#include "../codegen/c/emit_c_literals.h"
#include <string.h>

const char *emit_c_quoted_text(const char *begin, const char *end) {
    char *quoted = allocate((size_t)(end - begin) * 4 + 3);
    char *cursor = quoted;
    *cursor++ = '"';
    while (begin < end) {
        unsigned char byte = (unsigned char)*begin++;
        if (byte == '\\' && begin < end) {
            byte = (unsigned char)*begin++;
            switch (byte) {
            case 'n': byte = '\n'; break;
            case 'r': byte = '\r'; break;
            case 't': byte = '\t'; break;
            case '"': case '\\': case '$': case 96: break;
            default: fail("unsupported string escape");
            }
        }
        *cursor++ = '\\';
        *cursor++ = '0' + (byte >> 6);
        *cursor++ = '0' + ((byte >> 3) & 7);
        *cursor++ = '0' + (byte & 7);
    }
    *cursor++ = '"';
    *cursor = 0;
    return quoted;
}

const char *emit_c_quoted_source_path(const char *path) {
    size_t length = strlen(path);
    char *normalized = allocate(length + 1);
    size_t i;
    for (i = 0; i < length; i++)
        normalized[i] = path[i] == '\\' ? '/' : path[i];
    normalized[length] = 0;
    return emit_c_quoted_text(normalized, normalized + length);
}

void emit_c_directive_path(FILE *output, const char *path) {
    fputc('"', output);
    for (const unsigned char *cursor = (const unsigned char *)path; *cursor; ++cursor) {
        if (*cursor == '\\') {
            fputc('/', output);
            continue;
        }
        if (*cursor == '"')
            fputc('\\', output);
        if (*cursor == '\n' || *cursor == '\r')
            fputc(' ', output);
        else
            fputc(*cursor, output);
    }
    fputc('"', output);
}
