#include "exports.h"
#include <string.h>

template <typename A, typename B> struct same { enum { value = 0 }; };
template <typename A> struct same<A, A> { enum { value = 1 }; };

static_assert(same<vo4_bool, bool>::value, "vo4_bool must be C++ bool");
static_assert(same<decltype(&vo4_p7_exports_invert),
                   vo4_status (*)(vo4_context *, bool, bool *)>::value,
              "bool export must use bool parameter and result pointer");

int main() {
    if (!vo4_abi_compatible(vo4_p7_exports_abi_version(), vo4_p7_exports_ABI_VERSION))
        return 1;
    vo4_context *context = nullptr;
    if (vo4_p7_exports_context_create(&context) != VO4_OK)
        return 2;

    int64_t value = 0;
    bool flag = false;
    vo4_buffer text = {};
    vo4_error error = {};
    bool ok = vo4_p7_exports_add(context, 19, 23, &value) == VO4_OK && value == 42 &&
              vo4_p7_exports_invert(context, false, &flag) == VO4_OK && flag &&
              vo4_p7_exports_invert(context, true, &flag) == VO4_OK && !flag &&
              vo4_p7_exports_greet(context, reinterpret_cast<const unsigned char *>("Vo4"), 3, &text) == VO4_OK &&
              text.length == 11 && text.data && memcmp(text.data, "Hello, Vo4!", 11) == 0;
    if (vo4_p7_exports_buffer_release(&text) != VO4_OK)
        ok = false;
    value = 123;
    if (vo4_p7_exports_throw_error(context, &value) != VO4_EXCEPTION || value != 123 ||
        vo4_p7_exports_last_error(context, &error) != VO4_OK ||
        !error.name || strcmp(error.name, "Failure") != 0)
        ok = false;
    if (vo4_p7_exports_context_destroy(context) != VO4_OK)
        ok = false;
    return ok ? 0 : 3;
}
