#define WIN32_LEAN_AND_MEAN
#include "../../../../driver/common/native_units.h"
_Thread_local NativeUnits meo_link_units;
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "../../../../driver/host/windows/native_headers.h"

static int file_is_write_locked(const wchar_t *path) {
    HANDLE file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                              NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        CloseHandle(file);
        return 0;
    }
    return GetLastError() == ERROR_SHARING_VIOLATION;
}

int main(void) {
    const wchar_t *clang = _wgetenv(L"MEO_TEST_CLANG");
    const wchar_t *linker = _wgetenv(L"MEO_TEST_LINKER");
    const wchar_t *sysroot = _wgetenv(L"MEO_TEST_SYSROOT");
    const wchar_t *declarations_path = _wgetenv(L"MEO_TEST_DECLARATIONS");
    const wchar_t *symbols_path = _wgetenv(L"MEO_TEST_SYMBOLS");
    const wchar_t *generated_path = _wgetenv(L"MEO_TEST_GENERATED");
    const wchar_t *header = _wgetenv(L"MEO_TEST_HEADER");
    const wchar_t *transitive_header = _wgetenv(L"MEO_TEST_TRANSITIVE_HEADER");
    if (!clang || !linker || !sysroot || !declarations_path || !symbols_path || !generated_path || !header)
        return 2;
    FILE *declarations = _wfopen(declarations_path, L"rb");
    FILE *symbols = _wfopen(symbols_path, L"rb");
    FILE *generated = _wfopen(generated_path, L"r+b");
    if (!declarations || !symbols || !generated) {
        if (declarations)
            fclose(declarations);
        if (symbols)
            fclose(symbols);
        if (generated)
            fclose(generated);
        return 2;
    }
    MeoWindowsClang toolchain = {clang, linker, sysroot};
    int has_native = 0;
    MeoNativeHeaderGuard *guard = NULL;
    int ok = meo_validate_clang_native_headers(declarations, symbols, generated, generated_path,
                                                &header, 1, &has_native, &toolchain, &guard) && has_native;
    if (ok && (!file_is_write_locked(header) ||
               (transitive_header && !file_is_write_locked(transitive_header))))
        ok = 0;
    if (!meo_release_native_header_guard(guard))
        ok = 0;
    if (fclose(declarations))
        ok = 0;
    if (fclose(symbols))
        ok = 0;
    if (fclose(generated))
        ok = 0;
    return ok ? 0 : 1;
}
