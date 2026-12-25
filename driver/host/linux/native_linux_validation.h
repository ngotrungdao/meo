#ifndef MEO_NATIVE_LINUX_VALIDATION_H
#define MEO_NATIVE_LINUX_VALIDATION_H

#include <stdio.h>

int meo_reject_linux_native(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int meo_validate_linux_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols);
int meo_validate_linux_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols);

#endif
