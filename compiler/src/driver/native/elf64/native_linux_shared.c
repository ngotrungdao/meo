#include "native_linux_shared.h"
#include "native_elf_machine.h"
#include <stdint.h>
#include <string.h>

typedef struct {
    const unsigned char *data;
    size_t size;
    uint64_t programs;
    unsigned stride, count;
} SharedElf;

static int mapped(const SharedElf *elf, uint64_t address, uint64_t length,
                  unsigned flags, size_t *result) {
    if (!length || length > UINT64_MAX - address)
        return 0;
    unsigned matches = 0;
    for (unsigned i = 0; i < elf->count; ++i) {
        const unsigned char *p = elf->data + (size_t)elf->programs + (size_t)i * elf->stride;
        if (native_u32(p) != 1)
            continue;
        uint64_t offset = native_u64(p + 8), start = native_u64(p + 16);
        uint64_t filesz = native_u64(p + 32), memsz = native_u64(p + 40);
        if (!native_in_range(elf->size, offset, filesz) || filesz > memsz ||
            memsz > UINT64_MAX - start)
            return 0;
        if (address < start + memsz && start < address + length) {
            if (address < start || address - start > filesz ||
                length > filesz - (address - start) ||
                (native_u32(p + 4) & flags) != flags)
                return 0;
            *result = (size_t)(offset + (address - start));
            ++matches;
        }
    }
    return matches == 1;
}

static uint32_t sysv_hash(const char *name) {
    uint32_t hash = 0;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
        hash = (hash << 4) + *p;
        uint32_t high = hash & 0xf0000000u;
        if (high)
            hash ^= high >> 24;
        hash &= ~high;
    }
    return hash;
}

static uint32_t gnu_hash(const char *name) {
    uint32_t hash = 5381;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p)
        hash = hash * 33 + *p;
    return hash;
}

static int shared_symbol_count(const SharedElf *elf, uint64_t symaddr, uint64_t hash,
                               int gnu, uint64_t *result) {
    size_t offset;
    if (!mapped(elf, hash, gnu ? 16 : 8, 4, &offset))
        return 0;
    const unsigned char *header = elf->data + offset;
    uint32_t buckets = native_u32(header);
    if (!buckets)
        return 0;
    uint64_t bucket_bytes = (uint64_t)buckets * 4;
    if (!gnu) {
        uint32_t chains = native_u32(header + 4);
        uint64_t chain_bytes = (uint64_t)chains * 4;
        if (!chains || hash > UINT64_MAX - 8 - bucket_bytes ||
            hash + 8 + bucket_bytes > UINT64_MAX - chain_bytes ||
            !mapped(elf, hash + 8, bucket_bytes + chain_bytes, 4, &offset))
            return 0;
        *result = chains;
        return 1;
    }
    uint32_t first = native_u32(header + 4), bloom_size = native_u32(header + 8);
    uint64_t bloom_bytes = (uint64_t)bloom_size * 8;
    if (!bloom_size || (bloom_size & (bloom_size - 1)) || native_u32(header + 12) >= 32 ||
        hash > UINT64_MAX - 16 - bloom_bytes ||
        hash + 16 + bloom_bytes > UINT64_MAX - bucket_bytes ||
        !mapped(elf, hash + 16, bloom_bytes + bucket_bytes, 4, &offset))
        return 0;
    const unsigned char *table = elf->data + offset + (size_t)bloom_bytes;
    uint32_t last = 0;
    for (uint32_t i = 0; i < buckets; ++i) {
        uint32_t index = native_u32(table + (size_t)i * 4);
        if (index && index < first)
            return 0;
        if (index > last)
            last = index;
    }
    if (!last) {
        *result = first;
        return first != 0;
    }
    uint64_t chain = hash + 16 + bloom_bytes + bucket_bytes;
    for (uint64_t index = last; index < UINT32_MAX; ++index) {
        uint64_t delta = (index - first) * 4, symbol_delta = index * 24;
        size_t symbol;
        if (delta > UINT64_MAX - chain || symbol_delta > UINT64_MAX - symaddr ||
            !mapped(elf, chain + delta, 4, 4, &offset) ||
            !mapped(elf, symaddr + symbol_delta, 24, 4, &symbol))
            return 0;
        if (native_u32(elf->data + offset) & 1) {
            *result = index + 1;
            return 1;
        }
    }
    return 0;
}

typedef struct {
    SharedElf elf;
    size_t symbols, strings, versions;
    uint64_t symbol_count, string_size;
    uint64_t hash, verdef, verdef_count;
    int gnu, has_versions;
} SharedSymbols;

static int defined_version(const SharedSymbols *shared, uint16_t version) {
    uint64_t address = shared->verdef;
    if (!address || !shared->verdef_count || shared->verdef_count > shared->elf.size / 20)
        return 0;
    for (uint64_t i = 0; i < shared->verdef_count; ++i) {
        size_t offset, auxiliary;
        if (!mapped(&shared->elf, address, 20, 4, &offset))
            return 0;
        const unsigned char *entry = shared->elf.data + offset;
        uint32_t aux = native_u32(entry + 12), next = native_u32(entry + 16);
        if (native_u16(entry) != 1 || !native_u16(entry + 6) || aux < 20 ||
            aux > UINT64_MAX - address || !mapped(&shared->elf, address + aux, 8, 4, &auxiliary))
            return 0;
        uint32_t name = native_u32(shared->elf.data + auxiliary);
        if (name >= shared->string_size ||
            !memchr(shared->elf.data + shared->strings + name, 0,
                    (size_t)(shared->string_size - name)))
            return 0;
        if ((native_u16(entry + 4) & 0x7fff) == version)
            return 1;
        if (i + 1 == shared->verdef_count || next < 20 || next > UINT64_MAX - address)
            return 0;
        address += next;
    }
    return 0;
}

static int inspect_entry(const SharedSymbols *shared, uint32_t index, NativeSymbol *wanted,
                         int *found) {
    if (index >= shared->symbol_count)
        return 0;
    const unsigned char *entry = shared->elf.data + shared->symbols + (size_t)index * 24;
    uint32_t name_offset = native_u32(entry);
    if (name_offset >= shared->string_size)
        return 0;
    const char *name = (const char *)shared->elf.data + shared->strings + name_offset;
    if (!memchr(name, 0, (size_t)(shared->string_size - name_offset)))
        return 0;
    unsigned binding = entry[4] >> 4, visibility = entry[5] & 3;
    uint16_t version = shared->has_versions ?
        native_u16(shared->elf.data + shared->versions + (size_t)index * 2) : 1;
    uint16_t section = native_u16(entry + 6);
    if (strcmp(name, wanted->name) || (binding != 1 && binding != 2 && binding != 10) ||
        (visibility != 0 && visibility != 3) || !section || section >= 0xff00 ||
        (version & 0x8000) || !(version & 0x7fff))
        return 1;
    if ((version & 0x7fff) > 1 && !defined_version(shared, version & 0x7fff))
        return 0;
    size_t position;
    uint64_t value = native_u64(entry + 8), length = native_u64(entry + 16);
    unsigned type = entry[4] & 15;
    int function = (type == 2 || type == 10) && value &&
                   mapped(&shared->elf, value, length ? length : 1, 1, &position);
    *found = 1;
    NativeSymbol entry_symbol = *wanted;
    entry_symbol.next = NULL;
    if (!native_record_definition(&entry_symbol, name, function))
        return 0;
    wanted->local_definitions = entry_symbol.local_definitions;
    return 1;
}

static int lookup(const SharedSymbols *shared, NativeSymbol *wanted) {
    const SharedElf *elf = &shared->elf;
    size_t offset;
    if (!mapped(elf, shared->hash, shared->gnu ? 16 : 8, 4, &offset))
        return 0;
    const unsigned char *header = elf->data + offset;
    uint32_t buckets = native_u32(header);
    if (!buckets)
        return 0;
    uint32_t index, hash;
    uint64_t chain;
    if (shared->gnu) {
        uint32_t first = native_u32(header + 4), bloom_size = native_u32(header + 8);
        uint32_t shift = native_u32(header + 12);
        uint64_t bloom_bytes = (uint64_t)bloom_size * 8, bucket_bytes = (uint64_t)buckets * 4;
        if (!bloom_size || (bloom_size & (bloom_size - 1)) ||
            shift >= 32 || first > shared->symbol_count ||
            shared->hash > UINT64_MAX - 16 - bloom_bytes ||
            shared->hash + 16 + bloom_bytes > UINT64_MAX - bucket_bytes)
            return 0;
        uint64_t bloom = shared->hash + 16, bucket = bloom + bloom_bytes;
        chain = bucket + bucket_bytes;
        hash = gnu_hash(wanted->name);
        if (!mapped(elf, bloom + ((uint64_t)(hash / 64) % bloom_size) * 8, 8, 4, &offset))
            return 0;
        uint64_t word = native_u64(elf->data + offset);
        uint64_t mask = (UINT64_C(1) << (hash % 64)) | (UINT64_C(1) << ((hash >> shift) % 64));
        if ((word & mask) != mask)
            return 1;
        if (!mapped(elf, bucket + (uint64_t)(hash % buckets) * 4, 4, 4, &offset))
            return 0;
        index = native_u32(elf->data + offset);
        if (!index)
            return 1;
        if (index < first)
            return 0;
        for (; index < shared->symbol_count; ++index) {
            uint64_t delta = (uint64_t)(index - first) * 4;
            if (delta > UINT64_MAX - chain || !mapped(elf, chain + delta, 4, 4, &offset))
                return 0;
            uint32_t value = native_u32(elf->data + offset);
            if ((value | 1) == (hash | 1)) {
                int found = 0;
                if (!inspect_entry(shared, index, wanted, &found))
                    return 0;
                if (found)
                    return 1;
            }
            if (value & 1)
                return 1;
        }
        return 0;
    }
    uint32_t chains = native_u32(header + 4);
    uint64_t bucket_bytes = (uint64_t)buckets * 4;
    if (chains != shared->symbol_count || shared->hash > UINT64_MAX - 8 - bucket_bytes)
        return 0;
    uint64_t bucket = shared->hash + 8;
    chain = bucket + bucket_bytes;
    hash = sysv_hash(wanted->name);
    if (!mapped(elf, bucket + (uint64_t)(hash % buckets) * 4, 4, 4, &offset))
        return 0;
    index = native_u32(elf->data + offset);
    for (uint32_t steps = 0; index && steps < chains; ++steps) {
        int found = 0;
        if (!inspect_entry(shared, index, wanted, &found))
            return 0;
        if (found)
            return 1;
        if (index >= chains || (uint64_t)index * 4 > UINT64_MAX - chain ||
            !mapped(elf, chain + (uint64_t)index * 4, 4, 4, &offset))
            return 0;
        index = native_u32(elf->data + offset);
    }
    return index == 0;
}

static int inspect_shared(const unsigned char *data, size_t size, NativeSymbol *symbols,
                          const char **soname, unsigned machine, unsigned char *isolate,
                          NativeSymbol *exports, const char *expected_soname) {
    if (soname)
        *soname = NULL;
    if (size < 64 || memcmp(data, "\177ELF", 4) || data[4] != 2 || data[5] != 1 ||
        data[6] != 1 || native_u16(data + 16) != 3 || native_u16(data + 18) != machine ||
        native_u32(data + 20) != 1 || native_u16(data + 52) < 64)
        return 0;
    SharedSymbols shared = {0};
    shared.elf = (SharedElf){data, size, native_u64(data + 32),
                             native_u16(data + 54), native_u16(data + 56)};
    SharedElf *elf = &shared.elf;
    if (elf->stride < 56 || !elf->count ||
        !native_in_range(size, elf->programs, (uint64_t)elf->stride * elf->count))
        return 0;
    uint64_t dynamic_addr = 0, dynamic_size = 0, dynamic_offset = 0;
    unsigned dynamic_count = 0;
    for (unsigned i = 0; i < elf->count; ++i) {
        const unsigned char *p = data + (size_t)elf->programs + (size_t)i * elf->stride;
        if (native_u32(p) == 2) {
            dynamic_addr = native_u64(p + 16);
            dynamic_offset = native_u64(p + 8);
            dynamic_size = native_u64(p + 32);
            if (++dynamic_count != 1 || !dynamic_size || dynamic_size % 16 ||
                dynamic_size > native_u64(p + 40) || !native_in_range(size, dynamic_offset, dynamic_size))
                return 0;
        }
    }
    size_t dynamic;
    if (dynamic_count != 1 || !mapped(elf, dynamic_addr, dynamic_size, 4, &dynamic) ||
        dynamic != dynamic_offset)
        return 0;
    uint64_t symaddr = 0, straddr = 0, strsize = 0, syment = 0, sysv = 0, gnu = 0, versions = 0;
    uint64_t soname_offset = 0;
    unsigned seen = 0;
    int ended = 0;
    for (uint64_t pos = 0; pos < dynamic_size; pos += 16) {
        const unsigned char *entry = data + dynamic + (size_t)pos;
        uint64_t tag = native_u64(entry), value = native_u64(entry + 8);
        if (!tag) { ended = 1; break; }
        unsigned bit = tag == 6 ? 1 : tag == 5 ? 2 : tag == 10 ? 4 : tag == 11 ? 8 :
                       tag == 4 ? 16 : tag == 0x6ffffef5 ? 32 : tag == 0x6ffffff0 ? 64 :
                       tag == 0x6ffffffc ? 128 : tag == 0x6ffffffd ? 256 :
                       tag == 14 ? 512 : 0;
        if (bit && (seen & bit))
            return 0;
        seen |= bit;
        if (tag == 6) symaddr = value;
        else if (tag == 5) straddr = value;
        else if (tag == 10) strsize = value;
        else if (tag == 11) syment = value;
        else if (tag == 4) sysv = value;
        else if (tag == 0x6ffffef5) gnu = value;
        else if (tag == 0x6ffffff0) versions = value;
        else if (tag == 0x6ffffffc) shared.verdef = value;
        else if (tag == 0x6ffffffd) shared.verdef_count = value;
        else if (tag == 14) soname_offset = value;
        else if (tag == 0x6ffffffb && (value & 0x08000000))
            return 0;
    }
    if (!ended || (seen & 15) != 15 || !(seen & 48) ||
        (!!(seen & 128) != !!(seen & 256)) || syment != 24 || !strsize ||
        !mapped(elf, straddr, strsize, 4, &shared.strings) || data[shared.strings] != 0)
        return 0;
    if (seen & 512) {
        if (soname_offset >= strsize || !data[shared.strings + (size_t)soname_offset] ||
            !memchr(data + shared.strings + (size_t)soname_offset, 0,
                    (size_t)(strsize - soname_offset)))
            return 0;
        if (soname)
            *soname = (const char *)data + shared.strings + (size_t)soname_offset;
    }
    shared.gnu = !!(seen & 32);
    shared.hash = shared.gnu ? gnu : sysv;
    if (!shared_symbol_count(elf, symaddr, shared.hash, shared.gnu, &shared.symbol_count) ||
        !mapped(elf, symaddr, shared.symbol_count * 24, 4, &shared.symbols))
        return 0;
    shared.string_size = strsize;
    shared.has_versions = !!(seen & 64);
    if (shared.has_versions &&
        !mapped(elf, versions, shared.symbol_count * 2, 4, &shared.versions))
        return 0;
    for (NativeSymbol *symbol = symbols; symbol; symbol = symbol->next)
        if (!lookup(&shared, symbol))
            return 0;
    if (isolate) {
        if (!(seen & 512) || strcmp((const char *)data + shared.strings + (size_t)soname_offset,
                                    expected_soname))
            return 0;
        for (uint64_t i = 0; i < shared.symbol_count; ++i) {
            const unsigned char *entry = data + shared.symbols + (size_t)i * 24;
            uint32_t name_offset = native_u32(entry);
            if (name_offset >= shared.string_size ||
                !memchr(data + shared.strings + name_offset, 0,
                        (size_t)(shared.string_size - name_offset)))
                return 0;
        }
        for (uint64_t i = 0; i < shared.symbol_count; ++i) {
            const unsigned char *entry = data + shared.symbols + (size_t)i * 24;
            const char *name = (const char *)data + shared.strings + native_u32(entry);
            for (NativeSymbol *symbol = exports; symbol; symbol = symbol->next) {
                if (strcmp(symbol->name, name) || !native_u16(entry + 6))
                    continue;
                if (symbol->linked_import || (entry[4] >> 4) != 1 ||
                    (entry[4] & 15) != 2 || (entry[5] & 3))
                    return 0;
                symbol->linked_import = 1;
            }
        }
        for (NativeSymbol *symbol = exports; symbol; symbol = symbol->next)
            if (!symbol->linked_import)
                return 0;
        for (uint64_t i = 0; i < shared.symbol_count; ++i) {
            unsigned char *entry = isolate + shared.symbols + (size_t)i * 24;
            const char *name = (const char *)data + shared.strings + native_u32(entry);
            unsigned binding = entry[4] >> 4;
            if ((binding == 1 || binding == 2) && native_u16(entry + 6) &&
                !native_matches_symbol(exports, name))
                entry[5] = (unsigned char)((entry[5] & ~3u) | 2u);
        }
    }
    return 1;
}

int native_inspect_linux_shared_soname_for_machine(const unsigned char *data, size_t size,
                                                   NativeSymbol *symbols, const char **soname,
                                                   unsigned machine) {
    return inspect_shared(data, size, symbols, soname, machine, NULL, NULL, NULL);
}

int native_isolate_linux_shared_symbols(unsigned char *data, size_t size, NativeSymbol *exports,
                                        const char *expected_soname, unsigned machine) {
    return exports && inspect_shared(data, size, NULL, NULL, machine, data, exports, expected_soname);
}

int native_inspect_linux_shared_soname(const unsigned char *data, size_t size,
                                       NativeSymbol *symbols, const char **soname) {
    return native_inspect_linux_shared_soname_for_machine(data, size, symbols, soname, VO4_ELF_MACHINE);
}

int native_inspect_linux_shared(const unsigned char *data, size_t size, NativeSymbol *symbols) {
    return native_inspect_linux_shared_soname(data, size, symbols, NULL);
}
