#define _XOPEN_SOURCE 700
#include "../../common/package_build_internal.h"
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>

static int has_meo(const char *name) {
    size_t length = strlen(name);
    return length > 4 && !strcmp(name + length - 4, ".meo");
}

static int entry_type(DIR *dir, const char *name, int directory) {
    struct stat info;
    if (fstatat(dirfd(dir), name, &info, 0))
        return errno == ENOENT || errno == ELOOP ? 0 : -1;
    return directory ? S_ISDIR(info.st_mode) : S_ISREG(info.st_mode);
}

int package_list_sources(ModuleDir *module, const PackagePath *path) {
    DIR *dir = opendir(path);
    if (!dir) return 0;
    int ok = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            ok = !errno;
            break;
        }
        if (!has_meo(entry->d_name)) continue;
        int present = entry_type(dir, entry->d_name, 0);
        if (present < 0 || (present && !package_add_source(module, path, entry->d_name)))
            break;
    }
    return !closedir(dir) && ok;
}

int package_discover_modules(Package *package) {
    DIR *dir = opendir(package->src);
    int ok = 0;
    if (!dir)
        goto done;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            ok = !errno;
            break;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, ".."))
            continue;
        int is_directory = entry_type(dir, entry->d_name, 1);
        if (is_directory < 0)
            break;
        if (!is_directory)
            continue;
        PackagePath *name = package_path_from_utf8(entry->d_name);
        int discovered = name && package_discover_directory(package, name);
        free(name);
        if (!discovered) break;
    }
    if (closedir(dir))
        ok = 0;
done:
    if (!ok)
        fprintf(stderr, "%s: cannot discover modules\n", package->manifest_path);
    return ok;
}

int package_entry_sources(Graph *graph, Package *package, const MeoSource **files, size_t *count) {
    if (meo_package_kind_is_dependency(package->manifest.kind))
        return package_load_module(graph, package, package->manifest.name, files, count);
    const char *entry = package->manifest.entry;
    char *default_entry = NULL, *copy = NULL, **parts = NULL;
    int ok = 0;
    if (!entry) {
        size_t length = strlen(package->manifest.name);
        if (length > SIZE_MAX - sizeof("src//main.meo") ||
            !(default_entry = malloc(length + sizeof("src//main.meo"))))
            goto done;
        sprintf(default_entry, "src/%s/main.meo", package->manifest.name);
        entry = default_entry;
    }
    PackagePath *entry_path = package_path_from_utf8(entry);
    if (!entry_path || !package_relative_path(entry_path)) {
        free(entry_path);
        goto done;
    }
    free(entry_path);
    size_t length = strlen(entry);
    if (length > SIZE_MAX / sizeof(*parts) - 1 ||
        !(copy = strdup(entry)) || !(parts = malloc((length + 1) * sizeof(*parts))))
        goto done;
    size_t used = 0;
    char *state = NULL;
    for (char *part = strtok_r(copy, "/", &state); part; part = strtok_r(NULL, "/", &state)) {
        if (!strcmp(part, "."))
            continue;
        if (!strcmp(part, "..")) {
            if (!used)
                goto done;
            --used;
        } else
            parts[used++] = part;
    }
    if (used != 3 || strcmp(parts[0], "src") || !meo_valid_module_name(parts[1]) || !has_meo(parts[2]))
        goto done;
    if (!package_load_module(graph, package, parts[1], files, count))
        goto done;
    for (size_t i = 0; i < *count; ++i) {
        const char *leaf = strrchr((*files)[i].path, '/');
        if (leaf && !strcmp(leaf + 1, parts[2])) {
            ok = 1;
            break;
        }
    }
done:
    if (!ok)
        fprintf(stderr, "%s: entry must be a relative file inside src/<module>\n", package->manifest_path);
    free(parts);
    free(copy);
    free(default_entry);
    return ok;
}
