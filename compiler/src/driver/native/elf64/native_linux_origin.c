#include "native_linux_origin.h"
#include "native_elf_machine.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int native_write_linux_provider_assembly_for_machine(FILE *output, NativeSymbol *symbols, const char *prefix,
                                                     const unsigned char marker[32], int witness,
                                                     unsigned machine) {
    if (machine != VO4_ELF_AARCH64 && machine != VO4_ELF_X86_64)
        return 0;
    int ok = fputs(".data\n.balign 8\n", output) != EOF;
    if (witness) {
        if (fputs(".byte ", output) == EOF)
            ok = 0;
        for (unsigned i = 0; i < 32; ++i)
            if (fprintf(output, "%s%u", i ? "," : "", marker[i]) < 0)
                ok = 0;
        if (fputc('\n', output) == EOF)
            ok = 0;
    }
    size_t index = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
        if (fprintf(output, ".quad %s\n", symbol->name) < 0 ||
            (witness && fprintf(output, ".quad %s%zu\n", prefix, index) < 0))
            ok = 0;
        if (!witness && !strncmp(symbol->name, "__builtin_", 10) &&
            fprintf(output, ".text\n.globl %swrap_%zu\n.hidden %swrap_%zu\n"
                            "%swrap_%zu:\n%s %s\n.data\n",
                    prefix, index, prefix, index, prefix, index,
                    machine == VO4_ELF_AARCH64 ? "b" : "jmp", symbol->name) < 0)
            ok = 0;
    }
    if (witness) {
        if (fputs(".byte ", output) == EOF)
            ok = 0;
        for (unsigned i = 0; i < 32; ++i)
            if (fprintf(output, "%s%u", i ? "," : "", marker[i] ^ 255) < 0)
                ok = 0;
        if (fputc('\n', output) == EOF)
            ok = 0;
    }
    return ok;
}

int native_write_linux_provider_assembly(FILE *output, NativeSymbol *symbols, const char *prefix,
                                         const unsigned char marker[32], int witness) {
    return native_write_linux_provider_assembly_for_machine(output, symbols, prefix, marker, witness,
                                                             VO4_ELF_MACHINE);
}

static void put32(unsigned char *p, uint32_t value) {
    for (unsigned i = 0; i < 4; ++i)
        p[i] = (unsigned char)(value >> (i * 8));
}

static void put64(unsigned char *p, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        p[i] = (unsigned char)(value >> (i * 8));
}

static int virtual_file_range(const unsigned char *data, size_t size, uint64_t programs,
                              unsigned stride, unsigned count, uint64_t address,
                              uint64_t bytes, size_t *result) {
    if (!bytes || bytes > UINT64_MAX - address)
        return 0;
    unsigned matches = 0;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *program = data + (size_t)programs + (size_t)i * stride;
        if (native_u32(program) != 1)
            continue;
        uint64_t offset = native_u64(program + 8), start = native_u64(program + 16);
        uint64_t length = native_u64(program + 32), memory = native_u64(program + 40);
        if (!native_in_range(size, offset, length) || length > memory ||
            memory > UINT64_MAX - start)
            return 0;
        if (address < start + memory && start < address + bytes) {
            if (address < start || address - start > length ||
                bytes > length - (address - start))
                return 0;
            *result = (size_t)(offset + address - start);
            ++matches;
        }
    }
    return matches == 1;
}

int native_verify_linux_needed_for_machine(const unsigned char *data, size_t size,
                                           const char *const *required, size_t count, unsigned machine) {
    if (!data || (count && !required) || size < 64 || memcmp(data, "\177ELF", 4) ||
        data[4] != 2 || data[5] != 1 || data[6] != 1 ||
        (native_u16(data + 16) != 2 && native_u16(data + 16) != 3) ||
        native_u16(data + 18) != machine || native_u32(data + 20) != 1 ||
        native_u16(data + 52) < 64)
        return 0;
    for (size_t i = 0; i < count; ++i) {
        if (!required[i] || !*required[i])
            return 0;
        for (size_t j = 0; j < i; ++j)
            if (!strcmp(required[i], required[j]))
                return 0;
    }
    uint64_t programs = native_u64(data + 32);
    uint16_t stride = native_u16(data + 54), program_count = native_u16(data + 56);
    if (stride < 56 || !program_count ||
        !native_in_range(size, programs, (uint64_t)stride * program_count))
        return 0;
    uint64_t dynamic_addr = 0, dynamic_offset = 0, dynamic_size = 0;
    unsigned dynamic_count = 0, load_count = 0, interpreter_count = 0;
    for (unsigned i = 0; i < program_count; ++i) {
        const unsigned char *program = data + (size_t)programs + (size_t)i * stride;
        if (native_u32(program) == 3 && ++interpreter_count > 1)
            return 0;
        if (native_u32(program) == 1) {
            uint64_t address = native_u64(program + 16), file_size = native_u64(program + 32);
            uint64_t memory_size = native_u64(program + 40);
            if (!native_in_range(size, native_u64(program + 8), file_size) ||
                file_size > memory_size || memory_size > UINT64_MAX - address)
                return 0;
            ++load_count;
        }
        if (native_u32(program) != 2)
            continue;
        dynamic_offset = native_u64(program + 8);
        dynamic_addr = native_u64(program + 16);
        dynamic_size = native_u64(program + 32);
        if (++dynamic_count > 1 || !dynamic_size || dynamic_size % 16 ||
            dynamic_size > native_u64(program + 40) ||
            !native_in_range(size, dynamic_offset, dynamic_size))
            return 0;
    }
    if (!load_count)
        return 0;
    if (!dynamic_count)
        return !interpreter_count && count == 0;
    size_t dynamic;
    if (!virtual_file_range(data, size, programs, stride, program_count,
                            dynamic_addr, dynamic_size, &dynamic) ||
        dynamic != dynamic_offset)
        return 0;
    uint64_t straddr = 0, strsize = 0, end = 0;
    unsigned seen = 0;
    size_t needed = 0;
    for (uint64_t pos = 0; pos < dynamic_size; pos += 16) {
        const unsigned char *entry = data + dynamic + (size_t)pos;
        uint64_t tag = native_u64(entry), value = native_u64(entry + 8);
        if (!tag) {
            end = pos + 16;
            break;
        }
        if (tag == 1)
            ++needed;
        else if (tag == 5 || tag == 10) {
            unsigned bit = tag == 5 ? 1 : 2;
            if (seen & bit)
                return 0;
            seen |= bit;
            if (tag == 5) straddr = value;
            else strsize = value;
        }
    }
    if (!end)
        return 0;
    if (!needed)
        return count == 0;
    size_t strings;
    if (seen != 3 || !strsize ||
        !virtual_file_range(data, size, programs, stride, program_count, straddr, strsize, &strings) ||
        data[strings] != 0)
        return 0;
    for (uint64_t pos = 0; pos < end; pos += 16) {
        const unsigned char *entry = data + dynamic + (size_t)pos;
        if (native_u64(entry) != 1)
            continue;
        uint64_t offset = native_u64(entry + 8);
        if (offset >= strsize)
            return 0;
        const char *name = (const char *)data + strings + (size_t)offset;
        if (!*name || !memchr(name, 0, (size_t)(strsize - offset)) ||
            !strncmp(name, "/proc/self/fd/", 14) || !strncmp(name, "/dev/fd/", 8))
            return 0;
    }
    for (size_t i = 0; i < count; ++i) {
        size_t matches = 0;
        for (uint64_t pos = 0; pos < end; pos += 16) {
            const unsigned char *entry = data + dynamic + (size_t)pos;
            if (native_u64(entry) == 1 &&
                !strcmp((const char *)data + strings + (size_t)native_u64(entry + 8), required[i]))
                ++matches;
        }
        if (matches != 1)
            return 0;
    }
    return 1;
}

int native_verify_linux_needed(const unsigned char *data, size_t size,
                               const char *const *required, size_t count) {
    return native_verify_linux_needed_for_machine(data, size, required, count, VO4_ELF_MACHINE);
}

int native_mark_linux_origins_for_machine(const unsigned char *data, size_t size,
                                          NativeSymbol *symbols, const char *prefix,
                                          unsigned char **result, size_t *result_size, unsigned machine) {
    const unsigned char **definitions = NULL;
    unsigned char *output = NULL;
    size_t symbol_count = 0, name_bytes = 0;
    int ok = 0;
    *result = NULL;
    *result_size = 0;
    if (size < 64 || memcmp(data, "\177ELF", 4) || data[4] != 2 || data[5] != 1 ||
        data[6] != 1 || native_u16(data + 16) != 1 || native_u16(data + 18) != machine ||
        native_u32(data + 20) != 1 || native_u16(data + 52) < 64)
        goto cleanup;
    uint64_t table = native_u64(data + 40);
    uint16_t stride = native_u16(data + 58), count = native_u16(data + 60);
    if (stride < 64 || !count || !native_in_range(size, table, (uint64_t)stride * count))
        goto cleanup;
    unsigned sym_index = count;
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *section = data + (size_t)table + (size_t)i * stride;
        if (native_u32(section + 4) == 2) {
            if (sym_index != count)
                goto cleanup;
            sym_index = i;
        }
    }
    if (sym_index == count)
        goto cleanup;
    const unsigned char *symtab = data + (size_t)table + (size_t)sym_index * stride;
    uint64_t sym_offset = native_u64(symtab + 24), sym_bytes = native_u64(symtab + 32);
    uint64_t sym_stride = native_u64(symtab + 56);
    uint32_t strings_index = native_u32(symtab + 40);
    if (sym_stride != 24 || native_u64(symtab + 48) > 8 ||
        sym_bytes % sym_stride || strings_index >= count ||
        !native_in_range(size, sym_offset, sym_bytes))
        goto cleanup;
    const unsigned char *strings = data + (size_t)table + (size_t)strings_index * stride;
    uint64_t strings_offset = native_u64(strings + 24), strings_size = native_u64(strings + 32);
    if (native_u32(strings + 4) != 3 || !native_in_range(size, strings_offset, strings_size) ||
        !strings_size || data[strings_offset] != 0)
        goto cleanup;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        if (symbol_count == SIZE_MAX)
            goto cleanup;
        ++symbol_count;
    }
    if (symbol_count > SIZE_MAX / sizeof(*definitions) ||
        (symbol_count && !(definitions = calloc(symbol_count, sizeof(*definitions)))))
        goto cleanup;
    for (uint64_t pos = 0; pos < sym_bytes; pos += sym_stride) {
        const unsigned char *entry = data + (size_t)(sym_offset + pos);
        uint32_t name_offset = native_u32(entry);
        if (name_offset >= strings_size)
            goto cleanup;
        const char *name = (const char *)(data + (size_t)strings_offset + name_offset);
        if (!memchr(name, 0, (size_t)(strings_size - name_offset)))
            goto cleanup;
        size_t index = 0;
        for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next, ++index) {
            char alias[128];
            int length = snprintf(alias, sizeof(alias), "%s%zu", prefix, index);
            if (length < 0 || (size_t)length >= sizeof(alias) || !strcmp(name, alias))
                goto cleanup;
            if (strcmp(name, symbol->name) || !native_u16(entry + 6))
                continue;
            unsigned binding = entry[4] >> 4, type = entry[4] & 15;
            uint16_t target_index = native_u16(entry + 6);
            if (!binding)
                continue;
            if ((binding != 1 && binding != 2) || type != 2 ||
                target_index >= count || definitions[index])
                goto cleanup;
            const unsigned char *target = data + (size_t)table + (size_t)target_index * stride;
            uint64_t value = native_u64(entry + 8), bytes = native_u64(entry + 16);
            uint64_t target_size = native_u64(target + 32);
            if (native_u32(target + 4) != 1 || (native_u64(target + 8) & 6) != 6 ||
                !native_in_range(size, native_u64(target + 24), target_size) ||
                value >= target_size || bytes > target_size - value)
                goto cleanup;
            definitions[index] = entry;
        }
    }
    for (size_t i = 0; i < symbol_count; ++i) {
        char alias[128];
        int length = snprintf(alias, sizeof(alias), "%s%zu", prefix, i);
        if (!definitions[i] || length < 0 || (size_t)length >= sizeof(alias) ||
            name_bytes > SIZE_MAX - (size_t)length - 1)
            goto cleanup;
        name_bytes += (size_t)length + 1;
    }
    if (strings_size > UINT32_MAX || name_bytes > UINT32_MAX - strings_size ||
        symbol_count > SIZE_MAX / 24 || size > SIZE_MAX - (size_t)strings_size ||
        size + (size_t)strings_size > SIZE_MAX - name_bytes ||
        size + (size_t)strings_size + name_bytes > SIZE_MAX - 7)
        goto cleanup;
    size_t new_strings = size;
    size_t new_symtab = (size + (size_t)strings_size + name_bytes + 7) & ~(size_t)7;
    if (sym_bytes > SIZE_MAX - new_symtab ||
        symbol_count * 24 > SIZE_MAX - new_symtab - (size_t)sym_bytes)
        goto cleanup;
    size_t total = new_symtab + (size_t)sym_bytes + symbol_count * 24;
    output = calloc(1, total);
    if (!output)
        goto cleanup;
    memcpy(output, data, size);
    memcpy(output + new_strings, data + (size_t)strings_offset, (size_t)strings_size);
    memcpy(output + new_symtab, data + (size_t)sym_offset, (size_t)sym_bytes);
    size_t cursor = (size_t)strings_size;
    for (size_t i = 0; i < symbol_count; ++i) {
        unsigned char *entry = output + new_symtab + (size_t)sym_bytes + i * 24;
        int length = snprintf((char *)output + new_strings + cursor, name_bytes - (cursor - (size_t)strings_size),
                              "%s%zu", prefix, i);
        memcpy(entry, definitions[i], 24);
        put32(entry, (uint32_t)cursor);
        entry[4] = (1 << 4) | 2;
        entry[5] = 2;
        cursor += (size_t)length + 1;
    }
    unsigned char *new_strings_section = output + (size_t)table + (size_t)strings_index * stride;
    unsigned char *new_symtab_section = output + (size_t)table + (size_t)sym_index * stride;
    put64(new_strings_section + 24, new_strings);
    put64(new_strings_section + 32, strings_size + name_bytes);
    put64(new_symtab_section + 24, new_symtab);
    put64(new_symtab_section + 32, sym_bytes + symbol_count * 24);
    *result = output;
    *result_size = total;
    output = NULL;
    ok = 1;
cleanup:
    free(output);
    free(definitions);
    return ok;
}

int native_mark_linux_origins(const unsigned char *data, size_t size, NativeSymbol *symbols,
                              const char *prefix, unsigned char **result, size_t *result_size) {
    return native_mark_linux_origins_for_machine(data, size, symbols, prefix, result, result_size,
                                                 VO4_ELF_MACHINE);
}

/* TinyCC can retain symbol relocations even with DT_SYMBOLIC; verify their local definitions. */
static int symbolic_provider_value(const unsigned char *data, size_t size, uint64_t programs,
                                   unsigned stride, unsigned count, uint64_t hash_address,
                                   uint64_t symbols_address, uint64_t symbol_stride,
                                   uint64_t strings_address, uint64_t strings_size,
                                   uint64_t index, uint64_t *value) {
    size_t hash, symbols, strings;
    if (!hash_address || !index || symbol_stride != 24 || !strings_size ||
        !virtual_file_range(data, size, programs, stride, count, hash_address, 8, &hash))
        return 0;
    uint32_t buckets = native_u32(data + hash), symbols_count = native_u32(data + hash + 4);
    uint64_t hash_size = 8 + ((uint64_t)buckets + symbols_count) * 4;
    if (!buckets || index >= symbols_count ||
        !virtual_file_range(data, size, programs, stride, count, hash_address, hash_size, &hash) ||
        !virtual_file_range(data, size, programs, stride, count, symbols_address,
                            (uint64_t)symbols_count * 24, &symbols) ||
        !virtual_file_range(data, size, programs, stride, count, strings_address, strings_size, &strings))
        return 0;
    const unsigned char *symbol = data + symbols + (size_t)index * 24;
    uint32_t name_offset = native_u32(symbol);
    unsigned binding = symbol[4] >> 4;
    uint16_t section = native_u16(symbol + 6);
    if ((binding != 1 && binding != 2) || (symbol[4] & 15) != 2 ||
        !section || section >= 0xff00 || name_offset >= strings_size)
        return 0;
    const char *name = (const char *)data + strings + name_offset;
    if (!*name || !memchr(name, 0, (size_t)(strings_size - name_offset)))
        return 0;
    for (uint32_t i = 1; i < symbols_count; ++i) {
        const unsigned char *other = data + symbols + (size_t)i * 24;
        uint32_t other_name = native_u32(other);
        if (other_name >= strings_size ||
            !memchr(data + strings + other_name, 0, (size_t)(strings_size - other_name)))
            return 0;
        if (i != index && native_u16(other + 6) &&
            !strcmp(name, (const char *)data + strings + other_name))
            return 0;
    }
    uint64_t address = native_u64(symbol + 8), length = native_u64(symbol + 16);
    for (unsigned i = 0; i < count; ++i) {
        const unsigned char *program = data + (size_t)programs + (size_t)i * stride;
        uint64_t start = native_u64(program + 16), memory = native_u64(program + 40);
        if (native_u32(program) == 1 && (native_u32(program + 4) & 1) &&
            address >= start && address - start < memory && length <= memory - (address - start)) {
            *value = address;
            return address != 0;
        }
    }
    return 0;
}

int native_verify_linux_origins_for_machine(const unsigned char *data, size_t size,
                                            const unsigned char marker[32], size_t count, unsigned machine) {
    if (size < 64 || memcmp(data, "\177ELF", 4) || data[4] != 2 || data[5] != 1 || data[6] != 1 ||
        (native_u16(data + 16) != 2 && native_u16(data + 16) != 3) ||
        (machine != VO4_ELF_AARCH64 && machine != VO4_ELF_X86_64) ||
        native_u16(data + 18) != machine || native_u32(data + 20) != 1 ||
        native_u16(data + 52) < 64 || count > (SIZE_MAX - 64) / 16)
        return 0;
    uint16_t type = native_u16(data + 16);
    uint64_t programs = native_u64(data + 32);
    uint16_t program_stride = native_u16(data + 54), program_count = native_u16(data + 56);
    if (program_stride < 56 || !program_count ||
        !native_in_range(size, programs, (uint64_t)program_stride * program_count))
        return 0;
    size_t bytes = 64 + count * 16, marker_offset = SIZE_MAX;
    if (bytes > size)
        return 0;
    for (size_t i = 0; i <= size - bytes; ++i) {
        if (memcmp(data + i, marker, 32))
            continue;
        int end_matches = 1;
        for (size_t j = 0; j < 32; ++j)
            if (data[i + 32 + count * 16 + j] != (unsigned char)(marker[j] ^ 0xff)) {
                end_matches = 0;
                break;
            }
        if (end_matches) {
            if (marker_offset != SIZE_MAX)
                return 0;
            marker_offset = i;
        }
    }
    if (marker_offset == SIZE_MAX)
        return 0;
    uint64_t record_address = 0, dynamic_offset = 0, dynamic_size = 0, dynamic_address = 0;
    unsigned matching_segments = 0, dynamic_count = 0;
    for (unsigned i = 0; i < program_count; ++i) {
        const unsigned char *program = data + (size_t)programs + (size_t)i * program_stride;
        uint32_t kind = native_u32(program);
        if (kind == 2) {
            dynamic_offset = native_u64(program + 8);
            dynamic_address = native_u64(program + 16);
            dynamic_size = native_u64(program + 32);
            if (++dynamic_count > 1 || !native_in_range(size, dynamic_offset, dynamic_size) ||
                dynamic_size > native_u64(program + 40) || dynamic_size % 16)
                return 0;
        }
        if (kind != 1)
            continue;
        uint64_t offset = native_u64(program + 8), address = native_u64(program + 16);
        uint64_t file_size = native_u64(program + 32), memory_size = native_u64(program + 40);
        if (!native_in_range(size, offset, file_size) || file_size > memory_size)
            return 0;
        if (marker_offset >= offset && marker_offset - offset <= file_size &&
            bytes <= file_size - (marker_offset - offset)) {
            uint64_t delta = marker_offset - offset;
            if (!(native_u32(program + 4) & 4) || delta > UINT64_MAX - 32 ||
                address > UINT64_MAX - delta - 32 ||
                address + delta + 32 > UINT64_MAX - count * 16)
                return 0;
            record_address = address + delta + 32;
            ++matching_segments;
        }
    }
    if (matching_segments != 1 || (type == 3 && !dynamic_count))
        return 0;
    for (unsigned i = 0; i < program_count; ++i) {
        const unsigned char *program = data + (size_t)programs + (size_t)i * program_stride;
        if (native_u32(program) != 1)
            continue;
        uint64_t address = native_u64(program + 16), memory_size = native_u64(program + 40);
        if (memory_size > UINT64_MAX - address)
            return 0;
        if (address < record_address + count * 16 && address + memory_size > record_address) {
            uint64_t offset = native_u64(program + 8), file_size = native_u64(program + 32);
            if (marker_offset < offset || marker_offset - offset > file_size ||
                bytes > file_size - (marker_offset - offset) ||
                marker_offset - offset > UINT64_MAX - 32 ||
                address > UINT64_MAX - (marker_offset - offset) - 32 ||
                address + (marker_offset - offset) + 32 != record_address)
                return 0;
        }
    }
    size_t mapped_dynamic = 0;
    if (dynamic_count &&
        (!virtual_file_range(data, size, programs, program_stride, program_count,
                             dynamic_address, dynamic_size, &mapped_dynamic) ||
         mapped_dynamic != dynamic_offset))
        return 0;
    uint64_t rela_address = 0, rela_size = 0, rela_stride = 0;
    uint64_t plt_address = 0, plt_size = 0, plt_kind = 0;
    uint64_t dynamic_symbols = 0, dynamic_symbol_stride = 0;
    uint64_t dynamic_hash = 0, dynamic_strings = 0, dynamic_strings_size = 0;
    int symbolic = 0;
    unsigned seen = 0;
    int ended = !dynamic_count;
    for (uint64_t pos = 0; pos < dynamic_size; pos += 16) {
        const unsigned char *entry = data + (size_t)(dynamic_offset + pos);
        uint64_t tag = native_u64(entry), value = native_u64(entry + 8);
        if (!tag) {
            ended = 1;
            break;
        }
        unsigned bit = tag == 7 ? 1 : tag == 8 ? 2 : tag == 9 ? 4 :
                       tag == 23 ? 8 : tag == 2 ? 16 : tag == 20 ? 32 :
                       tag == 6 ? 64 : tag == 11 ? 128 :
                       tag == 4 ? 256 : tag == 5 ? 512 : tag == 10 ? 1024 :
                       tag == 16 ? 2048 : 0;
        if (bit && (seen & bit))
            return 0;
        seen |= bit;
        if (tag == 7) rela_address = value;
        else if (tag == 8) rela_size = value;
        else if (tag == 9) rela_stride = value;
        else if (tag == 23) plt_address = value;
        else if (tag == 2) plt_size = value;
        else if (tag == 20) plt_kind = value;
        else if (tag == 6) dynamic_symbols = value;
        else if (tag == 11) dynamic_symbol_stride = value;
        else if (tag == 4) dynamic_hash = value;
        else if (tag == 5) dynamic_strings = value;
        else if (tag == 10) dynamic_strings_size = value;
        else if (tag == 16) symbolic = 1;
        else if ((tag >= 17 && tag <= 19) || (tag >= 35 && tag <= 37) ||
                 (tag >= 0x6000000f && tag <= 0x60000012))
            return 0;
    }
    if (!ended || ((rela_size || plt_size) && rela_stride != 24) ||
        (rela_size % 24) || (plt_size % 24) || (plt_size && plt_kind != 7))
        return 0;
    uint64_t lengths[2] = {rela_size, plt_size};
    size_t offsets[2] = {0, 0};
    if ((rela_size && !virtual_file_range(data, size, programs, program_stride, program_count,
                                          rela_address, rela_size, &offsets[0])) ||
        (plt_size && !virtual_file_range(data, size, programs, program_stride, program_count,
                                         plt_address, plt_size, &offsets[1])))
        return 0;
    for (unsigned i = 0; i < 2; ++i) {
        for (uint64_t pos = 0; pos < lengths[i]; pos += 24) {
            const unsigned char *entry = data + offsets[i] + (size_t)pos;
            uint64_t address = native_u64(entry), info = native_u64(entry + 8);
            uint32_t relocation = (uint32_t)info;
            uint64_t width;
            int arm64 = machine == VO4_ELF_AARCH64;
            if (relocation == (arm64 ? 1024u : 5u)) {
                uint64_t index = info >> 32;
                size_t symbol_offset;
                if (!index || dynamic_symbol_stride != 24 ||
                    index > (UINT64_MAX - dynamic_symbols) / 24 ||
                    !virtual_file_range(data, size, programs, program_stride, program_count,
                                        dynamic_symbols + index * 24, 24, &symbol_offset))
                    return 0;
                width = native_u64(data + symbol_offset + 16);
            } else if (arm64) {
                switch (relocation) {
                case 0: width = 0; break;
                case 257: case 260: case 1025: case 1026: case 1027: case 1028:
                case 1029: case 1030: case 1032: width = 8; break;
                case 258: case 261: width = 4; break;
                case 259: case 262: width = 2; break;
                case 1031: width = 16; break;
                default: return 0;
                }
            } else {
                switch (relocation) {
                case 0: width = 0; break;
                case 1: case 6: case 7: case 8: case 16: case 17: case 18: case 37: case 38:
                    width = 8; break;
                case 2: case 10: case 11: width = 4; break;
                case 12: case 13: width = 2; break;
                case 14: case 15: width = 1; break;
                case 36: width = 16; break;
                default: return 0;
                }
            }
            if (width > UINT64_MAX - address)
                return 0;
            if (!width || address >= record_address + count * 16 ||
                address + width <= record_address)
                continue;
            if (address < record_address || (address - record_address) % 8 || type != 3 ||
                !((relocation == (arm64 ? 1027u : 8u) && !(info >> 32)) ||
                  (symbolic && relocation == (arm64 ? 257u : 1u) &&
                   (info >> 32) && !native_u64(entry + 16))))
                return 0;
        }
    }
    for (size_t i = 0; i < count; ++i) {
        uint64_t values[2] = {0, 0};
        for (unsigned side = 0; side < 2; ++side) {
            size_t slot = i * 2 + side;
            uint64_t address = record_address + slot * 8;
            unsigned matches = 0;
            values[side] = native_u64(data + marker_offset + 32 + slot * 8);
            for (unsigned j = 0; j < 2; ++j) {
                for (uint64_t pos = 0; pos < lengths[j]; pos += 24) {
                    const unsigned char *entry = data + offsets[j] + (size_t)pos;
                    if (native_u64(entry) == address) {
                        uint64_t info = native_u64(entry + 8);
                        if (info >> 32) {
                            if (!symbolic_provider_value(data, size, programs, program_stride, program_count,
                                                         dynamic_hash, dynamic_symbols, dynamic_symbol_stride,
                                                         dynamic_strings, dynamic_strings_size, info >> 32,
                                                         &values[side]))
                                return 0;
                        } else {
                            values[side] = native_u64(entry + 16);
                        }
                        ++matches;
                    }
                }
            }
            if ((type == 3 && matches != 1) || (type == 2 && matches))
                return 0;
        }
        if (!values[0] || values[0] != values[1])
            return 0;
    }
    return 1;
}

int native_verify_linux_origins(const unsigned char *data, size_t size,
                                const unsigned char marker[32], size_t count) {
    return native_verify_linux_origins_for_machine(data, size, marker, count, VO4_ELF_MACHINE);
}
