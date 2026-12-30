# C records, pointers and numeric slots

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

## Scoped pointers to C structs

```meo
// requires: matching C header and native provider
// C header: #include <stdint.h>
//           struct CPoint { int x; int16_t delta; _Bool valid; };
//           void read_point(const struct CPoint *);
//           void move_point(struct CPoint *);
//           struct CPoint translate_point(struct CPoint);
extern "C" struct CPoint {
    c_int v_x as "x";
    int16 v_delta as "delta";
    bool v_valid as "valid";
}
extern "C" void read_point(c_in CPoint v_point);
extern "C" void move_point(c_inout CPoint v_point);
extern "C" CPoint translate_point(CPoint v_point);

void main() {
    CPoint v_point = CPoint(40, 2, true);
    unsafe {
        move_point(v_point);
        read_point(v_point);
        CPoint v_copy = translate_point(v_point);
    }
}
```

The private declaration names a C struct tag or [explicit typedef](c-import.md#explicit-c-binding-names) and maps each Meo field to an
explicit C member name. Supported fields are the 17 C integer aliases in
the table above, all fixed-width signed and unsigned integer types (`int8`
through `int64` and `uint8` through
`uint64`) with their corresponding C `intN_t`/`uintN_t` member types, `bool`/
C `_Bool`, `float32`/C `float`, `float64`/C `double`, and non-null `char4`/
C `uint32_t`, `NativePtr`/C `void *`, `NativeConstPtr`/C `const void *`, and
`cstring`/C `const char *` exposed in Meo as `NativeConstPtr`. A field may
also be an already-defined `extern "C" struct`, embedded by value:

```meo
// C header: struct Inner { int x; };
//           struct Outer { struct Inner inner; };
extern "C" struct Inner { c_int v_x as "x"; }
extern "C" struct Outer { Inner v_inner as "inner"; }
```

The corresponding C member must have the declared struct type, not merely
an identical layout. Both declarations must define the child before its
parent. Meo records, forward-defined children, recursive inline
structs, and nullable nested values are not supported.
For `cstring`, the header must use exactly `const char *`, not `char *` or
`const void *`.
The declared C type must match; matching size alone is not sufficient.
Pointer fields are inherently nullable: default initialization and `null`
produce null pointers; `NativePtr?`, `NativeConstPtr?`, and `cstring?` are not
valid field types. These fields are opaque and non-owning: the user must
ensure pointee lifetimes and any required release. Reading or assigning a
`cstring` field only reads or stores the borrowed address; Meo does not
automatically copy, retain, or free the native string. Its const qualification
is preserved when converting the field to or from `NativeConstPtr`.

```meo
// C header: struct TextView { const char *text; };
extern "C" struct TextView {
    cstring v_text as "text";
}
```

To obtain an independent Meo string, call
`v_view.v_text.copyUtf8Z(v_readableBytes)` inside `unsafe`. The positive
bound must be the actual readable byte extent, including the terminating NUL;
the bytes must remain readable and unchanged during the copy. A null pointer
or invalid bound/UTF-8 sequence follows the `NativeStringError` behavior
described in [borrowed native strings](native-results.md#borrowed-native-strings). The pointer
remains borrowed and is not released by the copy. Native code and the Meo
caller must honor the provider's constness and lifetime contract.
Neither `NativeConstPtr` nor `cstring` fields are allowed in ordinary managed
class or struct fields.

```meo
// requires: matching C header and native provider
// C header: struct Handles { void *mutable_value; const void *readonly_value; };
extern "C" struct Handles {
    NativePtr v_mutable as "mutable_value";
    NativeConstPtr v_readonly as "readonly_value";
}
void main() {
    Handles v_handles = Handles(null, null);
}
```

### Fixed arrays in C records

In an `extern "C" struct` a field can use `uint8[N]` or `c_int[N]`.
The bound is a positive decimal integer literal or a positive representable integer module `final`. The element count and
byte extent must be representable on the target. Use one dimension only.

```meo
// requires: matching C header and native provider
// C header declares struct Packet { uint8_t bytes[4]; int slots[3]; };
extern "C" struct Packet {
    uint8[4] v_bytes as "bytes";
    c_int[3] v_slots as "slots";
}
void main() {
    Packet v_packet = Packet();
    v_packet.v_slots[2] = 42;
    Packet v_copy = v_packet;
    v_copy.v_slots[2] = 7;
    print(v_packet.v_slots[2]); // 42
}
```

A record declaring any such field takes zero constructor arguments.
`Packet()` initializes all its fields to their zero values. Ordinary record
assignment and by-value calls copy the elements independently. The existing
pointer field lifetime rules still apply to other fields. Consider the size
of each copy and available stack space before binding large records.

Each array field requires an index. The index has type `int64`, is evaluated
once and must be in `0 <= index < N`. Assignment checks the index before
evaluating the right side. A bad index or a `c_int` store outside the
target range triggers fatal cleanup. A byte element has type `uint8` and a
`c_int` element has type `int64`. Ordinary conversion rules apply.

The array has no standalone value, borrow, implicit pointer conversion or
separate owner. Use a whole record for a scoped native call. Use a checked
adapter for other element types, flexible members or additional dimensions.
[Array parameters](native-views.md#typed-byte-array-pointers) retain their existing rules.

### Native record calls and layout

Alias fields use the table's Meo value types and target ranges;
construction and assignment outside those ranges fail with normal cleanup.
Struct tags must be unique across the program. C
structs cannot declare Meo methods or constructors in this milestone.

`c_in` passes `const struct CPoint *`; `c_inout` passes `struct CPoint *`.
Arguments must be matching, non-null local values, and calls require `unsafe`.
The actual local is borrowed without copying, so repeated arguments alias and
other arguments are evaluated before the call as usual. C may mutate the struct through
`c_inout` but not through a `c_in` pointer. This constness is shallow: a C
function can still have mutable effects through a `void *` field. Such native
effects and pointee validity remain unsafe user responsibilities.
Native code must not free or
retain either pointer, return it for later use, or access it after the call.
These are native-code obligations, not guarantees the compiler can enforce.
After a native call, each `char4` field, including nested fields, of every
`c_inout` argument is validated as a Unicode scalar, including repeated aliases. An invalid field
causes the same fatal cleanup and diagnostic as an invalid native `char4`
result: an application terminates, while an exported-library call returns
`MEO_FATAL` and poisons its context. This also applies to native resource
factories; an acquired handle is released during cleanup.

The supplied header's actual struct definition is used in generated C.
Validation checks declared field types, offsets, total size and alignment
against a naturally laid-out declaration. All fields must be described in C
order; the compiler cannot detect every omitted member, including a member
that fits in padding or a flexible array. The binding author must ensure the
header contains no such omitted fields or unsupported ownership. Packed
layouts, bitfields, unions, flexible arrays, other pointer field types, nullable
value fields and managed values are not supported. The emitted C includes the
supplied headers by resolved path; recompiling it elsewhere requires those
headers at the recorded paths.

An imported external function can also accept or return a non-null declared
C struct by value, as in `translate_point`. The argument must have the exact
struct type and is copied before the call; a returned value has that same
declared type. Header validation checks the actual function signature and
struct definition. Each returned `char4` field, including nested fields, is
validated before use, even when the result is discarded; an invalid scalar
causes fatal cleanup and, in a library call, `MEO_FATAL` and context poisoning. C integer alias fields use
the checked mappings above. Exported Meo unmanaged structs have a separate
[C library contract](c-export.md#c-library-exports). Focused by-value tests on Windows
x64, WSL Linux x86-64, and Apple Silicon macOS are not full ABI certification;
see nested struct verification.

## Scoped pointers to scalar values

Imported `extern "C"` function parameters may use `c_in` or `c_inout` with
these scalar Meo types, optionally followed by `?` for a nullable parameter:

| Meo type | Exact C pointee type | `c_in` parameter | `c_inout` parameter |
| --- | --- | --- | --- |
| `int8` through `int64` | corresponding `intN_t` | `const intN_t *` | `intN_t *` |
| `uint8` through `uint64` | corresponding `uintN_t` | `const uintN_t *` | `uintN_t *` |
| `float32` | `float` | `const float *` | `float *` |
| `float64` | `double` | `const double *` | `double *` |
| `char4` | `uint32_t` | `const uint32_t *` | `uint32_t *` |
| `bool` | `_Bool` | `const _Bool *` | `_Bool *` |
| All 17 C integer aliases above | exact C type in the alias table | `const T *` | `T *` |

For example, the C declarations for `read_count` and `update_scalar` below
must use `const int32_t *` and `uint32_t *` respectively:

```meo
// requires: matching C header and native provider
extern "C" void read_count(c_in int32 v_count);
extern "C" void update_scalar(c_inout char4 v_scalar);
// C header: void update_count(int *); void update_flag(_Bool *);
extern "C" void update_count(c_inout c_int v_count);
extern "C" void update_flag(c_inout bool v_flag);

void main() {
    int32 v_count = 4;
    int64 v_native_count = 4;
    bool v_flag = true;
    char4 v_scalar = 'a';
    unsafe {
        read_count(v_count);
        update_scalar(v_scalar);
        update_count(v_native_count);
        update_flag(v_flag);
    }
}
```

The supplied header must declare the exact pointee C type and const
qualification; matching size alone is insufficient. In particular, a `bool`
pointee is C `_Bool`, not `uint8_t`.
Calls require `unsafe`; literal values, fields, and other expressions are
rejected except that a nullable parameter accepts the literal `null`.
Non-null parameters require a matching non-null local. Nullable parameters
accept `null`, a matching nullable local, or a matching non-null local. This
does not permit passing a nullable local to a non-null parameter. Fixed-width integer, float,
and `char4` non-null borrows pass the actual local address without a copy.
`bool` and C integer aliases instead use exact-C-type staging locals: `bool`
borrows require a Meo `bool` local, signed aliases (including `c_char`)
require `int64`, and unsigned aliases require `uint64`. For nullable aliases,
the corresponding local can also be nullable `int64?` or `uint64?`. The alias itself is
not a Meo local type. Unlike by-value unsigned arguments, signed `int64`
locals are not accepted for unsigned alias borrows.

Staging reads the local after all other arguments have been evaluated,
checks the target C argument range before the call, and passes the temporary's
address. Repeated borrows of one local with the same native pointee type share
one address, including mixed `c_in`/`c_inout` uses. Borrowing one local with
different native pointee types in a single call is rejected even if those
types have the same size or are compatible typedefs on the host. `c_in` is
read-only by contract and does not copy back staged storage. If any matching
borrow is `c_inout`, staged storage is converted back once after the native
call; bool is normalized to true/false and alias results use checked native
integer conversion. This applies to void calls, value results (including C
structs), and native resource factories. A fatal result conversion can stop
execution before copyback completes; copyback is not transactional, and native
side effects are not rolled back. Existing wider-target conversion limitations
above also apply to staged aliases; no real wider-than-64-bit target is supported.

Nullable parameters have the same exact C pointee type and const qualification
as their non-null counterparts. An absent nullable local is passed as `NULL`;
`c_inout` does not use pointer nullness to copy back or make the Meo value
present. Present nullable values use call-scoped exact-C-type storage so
mutations cannot change their presence bit. Repeated nullable borrows of one
local with the same native pointee type share one address, including mixed
`c_in`/`c_inout` uses. A non-null local may be borrowed simultaneously by
nullable and non-null parameters of the same native pointee type, preserving
the same address and once-per-call staged copyback.

These are call-scoped synchronous borrows. Native code must not free, retain,
or store a borrowed pointer, or access it after the call. It may return one only
through the immediate-copy `c_borrow` result described below, not as an
escaping opaque pointer. Explicit `c_ptr T` results and pointer-slot parameters
are a separate, type-erased interface described below. These are unsafe native-code obligations, not guarantees the compiler can
enforce. A `char4` passed through `c_inout` is checked as a Unicode scalar
after the native call when the local is present,
including on void and non-void calls. An invalid value triggers ordinary fatal
cleanup in an application; during an exported-library call it returns
`MEO_FATAL`, poisons that context, and cleanup releases owned native resources.

Typed array borrows and explicit `c_ptr T` forms are described separately.
Other arbitrary typed-pointer expressions, dereferencing, and pointer
arithmetic remain unsupported. See the
[typed byte-array pointer contract](native-views.md#typed-byte-array-pointers).
This subset does not change the separate opaque
`NativePtr`/`void *` contract or make scalar borrows available as C library
export parameters. Focused tests cover these scalar borrows on Windows x64,
WSL Linux x86-64, and Apple Silicon macOS; see
[platform support](../internals/platforms.md).

## Borrowed scalar results

Imported functions may declare `c_borrow T` for C `T *` or
`const c_borrow T` for C `const T *`. `T` is one of the scalar types in
the table above, including all 17 C integer aliases. For example:

```meo
// requires: matching C header and native provider
import std.console { print };
// C header: const int *find_count(void);
extern "C" const c_borrow c_int find_count();
void main() {
    unsafe {
        int64? v_count = find_count();
        print(v_count ?? 0);
    }
}
```

The call requires `unsafe` and the supplied header must match the exact
pointee type and qualification. C `NULL` becomes Meo `null`; otherwise Meo
immediately copies one scalar into `T?`, so a real zero is present, not null.
Aliases produce `int64?` or `uint64?` according to the alias table, with
checked native conversion; they are not Meo value types. Do not write `?` in
the `c_borrow` declaration. An invalid `char4` uses the fatal cleanup and
library context-poisoning behavior described above.

The pointer is not exposed to Meo, freed, or transferred. Use provider-owned
or otherwise separately managed memory whose non-null pointee is valid,
properly aligned and readable through the immediate copy. The copy precedes
argument borrow copyback and temporary cleanup. It may therefore point to a
compatible scalar borrow or a call-scoped `cstring` temporary, provided the
pointee satisfies those requirements. This exception is only for the
immediate `c_borrow` copy: C must not retain, free, or use a scoped borrow
beyond the call, and cannot return it as an escaping opaque pointer. Native
code can violate these obligations. `c_borrow` does not provide owned
results, array returns, or arbitrary typed-pointer returns; the separate
`c_ptr T` form provides only the documented opaque non-owning typed pointer
result. See
focused platform evidence.

`NativePtr` is an inherently nullable, opaque, non-owning native address value. It defaults to `null`, can be passed or returned by functions, and supports equality and null comparisons. It is not a strong owner or managed object. It cannot be dereferenced, ordered, converted to an integer or managed reference, stored in ordinary class or struct fields or collections, used as a generic type argument, or captured by a closure. A header-backed C struct may store a native pointer. A closure or task cannot capture that struct, including through nested C fields. Copy eligible fields first. See [capture and communication](../language/type-capabilities.md#capture-suspension-and-communication). Its lifetime and any release required by the native API remain the caller's responsibility; the compiler does not validate the address or free it. `NativePtr?` is invalid because the type is already nullable.

`NativeConstPtr` has the same nullable, non-owning and opaque restrictions,
and maps to C `const void *` in external declarations. It cannot be assigned
to `NativePtr` or passed to a mutable C `void *` parameter. Both pointer
types support `copyUtf8Z` only inside `unsafe`; the caller must guarantee the
readable extent and lifetime described below.

## Native opaque pointer types

An incomplete C tag may be declared for pointer-only use:

```meo
extern "C" struct Handle;
extern "C" c_ptr Handle lookup_handle();
extern "C" const c_ptr Handle lookup_const_handle();
extern "C" c_int use_handle(c_ptr Handle v_handle);
```

`extern "C" struct Handle;` describes a C `struct Handle;` declaration, not a
layout. The incomplete tag can be used as the pointee of supported native
pointer and ownership declarations only; it cannot be instantiated, used as a
value, array element, field, or generic argument. Complete header-backed C
structs and supported scalar types may also be pointees.

Use `c_ptr T` for a mutable C `T *` result or parameter and `const c_ptr T`
for `const T *`. A nullable Meo pointee type (`T?`) and array pointees are
rejected; the C pointer value itself may still be NULL. Results are
non-owning `NativePtr` or `NativeConstPtr` values and NULL maps to `null`.
They are opaque at the Meo boundary: they do not expose an address as an
integer or managed reference, validate the address, or acquire ownership.
The caller is responsible for exact pointee type, constness, alignment,
accessible bounds, and lifetime. A call-scoped string or borrowed argument
must not escape via `c_ptr`.

Pointer-to-pointer parameters use explicit slots. For C `T **`, declare
`c_inout c_ptr T`; for C `T *const *`, declare `c_in c_ptr T`. For const
pointees, use `const c_ptr T`: `c_inout const c_ptr T` corresponds to
`const T **`, while `c_in const c_ptr T` corresponds to
`const T *const *`. Thus the outer pointer's read-only qualification is
selected by `c_in` versus `c_inout`, independently of the inner pointee's
`const`. The Meo argument is a local whose value is `NativePtr` or
`NativeConstPtr` as required, for example:

```meo
// requires: matching C header and native provider
extern "C" c_int read_slot(c_in const c_ptr c_int v_slot);
extern "C" void replace_slot(c_inout c_ptr c_int v_slot);
extern "C" void replace_const_slot(c_inout const c_ptr c_int v_slot);
extern "C" void replace_nullable_slot(c_inout c_ptr c_int? v_slot);

void main() {
    unsafe {
        NativePtr v_slot = null;
        NativeConstPtr v_constSlot = null;
        read_slot(v_constSlot);     // non-NULL outer slot; inner const T * is NULL
        replace_slot(v_slot);       // C may replace the inner pointer
        replace_const_slot(v_constSlot);
        replace_nullable_slot(null); // NULL outer pointer is allowed here
    }
}
```

Append `?` to the pointer-slot parameter type when the outer slot pointer may
itself be NULL, e.g. `c_inout c_ptr c_int?`. Passing `null` then supplies a
NULL outer pointer. Passing a local whose `NativePtr` value is `null` supplies
a non-NULL address of a slot containing a NULL inner pointer. These are
different C states. The slot is call-scoped; C must not retain its address or
use it asynchronously. `c_inout` can copy pointer replacement back to the
local; `c_in` promises a read-only outer slot. Repeated identical slots
preserve address/identity; incompatible pointee, constness, ownership, or
local constraints are rejected. Header validation checks the declared C
pointer depth and qualifiers.

These forms do not transfer ownership, implement `detach`, dereference
arbitrary memory, or guarantee that C returns a pointer to the declared
pointee. `c_owned` and `c_owned_out` are separate unique-ownership forms.
`NativePtr` and `NativeConstPtr` remain non-owning values; their lifetime and
any required release remain the caller's responsibility.

## Regression coverage

- [Native type tests](../../tests/interop/providers/native_types_tests.py)

## Scalar copyback

For an ordinary imported `c_inout int64` parameter, pass a mutable
`int64 v_number` local. A literal, computed expression, indexed element
or record field has no eligible local storage. Removing `final` from a
record does not make `v_row.v_id` a local. Instead copy the number to a
mutable local, call C and explicitly assign the result back only when the
field is writable and the provider's contract permits it. A matching
read-only `c_in` parameter can borrow a final scalar local.

See [final writes](../language/variables.md#final-records-and-embedded-collections)
and the separate [native resource borrow](native-resources.md) rules.

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
