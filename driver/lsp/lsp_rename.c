#include "lsp_rename.h"
#include "../../compiler/src/types/name_visibility.h"
#include "lsp_cursor.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    const SearchRow **sites;
    size_t count, before, after;
    const char *name;
} RenamePlan;

static int editable_symbol(const SearchRow *target, int label) {
    if (!target || !strcmp(target->kind, "external")) return 0;
    if (!label && !strcmp(target->name, "main") && strcmp(target->kind, "module_alias")) return 0;
    return meo_valid_module_name(target->name);
}

static size_t prefix_size(const char *name) {
    return meo_private_name(name);
}

static const SearchRow *selected(const WorkspaceIndex *index, const char *path, size_t offset) {
    const SearchRow *end = NULL;
    for (size_t i = 0; i < index->count; ++i) {
        const SearchRow *row = &index->rows[i];
        if (!meo_lsp_path_equal(row->path, path)) continue;
        if (row->begin <= offset && offset < row->end) return row;
        if (row->end == offset) end = row;
    }
    return end;
}

static const char *collect_sites(const WorkspaceIndex *index, const SearchRow *target,
                                 RenamePlan *plan) {
    int declared = 0;
    for (size_t i = 0; i < index->count; ++i) {
        const SearchRow *row = &index->rows[i];
        if (!meo_lsp_same_target(row, target)) continue;
        if ((!strcmp(target->kind, "module_alias") || !strcmp(target->kind, "loop_label")) &&
            !meo_lsp_path_equal(row->path, target->target))
            return "A file-local name cannot resolve outside its declaring file.";
        if (row->end - row->begin != plan->before)
            return "A generated or synthetic reference cannot be edited.";
        if (i && !strcmp(index->rows[i-1].path, row->path) && index->rows[i-1].end > row->begin)
            return "This name has overlapping or ambiguous references.";
        if (i+1 < index->count && !strcmp(index->rows[i+1].path, row->path) &&
            index->rows[i+1].begin < row->end)
            return "This name has overlapping or ambiguous references.";
        declared += row->declaration;
        plan->sites[plan->count++] = row;
    }
    if (declared != 1) return "Rename requires one editable declaration in this project.";
    return NULL;
}

/* Remap both ends of every occurrence and its declaration. Even a successful
   recompile is unsafe if an unrelated reference silently changes its target. */
static size_t preceding(const RenamePlan *plan, const char *path, size_t offset) {
    size_t lo = 0, hi = plan->count;
    while (lo < hi) {
        size_t mid = lo + (hi-lo)/2;
        const SearchRow *site = plan->sites[mid];
        int order = strcmp(site->path, path);
        if (order < 0 || (!order && site->end <= offset)) lo = mid+1;
        else hi = mid;
    }
    return lo;
}

static size_t mapped(const RenamePlan *plan, const char *path, size_t offset) {
    size_t prior = preceding(plan, path, offset) - preceding(plan, path, 0);
    return offset - plan->before * prior + plan->after * prior;
}

static int preserved(const RenamePlan *plan, const WorkspaceIndex *before,
                     const WorkspaceIndex *after) {
    if (after->partial || after->full || before->count != after->count) return 0;
    for (size_t i = 0; i < before->count; ++i) {
        const SearchRow *a = &before->rows[i], *b = &after->rows[i];
        const char *expected = meo_lsp_same_target(a, plan->sites[0]) ? plan->name : a->name;
        if (strcmp(a->path, b->path) || strcmp(a->target, b->target) ||
            strcmp(a->kind, b->kind) || strcmp(expected, b->name) ||
            a->declaration != b->declaration ||
            mapped(plan, a->path, a->begin) != b->begin ||
            mapped(plan, a->path, a->end) != b->end ||
            mapped(plan, a->target, a->target_begin) != b->target_begin ||
            mapped(plan, a->target, a->target_end) != b->target_end) return 0;
    }
    return 1;
}

static int attach(MeoJson *object, const char *key, MeoJson *value) {
    if (value && meo_json_set(object, key, value)) return 1;
    meo_json_free(value);
    return 0;
}

static MeoJson *document_edits(MeoJson *changes, MeoLspDocument *open, const char *path) {
    MeoJson *entry = meo_json_new_object();
    if (!meo_json_append(changes, entry)) {
        meo_json_free(entry);
        return NULL;
    }
    MeoJson *doc = meo_json_new_object();
    if (!attach(entry, "textDocument", doc)) return NULL;
    char *uri = open ? NULL : meo_lsp_uri_from_path(path);
    int ok = (open || uri) && attach(doc, "uri", meo_json_new_string(
        open ? meo_lsp_document_uri(open) : uri));
    free(uri);
    if (!ok || !attach(doc, "version", open ?
        meo_json_new_number_signed(meo_lsp_document_version(open)) : meo_json_new_null())) return NULL;
    MeoJson *edits = meo_json_new_array();
    return attach(entry, "edits", edits) ? edits : NULL;
}

static int stage_file(MeoLspAnalysis *trial, MeoLspDocuments *docs, const RenamePlan *plan,
                      size_t first, size_t limit, MeoJson *changes) {
    const char *path = plan->sites[first]->path;
    size_t length = 0, pos = 0, written = 0;
    char *text = meo_lsp_read_text(docs, path, &length);
    if (!text) return 0;
    if (plan->sites[limit-1]->end > length) { free(text); return 0; }
    size_t size = mapped(plan, path, length);
    char *updated = malloc(size+1);
    MeoJson *edits = changes ? document_edits(changes,
        meo_lsp_documents_find_path(docs, path), path) : NULL;
    int ok = 0;
    if (!updated || (changes && !edits)) goto done;
    for (size_t i = first; i < limit; ++i) {
        const SearchRow *site = plan->sites[i];
        if (site->begin < pos || site->end > length ||
            memcmp(text+site->begin, site->name, plan->before)) goto done;
        if (edits) {
            MeoJson *edit = meo_json_new_object();
            if (!meo_json_append(edits, edit)) { meo_json_free(edit); goto done; }
            if (!attach(edit, "range", meo_lsp_range(text, length, site->begin, site->end)) ||
                !attach(edit, "newText", meo_json_new_string(plan->name))) goto done;
        }
        memcpy(updated+written, text+pos, site->begin-pos);
        written += site->begin-pos;
        memcpy(updated+written, plan->name, plan->after);
        written += plan->after;
        pos = site->end;
    }
    memcpy(updated+written, text+pos, length-pos+1);
    ok = meo_lsp_analysis_override(trial, path, updated);
done:
    free(updated);
    free(text);
    return ok;
}

MeoJson *meo_lsp_rename(WorkspaceIndex *index, MeoLspAnalysis *trial,
                        MeoLspDocuments *docs, MeoLspDocument *doc,
                        size_t offset, const char *replacement,
                        ValidateRename validate, void *context, const char **error) {
    const SearchRow *target = selected(index, meo_lsp_document_path(doc), offset);
    *error = "No unambiguous editable symbol at this position.";
    int label = target && !strcmp(target->kind, "loop_label");
    if (!editable_symbol(target, label)) return NULL;

    /* A dry run also catches references with no editable source token. */
    size_t prefix = label ? 0 : prefix_size(target->name);
    char probe[64];
    snprintf(probe, sizeof(probe), "%.*smeoRenameProbe%zu", (int)prefix, target->name,
             target->target_begin);
    const char *name = replacement ? replacement : probe;
    *error = "The replacement must be a valid, nonreserved Meo identifier.";
    if (!meo_valid_module_name(name) || !strcmp(name, "_")) return NULL;
    *error = "Rename must preserve visibility.";
    if (!label && (prefix_size(name) != prefix || memcmp(name, target->name, prefix))) return NULL;

    RenamePlan plan = {.name = name, .before = strlen(target->name), .after = strlen(name)};
    *error = "Cannot allocate the rename plan.";
    plan.sites = calloc(index->count, sizeof(*plan.sites));
    if (!plan.sites) return NULL;
    MeoJson *result = NULL;
    WorkspaceIndex *checked = NULL;
    const char *reason = collect_sites(index, target, &plan);
    if (reason) { *error = reason; goto done; }
    *error = "The proposed edits exceed the workspace byte budget.";
    if (plan.after > INDEX_BYTES / plan.count) goto done;
    *error = "Cannot allocate workspace edits.";
    result = meo_json_new_object();
    if (!result) goto done;
    MeoJson *changes = NULL;
    if (replacement) {
        changes = meo_json_new_array();
        if (!attach(result, "documentChanges", changes)) goto done;
    } else if (!attach(result, "placeholder", meo_json_new_string(target->name)) ||
               !attach(result, "range", meo_lsp_range(meo_lsp_document_text(doc),
                   meo_lsp_document_length(doc), target->begin, target->end))) goto done;
    *error = "A rename location is stale, inaccessible or synthetic.";
    for (size_t i = 0; i < plan.count;) {
        size_t end = i+1;
        while (end < plan.count && !strcmp(plan.sites[i]->path, plan.sites[end]->path)) ++end;
        if (!stage_file(trial, docs, &plan, i, end, changes)) goto done;
        i = end;
    }
    *error = "Cannot allocate the verification index.";
#ifdef MEO_LSP_TEST
    if (!getenv("MEO_LSP_FAIL_RENAME"))
#endif
        checked = calloc(1, sizeof(*checked));
    if (!checked) goto done;
    *error = "Rename would cause a collision, change a binding or leave unresolved references.";
    if (!validate(context, trial, checked) || !preserved(&plan, index, checked)) goto done;
    *error = NULL;
done:
    free(checked);
    free(plan.sites);
    if (*error) { meo_json_free(result); return NULL; }
    return result;
}
