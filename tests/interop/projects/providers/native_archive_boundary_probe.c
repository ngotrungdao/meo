#include "native/archive/native_archive.h"
#include <stdio.h>
#include <string.h>

static unsigned calls, reject_at;
static NativeSymbol *expected_symbols;

static int inspect_member(const unsigned char *data, size_t size, size_t offset,
                          const NativeArchiveIndex *index, size_t count, NativeSymbol *symbols) {
    ++calls;
    if (symbols != expected_symbols || count != 2 || index[0].member != 88 ||
        index[1].member != 152 || strcmp(index[0].name, "add") || strcmp(index[1].name, "two") ||
        size != 4 || offset != (calls == 1 ? 88 : 152) ||
        memcmp(data, calls == 1 ? "one!" : "two!", 4))
        return 0;
    return calls != reject_at;
}

static void header(unsigned char *output, const char *name, const char *size) {
    memset(output, ' ', 60);
    memcpy(output, name, strlen(name));
    memcpy(output + 48, size, strlen(size));
    output[58] = '`';
    output[59] = '\n';
}

int main(void) {
    unsigned char archive[216] = {0};
    NativeSymbol symbol = {0};
    expected_symbols = &symbol;
    memcpy(archive, "!<arch>\n", 8);
    header(archive + 8, "/", "20");
    archive[71] = 2;
    archive[75] = 88;
    archive[79] = 152;
    memcpy(archive + 80, "add\0two", 8);
    header(archive + 88, "one/", "4");
    memcpy(archive + 148, "one!", 4);
    header(archive + 152, "two/", "4");
    memcpy(archive + 212, "two!", 4);
    calls = reject_at = 0;
    if (!native_inspect_archive(archive, sizeof(archive), &symbol, inspect_member) || calls != 2)
        return 1;
    calls = 0;
    reject_at = 1;
    if (native_inspect_archive(archive, sizeof(archive), &symbol, inspect_member) || calls != 1)
        return 1;
    calls = 0;
    reject_at = 2;
    if (native_inspect_archive(archive, sizeof(archive), &symbol, inspect_member) || calls != 2)
        return 1;
    calls = 0;
    archive[75] = 87;
    if (native_inspect_archive(archive, sizeof(archive), &symbol, inspect_member) || calls ||
        native_inspect_archive(archive, sizeof(archive), &symbol, NULL))
        return 1;
    return 0;
}
