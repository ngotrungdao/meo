/* Reuse the backend fixture's allocator ledger and native-library stubs.
   Only ask Clang to print the phases for a large unit list. */
#define wmain unused_allocation_entry
#include "windows_clang_backend_allocation_probe.c"
#undef wmain

int wmain(int argc, wchar_t **argv) {
    enum { CAP = 32768, COUNT = 384 };
    static wchar_t command[CAP], response[CAP], clang[CAP], linker[CAP], sysroot[CAP];
    const wchar_t *files[COUNT];
    MeoWindowsClang tool;
    MeoClangStage *stage = NULL;
    if (argc != 3 || !probe_toolchain(&tool, clang, linker, sysroot, CAP) ||
        !meo_windows_clang_native_command(&tool, command, CAP, argv[1], NULL,
                                          NULL, 0, L"unused.exe", 0, 1) ||
        wcslen(command) + 32 >= CAP || !meo_clang_stage_create(&stage)) return 1;
    const wchar_t *root = meo_clang_stage_path(stage);
    for (size_t i = 0; i < COUNT; ++i) files[i] = argv[2];
    meo_link_units.files = files;
    meo_link_units.count = 1;
    wcscat(command, L" -ccc-print-phases");
    size_t base = wcslen(command);
    int ok = append_c_units(command, CAP, MEO_BUILD_PROFILE_NORMAL, root, response) && !*response;
    size_t direct = base + COUNT * (wcslen(command) - base) + 1;
    command[base] = 0;
    meo_link_units.count = COUNT;
    WIN32_FILE_ATTRIBUTE_DATA file;
    unsigned long status;
    if (ok) ok = direct > CAP &&
        append_c_units(command, CAP, MEO_BUILD_PROFILE_NORMAL, root, response) &&
        *response && GetFileAttributesExW(response, GetFileExInfoStandard, &file);
    if (ok) {
        printf("%zu %zu %lu\n", direct, wcslen(command) + 1, file.nFileSizeLow);
        ok = meo_windows_clang_run(clang, command, root, &status) && !status;
    }
    if (!remove_file(response)) ok = 0;
    *response = 0;
    /* Force the same path with a small command buffer and one real debug
       object. Prove Clang can open the Unicode path and consume the file. */
    meo_link_units.count = 1;
    if (ok) ok = meo_wide_format(command, CAP, L"\"%ls\" --no-default-config -c -o \"%ls\"",
                                  clang, argv[1]) > 0;
    if (ok) {
        size_t limit = wcslen(command) + wcslen(root) + 32;
        ok = limit < CAP && append_c_units(command, limit, MEO_BUILD_PROFILE_DEBUG, root, response) &&
             *response && meo_windows_clang_run(clang, command, root, &status) && !status &&
             GetFileAttributesExW(argv[1], GetFileExInfoStandard, &file) && file.nFileSizeLow;
    }
    meo_link_units = (NativeUnits){0};
    if (!remove_file(response)) ok = 0;
    if (!meo_clang_stage_release(stage)) ok = 0;
    return ok && !live && !invalid ? 0 : 1;
}
