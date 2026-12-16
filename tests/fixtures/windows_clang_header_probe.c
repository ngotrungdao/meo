#include <stdio.h>
#include <stdlib.h>
#include "../../compiler/src/driver/host/windows/native_headers.h"

int main(void) {
    const wchar_t *clang = _wgetenv(L"VO4_TEST_CLANG");
    const wchar_t *linker = _wgetenv(L"VO4_TEST_LINKER");
    const wchar_t *sysroot = _wgetenv(L"VO4_TEST_SYSROOT");
    const wchar_t *declarations_path = _wgetenv(L"VO4_TEST_DECLARATIONS");
    const wchar_t *symbols_path = _wgetenv(L"VO4_TEST_SYMBOLS");
    const wchar_t *generated_path = _wgetenv(L"VO4_TEST_GENERATED");
    const wchar_t *header = _wgetenv(L"VO4_TEST_HEADER");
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
    Vo4WindowsClang toolchain = {clang, linker, sysroot};
    int has_native = 0;
    int ok = vo4_validate_clang_native_headers(declarations, symbols, generated, generated_path,
                                                &header, 1, &has_native, &toolchain) && has_native;
    if (fclose(declarations))
        ok = 0;
    if (fclose(symbols))
        ok = 0;
    if (fclose(generated))
        ok = 0;
    return ok ? 0 : 1;
}
