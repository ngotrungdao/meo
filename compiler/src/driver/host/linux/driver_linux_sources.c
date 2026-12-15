#define _XOPEN_SOURCE 700
#include "driver_linux_sources.h"
#include <dirent.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

int driver_linux_has_extension(const char *path, const char *extension) {
    size_t length = strlen(path), suffix = strlen(extension);
    return length > suffix && !strcmp(path + length - suffix, extension);
}

static char *join_path(const char *directory, const char *name) {
    size_t a = strlen(directory), b = strlen(name);
    if (a > SIZE_MAX - b - 2)
        return NULL;
    char *result = malloc(a + b + 2);
    if (result)
        sprintf(result, "%s/%s", directory, name);
    return result;
}

char *driver_linux_read_source(const char *path) {
    FILE *file = fopen(path, "rb");
    char *text = NULL;
    long length;
    if (!file)
        return NULL;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 &&
        (uintmax_t)length < SIZE_MAX && !fseek(file, 0, SEEK_SET)) {
        text = malloc((size_t)length + 1);
        if (text) {
            if (fread(text, 1, (size_t)length, file) != (size_t)length ||
                memchr(text, 0, (size_t)length)) {
                free(text);
                text = NULL;
            } else {
                text[length] = 0;
            }
        }
    }
    if (fclose(file)) {
        free(text);
        return NULL;
    }
    return text;
}

int driver_linux_prepare_sources(const char **inputs, size_t count, Vo4Source **sources, LinuxProjectSources *project) {
    *sources = calloc(count, sizeof(**sources));
    if (!*sources) {
        fputs("could not allocate input list\n", stderr);
        return 0;
    }
    for (size_t i = 0; i < count; ++i) {
        (*sources)[i].path = realpath(inputs[i], NULL);
        (*sources)[i].text = (*sources)[i].path ? driver_linux_read_source((*sources)[i].path) : NULL;
        if (!(*sources)[i].path || !(*sources)[i].text) {
            fprintf(stderr, "%s: could not read source\n", inputs[i]);
            return 0;
        }
    }
    project->root = strdup((*sources)[0].path);
    if (project->root) {
        char *end = strrchr(project->root, '/');
        if (end) {
            *end = 0;
            end = strrchr(project->root, '/');
            if (end)
                end[end == project->root ? 1 : 0] = 0;
        }
    }
    return 1;
}

void driver_linux_release_project_sources(LinuxProjectSources *project) {
    while (project->loaded) {
        LinuxLoadedModule *next = project->loaded->next;
        driver_linux_release_sources(project->loaded->sources, project->loaded->count);
        free(project->loaded);
        project->loaded = next;
    }
    free(project->root);
    project->root = NULL;
}

void driver_linux_release_sources(Vo4Source *sources, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        free((void *)sources[i].path);
        free((void *)sources[i].text);
    }
    free(sources);
}

static int compare_sources(const void *a, const void *b) {
    return strcmp(((const Vo4Source *)a)->path, ((const Vo4Source *)b)->path);
}

int driver_linux_load_module(void *context, const char *name, const Vo4Source **result, size_t *count) {
    LinuxProjectSources *project = context;
    char *directory = join_path(project->root, name);
    DIR *dir = directory ? opendir(directory) : NULL;
    LinuxLoadedModule *batch = NULL;
    size_t capacity = 0;
    int ok = 0;
    if (!dir)
        goto cleanup;
    batch = calloc(1, sizeof(*batch));
    if (!batch)
        goto cleanup;
    batch->next = project->loaded;
    project->loaded = batch;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            if (!errno)
                ok = 1;
            break;
        }
        if (!driver_linux_has_extension(entry->d_name, ".vo4"))
            continue;
        char *path = join_path(directory, entry->d_name);
        struct stat info;
        if (!path)
            break;
        if (stat(path, &info)) {
            free(path);
            break;
        }
        if (!S_ISREG(info.st_mode)) {
            free(path);
            continue;
        }
        if (batch->count == capacity) {
            if (capacity > SIZE_MAX / sizeof(*batch->sources) / 2) {
                free(path);
                break;
            }
            size_t next = capacity ? capacity * 2 : 8;
            Vo4Source *grown = realloc(batch->sources, next * sizeof(*grown));
            if (!grown) {
                free(path);
                break;
            }
            batch->sources = grown;
            capacity = next;
        }
        Vo4Source *source = &batch->sources[batch->count++];
        source->path = path;
        source->text = driver_linux_read_source(path);
        if (!source->text)
            break;
    }
    if (closedir(dir))
        ok = 0;
    dir = NULL;
    if (ok && batch->count) {
        qsort(batch->sources, batch->count, sizeof(*batch->sources), compare_sources);
        *result = batch->sources;
        *count = batch->count;
    } else {
        ok = 0;
    }
cleanup:
    if (dir)
        closedir(dir);
    free(directory);
    return ok;
}

