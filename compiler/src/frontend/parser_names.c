#include "parser_internal.h"
#include "compiler.h"
#include <ctype.h>
#include <string.h>

static int reserved_name(const char *name) {
    return type_of(name) || equal(name, "x") ||
        equal(name, "return") || equal(name, "true") || equal(name, "false") ||
        equal(name, "null") || equal(name, "if") || equal(name, "else") ||
        equal(name, "while") || equal(name, "for") || equal(name, "in") ||
        equal(name, "break") || equal(name, "continue") || equal(name, "atomic") ||
        equal(name, "class") || equal(name, "new") || equal(name, "List") || equal(name, "NativeBuffer") ||
        equal(name, "NativeResource") || equal(name, "NativeView") || equal(name, "nativeresource") ||
        equal(name, "nativebuffer") || equal(name, "NativeCallback") ||
        equal(name, "c_callback_int64") || equal(name, "c_callback_done") ||
        equal(name, "c_int") || equal(name, "c_size_t") ||
        equal(name, "c_long") || equal(name, "c_unsigned_long") ||
        equal(name, "c_ptrdiff_t") || equal(name, "c_intptr_t") || equal(name, "c_uintptr_t") ||
        equal(name, "c_char") ||
        equal(name, "c_signed_char") || equal(name, "c_unsigned_char") || equal(name, "c_short") ||
        equal(name, "c_unsigned_short") || equal(name, "c_unsigned_int") || equal(name, "c_long_long") ||
        equal(name, "c_unsigned_long_long") || equal(name, "c_intmax_t") || equal(name, "c_uintmax_t") ||
        equal(name, "Map") || equal(name, "Set") || equal(name, "Task") ||
        equal(name, "await") || equal(name, "async") || equal(name, "Isolate") || equal(name, "isolate") ||
        equal(name, "Channel") || equal(name, "Sender") || equal(name, "Receiver") ||
        equal(name, "this") || equal(name, "constructor") || equal(name, "extends") ||
        equal(name, "super") || equal(name, "protected") || equal(name, "virtual") ||
        equal(name, "override") || equal(name, "abstract") || equal(name, "interface") ||
        equal(name, "implements") || equal(name, "struct") || equal(name, "required") ||
        equal(name, "module") || equal(name, "import") || equal(name, "public") || equal(name, "as") ||
        equal(name, "enum") || equal(name, "flags") || equal(name, "switch") || equal(name, "case") ||
        equal(name, "default") || equal(name, "static") || equal(name, "is") ||
        equal(name, "extern") || equal(name, "unsafe") ||
        equal(name, "transfer") || equal(name, "c_take_if_true") ||
        equal(name, "c_take_if_false") || equal(name, "c_take_always") ||
        equal(name, "c_take_if_null") || equal(name, "c_take_if_nonnull") ||
        equal(name, "c_take_if_zero") || equal(name, "c_take_if_nonzero") ||
        equal(name, "c_take_if_eq") || equal(name, "c_take_if_ne") ||
        equal(name, "c_release_if_nonzero") ||
        equal(name, "c_owned_out_if_true") || equal(name, "c_owned_out_if_false") ||
        equal(name, "c_owned_out_if_zero") || equal(name, "c_owned_out_if_nonzero") ||
        equal(name, "c_owned_out_if_null") || equal(name, "c_owned_out_if_nonnull") ||
        equal(name, "c_owned_out_if_eq") || equal(name, "c_owned_out_if_ne");
}

static int bare_owner_prefix(const char *name) {
    return equal(name, "s_") || equal(name, "w_") || equal(name, "e_");
}

int vo4_valid_module_name(const char *name) {
    const unsigned char *p = (const unsigned char *)name;
    if (!*p || !valid_utf8(p) || !(*p == '_' || isalpha(*p) || *p >= 128))
        return 0;
    for (p++; *p; p++)
        if (!(*p == '_' || isalpha(*p) || isdigit(*p) || *p >= 128))
            return 0;
    return !reserved_name(name) && !bare_owner_prefix(name);
}

/* References can resolve to native symbols, which retain their C spelling. */
Token parser_symbol(Parser *p) {
    Token token = p->token;
    const char *name = token.text;
    if (token.kind != NAME || reserved_name(name))
        fail("expected an identifier, got '%s'", name);
    advance(p);
    return token;
}

Token parser_name(Parser *p, int primitive) {
    Token token = parser_symbol(p);
    if (bare_owner_prefix(token.text)) {
        locate(token);
        fail("ownership prefix '%s' requires a name", token.text);
    }
    if (primitive && !parser_has_prefix(token.text, 'v')) {
        locate(token);
        fail("value name '%s' requires v_ or _v_", token.text);
    }
    return token;
}

