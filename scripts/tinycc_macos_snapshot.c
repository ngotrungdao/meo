/* Included by the macOS TinyCC build to accept Vo4's anonymous snapshots. */
#include <sys/mman.h>
#include <sys/stat.h>

static uint32_t vo4_snapshot_u32(const unsigned char *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 |
           (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int vo4_snapshot_range(size_t size, uint64_t offset, uint64_t length)
{
    return offset <= size && length <= size - (size_t)offset;
}

ST_FUNC int vo4_macho_load_snapshot(TCCState *s1, int fd, size_t size)
{
    struct stat info;
    unsigned char *data = MAP_FAILED;
    const unsigned char *symtab = NULL, *dysymtab = NULL;
    const char *install_name = NULL;
    size_t position = 32, end;
    uint32_t ncmds, cmdsize, symoff, nsyms, stroff, strsize, first, count, i;
    int result = -1;

    if (size < 32 || fstat(fd, &info) || info.st_size < 0 ||
        (uint64_t)info.st_size < size)
        goto cleanup;
    data = mmap(NULL, size, PROT_READ, MAP_SHARED, fd, 0);
    if (data == MAP_FAILED)
        goto cleanup;
    if (vo4_snapshot_u32(data) != MH_MAGIC_64 ||
#ifdef TCC_TARGET_X86_64
        vo4_snapshot_u32(data + 4) != CPU_TYPE_X86_64 ||
#else
        vo4_snapshot_u32(data + 4) != CPU_TYPE_ARM64 ||
#endif
        vo4_snapshot_u32(data + 12) != MH_DYLIB)
        goto cleanup;
    ncmds = vo4_snapshot_u32(data + 16);
    cmdsize = vo4_snapshot_u32(data + 20);
    if (ncmds > cmdsize / 8 || !vo4_snapshot_range(size, 32, cmdsize))
        goto cleanup;
    end = 32 + (size_t)cmdsize;
    for (i = 0; i < ncmds; ++i) {
        const unsigned char *cmd;
        uint32_t kind, length;
        if (end - position < 8)
            goto cleanup;
        cmd = data + position;
        kind = vo4_snapshot_u32(cmd);
        length = vo4_snapshot_u32(cmd + 4);
        if (length < 8 || (length & 7) || length > end - position)
            goto cleanup;
        if (kind == LC_SYMTAB) {
            if (symtab || length != 24)
                goto cleanup;
            symtab = cmd;
        } else if (kind == LC_DYSYMTAB) {
            if (dysymtab || length != 80)
                goto cleanup;
            dysymtab = cmd;
        } else if (kind == LC_ID_DYLIB) {
            uint32_t offset;
            if (install_name || length < 24)
                goto cleanup;
            offset = vo4_snapshot_u32(cmd + 8);
            if (offset < 24 || offset >= length || !cmd[offset] ||
                !memchr(cmd + offset, 0, length - offset))
                goto cleanup;
            install_name = (const char *)cmd + offset;
        } else if (kind == LC_REEXPORT_DYLIB) {
            goto cleanup;
        }
        position += length;
    }
    if (position != end || !symtab || !dysymtab || !install_name)
        goto cleanup;
    symoff = vo4_snapshot_u32(symtab + 8);
    nsyms = vo4_snapshot_u32(symtab + 12);
    stroff = vo4_snapshot_u32(symtab + 16);
    strsize = vo4_snapshot_u32(symtab + 20);
    first = vo4_snapshot_u32(dysymtab + 16);
    count = vo4_snapshot_u32(dysymtab + 20);
    if (!vo4_snapshot_range(size, symoff, (uint64_t)nsyms * 16) ||
        !vo4_snapshot_range(size, stroff, strsize) || first > nsyms ||
        count > nsyms - first)
        goto cleanup;
    for (i = 0; i < count; ++i) {
        uint32_t offset = vo4_snapshot_u32(data + symoff + (size_t)(first + i) * 16);
        if (offset >= strsize || !memchr(data + stroff + offset, 0, strsize - offset))
            goto cleanup;
    }
    if (!tcc_add_dllref(s1, install_name, 0)->found)
        for (i = 0; i < count; ++i) {
            uint32_t offset = vo4_snapshot_u32(data + symoff + (size_t)(first + i) * 16);
            set_elf_sym(s1->dynsymtab_section, 0, 0,
                        ELFW(ST_INFO)(STB_GLOBAL, STT_NOTYPE), 0, SHN_UNDEF,
                        (const char *)data + stroff + offset);
        }
    result = 0;
cleanup:
    if (data != MAP_FAILED && munmap(data, size))
        result = -1;
    if (result)
        tcc_error_noabort("invalid Vo4 Mach-O snapshot");
    return result;
}
