#include "api.h"
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct NativeAllocation {
    void *pointer;
    void *base;
    int guarded;
} NativeAllocation;

static NativeAllocation allocations[64];
static int64_t active;

static void mark(char event) {
    FILE *file = fopen("native_string_events", "ab");
    if (!file || fputc(event, file) == EOF || fclose(file))
        ExitProcess(97);
}

void *native_get(int64_t mode) {
    static const unsigned char data[][8] = {
        {0},
        {'a', 'b', 'c', 0},
        {'c', 'a', 'f', 0xc3, 0xa9, 0},
        {0},
        {'a', 'b', 'c'},
        {0xc0, 0xaf, 0},
        {'x', 0xe2, '(', 0xa1, 0},
        {'x', 0xe2, 0x82, 0},
        {0xed, 0xa0, 0x80, 0},
        {0xf4, 0x90, 0x80, 0x80, 0},
        {0xf4, 0x8f, 0xbf, 0xbf, 0},
        {'a', 'b', 'c'},
        {'a', 0},
        {0xe0, 0x80, 0x80, 0},
        {0xf0, 0x80, 0x80, 0x80, 0},
        {0xf5, 0x80, 0x80, 0x80, 0},
        {0x80, 0},
        {'a', 0, 0xff}
    };
    static const size_t lengths[] = {0, 4, 6, 1, 3, 3, 5, 4, 4, 5, 5, 3, 2, 4, 5, 5, 2, 3};
    if (mode == 0)
        return NULL;
    if (mode < 0 || (size_t)mode >= sizeof(lengths) / sizeof(lengths[0]))
        ExitProcess(97);
    int slot = 0;
    while (slot < 64 && allocations[slot].pointer)
        ++slot;
    if (slot == 64)
        ExitProcess(97);
    size_t length = lengths[mode];
    int guarded = mode == 11 || mode == 12;
    void *base;
    unsigned char *pointer;
    if (guarded) {
        SYSTEM_INFO info;
        DWORD previous;
        GetSystemInfo(&info);
        size_t page = info.dwPageSize;
        base = VirtualAlloc(NULL, page * 2, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
        if (!base)
            ExitProcess(97);
        if (!VirtualProtect((unsigned char *)base + page, page, PAGE_NOACCESS, &previous))
            ExitProcess(97);
        pointer = (unsigned char *)base + page - length;
    } else {
        base = malloc(length);
        if (!base)
            return NULL;
        pointer = base;
    }
    memcpy(pointer, data[mode], length);
    allocations[slot] = (NativeAllocation){pointer, base, guarded};
    ++active;
    mark('O');
    return pointer;
}

void native_release(void *pointer) {
    int slot = 0;
    while (slot < 64 && allocations[slot].pointer != pointer)
        ++slot;
    if (slot == 64 || !pointer)
        ExitProcess(97);
    NativeAllocation allocation = allocations[slot];
    allocations[slot] = (NativeAllocation){0};
    --active;
    mark('C');
    if (allocation.guarded) {
        if (!VirtualFree(allocation.base, 0, MEM_RELEASE))
            ExitProcess(97);
    } else {
        free(allocation.base);
    }
}

void native_mutate(void *pointer) {
    if (!pointer)
        ExitProcess(97);
    ((unsigned char *)pointer)[0] = 'X';
}

int64_t native_active(void) {
    return active;
}
