#ifndef MEO_DRIVER_LINUX_SOURCES_H
#define MEO_DRIVER_LINUX_SOURCES_H

#include "compiler.h"

typedef struct LinuxLoadedModule {
    MeoSource *sources;
    size_t count;
    struct LinuxLoadedModule *next;
} LinuxLoadedModule;

typedef struct {
    char *root;
    LinuxLoadedModule *loaded;
} LinuxProjectSources;

int driver_linux_has_extension(const char *path, const char *extension);
char *driver_linux_read_source(const char *path);
int driver_linux_prepare_sources(const char **inputs, size_t count, MeoSource **sources, LinuxProjectSources *project);
void driver_linux_release_project_sources(LinuxProjectSources *project);
void driver_linux_release_sources(MeoSource *sources, size_t count);
int driver_linux_load_module(void *context, const char *name, const MeoSource **result, size_t *count);

#endif
