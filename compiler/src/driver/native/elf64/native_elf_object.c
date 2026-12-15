#include "native_elf_object.h"
#include "native_elf_machine.h"
#include <string.h>

static int indexed(const NativeArchiveIndex *index, size_t count, const char *name, size_t member) {
    unsigned matches = 0;
    for (size_t i = 0; i < count; i++)
        if (!strcmp(index[i].name, name)) {
            if (index[i].member != member || ++matches > 1)
                return 0;
        }
    return matches == 1;
}

int native_inspect_elf_object_for_machine(const unsigned char *data, size_t size, size_t member_offset,
                                          const NativeArchiveIndex *index, size_t index_count,
                                          NativeSymbol *symbols, int runtime_check, unsigned machine) {
    if (size < 64 || memcmp(data, "\177ELF", 4) || data[4] != 2 || data[5] != 1 ||
        native_u16(data + 16) != 1 || native_u16(data + 18) != machine)
        return 0;
    uint64_t table = native_u64(data + 40);
    uint16_t stride = native_u16(data + 58), count = native_u16(data + 60);
    if (stride < 64 || !count || !native_in_range(size, table, (uint64_t)stride * count))
        return 0;
    for (unsigned i = 0; i < count; i++) {
        const unsigned char *section = data + (size_t)table + (size_t)i * stride;
        uint32_t kind = native_u32(section + 4);
        uint64_t offset = native_u64(section + 24), bytes = native_u64(section + 32);
        if (kind != 8 && !native_in_range(size, offset, bytes))
            return 0;
        if (kind != 2)
            continue;
        uint64_t symbol_stride = native_u64(section + 56);
        uint32_t strings_index = native_u32(section + 40);
        if (symbol_stride < 24 || bytes % symbol_stride || strings_index >= count)
            return 0;
        const unsigned char *strings = data + (size_t)table + (size_t)strings_index * stride;
        uint64_t strings_offset = native_u64(strings + 24), strings_size = native_u64(strings + 32);
        if (native_u32(strings + 4) != 3 || !native_in_range(size, strings_offset, strings_size))
            return 0;
        for (uint64_t pos = 0; pos < bytes; pos += symbol_stride) {
            const unsigned char *entry = data + (size_t)(offset + pos);
            uint32_t name_offset = native_u32(entry);
            if (name_offset >= strings_size)
                return 0;
            const char *name = (const char *)(data + (size_t)strings_offset + name_offset);
            if (!memchr(name, 0, (size_t)(strings_size - name_offset)))
                return 0;
            unsigned binding = entry[4] >> 4, type = entry[4] & 15;
            uint16_t section_index = native_u16(entry + 6);
            if ((binding != 1 && binding != 2) || !section_index || !native_matches_symbol(symbols, name))
                continue;
            if (runtime_check) {
                fprintf(stderr, runtime_check == 2
                        ? "native symbol '%s' conflicts with generated code\n"
                        : "native symbol '%s' conflicts with the bundled TCC runtime\n", name);
                return 0;
            }
            if (section_index >= count)
                return 0;
            const unsigned char *target = data + (size_t)table + (size_t)section_index * stride;
            uint64_t value = native_u64(entry + 8), symbol_size = native_u64(entry + 16);
            uint64_t target_size = native_u64(target + 32);
            int function = type == 2 && native_u32(target + 4) != 8 &&
                           (native_u64(target + 8) & 4) != 0 &&
                           value < target_size && symbol_size <= target_size - value;
            if (!function)
                return native_record_definition(symbols, name, 0);
            if (!indexed(index, index_count, name, member_offset)) {
                fprintf(stderr, "native archive index does not expose '%s'\n", name);
                return 0;
            }
            if (!native_record_definition(symbols, name, 1))
                return 0;
        }
    }
    return 1;
}

int native_inspect_elf_object(const unsigned char *data, size_t size, size_t member_offset,
                              const NativeArchiveIndex *index, size_t index_count, NativeSymbol *symbols,
                              int runtime_check) {
    return native_inspect_elf_object_for_machine(data, size, member_offset, index, index_count,
                                                  symbols, runtime_check, VO4_ELF_MACHINE);
}

int native_inspect_runtime_object(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    return native_inspect_elf_object(data, size, 0, NULL, 0, symbols, 1);
}

int native_inspect_generated_object(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    return native_inspect_elf_object(data, size, 0, NULL, 0, symbols, 2);
}

