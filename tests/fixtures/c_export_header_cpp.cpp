#include "exports.h"

template <typename A, typename B> struct same { enum { value = 0 }; };
template <typename A> struct same<A, A> { enum { value = 1 }; };

static_assert(same<vo4_bool, bool>::value, "vo4_bool must be C++ bool");
static_assert(same<decltype(&vo4_p7_exports_invert),
                   vo4_status (*)(vo4_context *, bool, bool *)>::value,
              "bool export must use bool parameter and result pointer");
