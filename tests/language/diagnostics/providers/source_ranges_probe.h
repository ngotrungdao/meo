/* Included only by the in-process compiler fixture. */
#include "codegen/c/emit_c_lowering.h"

#define EXPECT_RANGE(test) do { if (!(test)) { \
    fprintf(stderr, "source range check failed at %d\n", __LINE__); return 0; \
} } while (0)

static int selects(SourceRange r, const char *text) {
    return r.file && r.begin <= r.end && r.end <= r.file->length &&
           r.end - r.begin == strlen(text) && !memcmp(r.file->text + r.begin, text, strlen(text));
}

static int receiver_seen;

static const char *observe_arguments(EmitCContext *ctx, Expression *result, Expression *arg,
                                     Function *fn, const char *args) {
    if (!strcmp(result->token.text, "count") && !strcmp(result->token.path, "ranges.meo")) {
        if (arg && arg != result->left && selects(arg->range, "\"aa\"") &&
            arg->range.file == result->range.file && arg->range.begin == result->left->range.begin &&
            selects(result->token.range, "count") && selects(result->range, "\"aa\".count(\"a\")"))
            ++receiver_seen;
    }
    return emit_c_lowering_arguments(ctx, result, arg, fn, args);
}

#define emit_c_lowering_arguments observe_arguments
#include "lowering/emit_c_strings.c"
#undef emit_c_lowering_arguments

static int positions(void *unused) {
    SourceFile *f = source_register("<unsaved>", "\tA\xcc\x81\xf0\x9f\x98\x80\r\nx\n");
    EXPECT_RANGE(f->line_count == 3 && f != source_register("<unsaved>", f->text));
    size_t columns[] = {8, 5, 4, 7}, back;
    SourcePosition pos;
    for (int enc = SOURCE_UTF8; enc <= SOURCE_DISPLAY; ++enc) {
        for (size_t i = 0; i <= f->length + 1; ++i) {
            int valid = i <= 2 || i == 4 || i == 8 || (10 <= i && i <= 12);
            EXPECT_RANGE(source_position(f, i, enc, &pos) == valid);
            if (!valid) continue;
            EXPECT_RANGE(source_offset(f, pos, enc, &back) && back == i);
            if (i == 8) EXPECT_RANGE(!pos.line && pos.column == columns[enc]);
            if (i == 12) EXPECT_RANGE(pos.line == 2 && !pos.column);
        }
    }
    EXPECT_RANGE(!source_offset(f, (SourcePosition){0, 4}, SOURCE_UTF16, &back));
    EXPECT_RANGE(!source_offset(f, (SourcePosition){0, 3}, SOURCE_UTF8, &back));
    EXPECT_RANGE(!source_offset(f, (SourcePosition){0, 2}, SOURCE_DISPLAY, &back));
    EXPECT_RANGE(!source_offset(f, (SourcePosition){3, 0}, SOURCE_UTF32, &back));
    Parser p = {.path = "<generated>", .line = 1, .rest = "a // one\r\n/* two\n */ \"\\n\""};
    advance(&p);
    EXPECT_RANGE(selects(p.token.range, "a"));
    Parser q = p;
    advance(&q);
    advance(&p);
    SourceComment *c = p.file->comments;
    EXPECT_RANGE(c && selects(c->range, "// one") && c->next &&
                 selects(c->next->range, "/* two\n */") && !c->next->next);
    EXPECT_RANGE(p.file == q.file && selects(p.token.range, "\"\\n\"") && p.token.line == 3);
    advance(&p);
    EXPECT_RANGE(selects(p.token.range, "") && p.token.range.begin == p.file->length);
    return 1;
}

static int inspect_ranges(void *data, FILE *out, FILE *decls, FILE *symbols) {
    int main_seen = 0, specialized = 0;
    for (Function *fn = meo_context->functions; fn; fn = fn->next) {
        if (!strcmp(fn->name.text, "main")) {
            Statement *s = fn->body;
            EXPECT_RANGE(s && selects(s->range, "string labelValue = \x60" "first\n$" "{keep(42)}\x60;"));
            Expression *call = s->value->arguments;
            SourcePosition pos;
            EXPECT_RANGE(call && selects(call->range, "keep(42)") && selects(call->token.range, "keep"));
            EXPECT_RANGE(call->range.file == fn->name.range.file &&
                         source_position(call->range.file, call->range.begin, SOURCE_UTF16, &pos) &&
                         pos.line == 3 && pos.column == 2);
            ++main_seen;
        }
        if (fn->generic_instance && selects(fn->generic_instance->first_use, "keep")) {
            EXPECT_RANGE(selects(fn->name.range, "keep") && fn->body &&
                         selects(fn->body->range, "return aValue;") &&
                         fn->name.range.begin < fn->generic_instance->first_use.begin);
            ++specialized;
        }
    }
    EXPECT_RANGE(main_seen == 1 && specialized == 1 && receiver_seen == 1);
    ++*(int *)data;
    return 1;
}

static int check_source_ranges(void) {
    MeoSource input = {"ranges.meo", "\xef\xbb\xbf" "T keep<T : value>(T aValue) { return aValue; }\r\n"
        "void main() {\n\tstring labelValue = \x60" "first\n$" "{keep(42)}\x60; // end\r\n"
        "int64 countValue = \"aa\".count(\"a\");\n}"};
    EXPECT_RANGE(compiler_with_context(positions, NULL) && clean());
    FILE *out = tmpfile(), *decls = tmpfile(), *symbols = tmpfile();
    int called = 0, ok = out && decls && symbols;
    if (ok) ok = !meo_generate("invalid.meo", "\xc0\xaf", out, 1) && clean();
    if (ok) ok = !meo_generate("partial.meo", "void main() {\r\n/*", out, 1) && clean();
    if (ok) ok = meo_generate_native_project(&input, 1, out, 1, NULL, NULL,
                                              decls, symbols, inspect_ranges, &called) && called == 1;
    if (out && fclose(out)) ok = 0;
    if (decls && fclose(decls)) ok = 0;
    if (symbols && fclose(symbols)) ok = 0;
    return ok && clean();
}
#undef EXPECT_RANGE
