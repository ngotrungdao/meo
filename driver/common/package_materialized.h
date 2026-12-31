static int package_pending_transaction(const PackagePath *root) {
    PackagePath *path = root ? package_join_utf8(root, ".meo/package-transaction.toml") : NULL;
    PackagePath *file = path ? package_canonical(path, 0) : NULL;
    PackagePath *directory = path && !file ? package_canonical(path, 1) : NULL;
    int pending = file || directory;
    free(file);free(directory);free(path);return pending;
}
/* Read-only materialized inputs. Acquisition and source selection live in the
   Meo-written shared package tool; no networking or Git subprocesses here. */
static const char *materialized_string(toml_datum_t table, const char *key) {
    toml_datum_t value = toml_get(table, key);
    return value.type == TOML_STRING && strlen(value.u.str.ptr) == (size_t)value.u.str.len ? value.u.str.ptr : NULL;
}
static int materialized_hex(const char *text, size_t size) {
    return text && strlen(text) == size && strspn(text, "0123456789abcdef") == size;
}
static int materialized_relative(const char *text) {
    if (!text || !*text || *text == '/' || strpbrk(text, "\\:")) return 0;
    for (const char *part = text; *part;) {
        size_t n = strcspn(part, "/");
        if (!n || (n == 1 && *part == '.') || (n == 2 && !memcmp(part, "..", 2))) return 0;
        part += n; if (*part) ++part;
    }
    return text[strlen(text)-1] != '/';
}
static int materialized_verify(Graph *g, void *context,
        const char *(*overlay)(void *, const char *), char *error, size_t capacity) {
    if (!g->package_transaction_update && package_pending_transaction(g->source_base)) {
        if (error && capacity) snprintf(error, capacity, "%s: package transaction pending; run meo package get to recover", g->source_lock_path);
        return 0;
    }
    if (g->source_lock.ok) {
        PackagePath *path = package_path_from_utf8(g->source_lock_path);
        uint64_t lock_budget = 16777216;char digest[65];
        int ok = path && package_digest_file(path, digest, &lock_budget) && !strcmp(digest, g->source_lock_disk_digest);
        free(path);
        if (!ok) {
            if (error && capacity) snprintf(error, capacity, "%s: source lock changed; reload the project", g->source_lock_path);return 0;
        }
    }
    uint64_t budget = 536870912;
    for (MaterializedSource *source = g->materialized; source; source = source->next) {
        Package view = {0};
        view.native_root = source->root;
        view.manifest_path = g->source_lock_path;
        view.manifest.verified_inputs = source->files;
        if (!verify_package_inputs(&view, context, overlay, &budget, error, capacity)) return 0;
    }
    return 1;
}
static int materialized_text(Graph *g, const PackagePath *path, const char *text) {
    if (!g || !text) return 0;
    for (MaterializedSource *source = g->materialized; source; source = source->next) {
        if (!package_inside(source->root, path)) continue;
        char *base = package_path_to_utf8(source->root), *file = package_path_to_utf8(path);
        int ok = base && file && strlen(file) > strlen(base);
        char digest[65];
        if (ok) {
            char *relative = file + strlen(base) + 1;
            for (char *c = relative; *c; ++c) if (*c == '\\') *c = '/';
            const char *expected = materialized_string(source->files, relative);
            ok = expected && package_digest_bytes(text, strlen(text), digest) && !strcmp(expected, digest);
        }
        free(base);free(file);
        if (!ok) {
            snprintf(g->input_error, sizeof g->input_error, "%s: source is not in the locked snapshot or has changed", g->source_lock_path);
            fprintf(stderr, "%s\n", g->input_error);
        }
        return ok;
    }
    return 1;
}
static int materialized_confinement(Graph *g, const PackagePath *owner, const PackagePath *target, const char *manifest) {
    for (MaterializedSource *source = g->materialized; source; source = source->next) {
        if (!package_inside(source->root, owner)) continue;
        PackagePath *canonical = target ? package_canonical(target, 1) : NULL;
        int ok = canonical && package_inside(source->root, canonical);
        free(canonical);
        if (!ok) {
            snprintf(g->input_error, sizeof g->input_error, "%s: locked source path escapes or cannot be read inside its repository snapshot", manifest);
            fprintf(stderr, "%s\n", g->input_error);
        }
        return ok;
    }
    return 1;
}
static int materialized_open(Graph *g) {
    if (g->source_lock.ok) return 1;
    PackagePath *path = g->project_root ? package_join_utf8(g->project_root, "meo.sources.lock") : NULL;
    int length = 0;
    char *text = path ? package_read_file(path, &length) : NULL;
    g->source_lock_path = path ? package_path_to_utf8(path) : NULL;
    free(path);
    if (!text || length > 16777216) {free(text);return 0;}
    g->source_lock = toml_parse(text, length);
    const char *body = strstr(text, "[[sources]]");
    int hashed = body && package_digest_bytes(body, strlen(body), g->source_lock_digest) && package_digest_bytes(text, (size_t)length, g->source_lock_disk_digest);
    free(text);
    if (!g->source_lock.ok || !hashed) return 0;
    toml_datum_t root = g->source_lock.toptab;
    toml_datum_t version = toml_get(root, "format"), records = toml_get(root, "sources");
    const char *base = materialized_string(root, "base");
    if (root.type != TOML_TABLE || root.u.tab.size != 3 || version.type != TOML_INT64 || version.u.int64 != 1 ||
        !base || records.type != TOML_ARRAY || records.u.arr.size > 64) return 0;
    PackagePath *relative = package_path_from_utf8(base);
    PackagePath *joined = relative && package_relative_path(relative) ? package_join(g->project_root, relative) : NULL;
    g->source_base = joined ? package_canonical(joined, 1) : NULL;
    free(relative);free(joined);
    if (!g->source_base) return 0;
    unsigned count = 0;
    for (int i = 0; i < records.u.arr.size; ++i) {
        toml_datum_t record = records.u.arr.elem[i], files = toml_get(record, "files");
        const char *id = materialized_string(record, "snapshot"), *commit = materialized_string(record, "commit");
        if (record.type != TOML_TABLE || record.u.tab.size != 8 || !materialized_hex(id, 64) ||
            (!materialized_hex(commit, 40) && !materialized_hex(commit, 64)) ||
            !materialized_string(record, "name") || !materialized_string(record, "git") ||
            !materialized_string(record, "tag") || !materialized_string(record, "rev") ||
            !materialized_string(record, "subdir") || files.type != TOML_TABLE ||
            files.u.tab.size > 4096 - count) return 0;
        count += files.u.tab.size;
        for (int j = 0; j < files.u.tab.size; ++j)
            if (!materialized_relative(files.u.tab.key[j]) || !materialized_hex(materialized_string(files, files.u.tab.key[j]), 64)) return 0;
        char leaf[sizeof(".meo/packages/") + 64];
        snprintf(leaf, sizeof leaf, ".meo/packages/%s", id);
        joined = package_join_utf8(g->source_base, leaf);
        PackagePath *snapshot = joined ? package_canonical(joined, 1) : NULL;
        free(joined);
        if (!snapshot || !package_inside(g->source_base, snapshot)) {free(snapshot);return 0;}
        MaterializedSource *source = calloc(1, sizeof(*source));
        if (!source) {free(snapshot);return 0;}
        source->root = snapshot; source->files = files;
        source->next = g->materialized; g->materialized = source;
    }
    return materialized_verify(g, NULL, NULL, g->input_error, sizeof g->input_error);
}
static PackagePath *materialized_dependency(Graph *g, const MeoDependency *spec, const char *name, const char *manifest) {
    if (!materialized_open(g)) {
        if (g->input_error[0]) fprintf(stderr, "%s\n", g->input_error);
        else fprintf(stderr, "%s: missing, invalid or changed materialized source lock; run meo package get\n", manifest);
        return NULL;
    }
    toml_datum_t records = toml_get(g->source_lock.toptab, "sources");
    for (int i = 0; i < records.u.arr.size; ++i) {
        toml_datum_t record = records.u.arr.elem[i];
        if (strcmp(materialized_string(record, "name"), name) ||
            strcmp(materialized_string(record, "git"), spec->git) ||
            strcmp(materialized_string(record, "tag"), spec->tag ? spec->tag : "") ||
            strcmp(materialized_string(record, "rev"), spec->rev ? spec->rev : "") ||
            strcmp(materialized_string(record, "subdir"), spec->subdir ? spec->subdir : "")) continue;
        const char *subdir = spec->subdir;
        if (subdir && !materialized_relative(subdir)) break;
        char leaf[sizeof(".meo/packages/") + 64];
        snprintf(leaf, sizeof leaf, ".meo/packages/%s", materialized_string(record, "snapshot"));
        PackagePath *raw_snapshot = package_join_utf8(g->source_base, leaf);
        PackagePath *snapshot = raw_snapshot ? package_canonical(raw_snapshot, 1) : NULL;
        free(raw_snapshot);
        PackagePath *selected = snapshot ? package_join_utf8(snapshot, subdir ? subdir : ".") : NULL;
        PackagePath *path = selected ? package_canonical(selected, 1) : NULL;
        free(selected);
        if (!path || !snapshot || !package_inside(snapshot, path)) {
            fprintf(stderr, "%s: materialized package path is inaccessible or escapes its snapshot\n", manifest);
            free(path);path = NULL;
        }
        free(snapshot);
        return path;
    }
    fprintf(stderr, "%s: dependency %s is not selected in meo.sources.lock; run meo package get\n", manifest, name);
    return NULL;
}
