#include "lsp_presentation.h"
#include <stdlib.h>
#include <string.h>

static const char *const legend[] = {
    "namespace", "class", "interface", "struct", "enum", "enumMember",
    "function", "method", "property", "parameter", "variable", "label", "type"
};

static int token_kind(const char *kind) {
    static const char *const kinds[] = {
        "module_alias", "class", "interface", "struct", "enum", "enum_member",
        "function", "method", "field", "parameter", "local", "loop_label"
    };
    if (!strcmp(kind, "constant")) return 10;
    if (!strcmp(kind, "record")) return 3;
    if (!strcmp(kind, "exception") || !strcmp(kind, "alias")) return 12;
    if (!strcmp(kind, "flags")) return 4;
    if (!strcmp(kind, "external") || !strcmp(kind, "task") || !strcmp(kind, "isolate")) return 6;
    for (size_t i = 0; i < sizeof(kinds)/sizeof(*kinds); ++i)
        if (!strcmp(kind, kinds[i])) return (int)i;
    return -1;
}

static int add(MeoJson *array, MeoJson *item) {
    if (item && meo_json_append(array, item)) return 1;
    meo_json_free(item);
    return 0;
}

static int put(MeoJson *obj, const char *name, MeoJson *item) {
    if (item && meo_json_set(obj, name, item)) return 1;
    meo_json_free(item);
    return 0;
}

MeoJson *meo_lsp_token_options(void) {
    MeoJson *out = meo_json_new_object(), *map = meo_json_new_object();
    if (!put(out, "legend", map) || !put(out, "full", meo_json_new_bool(1))) goto fail;
    MeoJson *types = meo_json_new_array();
    if (!put(map, "tokenTypes", types)) goto fail;
    MeoJson *mods = meo_json_new_array();
    if (!put(map, "tokenModifiers", mods) || !add(mods, meo_json_new_string("declaration"))) goto fail;
    for (size_t i = 0; i < sizeof(legend)/sizeof(*legend); ++i)
        if (!add(types, meo_json_new_string(legend[i]))) goto fail;
    return out;
fail:
    meo_json_free(out);
    return NULL;
}

typedef struct {
    const MeoAnalysisOccurrence *site;
    int kind;
} Span;

static int compare(const void *a, const void *b) {
    const Span *x = a, *y = b;
    if (x->site->begin != y->site->begin) return x->site->begin < y->site->begin ? -1 : 1;
    if (x->site->end != y->site->end) return x->site->end < y->site->end ? -1 : 1;
    if (x->site->role != y->site->role) return x->site->role < y->site->role ? -1 : 1;
    return x->kind - y->kind;
}

static int hint(MeoJson *items, long long line, long long column, const char *type) {
    MeoJson *item = meo_json_new_object();
    if (!add(items, item)) return 0;
    MeoJson *pos = meo_json_new_object();
    if (!put(item, "position", pos)) return 0;
    char *label = malloc(strlen(type)+3);
    if (!label) return 0;
    strcpy(label, ": ");
    strcat(label, type);
    int ok = put(item, "label", meo_json_new_string(label));
    free(label);
    return ok && put(item, "kind", meo_json_new_number_unsigned(1)) &&
           put(pos, "line", meo_json_new_number_signed(line)) &&
           put(pos, "character", meo_json_new_number_signed(column));
}

MeoJson *meo_lsp_present(const MeoAnalysisResult *result, MeoLspDocument *doc,
                         int hints, size_t first, size_t limit) {
    const char *text = meo_lsp_document_text(doc);
    size_t length = meo_lsp_document_length(doc);
    MeoJson *out = hints ? meo_json_new_array() : meo_json_new_object();
    MeoJson *items = hints ? out : meo_json_new_array();
    Span *rows = NULL;
    if (!hints && !put(out, "data", items)) goto fail;
    if (!result || !result->success || result->occurrences_truncated || !result->occurrence_count)
        return out;
    rows = calloc(result->occurrence_count, sizeof(*rows));
    if (!rows) goto fail;
    size_t count = 0;
    for (size_t i = 0; i < result->occurrence_count; ++i) {
        const MeoAnalysisOccurrence *o = &result->occurrences[i];
        if (o->symbol_index >= result->symbol_count || o->begin >= o->end || o->end > length ||
            !meo_lsp_path_equal(o->path, meo_lsp_document_path(doc))) continue;
        const MeoAnalysisSymbol *s = &result->symbols[o->symbol_index];
        int kind = token_kind(s->kind);
        if (kind >= 0 && strlen(s->name) == o->end-o->begin &&
            !memcmp(text+o->begin, s->name, o->end-o->begin))
            rows[count++] = (Span){o, kind};
    }
    qsort(rows, count, sizeof(*rows), compare);
    size_t cursor = 0;
    long long line = 0, column = 0;
    for (size_t i = 0; i < count; ++i) {
        const MeoAnalysisOccurrence *o = rows[i].site;
        if (o->begin < cursor) continue;
        long long lines, units, breaks, width;
        /* Convert only the next slice. Scanning from the beginning per
           occurrence would make full-document requests quadratic. */
        meo_lsp_utf16_position(text+cursor, length-cursor, o->begin-cursor, &lines, &units);
        meo_lsp_utf16_position(text+o->begin, length-o->begin, o->end-o->begin, &breaks, &width);
        if (breaks || !width) continue;
        long long start = lines ? units : column+units;
        if (hints) {
            const char *type = o->resolved_type && *o->resolved_type ?
                o->resolved_type : result->symbols[o->symbol_index].type;
            if (o->begin >= first && o->end <= limit && o->role == MEO_ANALYSIS_OCCURRENCE_REFERENCE &&
                (rows[i].kind == 10 || rows[i].kind == 9) && type && *type &&
                !hint(items, line+lines, start+width, type)) goto fail;
        } else {
            long long tuple[] = {lines, lines ? start : start-column, width, rows[i].kind,
                                 o->role == MEO_ANALYSIS_OCCURRENCE_DECLARATION};
            for (size_t k = 0; k < 5; ++k)
                if (!add(items, meo_json_new_number_signed(tuple[k]))) goto fail;
        }
        line += lines;
        column = start;
        cursor = o->begin;
        while (i+1 < count && rows[i+1].site->begin < o->end) ++i;
    }
    free(rows);
    return out;
fail:
    free(rows);
    meo_json_free(out);
    return NULL;
}
