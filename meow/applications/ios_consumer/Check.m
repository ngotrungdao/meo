#import "shared.h"
#include <string.h>

int checkObjC(void) {
    meo_context *ctx = NULL;
    int64_t n = 0;
    meo_buffer output = {0};
    meo_error error = {0};
    const unsigned char label[] = "M\xc3\xa9o";
    const char expected[] = "[\"M\\u00e9o\",42]";
    if (!meo_abi_compatible(meo_p6_shared_abi_version(), meo_p6_shared_ABI_VERSION) ||
        meo_p6_shared_context_create(&ctx) != MEO_OK) return 0;
    int ok = meo_p6_shared_next(ctx, &n) == MEO_OK && n == 1 &&
        meo_p6_shared_report(ctx, (const unsigned char *)"!", 1, &output) == MEO_EXCEPTION &&
        !output.data && !output.length && meo_p6_shared_last_error(ctx, &error) == MEO_OK &&
        error.name && strstr(error.name, "InvalidRecord") &&
        error.path && strstr(error.path, "api.meo") && error.line > 0 &&
        meo_p6_shared_report(ctx, label, sizeof label - 1, &output) == MEO_OK &&
        output.data && output.length == sizeof expected - 1 &&
        !memcmp(output.data, expected, output.length);
    if (output.data && meo_p6_shared_buffer_release(&output) != MEO_OK) ok = 0;
    return meo_p6_shared_context_destroy(ctx) == MEO_OK && ok;
}

#ifdef MEO_OBJC_STANDALONE
int main(void) { return checkObjC() ? 0 : 1; }
#endif
