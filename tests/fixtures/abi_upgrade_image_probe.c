/* Test-only constructor linked beside, never into, the frozen ABI client object.
 * Inspect the address of an actual import; never load the expected library. */
#ifndef _WIN32
#define _GNU_SOURCE
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
__declspec(dllimport) uint32_t vo4_p7_exports_abi_version(void);
#else
#include <dlfcn.h>
extern uint32_t vo4_p7_exports_abi_version(void);
#endif

static void probe_failed(void) {
    fputs("ABI upgrade image probe failed\n", stderr);
    exit(86);
}

__attribute__((constructor)) static void report_loaded_image(void) {
    int additive;
#ifdef _WIN32
    HMODULE image = NULL;
    HMODULE added_image = NULL;
    FARPROC added;
    wchar_t wide_path[32768];
    char path[131072];
    DWORD length;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                           GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           (LPCWSTR)(uintptr_t)&vo4_p7_exports_abi_version, &image))
        probe_failed();
    length = GetModuleFileNameW(image, wide_path, 32768);
    if (!length || length >= 32768 ||
        !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_path, -1,
                             path, sizeof(path), NULL, NULL))
        probe_failed();
    added = GetProcAddress(image, "vo4_p7_exports_additive");
    additive = 0;
    if (added) {
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                               GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCWSTR)(uintptr_t)added, &added_image))
            probe_failed();
        additive = added_image == image;
    }
#else
    Dl_info info, added_info;
    void *image, *added;
    const char *path;
    if (!dladdr((void *)(uintptr_t)&vo4_p7_exports_abi_version, &info) || !info.dli_fname)
        probe_failed();
    path = info.dli_fname;
    /* NOLOAD is essential: a successful probe must not introduce a new image. */
    image = dlopen(path, RTLD_LAZY | RTLD_NOLOAD);
    if (!image)
        probe_failed();
    added = dlsym(image, "vo4_p7_exports_additive");
    additive = added && dladdr(added, &added_info) &&
               added_info.dli_fbase == info.dli_fbase;
    if (dlclose(image))
        probe_failed();
#endif
    printf("ABI_UPGRADE_IMAGE=%s\nABI_UPGRADE_ADDITIVE=%d\n", path, additive);
}
