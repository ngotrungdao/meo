#include "parser_internal.h"

int parser_portable_c_name(const char *name) {
    static const char *keywords[] = {
        "auto", "break", "case", "char", "const", "continue", "default", "do", "double",
        "else", "enum", "extern", "float", "for", "goto", "if", "inline", "int", "long",
        "register", "restrict", "return", "short", "signed", "sizeof", "static", "struct",
        "switch", "typedef", "union", "unsigned", "void", "volatile", "while",
        "_Bool", "_Complex", "_Imaginary"
    };
    for (const unsigned char *c = (const unsigned char *)name; *c; c++)
        if (!((*c >= 'a' && *c <= 'z') || (*c >= 'A' && *c <= 'Z') ||
              (*c >= '0' && *c <= '9') || *c == '_'))
            return 0;
    for (size_t i = 0; i < sizeof(keywords) / sizeof(keywords[0]); i++)
        if (equal(name, keywords[i]))
            return 0;
    return 1;
}

static Type parse_external_type(Parser *p, int result) {
    if (take(p, "c_int"))
        return C_INT;
    if (take(p, "c_size_t"))
        return C_SIZE_T;
    if (!result && take(p, "const")) {
        require(p, "nativebuffer");
        return NATIVE_CONST_BUFFER_ARG;
    }
    if (!result && equal(p->token.text, "cstring")) {
        advance(p);
        return CSTRING;
    }
    if (!result && equal(p->token.text, "nativebuffer")) {
        advance(p);
        return NATIVE_BUFFER_ARG;
    }
    if (!result && take(p, "nativeresource"))
        return NATIVE_RESOURCE_ARG;
    Type type = type_of(p->token.text);
    if (type != INTEGER && type != FLOAT && type != FLOAT32 && type != NATIVE_PTR &&
        !(result && type == VOID))
        fail("external %s type must be %s", result ? "result" : "parameter",
             result ? "int64, float32, float64, NativePtr, c_int, c_size_t, or void" :
                      "int64, float32, float64, NativePtr, c_int, c_size_t, cstring, nativebuffer, const nativebuffer, or nativeresource");
    advance(p);
    return type;
}

Function *parser_external(Parser *p) {
    Function *function = allocate(sizeof(*function));
    function->external = 1;
    require(p, "\"C\"");
    function->external_result = parse_external_type(p, 1);
    function->type = function->external_result == C_INT || function->external_result == C_SIZE_T ?
                     INTEGER : function->external_result;
    function->name = parser_name(p, 0);
    if (!parser_portable_c_name(function->name.text)) {
        locate(function->name);
        fail("external function name '%s' must be a portable C identifier", function->name.text);
    }
    Binding **parameter = &function->parameters;
    require(p, "(");
    if (!take(p, ")")) {
        for (;;) {
            *parameter = allocate(sizeof(**parameter));
            (*parameter)->type = parse_external_type(p, 0);
            (*parameter)->name = parser_name(p, 1).text;
            parameter = &(*parameter)->next;
            if (take(p, ")"))
                break;
            require(p, ",");
            if (take(p, ")"))
                break;
        }
    }
    require(p, ";");
    return function;
}

