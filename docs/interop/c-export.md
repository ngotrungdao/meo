# C exports and layout contracts

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

## C library exports

This is an experimental ABI. A `kind = "library"` package can be built as a
Windows DLL, a Linux shared object using the experimental Linux-hosted driver,
or an Apple Silicon macOS dylib. Its entry module is `src/<package-name>/` and
must contain at least one `.meo` file. It must not define `main`. Imported
modules are compiled as needed. Only explicitly marked, top-level,
non-generic functions in the library package are exported:

```meo
module calculator;
export "C" int64 add(int64 v_left, int64 v_right) {
    return v_left + v_right;
}
```

`public` is independent of `export "C"`: it controls Meo module visibility,
not C exports. C export names must be portable C identifiers and must be unique
within the package; `main`, `context_create`, and `context_destroy` are
reserved, as are `abi_version`, `last_error`, `last_error_message`, and
`buffer_release`. Parameters support all signed and unsigned fixed-width
integer types, `float32`, `float64`, `bool`, `char4`, `string`, and
`NativeBuffer`; results also support `void` and `char4`. Fixed-width integers
correspond to their exact C `intN_t`/`uintN_t` types, floats to `float`/
`double`, and `char4` to `uint32_t` containing a Unicode scalar. For this
library export ABI, `bool` uses the actual C `_Bool` type for parameters and
result pointers. The generated header names this type `meo_bool` (`_Bool` in
C and `bool` in C++); the generated implementation uses `_Bool` as well.
Imported external `bool` parameters and results independently continue to map
to C `_Bool`. C callers passing `char4` must supply a value from U+0000 through
U+10FFFF, excluding surrogates; an invalid scalar returns
`MEO_INVALID_ARGUMENT` without entering Meo. The generated wrapper publishes a
`char4` result as `uint32_t` only when it is a valid scalar; if an invalid value
reaches the result boundary, it returns `MEO_FAILED` without writing the
result.

## Declaring an exported C layout

Use `record` for a layout defined by Meo at a C boundary.
Use `extern "C" struct` for a layout supplied by a C header. The two
directions have different validation rules. A class reference cannot
replace a by-value C parameter.

```meo
record Point {
    int32 v_x;
    int32 v_y;
}

export "C" Point swap(Point v_point) {
    return Point(v_point.v_y, v_point.v_x);
}
```

Declare a [record](../language/records.md#boundary-records) for each Meo layout. The bridge
copies values into the supported C views. The same record can also be a
channel payload when its fields satisfy both contracts.

Changing an existing exported layout declaration from `struct` to
`record` preserves field order, symbol names, the ABI version
and the release contract. See the
[mixed C and C++ client cases](../../tests/interop/export/runtime/c_exports_structs.meo).

## Unmanaged records and field layout

Nullable scalar parameters/results, managed values outside the forms below, general pointers,
callbacks and generics are not part of this export contract. Non-null,
non-empty, unmanaged export layouts are supported by value when their fields are
fixed-width integers,
`float32`, `float64`, `bool`, `char4`, their nullable forms, enums, flags,
or nested supported structs. The generated
header exposes namespaced struct types and preserves field order and
natural alignment; the generated implementation checks size, alignment and
every field offset against Meo's internal layout at compile time. Struct
arguments are copied into Meo values, and struct results are copied to the
result slot only on success. Nested `char4` inputs are validated before entering
Meo, and nested `char4` results are validated before publishing the result.
These checks verify layout under the compiler used to build the library; they
do not certify mixed integer/floating-point aggregate calling conventions
between unrelated toolchains or platforms. The focused C and C++ mixed-layout
fixture is evidence only for configurations where it is actually run.
Public struct names use a separate `meo_t` namespace and encode the library,
module and struct names as hexadecimal UTF-8 bytes. This avoids collisions with
function exports and different modules. In the exceptional case of identical
module and struct names in separate dependency scopes, a compiler-assigned
scope suffix disambiguates them; that suffix is not stable across graph changes.
The header is authoritative; early experimental `meo_p..._struct_...` typedef
spellings remain available only when they do not conflict with functions or
another public struct. Existing function symbols and the ABI version are
unchanged. Use the new names when an old spelling is ambiguous.
An export parameter written `c_in Nested v_value` instead uses
`const <package-prefixed-struct> *` in C; it must be non-null and is copied
into an ordinary Meo value. The caller retains the input, must keep it readable
and unchanged for the call, and may use the same object as the result slot.
Invalid nested `char4` values and null input return `MEO_INVALID_ARGUMENT`
without writing outputs. `c_inout Nested v_value` instead uses a non-null
mutable pointer. The function receives a value copy; on successful return its
final value is validated and copied back. This includes changes made by
`finally`. On an exception, fatal error, allocation failure, invalid output,
or invalid argument no output is written. Mutable output slots must not
overlap each other, the result, or a `NativeBuffer` output descriptor; overlap
returns `MEO_INVALID_ARGUMENT`. Read-only inputs may alias mutable slots.
Ordinary Meo calls still pass values and discard the copyback.
For exception lowering, eligible unmanaged Meo bindings changed between a
`try` boundary and a caught exception use durable generated storage. Focused
optimized tests cover caught and nested-catch cases; every managed value and
exception-unwinding path has not been independently verified.

## Managed record views

**Managed record views (ABI `0x00020006`).** A managed export layout can
be a direct export argument or result. Its C representation is a view, not
the Meo object layout. Use the generated header. For example:

```meo
record Report {
    int64 v_id;
    string v_title;
    List<string> e_names;
}
export "C" Report update(c_in Report v_item) {
    v_item.e_names?.add("new");
    return v_item;
}
```

The generated view preserves field order. Numeric, `bool`, and `char4`
fields use the scalar mappings above, nested supported structs use their
views by value, and `string` uses `meo_string_view` (UTF-8 bytes and byte
length, including any embedded NUL). Each owned list, map or set field uses
`{const Item *data; size_t length; meo_bool present;}`. The items follow the
collection rules below, including map pairs and recursive child views.
`present == false` requires null data and length zero. With `present == true`,
zero length means a live empty collection even when data is null.

A by-value layout parameter receives the view directly. `c_in` takes a non-null
pointer to a const view. In both cases C keeps all ranges readable and
unchanged for the call. Meo validates and copies all fields before invoking
the body. Invalid views, including duplicate keys or set elements, return
`MEO_INVALID_ARGUMENT` without changing outputs.

For a managed result the final C argument points to a zero-initialized
`<view>_owned` descriptor containing `const <view> *data` and `uint64_t _token`.
On success `data` points to a read-only snapshot. Release it exactly once
with the header's `struct_release_<view>` function from the same library and
live context, never by freeing fields. As with array results, outstanding
tokens block context destruction, successful release clears the descriptor,
and invalid releases leave it unchanged. Publication is atomic with other
outputs, including on allocation failures, exceptions and fatal errors.

## Enums and nullable fields

**Additional exported values (ABI `0x00020007`).** Enums and flags use
their exact backing integer type, not C `enum`. Inputs must match a declared
enum member or use only declared flag bits (including zero and combinations).
This applies to direct values, struct fields and collection items.

Nullable integer, floating-point, `bool` and `char4` fields use inline
`{meo_bool present; T value;}` storage. An absent payload is ignored on input
and zeroed on output. Present `char4` must be a Unicode scalar. Nullable
strings, enums and structs are not supported as exported fields.

Managed struct views may be list elements, map values and, when hashable,
map keys or set elements. The same deep-copy and single-root release rules
apply recursively; never release individual elements. Recursive type cycles
through collection fields, weak references, class instances, managed
`c_inout` and managed `c_array_inout` remain unsupported. This does not
change imported `extern "C" struct` layout rules.

## Array and collection inputs

For array parameters, `c_array List<T>` passes a read-only pointer and
`size_t` length, while `c_array_inout List<T>` passes a mutable pointer and
length with staged copyback:

```meo
export "C" int64 sum(c_array List<int32> w_values) { ... }
export "C" int32 update(c_array_inout List<int32> w_values) { ... }
```

`T` may be a fixed-width numeric value, `bool`, `char4`, enum, flags, or an unmanaged C export
layout whose fields satisfy the struct-export rules above, including nested
unmanaged structs. The header uses exact C scalar types (`_Bool` for `bool`,
`uint32_t` for `char4`) and package-namespaced struct types. The wrapper
validates length/multiplication bounds and nested `char4` values, and copies
input elements into Meo-owned list storage before calling Meo; it does not
retain the caller's pointer. `NULL` with length zero denotes a null list;
a non-NULL pointer with length zero denotes a present empty list. A NULL
pointer with nonzero length is invalid.

`c_array List<string>` also accepts `const meo_string_view *`, whose elements
contain `const unsigned char *data` and `size_t length`. Each element is
borrowed only for the call and copied into managed list storage; bytes need not
be terminated and may include NUL. Each must be valid UTF-8. A null element
pointer is valid only with zero length; either null or non-null with zero length
means the empty string. Invalid UTF-8 or pointer/length pairs return
`MEO_INVALID_ARGUMENT`; individual byte lengths must not exceed `INT64_MAX`
or equal `SIZE_MAX`. `c_array_inout List<string>` is not supported.

`c_array` also accepts `Map<K, V>`, `Set<K>` and collections nested through
`embed` list elements or map values. Use the generated header's `const` item
pointer and `size_t` count. Lists and sets take a sequence of elements; maps
take a sequence of `{key, value}` pairs. Each embedded child is a typed
`{data, length}` view of its own items. For example, a
`Map<string, embed List<int64>>` pair has a `meo_string_view` key and a
value containing `const int64_t *data` and `size_t length`.

Leaves use the array value types above, including strings and managed struct views. Keys and set
elements must also be valid Meo value keys. Weak references, identity keys
and classes are not supported. Top-level
`NULL, 0` means absent; a non-null pointer with zero count means present
and empty. A zero-length child is always present, even with null data.
Nonzero lengths require non-null pointers at every level.

## Nullable collection items

**Nullable collection items (ABI `0x00020008`).** `c_array` inputs and
`c_array_out` outputs accept nullable primitives, strings, enums, flags and
supported structs as list elements, map keys or values, and set elements.
The usual key restrictions apply. This also works inside nested collections
and owned collection fields. Each item uses a generated `{meo_bool present;
T value;}` type where `T` is the ordinary C representation of the payload.
For example, in package `opt`, `List<int32?>` containing `[0, null, -5]`
uses:

```c
meo_n3_opt_int32 items[] = {{1, 0}, {0, 0}, {1, -5}};
```

An absent item still counts toward the length. Its payload is ignored on
input and zeroed on output. Null is distinct from zero, false and an empty
string. A map or set may contain one null key or element; a second is a
duplicate. Present payloads follow the normal validation, deep-copy and
single-root release rules. This does not allow nullable collection rows or
direct nullable parameters or results. Mutable items follow the rules below.

C owns all descriptors and data and must keep them readable and unchanged
throughout the call. Meo validates lengths, address arithmetic, UTF-8 and
`char4`, and copies each occurrence into independent owned storage without
retaining C pointers. Duplicate map keys or set elements within one collection
are errors under Meo value equality. Invalid inputs return `MEO_INVALID_ARGUMENT`
without calling the exported body or changing outputs. No input release is needed.

## Returning nested collections

`c_array_out` supports the same list, map and set shapes as `c_array`.
The original `List<embed List<int32>>` ABI is unchanged. For package `nested`, the generated
header spells the row and output descriptors as follows (other packages use
their own prefix):

```c
typedef struct meo_p6_nested_list_int32_view {
    const int32_t *data; size_t length;
} meo_p6_nested_list_int32_view;
typedef struct meo_p6_nested_array_list_int32 {
    const meo_p6_nested_list_int32_view *data;
    size_t length, element_size;
    uint64_t _token;
} meo_p6_nested_array_list_int32;
```

The input is a `const meo_p6_nested_list_int32_view *` and a `size_t`
row count. The outer NULL/empty distinction is the same as for other input
arrays. Each row must have a readable `int32_t` range; NULL row data is valid
only for zero length, and either pointer value with zero length denotes a
present empty row, not an absent row. The wrapper checks pointer/length and
arithmetic bounds, then copies every row and value before entering Meo; the
caller must keep the ranges readable and unchanged for the call. Checks
cannot establish the validity or lifetime of arbitrary C pointers.

The output is a pointer to the zero-initialized descriptor. When nonempty,
one library allocation contains the row descriptors and their nonempty value
arrays; empty rows have NULL data and zero length. Its `element_size` is
`sizeof(meo_p6_nested_list_int32_view)`. Both row and value
views are read-only: do not modify or free them separately. Release the whole
result with `meo_p6_nested_array_release_list_int32` using the same library
and live context. The empty outer result also has an ownership token and must
be released. The general descriptor lifecycle, alias and rollback rules
below apply; in particular, input storage may alias output slots because it
is copied before publication, but mutable output ranges may not overlap.
Mutable nested lists use separate writable views, not these read-only rows.

For other nested lists, maps and sets, the outer descriptor has a read-only
typed `data` pointer, `length`, `element_size` and `_token`. `length` counts
outer items, and `element_size` is `sizeof(*data)`, not the total tree size.
Map items are `{key, value}` pairs; sets are sequences. Both retain Meo
iteration order. Embedded children have typed `{data, length}` views, and
strings use `meo_string_view`. Empty children have null data and zero length.
Each nonempty root owns one allocation containing every view, string byte
range and value. Never release a child or modify the data.

For example, `c_array_out Map<string, embed List<int64>> w_groups` in package
`demo` uses `meo_p4_demo_array_map_string_list_int64`. After success,
`groups.data[i].value.data[j]` reads a list element within bounds. Call
`meo_p4_demo_array_release_map_string_list_int64(context, &groups)` once,
even for an empty root. Use the generated header for the exact types and
release names. All outputs are staged together; a failure building any one
of them discards all staged allocations without changing caller slots.

## Fixed-shape copyback

**Fixed-shape copyback (ABI `0x00020009` for the extended forms).**
`c_array_inout` also accepts nested lists, maps, sets and nullable items.
Leaves may be fixed-width numbers, `bool`, `char4`, enums, flags, unmanaged
structs or their nullable forms. Keys and set elements must be hashable.
Strings and managed structs are excluded, including as map keys.

```meo
export "C" void edit(c_array_inout List<embed List<int32>> w_rows) {
    w_rows?.[0]?.[0] = 42;
}
```

For this example, pass a nonempty first row. Use the generated header's
mutable `{T *data; size_t length;}` row type. The outer argument is a pointer
to the rows and a row count. Maps use `{key, value}` pairs, sets use sequences.
Keep every descriptor and buffer valid, writable and unchanged by C through
the call. All nonempty ranges, including descriptor arrays, must be disjoint
from each other and from every other writable output. Invalid input, including
overlap or duplicate keys or set elements, returns `MEO_INVALID_ARGUMENT`
before the Meo body runs.

Every collection must have its original length at its original position
when the call returns. Map keys must compare equal in the same iteration
order. Sets may replace elements while preserving uniqueness and count;
the output sequence follows final iteration order. Nullable items may
change presence. A shape, key or order mismatch returns `MEO_FAILED`.
No row pointer or length is replaced. The caller owns the
provided memory, and Meo does not return or retain an allocation, so no
array-release function is needed. Array elements are staged before
publication. Exceptions, fatal errors, allocation failures, invalid values,
invalid arguments, or a changed list length leave all caller outputs
unchanged. Mutable array ranges must not overlap the result slot, another
mutable output array, a mutable struct-pointer output, or a `NativeBuffer`
output descriptor. Read-only input arrays may alias because they are copied
before the call.

## Output arrays and release obligations

An exported function can also declare `c_array_out List<T> w_values`. The
library creates a present, initially empty Meo list for the call; the function
may append or otherwise mutate it. The C signature receives a pointer to a
generated, element-typed array descriptor instead of caller storage. The
descriptor contains `T *data`, `size_t length`, `size_t element_size`, and an
opaque token, with read-only data for the recursive forms above. Each
element type has a package-prefixed descriptor typedef and matching
`array_release_<type>` function in the generated header. Nested
unmanaged struct arrays use the same namespaced struct types as struct values.
The generated element pointer is naturally aligned and has the declared
element type; `char4` values and nested struct fields are validated recursively
before publication.

`c_array_out List<string>` uses `meo_string_view` elements. The descriptor
array and all nonempty UTF-8 byte sequences are one library-owned allocation;
empty strings have null data and zero length. Strings are validated and
deep-copied before publication. Element data is read-only and remains valid
until the typed array is released; do not free it separately or alter the
element descriptors. The usual array descriptor release and rollback rules
apply to the whole allocation.

Initialize an output descriptor to all zeroes before calling. Nonzero
descriptors and null descriptor pointers are invalid. A successful empty
result is distinct from failure and from a nullable collection: it has
`data == NULL`, `length == 0`, `element_size == sizeof(T)`, and a nonzero
ownership token. A nonempty result has a library-allocated typed array. The
caller must release each successful descriptor exactly once with the
type-specific release function from the same library and the same live
`meo_context`. Successful release frees the allocation and zeros that
descriptor. A descriptor may be copied or moved to transfer responsibility,
but copies share one ownership record, not independent allocations: release
exactly one copy, and do not access the data through any alias afterward.
An invalid, stale-copy, double-released, wrong-type, or wrong-context
descriptor is rejected without freeing or changing it. Tokens are never
reused within a loaded library image, including after context destruction;
if the token space is exhausted, new array outputs fail without publication.
This is not a defense against deliberately forged descriptors. Stale
descriptors must not be used after the library is unloaded. Keep the library loaded
until all array descriptors are released and their context is destroyed.
Destroying a context with outstanding array results returns `MEO_BUSY` and
leaves the context usable. Array release is safe even if a later call has
poisoned the context, because it only releases the library-owned C allocation.
This lifecycle is separate from `meo_buffer` and `buffer_release`; neither
their layout nor their existing ownership contract changes.

All array output allocations and element conversions are staged. Exceptions,
fatal errors, allocation failures, invalid output values, invalid arguments,
or overlapping mutable output ranges leave every caller output unchanged.
An array output descriptor must not overlap another mutable output descriptor,
the scalar/struct result slot, a mutable struct-pointer output, a mutable
`c_array_inout` range, or a `NativeBuffer` output descriptor. Read-only inputs
may alias outputs because the wrapper copies them before calling Meo. Direct
function returns remain scalar/string/struct values; collection output uses
the explicit `c_array_out` parameter form. Other managed elements, general collection
handles, and arbitrary ownership transfers remain unsupported.
Nullable Meo primitives remain supported inside Meo, but there is
deliberately no universal nullable-primitive C ABI representation: C APIs
express optionality according to each API's own convention, such as a pointer,
sentinel, or explicit struct. Passing a nullable scalar across this boundary
requires an API-specific wrapper/conversion that follows that convention.
Direct nullable-scalar export signatures and a generic generated option struct
are intentionally out of scope.
Standalone libraries may use [validated native headers and providers](c-import.md). Native resources still require their explicit ownership and cleanup rules.

## Generated headers and function signatures

The generated header is authoritative for names and signatures. For example,
package `calculator` exports `meo_p10_calculator_add` and matching
`meo_p10_calculator_context_create` and `meo_p10_calculator_context_destroy`.
It also declares `meo_p10_calculator_abi_version()` and the required version
`meo_p10_calculator_ABI_VERSION`. Versions encode a 16-bit major in the upper
half and a 16-bit minor in the lower half. Before using a dynamically loaded
library, callers should resolve the version function and compare its result
with their header's version using `meo_abi_compatible(actual, required)`.
The helper accepts matching majors and an actual minor at least as large as
required. A missing version symbol or incompatible version must be treated as
an error. The current ABI is major 2: nested, map, set or nullable item
copyback reports `0x00020009`; otherwise nullable collection items report
`0x00020008`; otherwise enums, flags, nullable primitive fields
or managed struct elements report `0x00020007`; otherwise direct managed struct exports report
`0x00020006`; otherwise libraries with map, set or additional
nested `c_array_out` outputs report `0x00020005`; otherwise the corresponding
`c_array` inputs report `0x00020004`; otherwise nested int32 row exports
report `0x00020003`; otherwise libraries with string array exports report
`0x00020002`, and other libraries report `0x00020001`. Version
`0x00020000` introduced the breaking change from exported `bool` as `uint8_t`
to C `_Bool`, `0x00020001` adds owned typed array outputs, and `0x00020002`
adds string array descriptors, and `0x00020003` adds the nested int32 row
forms. A new header
rejects a previously defined major-1 header macro, and
dynamic callers must reject a major-1 library version. ABI versioning does not
check that individual package exports are present or compatible. This ABI is
still experimental; incompatible changes must increment the major, while
additive compatible changes increment the minor.
Within a major, the intended runtime ABI contract preserves existing
types, calling conventions, ownership and behavior for old clients; a new
major is not backward-compatible merely because an earlier major was.
This does not freeze an application's exported functions: library authors
must preserve their own names, signatures and behavior for their old clients.
The initial intended ABI platform scope is Windows x64, Linux x64, and Apple
Silicon macOS; the focused results below are evidence, not certification.
The immutable `tests/interop/abi/abi_v2` header, package source and clients
capture one representative major-2 package, not every possible API. They are
not regenerated by tests; new coverage belongs in separate fixtures. Tests
link the old C and C++ clients against newly generated libraries and include
a deliberately changed package behavior as a negative control. The separate
opt-in historical compiler comparison accepts caller-supplied compiler
binaries and cannot verify their source provenance; see the
platform evidence.
Focused exported-`bool` ABI checks have passed on Windows x64, WSL Linux
x86-64, and Apple Silicon macOS; the macOS result used its platform-specific
package harness rather than the ELF-specific generic library fixture. These
checks are not full-suite passes or C ABI certification; see
platform support.
The prefix includes the package name's UTF-8 byte length; ASCII letters and
digits remain unchanged, and each other byte is encoded as an underscore and
two lowercase hexadecimal digits. This separates names belonging to differently
named packages; two independently built libraries with the same package name
still have the same C symbol names. Functions return `meo_status`; a non-void result is written through
the final pointer only on `MEO_OK`. `meo_context` is opaque.

## String and buffer arguments

String arguments are UTF-8 bytes and an explicit `size_t` length, including
embedded zero bytes. A null pointer is allowed only for a zero length; invalid
UTF-8 returns `MEO_INVALID_ARGUMENT`. The library copies the input. A string
result is a `meo_buffer` containing bytes and length, not a NUL-terminated C
string. The caller must release every successful result with that library's
`buffer_release` before unloading the library; release resets the buffer.
Only pass buffers returned by the same library (or a zero-initialized buffer)
to its release function. Release an existing result before reusing its slot.

An exported `NativeBuffer s_data` parameter names a mutable temporary owned
by the C export adapter for the duration of the call. This special parameter
does not pass ownership of a Meo object across the C boundary.
Its C arguments are input bytes, input length, and a `meo_buffer *` output.
The library copies the input into a temporary Meo buffer and returns its
final contents as a separate library-owned buffer, which must be released with
`buffer_release`. Input length cannot exceed `INT64_MAX`; null input is valid
only for an empty buffer. Output slots, including the function result, must
not overlap. Multiple outputs are published only on `MEO_OK`; errors leave
them unchanged. Buffer export parameters keep their adapter-owned copy
contract. Direct Meo calls cannot supply an owner or scoped reference to
a resizable export buffer. `NativeBuffer` return values remain
unsupported.

## Exceptions and diagnostic lifetime

After `MEO_EXCEPTION`, `last_error` copies the exception type name, source path,
and line to a `meo_error`; payload fields are not exposed. Its strings belong
to the library and remain valid until it is unloaded. An accepted subsequent
export call clears the recorded error; an invalid, busy, or reentrant call does
not. `last_error` uses the same context exclusion rules and returns null names
when no exception is recorded.
`last_error_message` formats the exception type and source location into a
caller-owned NUL-terminated buffer. Its `required` output includes the NUL.
Pass a null buffer and zero capacity to obtain the size; insufficient capacity
returns `MEO_BUFFER_TOO_SMALL` without modifying the buffer. With no recorded
exception, the message is empty. The buffer and `required` must not overlap.
Exception payload fields are not formatted.

| Status | Meaning |
| --- | --- |
| `MEO_OK` | Operation completed. |
| `MEO_INVALID_ARGUMENT` | Null required pointer, invalid `char4` scalar, or context from another library. |
| `MEO_BUSY` | Another thread is already using the context. |
| `MEO_REENTRANT` | This thread is already executing inside the same library. |
| `MEO_FAILED` | Context creation or result allocation failed, a `char4` result was invalid, or a context was poisoned by a fatal error. |
| `MEO_PLATFORM_ERROR` | A platform synchronization or thread-state operation failed. |
| `MEO_EXCEPTION` | An uncaught Meo exception was cleaned up; its type and location are available through `last_error`. |
| `MEO_FATAL` | A fatal runtime error was cleaned up and the context is poisoned. |
| `MEO_BUFFER_TOO_SMALL` | The error-message buffer is too small; `required` reports the needed size. |

## Context lifetime

Create a context before calling exports and destroy it exactly once afterward.
Separate contexts have independent statics and can run concurrently. Calls
sharing a context are excluded, not queued; use external synchronization if
waiting is needed. The caller must prevent all future and racing uses of a
context before destroying it: a busy result cannot protect a stale pointer or
a destroy-versus-new-call race. A context cannot be used with another library,
and must be destroyed before unloading its library. After `MEO_FATAL`, only
destruction is allowed. A failed synchronization operation during destruction
does not free the context. Invalid non-null pointers and native violations of
these lifetime rules are not made safe by the ABI. Fatal errors during
mandatory cleanup abort the process instead of returning an unsafe result.
Library runtimes use compiler thread-local storage to select the active
context for each calling thread.

## Library bundles

Each successful build prints a new bundle directory containing
`<package>.h` and `<package>.dll` on Windows, or `lib<package>.so` on Linux
and Android, or `lib<package>.dylib` on macOS. Bundles are immutable build outputs; rebuilds do not overwrite
previous bundles, which can be removed when no longer used. Normally the
complete bundle is published by a directory rename. On Linux filesystems
without no-replace rename support, the compiler reports its unique hidden
staging directory only after both files are complete. An interrupted build can
leave an unreported staging directory. See the [C consumer example](../../examples/93_c_library/README.md)
and the [stock library example](../../examples/95_stock_library/README.md).

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
