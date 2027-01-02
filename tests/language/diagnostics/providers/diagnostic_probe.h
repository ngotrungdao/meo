/* Included by compiler_context_probe.c with the tracked arena allocator. */
#define VERIFY_DIAG(test) do { if (!(test)) { \
    fprintf(stderr, "diagnostic check failed at %d\n", __LINE__); return 0; \
} } while (0)

static int diagnosed(const char *text, DiagnosticReport *report, size_t expected) {
    MeoSource input = {"editor.meo", text};
    int accepted = compiler_check_sources(&input, 1, report);
    if (!clean() || accepted != !expected || report->count != expected) {
        fprintf(stderr, "accepted=%d, diagnostics=%zu, expected=%zu\n", accepted, report->count, expected);
        for (size_t i = 0; i < report->count; ++i)
            fprintf(stderr, "%s\n", report->entries[i].message);
        return 0;
    }
    return 1;
}

static Statement *fatal_statement(Parser *p, int allocation) {
    if (allocation) allocate(SIZE_MAX);
    fatal_error("internal error: invalid test state");
    return NULL;
}

static int check_fatal_boundary(void *input) {
    meo_context->report = input;
    try_statement(NULL, attempts != 0, fatal_statement);
    return 1; /* Must never reach a statement handler. */
}

static int check_diagnostics(void) {
    DiagnosticReport a, b;
    /* No C stream exists in this entry point. Assert the first source
       diagnostic and a clean next invocation for every migrated rule. */
    const char *invalid[][2] = {
        {"enum Mode { A, B } void main() { Mode modeValue = Mode.A; modeValue.name(1); }",
         "enum value methods do not accept weak access or arguments"},
        {"class One {} class Two {} class Box { embed One itemChild = new One(); } "
         "void main() { own Box boxOwner = new Box(); boxOwner.itemChild = new Two(); }",
         "embedded field 'itemChild' requires new One()"},
        {"void take(int8 xValue) {} void main() { take(-129); }", "int8 literal is out of range"},
        {"void main() { yield(1, 2); }", "yield expects at most one positional delay"},
        {"int64 read() { return; } void main() {}", "return does not match int64"},
        {"void main() { int64? nValue = null; int64 xValue = nValue; }", "nullable value types were removed"},
        {"void main() { own Map<int64,int64> m = new Map<int64,int64>(); int64 x = m[0]; }", "expected non-null int64"},
    };
    for (size_t i = 0; i < sizeof invalid / sizeof *invalid; ++i) {
        VERIFY_DIAG(diagnosed(invalid[i][0], &a, 1));
        VERIFY_DIAG(strstr(a.entries[0].message, invalid[i][1]));
        VERIFY_DIAG(a.entries[0].primary.source_id && a.entries[0].primary.end > a.entries[0].primary.begin);
        VERIFY_DIAG(diagnosed("void main() {}", &a, 0));
    }
    char text[] = "void main() {\r\n int64 aValue = ;\n /* ; */ int64 bValue = ;\n}";
    VERIFY_DIAG(diagnosed(text, &a, 2) && diagnosed(text, &b, 2));
    VERIFY_DIAG(!memcmp(&a, &b, sizeof a));
    for (size_t i = 0; i < 2; ++i) {
        Diagnostic *d = &a.entries[i];
        VERIFY_DIAG(d->id && d->id == a.entries[0].id && d->severity == DIAG_ERROR);
        VERIFY_DIAG(!strcmp(d->message, "expected an identifier, got ';'"));
        VERIFY_DIAG(d->primary.source_id && !strcmp(d->primary.path, "editor.meo"));
        VERIFY_DIAG(d->primary.end == d->primary.begin + 1 && text[d->primary.begin] == ';');
        VERIFY_DIAG(d->legacy_line == (int)i + 2 && !d->truncated);
    }
    VERIFY_DIAG(a.entries[0].primary.begin < a.entries[1].primary.begin);
    memset(text, 0, sizeof text);
    VERIFY_DIAG(diagnosed("void main() {}", &b, 0) && !b.limit_reached);
    VERIFY_DIAG(!strcmp(a.entries[0].message, "expected an identifier, got ';'"));
    VERIFY_DIAG(diagnosed("void main() { { return (1; return (2; } }", &b, 2));
    VERIFY_DIAG(b.entries[0].id != a.entries[0].id);
    const char *partial = "void main() { int64 aValue = ";
    VERIFY_DIAG(diagnosed(partial, &b, 1));
    VERIFY_DIAG(b.entries[0].primary.begin == strlen(partial) &&
                b.entries[0].primary.end == strlen(partial));
    VERIFY_DIAG(diagnosed("void main() { int64 aValue = ; /*", &b, 2));
    VERIFY_DIAG(!strcmp(b.entries[1].message, "unterminated block comment"));
    VERIFY_DIAG(diagnosed("alias F = int64 Function(); void main() { int64 aValue = ; /*", &b, 2));
    VERIFY_DIAG(!strcmp(b.entries[0].message, "expected an identifier, got ';'") &&
                !strcmp(b.entries[1].message, "unterminated block comment"));
    const char *runtime = "void main(){string 雪=\"😀\";own NativeBuffer bOwner=new NativeBuffer(8);bOwner.resize(true);}";
    VERIFY_DIAG(diagnosed(runtime, &b, 1));
    VERIFY_DIAG(b.entries[0].id && b.entries[0].primary.begin == (size_t)(strstr(runtime, "true") - runtime) &&
                b.entries[0].primary.end == b.entries[0].primary.begin + 4);
    VERIFY_DIAG(!strcmp(b.entries[0].message, "expected int64, got bool"));
    VERIFY_DIAG(diagnosed("void f() {} void f() {} void main() {}", &b, 1));
    VERIFY_DIAG(b.entries[0].primary.begin == 17 && b.entries[0].declaration.begin == 5);
    const char *generic = "T keep<T : value>(T xValue) { return (xValue; } void main() { keep(1); }";
    VERIFY_DIAG(diagnosed(generic, &b, 1));
    VERIFY_DIAG(b.entries[0].declaration.begin == 2 &&
                b.entries[0].origin.begin == (size_t)(strstr(generic, "keep(1)") - generic));
    char many[1024] = "void main() {";
    for (int i = 0; i <= DIAGNOSTIC_LIMIT; ++i) strcat(many, "return (1;");
    strcat(many, "}");
    VERIFY_DIAG(diagnosed(many, &b, DIAGNOSTIC_LIMIT) && b.limit_reached);
    char large[1024] = "void main() { return 1 ";
    memset(large + strlen(large), 'x', 800);
    strcat(large, "; }");
    VERIFY_DIAG(diagnosed(large, &b, 1) && b.entries[0].truncated);
    for (unsigned i = 0; i < 2; ++i) {
        memset(&b, 0, sizeof b);
        attempts = i;
        VERIFY_DIAG(!compiler_with_context(check_fatal_boundary, &b) && clean());
        VERIFY_DIAG(b.count == 1 && b.entries[0].severity == DIAG_FATAL);
        VERIFY_DIAG(!strcmp(b.entries[0].message, i ? "out of memory" : "internal error: invalid test state"));
    }
    return diagnosed("void main() {}", &b, 0);
}
#undef VERIFY_DIAG
