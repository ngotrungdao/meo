/* In-process checks use the compiler allocator and a fresh graph per build. */
#include "frontend/parser_internal.h"

#define FRONT(test) do { if (!(test)) { \
    fprintf(stderr, "frontend check failed at %d\n", __LINE__); return 0; \
} } while (0)

static int grammar(void *unused) {
    static const char *const ops[] = {
        "??", "||", "&&", "|", "^", "&", "==", "!=", "<", "<=", ">", ">=",
        "as", "is", "+", "-", "*", "/", "%", "?" "?=", "?.", "=>", "=", "!", ":"
    };
    static const int levels[] = {1,2,3,4,5,6,7,7,8,8,8,8,8,8,10,10,11,11,11,0,0,0,0,0,0};
    for (size_t i = 0; i < sizeof ops / sizeof *ops; ++i) {
        Parser p = {.rest = ops[i], .path = "op.meo", .line = 1};
        advance(&p);
        FRONT(!*p.rest && selects(p.token.range, ops[i]) && infix_precedence(p.token.text) == levels[i]);
    }
    Parser bits = {.rest = "1<<0o2 + 1 >> 2", .path = "bits.meo", .line = 1};
    advance(&bits);
    Expression *shift = parse_expression(&bits, 1, 0);
    FRONT(bits.token.kind == END && selects(shift->token.range, ">>"));
    FRONT(selects(shift->left->token.range, "<<") && selects(shift->left->right->range, "0o2 + 1"));
    FRONT(infix_precedence(shift->token.text) == 9 && infix_precedence(shift->left->token.text) == 9);
    Parser p = {.rest = "1 ?? 2 ?? 3 - 4 - 5 * 6", .path = "expr.meo", .line = 1};
    advance(&p);
    Expression *e = parse_expression(&p, 1, 0);
    FRONT(p.token.kind == END && selects(e->right->range, "2 ?? 3 - 4 - 5 * 6"));
    FRONT(selects(e->right->right->left->range, "3 - 4"));
    FRONT(selects(e->right->right->right->range, "5 * 6"));
    return 1;
}

/* Start one slot below the real ceiling. The repeated outer call must hit
   the cache. Only the queued nested call may exhaust the budget. */
static int expansion_boundary(void *report) {
    MeoSource source = {"limit.meo",
        "T inner<T : value>(T xValue) { return xValue; } "
        "T outer<T : value>(T xValue) { return inner<T>(xValue); } "
        "void main() { outer<int64>(1); outer<int64>(2); }"};
    meo_context->report = report;
    meo_context->counts[FUNCTION_INSTANCE] = 1023;
    compiler_load_modules(&source, 1, NULL, NULL, NULL, NULL);
    specialize_functions();
    return 1;
}

static int check_frontend(void) {
    DiagnosticReport r = {0};
    FRONT(compiler_with_context(grammar, NULL) && clean());
    FRONT(!compiler_with_context(expansion_boundary, &r) && clean());
    FRONT(r.count == 1 && !strcmp(r.entries[0].message,
          "generic specialization limit exceeded (1024) while expanding 'inner' <- outer#1024"));
    const char *valid[] = {"a\xd9\xa2", "\xe2\x98\x83", "a\xcc\x81", "\xc3\xa1",
                           "readiness", "provider", "owner", "operation", "_a", "a2", "x", "s_", "w_", "e_"};
    const char *invalid[] = {"2a", "\xd9\xa2" "a", "\xef\xbc\x99" "b",
                             "\xf0\x9d\x9f\x8e" "c", "atomic", "class", "while", "return"};
    char body[256];
    for (int good = 0; good <= 1; ++good) {
        const char **names = good ? valid : invalid;
        size_t count = good ? sizeof valid / sizeof *valid : sizeof invalid / sizeof *invalid;
        for (size_t i = 0; i < count; ++i) {
            FRONT(!!meo_valid_module_name(names[i]) == good);
            snprintf(body, sizeof body, "void %s() {} void main() {}", names[i]);
            FRONT(diagnosed(body, &r, !good));
            if (!good && i >= 1 && i <= 3)
                FRONT(r.entries[0].primary.begin == 5 && r.entries[0].primary.end == 6 + i);
            snprintf(body, sizeof body, "module %s; void main() {}", names[i]);
            FRONT(diagnosed(body, &r, !good));
        }
    }
    FRONT(!meo_valid_module_name("") && !meo_valid_module_name("\xc0\xaf"));
    FRONT(diagnosed("void a\xcc\x81() {} void \xc3\xa1() {} void main() {}", &r, 0));
    FRONT(diagnosed("void main() { char4 chValue = '\\n'; char4 face = '\xf0\x9f\x98\x80'; "
                    "string s = \x60$" "{1 + 2 * 3}\x60; }", &r, 0));
    const char *bad[] = {"'\\q'", "'aa'", "1e+", "1.", "(1 + 2]", "\x60$" "{1 + 2\x60", "\"open"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; ++i) {
        snprintf(body, sizeof body, "void main() { int64 aValue = %s; }", bad[i]);
        FRONT(diagnosed(body, &r, 1));
    }
    return 1;
}
#undef FRONT
