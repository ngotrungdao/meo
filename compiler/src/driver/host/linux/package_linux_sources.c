#define _XOPEN_SOURCE 700
#include "../../common/package_build_internal.h"
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <fcntl.h>

static int has_vo4(const char *name) {
    size_t length = strlen(name);
    return length > 4 && !strcmp(name + length - 4, ".vo4");
}

static int entry_type(DIR *dir, const char *name, int directory) {
    struct stat info;
    if (fstatat(dirfd(dir), name, &info, 0))
        return errno == ENOENT || errno == ELOOP ? 0 : -1;
    return directory ? S_ISDIR(info.st_mode) : S_ISREG(info.st_mode);
}

static int has_sources(const PackagePath *path) {
    DIR *dir = opendir(path);
    int result = -1;
    if (!dir)
        return -1;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (!errno)
                result = 0;
            break;
        }
        if (!has_vo4(entry->d_name))
            continue;
        int present = entry_type(dir, entry->d_name, 0);
        if (present < 0)
            break;
        if (present) {
            result = 1;
            break;
        }
    }
    if (closedir(dir))
        result = -1;
    return result;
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
        PackagePath *full = name ? package_join(package->src, name) : NULL;
        free(name);
        if (!full)
            break;
        int present = has_sources(full);
        if (present < 0) {
            free(full);
            break;
        }
        if (!present) {
            free(full);
            continue;
        }
        ModuleDir *module = calloc(1, sizeof(*module));
        if (!module || !(module->name = strdup(entry->d_name))) {
            free(module);
            free(full);
            break;
        }
        module->path = full;
        ModuleDir **slot = &package->modules;
        while (*slot && strcmp((*slot)->name, module->name) < 0)
            slot = &(*slot)->next;
        module->next = *slot;
        *slot = module;
    }
    if (closedir(dir))
        ok = 0;
done:
    if (!ok)
        fprintf(stderr, "%s: cannot discover modules\n", package->manifest_path);
    return ok;
}

static int compare_sources(const void *a, const void *b) {
    return strcmp(((const Vo4Source *)a)->path, ((const Vo4Source *)b)->path);
}

int package_load_module(void *context, const void *owner, const char *name,
                        const Vo4Source **files, size_t *count) {
    (void)context;
    const Package *package = owner;
    ModuleDir *module = package->modules;
    while (module && strcmp(module->name, name))
        module = module->next;
    if (!module)
        return 0;
    if (!module->files) {
        DIR *dir = opendir(module->path);
        int ok = 0;
        if (!dir)
            return 0;
        for (;;) {
            errno = 0;
            struct dirent *entry = readdir(dir);
            if (!entry) {
                ok = !errno;
                break;
            }
            if (!has_vo4(entry->d_name))
                continue;
            int is_file = entry_type(dir, entry->d_name, 0);
            if (is_file < 0)
                break;
            if (!is_file)
                continue;
            PackagePath *filename = package_path_from_utf8(entry->d_name);
            PackagePath *path = filename ? package_join(module->path, filename) : NULL;
            PackagePath *actual = path ? package_canonical(path, 0) : NULL;
            free(filename);
            if (!actual || !package_inside(package->src, actual)) {
                fprintf(stderr, "%s: source in module %s is inaccessible or escapes src\n",
                        package->manifest_path, name);
                free(path);
                free(actual);
                break;
            }
            if (module->count == SIZE_MAX / sizeof(*module->files)) {
                free(path);
                free(actual);
                break;
            }
            Vo4Source *grown = realloc(module->files, (module->count + 1) * sizeof(*grown));
            if (!grown) {
                free(path);
                free(actual);
                break;
            }
            module->files = grown;
            Vo4Source *source = &module->files[module->count++];
            source->path = package_path_to_utf8(path);
            source->text = package_read_file(actual, NULL);
            free(path);
            free(actual);
            if (!source->path || !source->text)
                break;
        }
        if (closedir(dir))
            ok = 0;
        if (!ok || !module->count) {
            fprintf(stderr, "%s: cannot load module %s\n", package->manifest_path, name);
            for (size_t i = 0; i < module->count; ++i) {
                free((void *)module->files[i].path);
                free((void *)module->files[i].text);
            }
            free(module->files);
            module->files = NULL;
            module->count = 0;
            return 0;
        }
        qsort(module->files, module->count, sizeof(*module->files), compare_sources);
    }
    *files = module->files;
    *count = module->count;
    return 1;
}

int package_entry_sources(Graph *graph, Package *package, const Vo4Source **files, size_t *count) {
    if (!strcmp(package->manifest.kind, "library"))
        return package_load_module(graph, package, package->manifest.name, files, count);
    const char *entry = package->manifest.entry;
    char *default_entry = NULL, *copy = NULL, **parts = NULL;
    int ok = 0;
    if (!entry) {
        size_t length = strlen(package->manifest.name);
        if (length > SIZE_MAX - sizeof("src//main.vo4") ||
            !(default_entry = malloc(length + sizeof("src//main.vo4"))))
            goto done;
        sprintf(default_entry, "src/%s/main.vo4", package->manifest.name);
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
    if (used != 3 || strcmp(parts[0], "src") || !vo4_valid_module_name(parts[1]) || !has_vo4(parts[2]))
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
