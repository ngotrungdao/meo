#include "emit_c_names.h"
#include <stdarg.h>
#include <string.h>

const char *emit_c_format(const char *pattern, ...) {
    va_list arguments;
    int length;
    char *buffer;
    va_start(arguments, pattern);
    length = vsnprintf(NULL, 0, pattern, arguments);
    va_end(arguments);
    if (length < 0)
        fail("could not format generated code");
    buffer = allocate((size_t)length + 1);
    va_start(arguments, pattern);
    vsnprintf(buffer, (size_t)length + 1, pattern, arguments);
    va_end(arguments);
    return buffer;
}

const char *emit_c_name(const char *prefix, const char *name) {
    const unsigned char *s = (const unsigned char *)name;
    static const char hex[] = "0123456789abcdef";
    size_t prefix_length = strlen(prefix);
    char *result = allocate(prefix_length + 2 * strlen(name) + 1);
    char *end = result + prefix_length;
    memcpy(result, prefix, prefix_length);
    while (*s) {
        *end++ = hex[*s >> 4];
        *end++ = hex[*s++ & 15];
    }
    return result;
}

const char *emit_c_field_name(Binding *field) {
    return field->native_field_name ? field->native_field_name : emit_c_name("vo_field_", field->name);
}

const char *emit_c_symbol(const char *prefix, Token name) {
    Module *module = token_module(name);
    if (module && module->scope_id)
        return emit_c_name(prefix, emit_c_format("%u.%s.%s", module->scope_id, module->name, name.text));
    return emit_c_name(prefix, module && module->name[0] ? emit_c_format("%s.%s", module->name, name.text) : name.text);
}
