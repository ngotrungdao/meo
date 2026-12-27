/* macOS SDK declarations describe the dynamically loaded system provider.
   Keep all temporary storage private until the full round trip succeeds. */
#include <dlfcn.h>
#include <stdint.h>
#include <string.h>
#include <zlib.h>

#define LOAD(name) \
    __typeof__(&name) api_##name = (__typeof__(&name))dlsym(lib, #name); \
    if (!api_##name) goto done

long system_zlib(const uint8_t *input, unsigned long length,
                 uint8_t *output, unsigned long capacity) {
    if (!input || !output || length != 3 || capacity != 3) return -1;
    void *lib = dlopen("/usr/lib/libz.1.dylib", RTLD_LOCAL | RTLD_NOW);
    if (!lib) return -2;
    long result = -3;
    Bytef compressed[32], short_output[2], restored[3];
    uLongf size = sizeof compressed, limited = sizeof short_output, full = sizeof restored;
    LOAD(crc32);
    LOAD(compressBound);
    LOAD(compress2);
    LOAD(uncompress);
    result = -4;
    if (api_compressBound(length) > size ||
        api_compress2(compressed, &size, input, length, 6) != Z_OK ||
        !size || size > sizeof compressed) goto done;
    result = -5;
    if (api_uncompress(short_output, &limited, compressed, size) != Z_BUF_ERROR) goto done;
    result = -6;
    if (api_uncompress(restored, &full, compressed, size) != Z_OK ||
        full != length || memcmp(restored, input, length)) goto done;
    result = (long)api_crc32(0, input, (uInt)length);
done:
    if (dlclose(lib) && result >= 0) return -7;
    if (result >= 0) memcpy(output, restored, length);
    return result;
}
