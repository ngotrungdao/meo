#ifndef VO4_DRIVER_LINUX_BACKEND_H
#define VO4_DRIVER_LINUX_BACKEND_H

#include "native_linux_link.h"
#include <stdio.h>

typedef struct {
    const char *destination;
    const char *executable;
    FILE **symbols;
    LinuxNativeValidation *native;
} LinuxSourceOutput;

int driver_linux_compile_sources(const char **inputs, size_t count, const char **headers, size_t header_count,
                                 const char **libraries, size_t library_count, const char *destination,
                                 int emit_only, unsigned disabled_features);
int driver_linux_save_generated(FILE *generated, const char *destination);
int driver_linux_build_executable(const char *source, const char *destination,
                                  Vo4BuildProfile profile);
int driver_linux_build_library(const char *source, const char *destination, const char *header,
                               FILE *symbols, LinuxNativeSnapshots *snapshots);
int driver_linux_build_native_executable(const char *source, const char *destination, FILE **symbols,
                                         LinuxNativeSnapshots **snapshots, Vo4BuildProfile profile);
int driver_linux_save_source_output(void *context, FILE *generated);
int driver_linux_link_source_output(void *context);

#endif
