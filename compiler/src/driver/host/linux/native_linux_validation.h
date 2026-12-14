#ifndef VO4_NATIVE_LINUX_VALIDATION_H
#define VO4_NATIVE_LINUX_VALIDATION_H

#include <stdio.h>

int vo4_reject_linux_native(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_validate_linux_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int vo4_validate_linux_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);

#endif
