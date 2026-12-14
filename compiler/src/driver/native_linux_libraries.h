#ifndef VO4_NATIVE_LINUX_LIBRARIES_H
#define VO4_NATIVE_LINUX_LIBRARIES_H

#include <stddef.h>
#include <stdio.h>

int vo4_validate_linux_libraries(FILE *symbols, const char **libraries, size_t count);

#endif
