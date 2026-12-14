#ifndef VO4_DRIVER_LINUX_TEMP_H
#define VO4_DRIVER_LINUX_TEMP_H

#include <stdio.h>

typedef struct {
    FILE *generated;
    FILE *declarations;
    FILE *symbols;
} LinuxSourceFiles;

int driver_linux_open_source_files(LinuxSourceFiles *files);
int driver_linux_close_source_files(LinuxSourceFiles *files);

#endif
