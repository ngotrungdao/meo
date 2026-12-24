#include "native_linux_validation.h"
#include "native_linux_link.h"
#include "../../common/native_internal.h"

int vo4_reject_linux_native(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    (void)context;
    (void)generated;
    int needs_struct_headers = 0;
    if (!native_needs_struct_headers(declarations, &needs_struct_headers)) {
        fputs("could not inspect C struct declarations\n", stderr);
        return 0;
    }
    long size = ftell(symbols);
    if (size < 0) {
        fputs("could not inspect external declarations\n", stderr);
        return 0;
    }
    if (size || needs_struct_headers) {
        fputs("native interoperability is not supported by the Linux driver\n", stderr);
        return 0;
    }
    return 1;
}

int vo4_validate_linux_native_emit(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    LinuxNativeValidation *native = context;
    return vo4_validate_linux_headers(&native->headers, generated, declarations, symbols) &&
           vo4_validate_linux_libraries(symbols, native->libraries, native->library_count);
}

int vo4_validate_linux_native_build(void *context, FILE *generated, FILE *declarations, FILE *symbols) {
    LinuxNativeValidation *native = context;
    if (!vo4_validate_linux_headers(&native->headers, generated, declarations, symbols))
        return 0;
    if (fseek(symbols, 0, SEEK_END) || ftell(symbols) < 0) {
        fputs("could not inspect external declarations\n", stderr);
        return 0;
    }
    if (ftell(symbols) && !native->library_count) {
        fputs("external functions require explicitly supplied native libraries\n", stderr);
        return 0;
    }
    if (!vo4_stage_linux_libraries(symbols, native->libraries, native->library_count, &native->snapshots))
        return 0;
    return 1;
}

