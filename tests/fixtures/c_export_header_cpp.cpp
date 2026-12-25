#include "exports.h"
#include <string.h>

template <typename A, typename B> struct same { enum { value = 0 }; };
template <typename A> struct same<A, A> { enum { value = 1 }; };

static_assert(same<meo_bool, bool>::value, "meo_bool must be C++ bool");
static_assert(same<decltype(&meo_p7_exports_invert),
                   meo_status (*)(meo_context *, bool, bool *)>::value,
              "bool export must use bool parameter and result pointer");

int main() {
    if (!meo_abi_compatible(meo_p7_exports_abi_version(), meo_p7_exports_ABI_VERSION))
        return 1;
    meo_context *context = nullptr;
    if (meo_p7_exports_context_create(&context) != MEO_OK)
        return 2;

    int64_t value = 0;
    bool flag = false;
    meo_buffer text = {};
    meo_error error = {};
    bool ok = meo_p7_exports_add(context, 19, 23, &value) == MEO_OK && value == 42 &&
              meo_p7_exports_invert(context, false, &flag) == MEO_OK && flag &&
              meo_p7_exports_invert(context, true, &flag) == MEO_OK && !flag &&
              meo_p7_exports_greet(context, reinterpret_cast<const unsigned char *>("Meo"), 3, &text) == MEO_OK &&
              text.length == 11 && text.data && memcmp(text.data, "Hello, Meo!", 11) == 0;
    if (meo_p7_exports_buffer_release(&text) != MEO_OK)
        ok = false;
    value = 123;
    if (meo_p7_exports_throw_error(context, &value) != MEO_EXCEPTION || value != 123 ||
        meo_p7_exports_last_error(context, &error) != MEO_OK ||
        !error.name || strcmp(error.name, "Failure") != 0)
        ok = false;
    if (meo_p7_exports_context_destroy(context) != MEO_OK)
        ok = false;
    return ok ? 0 : 3;
}
