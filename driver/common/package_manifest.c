#include "package_manifest.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

int meo_package_kind_is_dependency(const char *kind) {
    return kind && (!strcmp(kind, "library") || !strcmp(kind, "package"));
}

static int known_key(const char *key, int length, const char *const *allowed) {
    for (int i = 0; allowed[i]; i++)
        if (strlen(allowed[i]) == (size_t)length && memcmp(key, allowed[i], (size_t)length) == 0)
            return 1;
    return 0;
}

static int check_keys(toml_datum_t table, const char *path, const char *section,
                      const char *const *allowed) {
    for (int i = 0; i < table.u.tab.size; i++) {
        const char *key = table.u.tab.key[i];
        int length = table.u.tab.len[i];
        if (!known_key(key, length, allowed)) {
            fprintf(stderr, "%s: unknown field in %s: %.*s\n", path, section, length, key);
            return 0;
        }
    }
    return 1;
}

static int string_field(toml_datum_t table, const char *key, const char *path,
                        const char *section, int required, int nonempty, const char **value) {
    toml_datum_t field = toml_get(table, key);
    if (field.type == TOML_UNKNOWN && !required) {
        *value = NULL;
        return 1;
    }
    if (field.type != TOML_STRING || memchr(field.u.str.ptr, 0, (size_t)field.u.str.len) ||
        (nonempty && !field.u.str.len)) {
        fprintf(stderr, "%s: %s.%s must be %sstring\n",
                path, section, key, nonempty ? "a nonempty " : "a ");
        return 0;
    }
    *value = field.u.str.ptr;
    return 1;
}

static int directory_field(toml_datum_t table, const char *key, const char *path, const char **value) {
    if (!string_field(table, key, path, "package", 0, 1, value)) return 0;
    if (*value && (strpbrk(*value, "\\:") || **value == '/')) {
        fprintf(stderr, "%s: package.%s must be a relative forward-slash path\n", path, key);
        return 0;
    }
    return 1;
}

static int valid_git_url(const char *url) {
    const char *authority, *end, *at;
    int ssh;
    for (const unsigned char *p = (const unsigned char *)url; *p; p++)
        if (*p <= 0x20 || *p == 0x7f || *p == '?' || *p == '#' || *p == '\\')
            return 0;
    if (!strncmp(url, "https://", 8)) {
        authority = url + 8;
        ssh = 0;
    } else if (!strncmp(url, "ssh://", 6)) {
        authority = url + 6;
        ssh = 1;
    } else {
        const char *colon = strchr(url, ':');
        const char *at_sign = strchr(url, '@');
        if (!colon || colon == url || !colon[1] || colon[1] == ':' ||
            (colon[1] == '/' && colon[2] == '/') ||
            (colon == url + 1 && isalpha((unsigned char)*url)) ||
            memchr(url, '/', (size_t)(colon - url)) ||
            (at_sign && (at_sign == url || at_sign >= colon || at_sign + 1 == colon)))
            return 0;
        for (const unsigned char *p = (const unsigned char *)url; p < (const unsigned char *)colon; p++)
            if (!(isalnum(*p) || *p == '-' || *p == '.' || *p == '_' || *p == '@'))
                return 0;
        return !at_sign || !memchr(at_sign + 1, '@', (size_t)(colon - at_sign - 1));
    }
    end = strchr(authority, '/');
    if (!end || end == authority || !end[1])
        return 0;
    at = memchr(authority, '@', (size_t)(end - authority));
    if (at) {
        if (!ssh || at == authority || at + 1 == end ||
            memchr(authority, ':', (size_t)(at - authority)) ||
            memchr(at + 1, '@', (size_t)(end - at - 1)))
            return 0;
    }
    return 1;
}

static int valid_git_tag(const char *tag) {
    const char *component = tag;
    if (!*tag || *tag == '-' || *tag == '/' || tag[strlen(tag) - 1] == '.' ||
        tag[strlen(tag) - 1] == '/' || strstr(tag, "..") || strstr(tag, "@{") ||
        !strcmp(tag, "@"))
        return 0;
    for (const unsigned char *p = (const unsigned char *)tag;; p++) {
        if (!*p || *p == '/') {
            size_t length = (size_t)((const char *)p - component);
            if (!length || *component == '.' ||
                (length >= 5 && !memcmp(component + length - 5, ".lock", 5)))
                return 0;
            if (!*p)
                return 1;
            component = (const char *)p + 1;
        } else if (*p <= 0x20 || *p == 0x7f || strchr("~^:?*[\\", *p)) {
            return 0;
        }
    }
}

static int valid_git_revision(const char *rev) {
    size_t n = strlen(rev);
    if (n != 40 && n != 64)
        return 0;
    for (const unsigned char *p = (const unsigned char *)rev; *p; p++)
        if (!isxdigit(*p))
            return 0;
    return 1;
}

int meo_parse_dependency(MeoDependency *result, toml_datum_t table,
                         const char *path, const char *name) {
    static const char *const keys[] = {"path", "git", "tag", "rev", "subdir", NULL};
    memset(result, 0, sizeof(*result));
    if (!check_keys(table, path, name, keys) ||
        !string_field(table, "path", path, name, 0, 1, &result->path) ||
        !string_field(table, "git", path, name, 0, 1, &result->git) ||
        !string_field(table, "tag", path, name, 0, 1, &result->tag) ||
        !string_field(table, "rev", path, name, 0, 1, &result->rev) ||
        !string_field(table, "subdir", path, name, 0, 1, &result->subdir))
        return 0;
    if (result->path && !result->git && !result->tag && !result->rev && !result->subdir)
        return 1;
    if (!result->path && result->git && (!!result->tag != !!result->rev)) {
        if (!valid_git_url(result->git)) {
            fprintf(stderr, "%s: %s.git must be an HTTPS or SSH URL without credentials or a query\n",
                    path, name);
            return 0;
        }
        if ((result->tag && !valid_git_tag(result->tag)) ||
            (result->rev && !valid_git_revision(result->rev))) {
            fprintf(stderr, "%s: %s must specify a valid Git tag or full commit hash\n", path, name);
            return 0;
        }
        if (result->subdir && (result->subdir[0] == '/' || result->subdir[0] == '\\' ||
                               strchr(result->subdir, ':'))) {
            fprintf(stderr, "%s: %s.subdir must be relative to the repository\n", path, name);
            return 0;
        }
        return 1;
    }
    fprintf(stderr, "%s: %s must specify either path or git with exactly one of tag or rev\n",
            path, name);
    return 0;
}

static int native_settings(MeoManifest *m, toml_datum_t native, const char *path) {
    toml_datum_t dirs = m->include_dirs = toml_get(native, "include_dirs");
    if (dirs.type != TOML_UNKNOWN) {
        if (dirs.type != TOML_ARRAY || !dirs.u.arr.size) goto bad_dirs;
        for (int i = 0; i < dirs.u.arr.size; i++) {
            toml_datum_t dir = dirs.u.arr.elem[i];
            if (dir.type != TOML_STRING || !dir.u.str.len ||
                strlen(dir.u.str.ptr) != (size_t)dir.u.str.len ||
                strpbrk(dir.u.str.ptr, "\"\r\n:") || *dir.u.str.ptr == '/' ||
                *dir.u.str.ptr == '\\') goto bad_dirs;
        }
    }
    toml_datum_t defs = m->defines = toml_get(native, "defines");
    if (defs.type != TOML_UNKNOWN) {
        if (defs.type != TOML_TABLE || !defs.u.tab.size) goto bad_defs;
        for (int i = 0; i < defs.u.tab.size; ++i) {
            const char *key = defs.u.tab.key[i];
            toml_datum_t value = defs.u.tab.value[i];
            if (*key < 'A' || *key > 'Z' || !strncmp(key, "MEO_", 4) ||
                strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_") != (size_t)defs.u.tab.len[i] ||
                value.type != TOML_INT64 || value.u.int64 < INT32_MIN || value.u.int64 > INT32_MAX)
                goto bad_defs;
        }
    }
    toml_datum_t platform = toml_get(native, "platform");
    if (platform.type != TOML_UNKNOWN) {
        if (platform.type != TOML_TABLE || platform.u.tab.size != 1) goto bad_platform;
        toml_datum_t mac = toml_get(platform, "macos");
        if (mac.type != TOML_TABLE || mac.u.tab.size != 1) goto bad_platform;
        toml_datum_t frameworks = toml_get(mac, "frameworks");
        if (frameworks.type != TOML_ARRAY || !frameworks.u.arr.size) goto bad_platform;
        for (int i = 0; i < frameworks.u.arr.size; ++i) {
            toml_datum_t name = frameworks.u.arr.elem[i];
            if (name.type != TOML_STRING || !name.u.str.len) goto bad_platform;
            const char *key = name.u.str.ptr;
            const char *letters = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
            if (!*key || !strchr(letters, *key) ||
                strspn(key, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_") !=
                    (size_t)name.u.str.len) goto bad_platform;
            for (int j = 0; j < i; ++j)
                if (!strcmp(key, frameworks.u.arr.elem[j].u.str.ptr)) goto bad_platform;
        }
        m->frameworks = frameworks;
    }
    return 1;
bad_dirs:
    fprintf(stderr, "%s: native.include_dirs requires package-relative directories\n", path);
    return 0;
bad_defs:
    fprintf(stderr, "%s: native.defines requires uppercase non-MEO_ identifiers and signed 32-bit integers\n", path);
    return 0;
bad_platform:
    fprintf(stderr, "%s: native.platform.macos.frameworks requires distinct SDK framework names\n", path);
    return 0;
}

int meo_parse_manifest(MeoManifest *manifest, const char *path, const char *text, int length) {
    static const char *const root_keys[] = {"package", "dependencies", "native", "verified", NULL};
    static const char *const package_keys[] = {"name", "kind", "version", "entry", "stdlib_revision", "source_directory", "debug_directory", "native_directory", "artifact", NULL};
    static const char *const native_keys[] = {"headers", "libraries", "sources", "units", "source", "linked_symbols", "readiness", "select", "include_dirs", "defines", "platform", NULL};
    memset(manifest, 0, sizeof(*manifest));
    manifest->document = toml_parse(text, length);
    if (!manifest->document.ok) {
        fprintf(stderr, "%s: invalid TOML: %s\n", path, manifest->document.errmsg);
        return 0;
    }
    toml_datum_t root = manifest->document.toptab;
    if (!check_keys(root, path, "manifest", root_keys))
        goto invalid;
    toml_datum_t package = toml_get(root, "package");
    if (package.type != TOML_TABLE) {
        fprintf(stderr, "%s: package must be a table\n", path);
        goto invalid;
    }
    if (!check_keys(package, path, "package", package_keys) ||
        !string_field(package, "name", path, "package", 1, 1, &manifest->name) ||
        !string_field(package, "kind", path, "package", 1, 1, &manifest->kind) ||
        !string_field(package, "version", path, "package", 0, 0, &manifest->version) ||
        !string_field(package, "entry", path, "package", 0, 1, &manifest->entry) ||
        !directory_field(package, "source_directory", path, &manifest->source_directory) ||
        !directory_field(package, "debug_directory", path, &manifest->debug_directory) ||
        !directory_field(package, "native_directory", path, &manifest->native_directory))
        goto invalid;
    if (strcmp(manifest->kind, "application") && !meo_package_kind_is_dependency(manifest->kind)) {
        fprintf(stderr, "%s: package.kind must be application, library or package\n", path);
        goto invalid;
    }
    const char *artifact = NULL;
    if (!string_field(package, "artifact", path, "package", 0, 1, &artifact))
        goto invalid;
    if (artifact && strcmp(artifact, "native") && strcmp(artifact, "c-source")) {
        fprintf(stderr, "%s: package.artifact must be native or c-source\n", path);
        goto invalid;
    }
    if (artifact && !strcmp(manifest->kind, "package")) {
        fprintf(stderr, "%s: source packages cannot select a standalone artifact\n", path);
        goto invalid;
    }
    manifest->source_artifact = artifact && !strcmp(artifact, "c-source");
    if (manifest->source_artifact && strcmp(manifest->kind, "library")) {
        fprintf(stderr, "%s: c-source artifacts require a library package\n", path);
        goto invalid;
    }
    toml_datum_t revision = toml_get(package, "stdlib_revision");
    if (revision.type != TOML_UNKNOWN) {
        if (strcmp(manifest->kind, "library") || revision.type != TOML_INT64 || revision.u.int64 <= 0) {
            fprintf(stderr, "%s: package.stdlib_revision requires a positive integer in a library manifest\n", path);
            goto invalid;
        }
        manifest->stdlib_revision = revision.u.int64;
    }
    if (manifest->entry && meo_package_kind_is_dependency(manifest->kind)) {
        fprintf(stderr, "%s: package.entry is not allowed for libraries or source packages\n", path);
        goto invalid;
    }
    manifest->dependencies = toml_get(root, "dependencies");
    if (manifest->dependencies.type != TOML_UNKNOWN &&
        manifest->dependencies.type != TOML_TABLE) {
        fprintf(stderr, "%s: dependencies must be a table\n", path);
        goto invalid;
    }
    if (manifest->dependencies.type == TOML_TABLE) {
        toml_datum_t deps = manifest->dependencies;
        for (int i = 0; i < deps.u.tab.size; i++) {
            const char *name = deps.u.tab.key[i];
            int name_length = deps.u.tab.len[i];
            toml_datum_t dependency = deps.u.tab.value[i];
            MeoDependency parsed;
            if (!name_length || memchr(name, 0, (size_t)name_length) ||
                dependency.type != TOML_TABLE) {
                fprintf(stderr, "%s: dependency %.*s must be a table\n", path, name_length, name);
                goto invalid;
            }
            if (!meo_parse_dependency(&parsed, dependency, path, name))
                goto invalid;
        }
    }
    toml_datum_t verified = toml_get(root, "verified");
    if (verified.type != TOML_UNKNOWN) {
        static const char *const verified_keys[] = {"format", "inputs", NULL};
        toml_datum_t format = toml_get(verified, "format");
        manifest->verified_inputs = toml_get(verified, "inputs");
        if (verified.type != TOML_TABLE || !check_keys(verified, path, "verified", verified_keys) ||
            format.type != TOML_INT64 || format.u.int64 != 1 || manifest->verified_inputs.type != TOML_TABLE ||
            manifest->verified_inputs.u.tab.size > 4096) {
            fprintf(stderr, "%s: verified requires format=1 and an inputs table of at most 4096 SHA-256 entries\n", path);
            goto invalid;
        }
        for (int i = 0; i < manifest->verified_inputs.u.tab.size; ++i) {
            const char *key = manifest->verified_inputs.u.tab.key[i];
            toml_datum_t digest = manifest->verified_inputs.u.tab.value[i];
            if (!*key || strlen(key) != (size_t)manifest->verified_inputs.u.tab.len[i] ||
                *key == '/' || strpbrk(key, "\\:") || digest.type != TOML_STRING ||
                digest.u.str.len != 64 || strspn(digest.u.str.ptr, "0123456789abcdef") != 64) {
                fprintf(stderr, "%s: verified.inputs requires relative paths and lowercase SHA-256 values\n", path);
                goto invalid;
            }
        }
    }
    toml_datum_t native = toml_get(root, "native");
    if (native.type != TOML_UNKNOWN && native.type != TOML_TABLE) {
        fprintf(stderr, "%s: native must be a table\n", path);
        goto invalid;
    }
    if (native.type == TOML_TABLE) {
        if (!check_keys(native, path, "native", native_keys) || !native_settings(manifest, native, path))
            goto invalid;
        if (!string_field(native, "readiness", path, "native", 0, 1, &manifest->readiness))
            goto invalid;
        manifest->native_sources = toml_get(native, "sources");
        manifest->native_headers = toml_get(native, "headers");
        manifest->native_libraries = toml_get(native, "libraries");
        manifest->native_units = toml_get(native, "units");
        toml_datum_t arrays[] = {manifest->native_headers, manifest->native_libraries,
                                 manifest->native_sources, manifest->native_units};
        for (size_t i = 0; i < sizeof arrays / sizeof *arrays; i++) {
            if (arrays[i].type == TOML_UNKNOWN)
                continue;
            if (arrays[i].type != TOML_ARRAY) {
                fprintf(stderr, "%s: native.%s must be an array of nonempty paths\n", path, native_keys[i]);
                goto invalid;
            }
            for (int j = 0; j < arrays[i].u.arr.size; j++) {
                toml_datum_t item = arrays[i].u.arr.elem[j];
                if (item.type != TOML_STRING || !item.u.str.len ||
                    memchr(item.u.str.ptr, 0, (size_t)item.u.str.len)) {
                    fprintf(stderr, "%s: native.%s must be an array of nonempty paths\n",
                            path, native_keys[i]);
                    goto invalid;
                }
            }
        }
        const char *single = NULL;
        if (!string_field(native, "source", path, "native", 0, 1, &single))
            goto invalid;
        if (manifest->native_sources.type == TOML_ARRAY) {
            if (single || !manifest->native_sources.u.arr.size) {
                fprintf(stderr, "%s: native.sources must be nonempty and cannot accompany native.source\n", path);
                goto invalid;
            }
        } else if (single) {
            manifest->native_sources = toml_get(native, "source");
        }
        toml_datum_t select = toml_get(native, "select");
        if (select.type != TOML_UNKNOWN) {
            if (select.type != TOML_TABLE || (!select.u.tab.size && manifest->native_sources.type == TOML_UNKNOWN)) {
                fprintf(stderr, "%s: native.select requires a table with rules or an inline source\n", path);
                goto invalid;
            }
            for (int i = 0; i < select.u.tab.size; ++i) {
                const char *key = select.u.tab.key[i];
                toml_datum_t names = select.u.tab.value[i];
                int found = single && !strcmp(key, single);
                for (size_t k = 0; k < sizeof arrays / sizeof *arrays; ++k) {
                    if (arrays[k].type != TOML_ARRAY) continue;
                    for (int j = 0; j < arrays[k].u.arr.size; ++j)
                        if (!strcmp(key, arrays[k].u.arr.elem[j].u.str.ptr)) found = 1;
                }
                if (!found || strlen(key) != (size_t)select.u.tab.len[i] ||
                    names.type != TOML_ARRAY || !names.u.arr.size) {
                    fprintf(stderr, "%s: native.select expects a listed input and nonempty symbol array\n", path);
                    goto invalid;
                }
                for (int j = 0; j < names.u.arr.size; ++j) {
                    toml_datum_t name = names.u.arr.elem[j];
                    if (name.type != TOML_STRING || !name.u.str.len ||
                        isdigit((unsigned char)name.u.str.ptr[0]) ||
                        strspn(name.u.str.ptr, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ_0123456789") !=
                            (size_t)name.u.str.len) {
                        fprintf(stderr, "%s: native.select expects native identifiers\n", path);
                        goto invalid;
                    }
                    for (int k = 0; k < j; ++k)
                        if (!strcmp(name.u.str.ptr, names.u.arr.elem[k].u.str.ptr)) {
                            fprintf(stderr, "%s: duplicate native.select symbol '%s' for '%s'\n",
                                    path, name.u.str.ptr, key);
                            goto invalid;
                        }
                }
            }
            manifest->native_select = select;
        }
        int inline_c = manifest->native_sources.type != TOML_UNKNOWN;
        if (manifest->native_units.type == TOML_ARRAY &&
            (!inline_c || !manifest->native_units.u.arr.size)) {
            fprintf(stderr, "%s: native.units requires a nonempty list and native.source or native.sources declarations\n", path);
            goto invalid;
        }
        if (manifest->readiness && !inline_c) {
            fprintf(stderr, "%s: native.readiness requires native.source or native.sources\n", path);
            goto invalid;
        }
        toml_datum_t symbols = toml_get(native, "linked_symbols");
        int headers = manifest->native_headers.type == TOML_ARRAY && manifest->native_headers.u.arr.size;
        if (symbols.type != TOML_UNKNOWN) {
            if (!inline_c || !headers || symbols.type != TOML_ARRAY || !symbols.u.arr.size) {
                fprintf(stderr, "%s: native.linked_symbols requires a nonempty array, native.source and native.headers\n", path);
                goto invalid;
            }
            for (int i = 0; i < symbols.u.arr.size; ++i) {
                toml_datum_t item = symbols.u.arr.elem[i];
                if (item.type != TOML_STRING || !item.u.str.len ||
                    memchr(item.u.str.ptr, 0, (size_t)item.u.str.len)) {
                    fprintf(stderr, "%s: native.linked_symbols expects nonempty function names\n", path);
                    goto invalid;
                }
            }
            manifest->native_linked_symbols = symbols;
        } else if (inline_c && headers && manifest->native_libraries.type == TOML_ARRAY &&
                   manifest->native_libraries.u.arr.size) {
            fprintf(stderr, "%s: native.source with native.headers requires native.linked_symbols\n", path);
            goto invalid;
        }
    }
    return 1;
invalid:
    meo_free_manifest(manifest);
    return 0;
}

void meo_free_manifest(MeoManifest *manifest) {
    toml_free(manifest->document);
    memset(manifest, 0, sizeof(*manifest));
}

char *meo_manifest_debug_directory(const MeoManifest *manifest, const char *path, const char *fallback) {
    const char *relative = manifest->debug_directory;
    size_t prefix = 0, length;
    if (relative) {
        const char *slash = strrchr(path, '/'), *backslash = strrchr(path, '\\');
        if (backslash && (!slash || backslash > slash)) slash = backslash;
        if (!slash) return NULL;
        prefix = (size_t)(slash + 1 - path);
        length = strlen(relative);
    } else {
        relative = fallback;
        length = strlen(relative);
    }
    if (prefix > SIZE_MAX - length - 1) return NULL;
    char *result = malloc(prefix + length + 1);
    if (result) {
        if (prefix) memcpy(result, path, prefix);
        memcpy(result + prefix, relative, length + 1);
    }
    return result;
}
