#include "parser_internal.h"
#include "compiler.h"
#include <string.h>

#include "lexer_vocabulary.h"

static int reserved_name(const char *name) {
#define RESERVED(word) if (equal(name, word)) return 1;
    MEO_VOCABULARY_CONTROL(RESERVED)
    MEO_VOCABULARY_DECLARATION(RESERVED)
    MEO_VOCABULARY_MODIFIER(RESERVED)
    MEO_VOCABULARY_LITERALS(RESERVED)
    MEO_VOCABULARY_OPERATOR_WORDS(RESERVED)
    MEO_VOCABULARY_TYPES(RESERVED)
#undef RESERVED
    return type_of(name) || runtime_type_named(name, NULL);
}

int meo_valid_module_name(const char *name) {
    if (!name || !*name || !valid_utf8((const unsigned char *)name) || *identifier_end(name))
        return 0;
    return !reserved_name(name);
}

/* References can resolve to native symbols, which retain their C spelling. */
Token parser_symbol(Parser *p) {
    Token token = p->token;
    const char *name = token.text;
    if (token.kind != NAME || reserved_name(name))
        syntax_error(p->token, "expected an identifier, got '%s'", name);
    advance(p);
    return token;
}
