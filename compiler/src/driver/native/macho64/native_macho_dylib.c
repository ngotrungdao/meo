#include "native_macho_dylib.h"
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint64_t address, size;
    int executable;
} MachSection;

static uint32_t big_u32(const unsigned char *data) {
    return (uint32_t)data[0] << 24 | (uint32_t)data[1] << 16 |
           (uint32_t)data[2] << 8 | data[3];
}

static int select_macho_slice(const unsigned char **data, size_t *size, unsigned cpu,
                              int allow_other_subtypes) {
    const unsigned char *image = *data;
    if (*size < 8 || big_u32(image) != 0xcafebabeu)
        return 1;
    uint32_t count = big_u32(image + 4), subtype = cpu == 0x01000007u ? 3u : 0u;
    if (count > (*size - 8) / 20)
        return 0;
    size_t selected = 0, selected_size = 0;
    unsigned matches = 0;
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char *entry = image + 8 + (size_t)i * 20;
        uint32_t offset = big_u32(entry + 8), length = big_u32(entry + 12);
        uint32_t align = big_u32(entry + 16);
        if (align >= 32 || (offset & (((uint32_t)1 << align) - 1)) ||
            offset < 8 + (uint64_t)count * 20 || !length ||
            !native_in_range(*size, offset, length))
            return 0;
        if (big_u32(entry) == cpu) {
            if (big_u32(entry + 4) != subtype) {
                if (!allow_other_subtypes)
                    return 0;
                continue;
            }
            selected = offset;
            selected_size = length;
            ++matches;
        }
    }
    if (matches != 1)
        return 0;
    if (allow_other_subtypes) {
        for (uint32_t i = 0; i < count; ++i) {
            const unsigned char *entry = image + 8 + (size_t)i * 20;
            size_t offset = big_u32(entry + 8), length = big_u32(entry + 12);
            if (offset == selected && length == selected_size &&
                big_u32(entry) == cpu && big_u32(entry + 4) == subtype)
                continue;
            if (offset < selected + selected_size && selected < offset + length)
                return 0;
        }
    }
    *data = image + selected;
    *size = selected_size;
    return 1;
}

int native_select_macho_slice(const unsigned char **data, size_t *size, unsigned cpu) {
    return select_macho_slice(data, size, cpu, 0);
}

int native_select_macho_exact_slice(const unsigned char **data, size_t *size, unsigned cpu) {
    return select_macho_slice(data, size, cpu, 1);
}

int native_inspect_macho_header_object(const unsigned char *data, size_t size, unsigned cpu,
                                       NativeSymbol *symbols) {
    if (size < 32 || native_u32(data) != 0xfeedfacf || native_u32(data + 4) != cpu ||
        (native_u32(data + 8) & 0x00ffffffu) != (cpu == 0x01000007u ? 3u : 0u) ||
        native_u32(data + 12) != 1)
        return 0;
    uint32_t count = native_u32(data + 16), commands = native_u32(data + 20);
    if (count > commands / 8 || !native_in_range(size, 32, commands))
        return 0;
    const unsigned char *symtab = NULL;
    size_t position = 32, end = 32 + (size_t)commands;
    for (uint32_t i = 0; i < count; ++i) {
        if (end - position < 8)
            return 0;
        const unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (length < 8 || (length & 7) || length > end - position)
            return 0;
        if (kind == 2) {
            if (symtab || length != 24)
                return 0;
            symtab = command;
        }
        position += length;
    }
    if (position != end || !symtab)
        return 0;
    uint32_t offset = native_u32(symtab + 8), entries = native_u32(symtab + 12);
    uint32_t strings = native_u32(symtab + 16), strings_size = native_u32(symtab + 20);
    if (!native_in_range(size, offset, (uint64_t)entries * 16) ||
        !native_in_range(size, strings, strings_size))
        return 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        int found = 0, defined = 0;
        for (uint32_t i = 0; i < entries; ++i) {
            const unsigned char *entry = data + offset + (size_t)i * 16;
            uint32_t name_offset = native_u32(entry);
            if (name_offset >= strings_size)
                return 0;
            const char *name = (const char *)(data + strings + name_offset);
            if (!memchr(name, 0, strings_size - name_offset))
                return 0;
            if (*name != '_' || strcmp(name + 1, symbol->name) || (entry[4] & 0xe0))
                continue;
            if (entry[4] & 0x0e)
                defined = 1;
            else if ((entry[4] & 1) && !native_u64(entry + 8))
                found = 1;
        }
        if (!found || defined) {
            fprintf(stderr, "C header must declare '%s' as an external function, not define it inline or locally\n",
                    symbol->name);
            return 0;
        }
    }
    return 1;
}

static int uleb(const unsigned char *data, size_t size, size_t *position, uint64_t *value) {
    uint64_t result = 0;
    for (unsigned shift = 0; shift < 64; shift += 7) {
        if (*position >= size)
            return 0;
        unsigned byte = data[(*position)++];
        if (shift == 63 && (byte & 0x7e))
            return 0;
        result |= (uint64_t)(byte & 0x7f) << shift;
        if (!(byte & 0x80)) {
            *value = result;
            return 1;
        }
    }
    return 0;
}

static int export_matches(const unsigned char *trie, size_t size, const char *name, uint64_t address) {
    size_t position = 0, consumed = 0, length = strlen(name);
    for (size_t depth = 0; depth <= length; ++depth) {
        uint64_t terminal;
        if (!uleb(trie, size, &position, &terminal) || terminal > size - position)
            return 0;
        size_t end = position + (size_t)terminal;
        if (consumed == length) {
            uint64_t flags, value;
            return terminal && uleb(trie, end, &position, &flags) &&
                   !(flags & 0x1b) && uleb(trie, end, &position, &value) &&
                   position == end && value == address;
        }
        position = end;
        if (position >= size)
            return 0;
        unsigned children = trie[position++];
        size_t next = 0, advance = 0;
        unsigned matches = 0;
        for (unsigned i = 0; i < children; ++i) {
            size_t start = position;
            while (position < size && trie[position])
                ++position;
            if (position == size || position == start)
                return 0;
            size_t edge = position++ - start;
            uint64_t offset;
            if (!uleb(trie, size, &position, &offset) || offset >= size)
                return 0;
            if (edge <= length - consumed && !memcmp(trie + start, name + consumed, edge)) {
                ++matches;
                next = (size_t)offset;
                advance = edge;
            }
        }
        if (matches != 1)
            return 0;
        consumed += advance;
        position = next;
    }
    return 0;
}

int native_inspect_macho_dylib(const unsigned char *data, size_t size, unsigned cpu,
                               NativeSymbol *symbols, const char **install_name,
                               unsigned *current_version, unsigned *compatibility_version) {
    if (size < 32 || native_u32(data) != 0xfeedfacf || native_u32(data + 4) != cpu ||
        (native_u32(data + 8) & 0x00ffffffu) != (cpu == 0x01000007u ? 3u : 0u) ||
        native_u32(data + 12) != 6)
        return 0;
    uint32_t count = native_u32(data + 16), commands = native_u32(data + 20);
    if (count > commands / 8 || !native_in_range(size, 32, commands))
        return 0;
    const unsigned char *symtab = NULL, *dysymtab = NULL, *trie = NULL;
    size_t trie_size = 0, position = 32, end = 32 + (size_t)commands;
    const char *id = NULL;
    MachSection sections[256] = {{0}};
    unsigned section_count = 0, platform = 0;
    uint64_t base = 0;
    int have_base = 0;
    for (uint32_t i = 0; i < count; ++i) {
        if (end - position < 8)
            return 0;
        const unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (length < 8 || (length & 7) || length > end - position)
            return 0;
        if (kind == 0x19) {
            if (length < 72)
                return 0;
            uint64_t address = native_u64(command + 24), extent = native_u64(command + 32);
            uint64_t offset = native_u64(command + 40), bytes = native_u64(command + 48);
            uint32_t nsections = native_u32(command + 64), protection = native_u32(command + 60);
            if (nsections > (length - 72) / 80 || nsections > 255 - section_count ||
                extent > UINT64_MAX - address || bytes > extent || !native_in_range(size, offset, bytes))
                return 0;
            if (!memcmp(command + 8, "__TEXT\0", 7) && !offset && (protection & 4)) {
                if (have_base)
                    return 0;
                base = address;
                have_base = 1;
            }
            for (uint32_t j = 0; j < nsections; ++j) {
                const unsigned char *section = command + 72 + (size_t)j * 80;
                uint64_t start = native_u64(section + 32), span = native_u64(section + 40);
                uint32_t file_offset = native_u32(section + 48);
                uint32_t flags = native_u32(section + 64);
                if (start < address || start - address > extent || span > extent - (start - address))
                    return 0;
                if ((protection & 4) && (flags & 0x80000400u) &&
                    (file_offset < offset || file_offset - offset > bytes ||
                     span > bytes - (file_offset - offset)))
                    return 0;
                sections[++section_count] = (MachSection){start, span,
                    (protection & 4) && (flags & 0x80000400u)};
            }
        } else if (kind == 2) {
            if (symtab || length != 24)
                return 0;
            symtab = command;
        } else if (kind == 0xb) {
            if (dysymtab || length != 80)
                return 0;
            dysymtab = command;
        } else if (kind == 0xd) {
            if (id || length < 24)
                return 0;
            uint32_t offset = native_u32(command + 8);
            if (offset < 24 || offset >= length || !command[offset] ||
                !memchr(command + offset, 0, length - offset))
                return 0;
            id = (const char *)command + offset;
            *current_version = native_u32(command + 16);
            *compatibility_version = native_u32(command + 20);
        } else if (kind == 0x8000001fu) {
            return 0;
        } else if (kind == 0x80000033u || kind == 0x80000022u) {
            uint32_t offset, bytes;
            if (trie || (kind == 0x80000033u ? length != 16 : length != 48))
                return 0;
            offset = native_u32(command + (kind == 0x80000033u ? 8 : 40));
            bytes = native_u32(command + (kind == 0x80000033u ? 12 : 44));
            if (!bytes || !native_in_range(size, offset, bytes))
                return 0;
            trie = data + offset;
            trie_size = bytes;
        } else if (kind == 0x32) {
            if (length < 24 || native_u32(command + 8) != 1 || platform ||
                native_u32(command + 20) != (length - 24) / 8)
                return 0;
            platform = 1;
        } else if (kind == 0x24) {
            if (length != 16 || platform)
                return 0;
            platform = 1;
        } else if (kind == 0x25 || kind == 0x2f || kind == 0x30) {
            return 0;
        }
        position += length;
    }
    if (position != end || !id || !symtab || !dysymtab || !trie || !have_base || !platform)
        return 0;
    uint32_t symoff = native_u32(symtab + 8), nsyms = native_u32(symtab + 12);
    uint32_t stroff = native_u32(symtab + 16), strsize = native_u32(symtab + 20);
    uint32_t first = native_u32(dysymtab + 16), external = native_u32(dysymtab + 20);
    if (!native_in_range(size, symoff, (uint64_t)nsyms * 16) ||
        !native_in_range(size, stroff, strsize) || first > nsyms || external > nsyms - first)
        return 0;
    for (uint32_t i = 0; i < external; ++i) {
        const unsigned char *entry = data + symoff + (size_t)(first + i) * 16;
        uint32_t offset = native_u32(entry);
        if (offset >= strsize)
            return 0;
        const char *name = (const char *)data + stroff + offset;
        if (!memchr(name, 0, strsize - offset))
            return 0;
        if (*name != '_' || !native_matches_symbol(symbols, name + 1))
            continue;
        unsigned type = entry[4], section = entry[5];
        uint64_t address = native_u64(entry + 8);
        int function = !(type & 0xf0) && (type & 0x0f) == 0x0f && section &&
                       section <= section_count && sections[section].executable &&
                       address >= sections[section].address &&
                       address - sections[section].address < sections[section].size &&
                       address >= base && export_matches(trie, trie_size, name, address - base);
        if (!native_record_definition(symbols, name + 1, function))
            return 0;
    }
    *install_name = id;
    return 1;
}

typedef struct {
    size_t position, prefix;
    unsigned children;
} ExportFrame;

static int matches_export_prefix(NativeSymbol *symbols, const char *prefix, size_t length) {
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        size_t bytes = strlen(symbol->name);
        if (length <= bytes + 1 && (!length || prefix[0] == '_') &&
            (length <= 1 || !memcmp(prefix + 1, symbol->name, length - 1)))
            return 1;
    }
    return 0;
}

static int exact_exports(const unsigned char *trie, size_t size, NativeSymbol *symbols) {
    size_t max_length = 0, budget = 1, depth = 0, nodes = 0;
    char *name = NULL;
    ExportFrame *frames = NULL;
    int ok = 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next) {
        size_t length = strlen(symbol->name);
        if (length > SIZE_MAX - 2 || budget > SIZE_MAX - length - 1)
            return 0;
        if (length + 1 > max_length)
            max_length = length + 1;
        budget += length + 1;
        symbol->linked_import = 0;
        if (symbol->local_definitions != 1)
            return 0;
    }
    if (!max_length || max_length > SIZE_MAX / sizeof(*frames) - 1 ||
        !(name = malloc(max_length + 1)) ||
        !(frames = malloc((max_length + 1) * sizeof(*frames))))
        goto cleanup;
    frames[0] = (ExportFrame){0, 0, 0};
    for (;;) {
        ExportFrame *frame = &frames[depth];
        if (!frame->children) {
            size_t position = frame->position;
            uint64_t terminal;
            if (++nodes > budget || !uleb(trie, size, &position, &terminal) || terminal > size - position)
                goto cleanup;
            size_t end = position + (size_t)terminal;
            if (terminal) {
                uint64_t flags, address;
                name[frame->prefix] = 0;
                if (!uleb(trie, end, &position, &flags) || flags ||
                    !uleb(trie, end, &position, &address) || position != end ||
                    !frame->prefix || name[0] != '_')
                    goto cleanup;
                NativeSymbol *found = NULL;
                for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
                    if (!strcmp(name + 1, symbol->name)) {
                        found = symbol;
                        break;
                    }
                if (!found || found->linked_import)
                    goto cleanup;
                found->linked_import = 1;
            }
            position = end;
            if (position >= size)
                goto cleanup;
            frame->children = (unsigned)trie[position++] + 1;
            frame->position = position;
        }
        if (frame->children == 1) {
            if (!depth)
                break;
            --depth;
            continue;
        }
        --frame->children;
        size_t position = frame->position, start = position;
        while (position < size && trie[position])
            ++position;
        if (position == size || position == start || position - start > max_length - frame->prefix)
            goto cleanup;
        size_t length = position++ - start;
        uint64_t child;
        if (!uleb(trie, size, &position, &child) || child >= size)
            goto cleanup;
        memcpy(name + frame->prefix, trie + start, length);
        if (!matches_export_prefix(symbols, name, frame->prefix + length))
            goto cleanup;
        frame->position = position;
        frames[depth + 1] = (ExportFrame){(size_t)child, frame->prefix + length, 0};
        ++depth;
    }
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (!symbol->linked_import)
            goto cleanup;
    ok = 1;
cleanup:
    free(frames);
    free(name);
    return ok;
}

int native_verify_macho_dylib_exports(const unsigned char *data, size_t size, unsigned cpu,
                                     NativeSymbol *symbols, const char *expected_install_name) {
    const char *install_name;
    unsigned current, compatibility;
    if (!native_inspect_macho_dylib(data, size, cpu, symbols, &install_name, &current, &compatibility) ||
        strcmp(install_name, expected_install_name))
        return 0;
    size_t position = 32;
    uint32_t count = native_u32(data + 16);
    for (uint32_t i = 0; i < count; ++i) {
        const unsigned char *command = data + position;
        uint32_t kind = native_u32(command), length = native_u32(command + 4);
        if (kind == 0x80000033u || kind == 0x80000022u) {
            uint32_t offset = native_u32(command + (kind == 0x80000033u ? 8 : 40));
            uint32_t bytes = native_u32(command + (kind == 0x80000033u ? 12 : 44));
            return exact_exports(data + offset, bytes, symbols);
        }
        position += length;
    }
    return 0;
}
