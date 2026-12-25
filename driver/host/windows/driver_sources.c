#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>
#include "driver_internal.h"
#include "native_headers.h"

int driver_has_extension(const wchar_t *path, const wchar_t *extension) {
    size_t length = wcslen(path), suffix = wcslen(extension);
    return length > suffix && wcscmp(path + length - suffix, extension) == 0;
}

char *driver_read_source(const wchar_t *path) {
    FILE *file = _wfopen(path, L"rb");
    char *source = NULL;
    long length;
    if (!file)
        return NULL;
    if (!fseek(file, 0, SEEK_END) && (length = ftell(file)) >= 0 && !fseek(file, 0, SEEK_SET)) {
        source = malloc((size_t)length + 1);
        if (source) {
            if (fread(source, 1, (size_t)length, file) != (size_t)length ||
                memchr(source, 0, (size_t)length)) {
                free(source);
                source = NULL;
            } else {
                source[length] = 0;
            }
        }
    }
    fclose(file);
    return source;
}

char *driver_utf8_path(const wchar_t *path) {
    int length = WideCharToMultiByte(CP_UTF8, 0, path, -1, NULL, 0, NULL, NULL);
    char *result = length ? malloc((size_t)length) : NULL;
    if (result && !WideCharToMultiByte(CP_UTF8, 0, path, -1, result, length, NULL, NULL)) {
        free(result);
        return NULL;
    }
    return result;
}

int driver_prepare_sources(const wchar_t **inputs, size_t count, MeoSource **sources, ProjectSources *project) {
    wchar_t full_path[32768];
    *sources = calloc(count, sizeof(**sources));
    if (!*sources) {
        fputs("could not allocate input list\n", stderr);
        return 0;
    }
    for (size_t i = 0; i < count; ++i) {
        MeoSource *source = &(*sources)[i];
        DWORD size = GetFullPathNameW(inputs[i], 32768, full_path, NULL);
        if (size && size < 32768) {
            source->path = driver_utf8_path(full_path);
            source->text = driver_read_source(full_path);
        }
        if (!source->path || !source->text) {
            fprintf(stderr, "%s: could not read source\n", source->path ? source->path : "<source>");
            return 0;
        }
        if (i == 0) {
            wcscpy(project->root, full_path);
            wchar_t *end = wcsrchr(project->root, L'\\');
            if (end) {
                *end = 0;
                end = wcsrchr(project->root, L'\\');
                if (end)
                    *end = 0;
            }
        }
    }
    return 1;
}

void driver_release_project_sources(ProjectSources *project) {
    while (project->loaded) {
        LoadedModule *batch = project->loaded;
        project->loaded = batch->next;
        driver_release_sources(batch->files, batch->count);
        free(batch);
    }
}

static int compare_source_paths(const void *left, const void *right) {
    return strcmp(((const MeoSource *)left)->path, ((const MeoSource *)right)->path);
}

int driver_load_project_module(void *context, const char *name, const MeoSource **result, size_t *count) {
    ProjectSources *project = context;
    wchar_t directory[32768], path[32768];
    int root_size = (int)wcslen(project->root);
    if (root_size + 2 >= 32768)
        return 0;
    wcscpy(directory, project->root);
    directory[root_size++] = L'\\';
    if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name, -1, directory + root_size,
                             32768 - root_size))
        return 0;
    size_t directory_size = wcslen(directory);
    if (directory_size + 7 >= 32768)
        return 0;
    wcscpy(path, directory);
    wcscat(path, L"\\*.meo");
    WIN32_FIND_DATAW entry;
    HANDLE search = FindFirstFileW(path, &entry);
    if (search == INVALID_HANDLE_VALUE)
        return 0;
    LoadedModule *batch = calloc(1, sizeof(*batch));
    if (!batch) {
        FindClose(search);
        return 0;
    }
    batch->next = project->loaded;
    project->loaded = batch;
    size_t capacity = 0;
    int ok = 1;
    do {
        if ((entry.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || !driver_has_extension(entry.cFileName, L".meo"))
            continue;
        if (batch->count == capacity) {
            if (capacity > SIZE_MAX / sizeof(*batch->files) / 2) {
                ok = 0;
                break;
            }
            capacity = capacity ? capacity * 2 : 8;
            MeoSource *grown = realloc(batch->files, capacity * sizeof(*grown));
            if (!grown) {
                ok = 0;
                break;
            }
            batch->files = grown;
        }
        if (directory_size + wcslen(entry.cFileName) + 2 > 32768) {
            ok = 0;
            break;
        }
        wcscpy(path, directory);
        wcscat(path, L"\\");
        wcscat(path, entry.cFileName);
        MeoSource *source = &batch->files[batch->count++];
        source->path = driver_utf8_path(path);
        source->text = driver_read_source(path);
        if (!source->path || !source->text) {
            ok = 0;
            break;
        }
    } while (FindNextFileW(search, &entry));
    if (ok && GetLastError() != ERROR_NO_MORE_FILES)
        ok = 0;
    FindClose(search);
    if (!ok || !batch->count)
        return 0;
    qsort(batch->files, batch->count, sizeof(*batch->files), compare_source_paths);
    *result = batch->files;
    *count = batch->count;
    return 1;
}

void driver_release_sources(MeoSource *sources, size_t count) {
    for (size_t i = 0; i < count; ++i) {
        free((void *)sources[i].text);
        free((void *)sources[i].path);
    }
    free(sources);
}
