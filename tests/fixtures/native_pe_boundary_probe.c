#include "native/pe-x64/native_pe.h"
#include <stdio.h>
#include <string.h>

static int expected_provider, calls, match;

static void put16(unsigned char *p, unsigned value) {
    p[0] = (unsigned char)value;
    p[1] = (unsigned char)(value >> 8);
}

static void put32(unsigned char *p, unsigned value) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (unsigned char)(value >> (i * 8));
}

static int matches_provider(const NativeSymbol *symbol, const char *library) {
    ++calls;
    return match && symbol->provider_context == &expected_provider && !strcmp(library, "Provider.dll");
}

int main(void) {
    unsigned char image[1024] = {0};
    NativeSymbol symbol = {0};
    symbol.name = "add";
    symbol.called = 1;
    symbol.provider_is_dll = 1;
    symbol.provider_context = &expected_provider;
    memcpy(image, "MZ", 2);
    put32(image + 60, 128);
    memcpy(image + 128, "PE\0\0", 4);
    put16(image + 132, 0x8664);
    put16(image + 134, 1);
    put16(image + 148, 240);
    put16(image + 152, 0x20b);
    put32(image + 152 + 108, 2);
    put32(image + 152 + 120, 0x1000);
    put32(image + 152 + 124, 40);
    put32(image + 392 + 12, 0x1000);
    put32(image + 392 + 16, 512);
    put32(image + 392 + 20, 512);
    put32(image + 512, 0x1040);
    put32(image + 512 + 12, 0x1060);
    put32(image + 512 + 16, 0x1040);
    put32(image + 512 + 0x40, 0x1080);
    memcpy(image + 512 + 0x60, "Provider.dll", 13);
    memcpy(image + 512 + 0x82, "add", 4);
    match = 1;
    if (!native_inspect_executable_imports(image, sizeof(image), &symbol, matches_provider) ||
        calls != 1 || !symbol.linked_import)
        return 1;
    calls = symbol.linked_import = match = 0;
    if (native_inspect_executable_imports(image, sizeof(image), &symbol, matches_provider) || calls != 1)
        return 1;
    symbol.linked_import = 0;
    if (native_inspect_executable_imports(image, sizeof(image), &symbol, NULL))
        return 1;
    symbol.provider_is_dll = 0;
    calls = 0;
    if (native_inspect_executable_imports(image, sizeof(image), &symbol, matches_provider) || calls)
        return 1;
    symbol.provider_is_dll = 1;
    put32(image + 512 + 12, 0xffffffffu);
    if (native_inspect_executable_imports(image, sizeof(image), &symbol, matches_provider))
        return 1;
    return 0;
}
