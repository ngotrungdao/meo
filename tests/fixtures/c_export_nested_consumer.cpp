#include "nested.h"
#define C_EXPORT_NESTED_HEADER_INCLUDED

template <typename A, typename B> struct same_type { enum { value = 0 }; };
template <typename A> struct same_type<A, A> { enum { value = 1 }; };

static_assert(same_type<
        decltype(((meo_p6_nested_array_list_int32 *)0)->data),
        const meo_p6_nested_list_int32_view *>::value,
        "nested result row descriptors must be immutable");
static_assert(same_type<
        decltype(((meo_p6_nested_list_int32_view *)0)->data),
        const int32_t *>::value,
        "nested input row data must be borrowed read-only");

#include "c_export_nested_consumer.c"
