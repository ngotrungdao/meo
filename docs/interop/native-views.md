# Native views, buffers and text

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — An expired buffer or lease must fail the original validation. A fallback cannot restore a stale view. The earlier examples below describe the Phase 47 baseline.

## Bounded native views

```meo
own NativeBuffer buffer = new NativeBuffer(100);
own NativeView viewOwner = new NativeView(buffer, 10, 20);
viewOwner[0] = 42;        // byte 10 of buffer
print(viewOwner.count()); // 20; metadata only, does not access the backing
print(viewOwner[19]);     // last byte in the view
// print(viewOwner[20]);  // fatal before touching storage
```

Views use the existing explicit strong-local `new` construction syntax, rather
than introducing owner-returning `.view()` expressions. A view owns its small
descriptor, **not** the backing storage. Its first argument must be a strong
`NativeBuffer` or `NativeResource` local, a scoped buffer parameter or a supported buffer export
parameter. All three arguments are positional. Offsets and counts are
nonnegative `int64` byte quantities; their sum must fit both `int64` and
`size_t`. Buffer ranges must lie within the current buffer length. Empty views
are allowed, including at the end of a buffer, but have no valid index.

For native memory the same construction requires `unsafe`:

```meo
unsafe {
    own NativeResource dataOwner = new NativeResource(native_open(), native_close);
    // Binding-specific promise: dataOwner's address exposes at least 64 readable/
    // writable bytes which remain accessible until close or consumed transfer.
    own NativeView nativeOwner = new NativeView(dataOwner, 0, 64);
    nativeOwner[0] = 42;
    dataOwner.close();
    // print(nativeOwner[0]); // fatal: closed, checked before accessing native memory
}
```

The resource must be open, including for an empty view. Its handle must be an
actual byte-addressable memory base, not an integer-like OS handle. The caller
promises that the entire declared half-open range
`[offset, offset + count)` is accessible for the view's lifetime while the owner
remains open; a mutable resource promises writable as well as readable memory.
Pointer-address overflow is rejected, but Meo **cannot verify native extent,
external lifetime, alignment requirements, concurrent access, or this contract**.
Native code must not free, replace, resize or asynchronously use the storage
behind Meo's back. Contract violations can still cause memory corruption or
native faults outside cleanup guarantees. Arbitrary `NativePtr`/`NativeConstPtr`
values cannot back views because they supply no tracked owning lifetime.
Typed `const c_owned T` resources and closed owners with const release
signatures produce read-only views: reads work, indexed writes are rejected
at compile time, with an additional runtime write guard.

Indexed reads return `int64` bytes (0–255); stores require that same range.
Every access checks weak backing identity, open state, structural epoch,
and bounds **before** touching storage. A store checks before evaluating its
value, then rechecks after value evaluation, which may mutate the owner.
Invalid creation, invalidated/out-of-range access, or invalid stored bytes use
the existing fatal cleanup path, not a catchable exception. Exported-library
calls return `MEO_FATAL`, leave outputs untouched and poison only that context.
Ordinary argument/value exceptions retain their existing unwind behavior.

Any successful size-changing resize invalidates **all** existing buffer views,
even if their ranges still fit or the buffer is later resized back.
Unchanged-size resize preserves views. Allocation failure preserves storage
and identity until normal fatal cleanup. Byte writes do not invalidate views;
overlapping views observe each other's writes. Closing or consuming a resource
invalidates all its views. A conditional transfer which does not consume it
preserves views. Reacquiring an owned output into a previously closed/consumed
owner never revives old views, even if the native allocator reuses the address.
Create a new view for the new storage.

Views hold a reference-counted weak control, not a cached address or a pointer
to a stack owner slot. Owner destruction cannot produce a dangling access.
Descriptor allocation and weak-control allocation failures clean up normally.
An exhausted structural epoch never wraps: existing views fail and new view
creation is refused. The resource-owner moves described below retain the
backing object and preserve its views.

This milestone supports strong-local descriptors with only `count()` and
indexed byte access. Returning, capturing, field/collection storage, weak
aliases, ordinary/exported parameters, iteration, view-of-view construction,
native pointer export and general ownership transfer of views are unsupported
and rejected. Views do not add callback, concurrency, isolation, additional
release-status policies or general owner-move support.

## Unsafe bounded native-buffer copies

`NativePtr` and `NativeConstPtr` provide `copyToBuffer(buffer, bufferOffset,
nativeOffset, nativeBound, count)`. `copyToBuffer` copies from native memory
into the supplied writable `NativeBuffer`; `NativePtr` additionally provides
`copyFromBuffer` with the same arguments to copy buffer bytes into native
memory. Both methods require `unsafe`, exactly five positional arguments, and
a local or scoped `NativeBuffer`. Only `copyFromBuffer` accepts a read-only buffer.
`NativeConstPtr` cannot be the receiver of
`copyFromBuffer`.

All offsets, bound, and count are `int64` byte quantities and must be
nonnegative. The checked half-open ranges are
`buffer[bufferOffset, bufferOffset + count)` within the buffer's current
length, and `native[nativeOffset, nativeOffset + count)` within
`[0, nativeBound)`. `nativeBound` must also fit `size_t`. Invalid or
overflowing ranges, or a NULL native pointer with nonzero `count`, cause a
fatal `MEO native pointer copy range out of bounds` failure; this is not a
catchable exception. Applications take fatal cleanup, while an exported
library call uses its fatal boundary (`MEO_FATAL` and poisoned context). A
NULL native pointer is permitted when `count` is zero, but all range checks
still apply. The
caller must ensure that the native range is actually readable (`copyToBuffer`)
or writable (`copyFromBuffer`), alive, properly aligned as required by the
provider, and not concurrently mutated; the bound is a caller-supplied claim,
not a memory validation.

The copies use overlap-safe `memmove`; no pointer escapes and no native
allocation is freed. Method argument expressions are evaluated before the
copy. If an expression throws, that exception propagates normally and the
copy has not occurred. Native memory faults remain outside Meo's cleanup
guarantee.

`cstring` is an external declaration type, not a general Meo value type. A
parameter argument must be a non-null Meo `string`. Each argument is copied to
a separate NUL-terminated UTF-8 buffer for the duration of the synchronous
call; embedded NUL causes an explicit runtime failure with normal cleanup. The
C function must not retain or free that temporary buffer or use it after
the call. It may return a compatible pointee only for the immediate
`c_borrow` copy above, not as an escaping pointer. Native code can violate
this contract, so such calls remain `unsafe`. A `cstring` result has a different, borrowed contract described
[below](native-results.md#borrowed-native-strings).

`NativeBuffer` is a zero-initialized byte buffer held only by a strong local: `NativeBuffer dataOwner = new NativeBuffer(lengthValue);`. Its size is a nonnegative `int64`; `dataOwner.count()` returns that size. `dataOwner[indexValue]` reads an `int64` in the range 0–255, and indexed assignment accepts an `int64` in that range. `dataOwner.resize(lengthValue)` returns `void`, preserves the bytes within the new size, zero-initializes newly added bytes, and discards bytes removed by shrinking. Resizing to zero is allowed; resizing to the current size does nothing. A failed resize raises `OutOfMemoryException` and leaves the old buffer intact. Invalid sizes, indexes and byte values cause explicit runtime failures with normal cleanup. The index is checked before evaluating the assigned value. Buffers cannot be returned, captured, stored in fields or collections, or iterated. Ordinary functions and concrete methods can accept [scoped buffer parameters](#scoped-buffer-parameters). Imported C declarations can borrow them through the native pointer forms described below.

```meo
own NativeBuffer dataOwner = new NativeBuffer(1);
dataOwner[0] = 42;
dataOwner.resize(3);
print(dataOwner[0]); // 42
print(dataOwner[2]); // 0
```

### Scoped list parameters

List parameters use ordinary weak access. Declare a weak reference in the
caller before passing a local owner. The same argument rule applies to Meo
functions, methods, constructors, callables and collection methods.

```meo
// stdout:
void addName(weak List<string> namesView) { namesView?.add("Ada"); }
void main() {
    own List<string> namesOwner = new List<string>();
    weak List<string> namesView = &namesOwner;
    addName(namesView);
}
```

`swapContents` takes an explicit weak local or parameter of the same value
list type. A weak receiver uses `namesView?.swapContents(pendingView)`. A missing
receiver skips dispatch. An expired argument fails before mutation. Active
iteration prevents the exchange. Each list retains its own allocation unless
it needs to grow. Growth completes before values change. Both lists keep
their identities. The filesystem package stages names separately and
exchanges the values only after directory enumeration and close succeed.

See [streaming workers](native-packages.md)
for the three-argument native adapter accepted by `NativeBuffer.runAsync`.

### Scoped buffer parameters

Use `NativeBuffer dataView = dataOwner;` to refer to a local buffer. This
binding must have an initializer and cannot escape its source scope. It
shares the same storage without allocating a second owner or registering
a second destructor. A parameter uses `NativeBuffer dataView` for exclusive
writes or `const NativeBuffer dataView` for shared reads. Forwarding or
creating another reference preserves read-only access and alias identity.

```meo
int64 first(const weak NativeBuffer dataView) {
    if (dataView.count() == 0) { return -1; }
    return dataView[0];
}

void putFirst(weak NativeBuffer dataView, int64 byteValue) {
    if (dataView.count() > 0) { dataView[0] = byteValue; }
}
```

Pass an explicit `weak` reference or another compatible parameter. Multiple parameters
may name the same buffer only when all are read-only. A mutable parameter
may be forwarded for reading. A read-only parameter cannot be forwarded
for writing, including through a native pointer, filesystem read or local
`NativeView`. Views inherit the backing parameter's access and still check
their byte ranges. A call may modify bytes before throwing. Callers that
need all-or-nothing updates must stage their output.

Neither form permits replacement, resize, capture, escape, `runAsync` or
direct or indirect suspension. Use a concrete method or function. Virtual
and interface contracts do not carry scoped buffer parameters. A C export
still receives a separate mutable copy from its C caller. Do not forward a
scoped parameter into an export that could resize it.

### Synchronous native buffer arguments

`nativebuffer` and `const nativebuffer` are external parameter types only. Both accept a compatible scoped parameter or a strong `NativeBuffer` local and pass its address without copying for that synchronous unsafe call; lengths must be passed separately. The former maps to C `void *`; the latter maps to C `const void *` and native code must not modify the buffer during the call, including through another alias. A zero-length buffer still supplies a non-null address, but no bytes may be accessed. Native code must not free, retain or return either address, use it after the call, or access outside the buffer. Resizing may change the address and must not overlap native access. Calls are currently synchronous and callbacks into Meo are not supported. These rules cannot be enforced inside native code. Custom alignment, asynchronous access and ownership transfer remain future work.

### Typed byte-array pointers

Imported array parameters use `c_in T[]` for C `const T *` and
`c_inout T[]` for C `T *`. Supported element types are fixed-width signed and
unsigned integers (`int8` through `uint64`), `float32`, `float64`, `char4`,
`bool`, all 17 C integer aliases in the alias table, and already-defined
header-backed native C structs (including nested native structs). `char4`
uses `uint32_t`, `bool` uses C `_Bool`, and each C alias uses its exact C
type. The supplied header must match the element type and pointer constness.
`uint8[]` also accepts a local or compatible scoped `NativeBuffer`; all other typed arrays require
a strong `List<T>` local of the matching element type. C integer aliases are
not Meo element types: use `List<int64>` for signed aliases and
`List<uint64>` for unsigned aliases, as specified in the alias table.

Fixed-width integer, float, `char4`, and native-struct list storage is borrowed
as typed storage. `bool` and all C-alias arrays use call-scoped staging in the
exact C element type, with checked conversion and mutable copyback. Native
struct array storage uses the already-validated C layout; char4 fields,
including nested fields, are validated after mutable calls. A void or
non-void C result does not imply ownership or a transfer of list elements.

An optional array parameter is spelled, for example, `c_in uint8[]?`. Passing
`null` supplies a NULL outer array pointer. Passing a present-empty list,
including a list with reserved capacity or a just-cleared list, supplies a
non-NULL pointer and count zero. A zero-length `NativeBuffer` likewise
supplies a non-NULL address. Neither present-empty form has accessible
elements. Lengths are separate arguments and are not inferred or checked;
native code must honor the actual current count and not access beyond it.

Storage is obtained after all argument expressions have been evaluated, so a
later argument may resize the buffer or grow the list before the borrow
begins. Compatible repeated borrows of the same list preserve pointer
identity, including when the same list is passed through compatible nullable
and non-null parameters. The borrow lasts only for the synchronous call:
native code must not free, retain, return, or access the pointer afterward,
write through a `c_in` pointer, or structurally mutate the list during the
call (including through another alias). These native obligations cannot be
enforced. Invalid mutable `char4` array elements cause fatal cleanup, or
`MEO_FATAL` and context poisoning inside a library call; native side effects
are not rolled back. No general arbitrary-pointer dereference or pointer
arithmetic is provided.

### Synchronous UTF-8 inputs and managed string results

`c_in string` passes a non-null scalar string as a borrowed
`struct meo_utf8_view` with `const char *bytes` and `size_t length`.
The view permits embedded NUL and expires on return.

`extern "C" c_out string` declares a function producing a non-null Meo
string. C returns void and receives a leading
`const struct meo_string_sink *` followed by the declared inputs.
Use zero or more scalar inputs (fixed-width integers, Boolean, Char4,
floating point) or `c_in string`. The usual unsafe direct call and
atomic safety rules apply. See the [managed result contract](native-results.md)
for buffer lifetime, overflow and UTF-8 validation.

### Read-only string arrays

When Meo calls an external C function, use a strong `List<string>` local
for either of these flat representations. Use an explicitly embedded list
at each additional level for nested views.

```meo
// requires: matching C header and native provider
extern "C" void send_names(c_in cstring[] namesValue, c_size_t countValue);
extern "C" void send_text(c_in string[] itemsValue, c_size_t countValue);
extern "C" void send_rows(c_in string[][] rowsValue, c_size_t countValue);

void main() {
    own List<string> namesOwner = new List<string>();
    namesOwner.add("Alice");
    own List<embed List<string>> rowsOwner = new List<embed List<string>>();
    rowsOwner.add(new List<string>());
    rowsOwner[0]?.add("Bob");
    unsafe {
        send_names(namesOwner, namesOwner.count());
        send_text(namesOwner, namesOwner.count());
        send_rows(rowsOwner, rowsOwner.count());
    }
}
```

Matching C header:

```c
#include <stddef.h>
struct meo_utf8_view_1 { const unsigned char *data; size_t length; };
struct meo_utf8_view_2 { const struct meo_utf8_view_1 *data; size_t length; };
void send_names(const char *const *names, size_t count);
void send_text(const struct meo_utf8_view_1 *items, size_t count);
void send_rows(const struct meo_utf8_view_2 *rows, size_t count);
```

- `cstring[]` is flat. Each string has a trailing NUL and the vector has
  a final NULL pointer not included in the count. Embedded NUL triggers
  fatal cleanup before C runs. This does not accept a writable `char **`.
- `string[]` preserves embedded NUL. Lengths are UTF-8 byte counts, not
  character counts; there is no terminator requirement. Each extra `[]`
  adds a numbered view with a `const` pointer to the preceding view type
  and a count of child items. Supply the exact tagged structs in the C header.
  Empty strings and empty child lists use null data and length zero.
- The outer count is a separate argument, not inferred or bounds-checked.
  Empty outer lists pass non-null pointers; a trailing `?` on the array type
  also permits explicit `null`. Only `c_in` is supported.
- Meo stages the copies after evaluating all arguments. Repeat uses of the
  same local with the same representation share one temporary. C must not
  modify, free, retain or return any of these pointers. Meo releases the
  temporary storage after the call or on failure. Unlike `c_array_out`
  results from an exported library, these require no C release function.

## Counted UTF-8 conversion

`NativeBuffer.readUtf8(offset, length)` reads a complete UTF-8 byte
range and returns an independent `string`. Both arguments are positional
`int64` byte counts. Local buffers and scoped parameters, including
`const NativeBuffer`, support this synchronous operation. No import or
`unsafe` block is required for conversion. Import `std.native` to name
`NativeStringError` in a catch clause.

```meo
own NativeBuffer bytesOwner = new NativeBuffer(8);
int64 written = bytesOwner.writeUtf8("café", 0, 1);
string textValue2 = bytesOwner.readUtf8(1, written);
bytesOwner.resize(0);
print(textValue2); // café
```

Use the initialized count returned by a producer. Capacity can include
unwritten bytes. Embedded NUL is data. There is no terminator scan.
The buffer remains owned by the caller, and changing or releasing it
does not affect the result. An empty range at the end is valid.

| Failure | `reasonValue` | `offsetValue` |
| --- | --- | --- |
| Negative offset or length, or range outside the current buffer | `range` | `-1` |
| Invalid lead, overlong scalar, surrogate or value above U+10FFFF | `utf8` | Lead byte within the selected range |
| Invalid continuation | `utf8` | Offending byte within the range |
| Incomplete trailing scalar | `utf8` | Start of that scalar within the range |

All offsets are zero-based. A failed conversion publishes no partial
string. `writeUtf8` remains the reverse operation and may split a scalar
when space runs out. For arbitrary chunks use the streaming decoder.
For a borrowed NUL-terminated pointer use the bounded `copyUtf8Z` API.

## Streaming UTF-8

For UTF-8 byte streams, `import std.native as native;` provides a reusable `native.Utf8Decoder`. The legacy `builtin.native` spelling selects the same class. Ordinary class rules apply. An `own` local or an `embed` field can own a decoder. A `weak` reference shares its stream state without extending its lifetime.

```meo
own native.Utf8Decoder decoder = new native.Utf8Decoder();
weak NativeBuffer bufferView = buffer;
string partValue = decoder.decode(bufferView, offsetValue, countValue);
// At EOF, after processing every chunk:
decoder.finish();
```

`decode` accepts a local or scoped `NativeBuffer` and a nonnegative byte offset and length within it, including a zero-length slice. It returns an independently owned string containing all complete UTF-8 scalars, including embedded NUL. The decoder retains at most three trailing bytes, never a buffer reference; use separate decoders for independent streams. `finish()` returns void and rejects an incomplete final sequence. It does not close the decoder: after a failed finish, additional bytes can complete the sequence. Each result allocation is bounded by the current slice plus at most three pending bytes, not the total stream length.

Malformed input, including overlong sequences, surrogates and out-of-range scalars, throws `native.NativeStringError` with reason `utf8`. Its byte offset is relative to the pending bytes followed by the current slice; a bad continuation may be identified rather than its lead byte. For an incomplete sequence at `finish`, the offset is zero. Invalid ranges throw the same exception with reason `range` and offset `-1`. On either error, decoder state is unchanged and no partial result is returned. Allocation failure is fatal with normal owner cleanup.

Inside `unsafe`, `buffer.runAsync(adapter, msValue)` runs a native adapter on
a bounded worker pool. Insert any matching read-only resource owners and
then an optional error buffer before the timeout, for example
`buffer.runAsync(adapter, leftOwner, rightOwner, errors, msValue)`.
Buffers must be distinct strong locals. The primary buffer may be empty.
Each resource must be a distinct strong local or an independent
[owning field](native-resources.md#direct-resource-field-construction). For example,
`buffer.runAsync(adapter, this?.file, msValue)` borrows the open field.
The worker receives only its native handle. Closing the field revokes delivery
and the runtime defers release through the worker's last access.
The result is an `int64` byte count or a negative status.
The compiler treats the call as a suspension point. See the
[adapter signature and status table](readiness.md#package-operations).

`buffer.writeUtf8(textValue2, sourceByteOffset, bufferOffset)` copies as many UTF-8 bytes from the string as fit and returns the byte count. Both offsets may equal their respective lengths, yielding zero progress; out-of-range offsets throw `NativeStringError` with reason `range` and offset `-1`, without modifying the buffer. Offsets and counts are bytes, not characters: a copy may split a multibyte scalar, so preserve the byte order when sending successive chunks.

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
