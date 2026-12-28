/* Meo strings cannot carry malformed UTF-8. Exercise the package boundary. */
#include "toml/native/parser.h"
#include "toml/native/toml.h"

int main(void) {
    const char malformed[] = "a=1\nx=\"\xc3\xff\"";
    const char valid[] = "a=1\nx=\"ok\"";
    for (int pass = 0; pass < 2; ++pass) {
        const char *source = pass ? valid : malformed;
        uint8_t *owner = meoConfigParse(source, (int64_t)strlen(source));
        if (!owner) return 1;
        char error[201] = {0};
        int64_t n = meoConfigRead(owner, "", 0, 0, 0, error, 200);
        int64_t size = meoConfigRead(owner, "", 0, 8, 0, error, 200);
        meoConfigDrop(owner);
        if (size || (pass ? n != 0 : n <= 0 || !strstr(error, "line 2"))) return 2;
    }
    return 0;
}
