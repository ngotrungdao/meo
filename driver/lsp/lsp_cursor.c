#include "lsp_cursor.h"
#include "../common/source_build.h"
#include <stdlib.h>
#include <string.h>

enum { MAX_ITEMS = 256, MAX_DEPTH = 256 };

typedef struct {
    const char *text;
    char *mask;
    size_t length, offset, start, end, word_end, statement;
    size_t arguments[MEO_CURSOR_PARAMS];
    char types[MEO_CURSOR_PARAMS][128];
    unsigned active, total, generics;
    int signature, closed, importing, selection, failed, truncated, constructor;
    MeoJson *items, *range;
} Cursor;

static int ident(unsigned char c) {
    return c >= 128 || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

static size_t trim(const char *s, size_t i) {
    while (i && strchr(" \t\r\n", s[i - 1])) --i;
    return i;
}

static size_t skip(const char *s, size_t i) {
    while (s[i] && strchr(" \t\r\n", s[i])) ++i;
    return i;
}

/* Mask punctuation in comments and literals without moving byte positions. */
static int mask_source(Cursor *c) {
    char *s = c->mask;
    for (size_t i = 0; i < c->length;) {
        size_t start = i;
        int literal = 0, closed = 0;
        if (s[i] == '/' && s[i + 1] == '/') {
            while (s[i] && s[i] != '\n') ++i;
        } else if (s[i] == '/' && s[i + 1] == '*') {
            i += 2;
            while (s[i] && !(s[i] == '*' && s[i + 1] == '/')) ++i;
            if (s[i]) { i += 2; closed = 1; }
        } else if (s[i] == '"' || s[i] == '\'') {
            char quote = s[i++];
            literal = 1;
            while (s[i]) {
                if (s[i] == '\\' && s[i+1]) i += 2;
                else if (s[i++] == quote) { closed = 1; break; }
            }
        } else { ++i; continue; }
        if (start < c->offset && (c->offset < i || (!closed && c->offset == i))) return 0;
        memset(s + start, ' ', i - start);
        if (literal) memset(s + start, '#', i - start);
    }
    return 1;
}

static int signature_cursor(Cursor *c, size_t open) {
    char *s = c->mask;
    size_t end = trim(s, open);
    if (end && s[end - 1] == '>') {
        unsigned depth = 1;
        c->generics = 1;
        --end;
        while (end && depth) {
            char ch = s[--end];
            if (ch == '>') ++depth;
            if (ch == '<') --depth;
            if (ch == ',' && depth == 1) ++c->generics;
        }
        if (depth || c->generics > MEO_CURSOR_PARAMS) return 0;
        size_t first = end+1;
        unsigned slot = 0;
        for (size_t j = first; j < open; ++j) {
            if (s[j] == '<') ++depth;
            else if (depth && s[j] == '>') --depth;
            else if (!depth && (s[j] == ',' || s[j] == '>')) {
                size_t begin = skip(s, first), limit = trim(s, j);
                if (limit <= begin || limit-begin >= sizeof(c->types[0]) || slot >= c->generics) return 0;
                memcpy(c->types[slot++], s+begin, limit-begin);
                first = j+1;
            }
        }
    }
    c->word_end = c->end = end;
    c->arguments[0] = open + 1;
    unsigned depth = 0;
    for (size_t i = open + 1; s[i]; ++i) {
        if (s[i] == ';' || (!depth && s[i] == '}')) break;
        if (s[i] == '<' && ident(s[i-1])) {
            size_t k = i+1;
            unsigned angles = 1;
            for (; s[k] && s[k] != ';' && angles; ++k) {
                if (s[k] == '<') ++angles;
                else if (s[k] == '>') --angles;
            }
            if (!angles && s[k] == '(') { i = k-1; continue; }
        }
        if (strchr("([{", s[i])) ++depth;
        else if (strchr(")]}", s[i])) {
            if (!depth) {
                c->closed = 1;
                if (skip(s, open + 1) != i) ++c->total;
                break;
            }
            --depth;
        } else if (!depth && s[i] == ',') {
            if (++c->total >= MEO_CURSOR_PARAMS) return 0;
            c->arguments[c->total] = i + 1;
            if (i < c->offset) ++c->active;
        }
    }
    return 1;
}

static int locate_cursor(Cursor *c) {
    if (!mask_source(c)) return 0;
    char *s = c->mask;
    size_t opens[MAX_DEPTH], depth = 0, last = 0;
    for (size_t i = 0; i < c->offset; ++i) {
        if (s[i] == ';') { depth = 0; last = c->statement = i+1; }
        if (s[i] == '{' || s[i] == '}') c->statement = i+1;
        if (s[i] == '(') {
            if (depth == MAX_DEPTH) return 0;
            opens[depth++] = i;
        } else if (s[i] == ')' && depth) --depth;
    }
    c->word_end = c->end = c->offset;
    if (c->signature && (!depth || !signature_cursor(c, opens[depth-1]))) return 0;
    c->start = c->word_end;
    while (c->start && ident(s[c->start-1])) --c->start;
    if (c->signature) return c->start != c->word_end;
    while (ident(s[c->end])) ++c->end;
    last = skip(s, last);
    if (last < c->offset && !strncmp(s+last, "import", 6) && !ident(s[last+6])) {
        c->importing = 1;
        c->selection = c->statement > last;
        if (!c->selection) {
            while (c->start && (ident(s[c->start-1]) || s[c->start-1] == '.')) --c->start;
            while (ident(s[c->end]) || s[c->end] == '.') ++c->end;
        }
    }
    return 1;
}

static int put(MeoJson *obj, const char *key, MeoJson *value) {
    if (value && meo_json_set(obj, key, value)) return 1;
    meo_json_free(value);
    return 0;
}

static int applicable(Cursor *c, const MeoCursorItem *item, unsigned *active) {
    if (c->generics && c->generics != item->generic_count && strcmp(item->kind, "constructor")) return 0;
    if (c->closed && c->total && c->total != item->count &&
        c->mask[skip(c->mask, c->arguments[c->total-1])] != ')') return 0;
    if (c->total > item->count || (!c->closed && c->total && c->total >= item->count)) return 0;
    unsigned char used[MEO_CURSOR_PARAMS] = {0};
    int named = 0;
    for (unsigned i = 0; i <= c->active; ++i) {
        const char *s = c->mask;
        size_t begin = skip(s, c->arguments[i]), end = begin;
        while (ident(s[end])) ++end;
        size_t op = skip(s, end);
        unsigned slot = i;
        if (op < c->offset && end > begin && s[op] == '=' && s[op+1] != '=') {
            named = 1;
            for (slot = 0; slot < item->count; ++slot) {
                const MeoCursorParameter *p = &item->parameters[slot];
                if (p->named && strlen(p->name) == end-begin &&
                    !memcmp(p->name, s+begin, end-begin)) break;
            }
        } else if (named || (i < item->count && item->parameters[i].named)) {
            if (i < c->active) return 0;
            for (slot = 0; slot < item->count; ++slot)
                if (item->parameters[slot].named && !used[slot]) break;
        }
        if (!item->count && !i && begin >= c->offset) return 1;
        if (slot >= item->count || used[slot]) return 0;
        used[slot] = 1;
        *active = slot;
    }
    return 1;
}

static MeoJson *signature_item(const MeoCursorItem *item, unsigned active) {
    char label[4096];
    int n = !strcmp(item->kind, "constructor") ?
        snprintf(label, sizeof(label), "%s(", item->name) :
        snprintf(label, sizeof(label), "%s %s(", item->type, item->name);
    MeoJson *out = meo_json_new_object(), *params = meo_json_new_array();
    if (!out || !params || n < 0 || (size_t)n >= sizeof(label)) goto error;
    int named = 0;
    for (unsigned i = 0; i < item->count; ++i) {
        const MeoCursorParameter *p = &item->parameters[i];
        int len = snprintf(label+n, sizeof(label)-n, "%s%s%s%s%s",
                           i ? ", " : "", !named && p->named ? "{" : "",
                           p->type, *p->name ? " " : "", p->name);
        if (len < 0 || (size_t)len >= sizeof(label)-n) goto error;
        MeoJson *param = meo_json_new_object();
        if (!put(param, "label", meo_json_new_string(label+n+(i ? 2 : 0)+(!named && p->named))) ||
            !meo_json_append(params, param)) {
            meo_json_free(param);
            goto error;
        }
        n += len;
        named |= p->named;
    }
    if ((size_t)n + 3 > sizeof(label)) goto error;
    strcpy(label+n, named ? "})" : ")");
    if (!put(out, "label", meo_json_new_string(label)) ||
        !put(out, "activeParameter", meo_json_new_number_signed(active)) ||
        !meo_json_set(out, "parameters", params)) goto error;
    return out;
error:
    meo_json_free(params);
    meo_json_free(out);
    return NULL;
}

static int completion_kind(const char *kind) {
    if (!strcmp(kind, "method")) return 2;
    if (!strcmp(kind, "constant")) return 21;
    if (!strcmp(kind, "function")) return 3;
    if (!strcmp(kind, "constructor")) return 4;
    if (!strcmp(kind, "field")) return 5;
    if (!strcmp(kind, "module")) return 9;
    if (!strcmp(kind, "type")) return 7;
    return 6;
}

static void offer(void *context, const MeoCursorItem *item) {
    Cursor *c = context;
    size_t n = c->word_end - c->start;
    if (!item->name || !item->type || strncmp(item->name, c->text+c->start, n)) return;
    int kind = completion_kind(item->kind);
    MeoJson *out = NULL;
    if (c->items->u.array.count >= MAX_ITEMS) { c->truncated = 1; return; }
    if (c->signature) {
        unsigned active = 0;
        if (c->generics && kind == 4 && !c->constructor) return;
        if (kind < 2 || kind > 4 || strlen(item->name) != n || !applicable(c, item, &active)) return;
        MeoCursorItem concrete = *item;
        for (unsigned i = 0; i < c->generics; ++i) {
            const char *name = item->type_names[i];
            if (!name) continue;
            if (!strcmp(item->type, name)) concrete.type = c->types[i];
            for (unsigned j = 0; j < item->count; ++j)
                if (!strcmp(item->parameters[j].type, name))
                    concrete.parameters[j].type = c->types[i];
        }
        out = signature_item(&concrete, active);
    } else {
        for (size_t i = 0; i < c->items->u.array.count; ++i)
            if (!strcmp(meo_json_member(c->items->u.array.items[i], "label")->u.text, item->name)) return;
        out = meo_json_new_object();
        MeoJson *edit = meo_json_new_object();
        if (!put(out, "label", meo_json_new_string(item->name)) ||
            !put(out, "kind", meo_json_new_number_signed(kind)) ||
            !put(out, "detail", meo_json_new_string(item->type)) ||
            !put(edit, "newText", meo_json_new_string(item->name)) ||
            !put(edit, "range", meo_json_clone(c->range)) ||
            !meo_json_set(out, "textEdit", edit)) {
            meo_json_free(edit);
            meo_json_free(out);
            out = NULL;
        }
    }
    if (!meo_json_append(c->items, out)) {
        meo_json_free(out);
        c->failed = 1;
    }
}

static int offer_module(void *context, const char *module) {
    MeoCursorItem item = {.name = module, .kind = "module", .type = "project module"};
    offer(context, &item);
    return 1;
}

/* Replace only the current statement in a private override. Preserve the
   receiver path and the declarations following the statement when possible. */
static char *probe_text(Cursor *c, MeoCursorQuery *q, int truncate) {
    const char *s = c->mask;
    size_t head = c->statement, receiver = c->start, tail = c->end;
    const char *probe = "meoEditorCursor();";
    char *out = malloc(c->length + MAX_DEPTH + 128);
    if (!out) return NULL;
    if (c->selection) {
        head = trim(s, head-1);
        memcpy(out, c->text, head);
        if (truncate) strcpy(out+head, " as meoEditorModule;\nvoid main() { meoEditorModule.");
        else strcpy(out+head, " as meoEditorModule;\nvoid meoEditorProbe() { meoEditorModule.");
        q->offset = strlen(out);
        strcpy(out+q->offset, "meoEditorCursor(); }\n");
        while (s[tail] && s[tail] != ';') ++tail;
        if (s[tail] && !truncate) strcat(out, c->text+tail+1);
        return out;
    }
    while (receiver > head) {
        size_t dot = trim(s, receiver);
        if (dot <= head || s[dot-1] != '.') break;
        --dot;
        if (dot > head && s[dot-1] == '?') --dot;
        receiver = trim(s, dot);
        if (receiver && s[receiver-1] == '#') {
            while (receiver && s[receiver-1] == '#') --receiver;
            break;
        }
        while (receiver > head && (s[receiver-1] == ')' || s[receiver-1] == ']')) {
            char close = s[--receiver], open = close == ')' ? '(' : '[';
            unsigned depth = 1;
            while (receiver > head && depth) {
                if (s[--receiver] == close) ++depth;
                else if (s[receiver] == open) --depth;
            }
            if (depth) { free(out); return NULL; }
            receiver = trim(s, receiver);
        }
        if (receiver && s[receiver-1] == '>') {
            unsigned depth = 1;
            --receiver;
            while (receiver > head && depth) {
                if (s[--receiver] == '>') ++depth;
                else if (s[receiver] == '<') --depth;
            }
        }
        while (receiver > head && ident(s[receiver-1])) --receiver;
    }
    if (receiver < head || head > c->start) { free(out); return NULL; }
    memcpy(out, c->text, head);
    if (s[receiver] == '#' || s[receiver] == '(') {
        strcpy(out+head, "int64 v_meoProbe = ");
        head += strlen(out+head);
    }
    memcpy(out+head, c->text+receiver, c->start-receiver);
    q->offset = head + (c->start-receiver);
    if (q->constructor) {
        size_t stop = trim(s, c->arguments[0]-1);
        memcpy(out+q->offset, c->text+c->start, stop-c->start);
        q->offset += stop-c->start;
        out[q->offset++] = '.';
    }
    strcpy(out+q->offset, probe);
    while (s[tail] && s[tail] != ';' && s[tail] != '}') ++tail;
    if (!truncate && s[tail]) {
        strcat(out, c->text+tail+(s[tail] == ';'));
    } else {
        unsigned braces = 0;
        for (size_t i = 0; i < c->statement; ++i) {
            if (s[i] == '{' && ++braces > MAX_DEPTH) { free(out); return NULL; }
            if (s[i] == '}' && braces) --braces;
        }
        char *end = out + strlen(out);
        memset(end, '}', braces);
        end[braces] = 0;
    }
    return out;
}

static void collect(Cursor *c, MeoLspAnalysis *analysis, MeoLspDocuments *docs,
                    const char *path) {
    MeoCursorQuery query = {.path = path, .context = c, .emit = offer};
    if (c->importing && !c->selection) {
        if (meo_lsp_analysis_has_project(analysis))
            meo_lsp_visit_modules(analysis, offer_module, c);
        meo_lsp_cursor(NULL, &query);
        return;
    }
    for (int attempt = 0; attempt < 2; ++attempt) {
        if (attempt && query.reached) {
            if (!c->generics || c->items->u.array.count) break;
            query.reached = 0;
            c->constructor = query.constructor = 1;
        }
        char *probe = probe_text(c, &query, attempt && !query.constructor);
        if (!probe) return;
        MeoAnalysisSnapshot *snapshot = NULL;
        char error[256] = {0};
        if (meo_lsp_analysis_sync_overrides(analysis, docs) &&
            meo_lsp_analysis_override(analysis, path, probe)) {
            meo_lsp_cursor(analysis, &query);
            if (meo_lsp_analysis_has_project(analysis))
                meo_lsp_analysis_check_project(analysis, path, &snapshot, error, sizeof(error));
            else {
                MeoSource source = {path, probe};
                meo_lsp_analysis_check_raw(analysis, &source, 1, &snapshot, error, sizeof(error));
            }
            meo_lsp_cursor(analysis, NULL);
        } else c->failed = 1;
        meo_lsp_analysis_reset_overrides(analysis);
        meo_analysis_snapshot_destroy(snapshot);
        free(probe);
        if (c->failed) break;
    }
}

MeoJson *meo_lsp_cursor_result(MeoLspAnalysis *analysis, MeoLspDocuments *docs,
                               MeoLspDocument *doc, size_t offset, int signature) {
    Cursor c = {.text = meo_lsp_document_text(doc), .length = meo_lsp_document_length(doc),
                .offset = offset, .signature = signature};
    c.mask = malloc(c.length+1);
    if (!c.mask) return NULL;
    memcpy(c.mask, c.text, c.length+1);
    c.items = meo_json_new_array();
    if (c.items && locate_cursor(&c)) {
        c.range = meo_lsp_range(c.text, c.length, c.start, c.end);
        if (c.range) collect(&c, analysis, docs, meo_lsp_document_path(doc));
        else c.failed = 1;
    }
    free(c.mask);
    meo_json_free(c.range);
    if (!c.items || c.failed) { meo_json_free(c.items); return NULL; }
    if (signature && !c.items->u.array.count) {
        meo_json_free(c.items);
        return meo_json_new_null();
    }
    MeoJson *result = meo_json_new_object();
    if (!put(result, signature ? "signatures" : "items", c.items)) goto error;
    if (signature) {
        size_t best = 0;
        for (size_t i = 1; i < c.items->u.array.count; ++i)
            if (meo_json_member(c.items->u.array.items[i], "parameters")->u.array.count <
                meo_json_member(c.items->u.array.items[best], "parameters")->u.array.count) best = i;
        if (!put(result, "activeSignature", meo_json_new_number_signed(best)) ||
            !put(result, "activeParameter", meo_json_clone(
                meo_json_member(c.items->u.array.items[best], "activeParameter")))) goto error;
    } else if (!put(result, "isIncomplete", meo_json_new_bool(c.truncated))) goto error;
    return result;
error:
    meo_json_free(result);
    return NULL;
}
