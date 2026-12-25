#include <string.h>
#include "../../common/native_internal.h"
#include "native_elf_machine.h"

static int inspect_header_object(const unsigned char *data, size_t size, NativeSymbol *symbols,
                                 int allow_notype, unsigned machine, int leading_underscore) {
    if (size < 64 || memcmp(data, "\177ELF", 4) || data[4] != 2 || data[5] != 1 ||
        native_u16(data + 16) != 1 || native_u16(data + 18) != machine)
        return 0;
    uint64_t table = native_u64(data + 40);
    uint16_t entry_size = native_u16(data + 58), section_count = native_u16(data + 60);
    if (entry_size < 64 || !section_count ||
        !native_in_range(size, table, (uint64_t)entry_size * section_count))
        return 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        int found = 0, defined = 0;
        for (unsigned i = 0; i < section_count; i++) {
            const unsigned char *section = data + (size_t)table + (size_t)i * entry_size;
            if (native_u32(section + 4) != 2)
                continue;
            uint64_t offset = native_u64(section + 24), bytes = native_u64(section + 32);
            uint64_t stride = native_u64(section + 56);
            uint32_t strings_index = native_u32(section + 40);
            if (strings_index >= section_count || stride < 24 || bytes % stride ||
                !native_in_range(size, offset, bytes))
                return 0;
            const unsigned char *strings = data + (size_t)table + (size_t)strings_index * entry_size;
            uint64_t strings_offset = native_u64(strings + 24), strings_size = native_u64(strings + 32);
            if (native_u32(strings + 4) != 3 || !native_in_range(size, strings_offset, strings_size))
                return 0;
            for (uint64_t pos = 0; pos < bytes; pos += stride) {
                const unsigned char *entry = data + (size_t)(offset + pos);
                uint32_t name_offset = native_u32(entry);
                if (name_offset >= strings_size)
                    return 0;
                const char *name = (const char *)(data + (size_t)strings_offset + name_offset);
                if (!memchr(name, 0, (size_t)(strings_size - name_offset)))
                    return 0;
                if (leading_underscore) {
                    if (*name != '_')
                        continue;
                    ++name;
                }
                if (!strcmp(name, symbol->name)) {
                    unsigned binding = entry[4] >> 4, type = entry[4] & 15;
                    if (native_u16(entry + 6) != 0)
                        defined = 1;
                    else if (binding == 1 && (type == 2 || (allow_notype && type == 0)))
                        found = 1;
                }
            }
        }
        if (!found || defined) {
            fprintf(stderr, "C header must declare '%s' as an external function, not define it inline or locally\n",
                    symbol->name);
            return 0;
        }
    }
    return 1;
}

int native_inspect_header_object_for_machine(const unsigned char *data, size_t size,
                                             NativeSymbol *symbols, int allow_notype, unsigned machine) {
    return inspect_header_object(data, size, symbols, allow_notype, machine, 0);
}

int native_inspect_header_object_with_underscore(const unsigned char *data, size_t size,
                                                 NativeSymbol *symbols, int allow_notype, unsigned machine) {
    return inspect_header_object(data, size, symbols, allow_notype, machine, 1);
}

int native_inspect_header_object(const unsigned char *data, size_t size,
                                 NativeSymbol *symbols, int allow_notype) {
    return native_inspect_header_object_for_machine(data, size, symbols, allow_notype, MEO_ELF_MACHINE);
}
