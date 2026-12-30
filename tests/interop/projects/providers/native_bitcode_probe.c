/* Run the ordinary driver's Mach-O inspection against the prepared bytes. */
#include "native/macho64/native_macho_archive.h"
#include <stdlib.h>

int main(int argc, char **argv) {
    if (argc != 2) return 2;
    const unsigned cpu = 0x0100000c;
    NativeSymbol step = {.name = "step"}, chain = {.name = "chain", .next = &step};
    FILE *f = fopen(argv[1], "rb");
    unsigned char *data = NULL;
    unsigned refs[2] = {0}, calls[2] = {0};
    long size = 0;
    int ok = f && !fseek(f, 0, SEEK_END) && (size = ftell(f)) > 0 && !fseek(f, 0, SEEK_SET) &&
             (data = malloc((size_t)size)) && fread(data, 1, (size_t)size, f) == (size_t)size;
    if (f && fclose(f)) ok = 0;
    ok = ok && native_inspect_macho_archive(data, (size_t)size, cpu, &chain) &&
         chain.local_definitions == 1 && step.local_definitions == 1 &&
         native_macho_collect_references(data, (size_t)size, cpu, &chain, refs, 2) &&
         refs[0] == NATIVE_MACHO_REF_DEFINITION &&
         refs[1] == (NATIVE_MACHO_REF_DEFINITION | NATIVE_MACHO_REF_STRONG) &&
         native_macho_collect_provider_references(data, (size_t)size, cpu, &chain, &chain, calls, 2) &&
         calls[0] == NATIVE_MACHO_REF_DEFINITION && calls[1] == NATIVE_MACHO_REF_STRONG;
    free(data);
    return !ok;
}
