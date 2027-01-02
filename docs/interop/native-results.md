# Native output slots and string results

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Keep status and output ownership distinct. A native null result follows the provider contract. The earlier examples below describe the Phase 47 baseline.

## Owned native output slots

For synchronous APIs returning ownership through `T **`, bind an explicit
`c_owned_out T` parameter (or `const c_owned_out T` for `const T **`).
For APIs that transfer an output only under a raw-result condition, use one of
`c_owned_out_if_true T`, `c_owned_out_if_false T`,
`c_owned_out_if_zero T`, `c_owned_out_if_nonzero T`,
`c_owned_out_if_null T`, `c_owned_out_if_nonnull T`,
`c_owned_out_if_eq(N) T`, or `c_owned_out_if_ne(N) T`. Prefix any form with
`const` when the pointee is const:

```meo
// requires: matching C header and native provider
import std.console { print };
extern "C" c_int text_open(c_owned_out_if_nonzero c_char outValue);
extern "C" void text_release(c_inout c_char textValue2);
void main() {
    own NativeResource textOwner = new NativeResource(null, text_release);
    unsafe {
        int64 statusValue = text_open(textOwner);
        // The output is owned only when the raw status is nonzero.
        if (textOwner.isOpen()) { print(textOwner.copyUtf8Z(64)); }
        print(statusValue);
    }
}
```

The readable bound in this example must be guaranteed by the actual C API.
The `null` constructor pre-registers an initially closed strong owner. Its
release must be an external `void` function or an implemented status-release binding with exactly one non-nullable
typed pointer parameter: `c_inout T` for mutable ownership or `c_in T` for
const ownership. This fixes the owner's exact native pointee and constness;
even ABI-compatible but differently declared types cannot substitute.
Supported pointees are C character/integer aliases, fixed-width scalars,
complete header-backed native structs (including nested native structs), and
declared incomplete C struct tags used opaquely.

An owned-out call requires `unsafe`, a matching owner local, and an owner that
is closed after **all** arguments have been evaluated. The owner cannot occur
again in the same call, including as another output or a borrow. If an open
owner is detected at runtime, the call fails before native entry with normal
cleanup. Every slot is a call-scoped,
exactly typed `T *` initialized to NULL, never a cast from `void **`.
Neither the slot nor its address escapes or becomes an ordinary Meo pointer.
Borrowed `c_inout c_ptr` outputs do not adopt ownership and cannot use an owner.

**Binding contract:** `c_owned_out` requires that on **every** return,
irrespective of status, each slot contain NULL or a unique owned handle
releasable by that owner's release. For a conditional form, the condition
controls that contract independently for each slot: when it matches, C must
write NULL or a unique owned handle for that owner's release; when it does not
match, C retains or releases whatever it wrote and transfers no outstanding
ownership to Meo. On a nonmatching result Meo does not read, compare, validate,
free, or otherwise evaluate that slot; it may be indeterminate or dangling.
C remains responsible for fulfilling these unsafe binding contracts.
C must not free or retain the slot, retain its address, release an existing
borrowed handle, or use it asynchronously. APIs with a different error-path
contract need a C adapter; Meo does not assume that C releases outputs on error.
All distinct eligible non-NULL outputs are registered immediately upon return,
before any fallible result conversion, copyback, or scalar/nested-struct
validation. Nonmatching slots are left untouched. NULL leaves an owner closed.
Output status is returned normally and is not replaced with a success-shaped
value. Acquired handles remain owned on native error status and are released
once by close, scope exit, exceptions, or fatal cleanup.

Same-call eligible output aliases of existing current owners, or duplicate
eligible outputs, are contract errors: Meo registers each distinct new handle
once before failing, and never releases an alias twice. Ineligible slots are
not inspected by alias checks. Consumed transfer inputs are cleared before
these checks, so a freed address immediately reused for an output is treated as
a new handle rather than an alias of its former owner. This is not a global
provenance check; uniqueness and validity outside those detectable aliases
remain the unsafe caller's responsibility. Fatal library calls poison their
context and leave exported result slots unchanged, not the already-acquired
owner state.

The conditional predicate uses the exact raw C result, before Meo conversion.
`true`/`false` require `_Bool`; `zero`/`nonzero` and `eq`/`ne` require an
integer result; `null`/`nonnull` require a pointer result. For `eq(N)` and
`ne(N)`, `N` is a decimal integer literal, optionally negative, in
`-9223372036854775808` through `18446744073709551615`, and must also fit the
target C result type. Both normal header validation and generated C enforce
that target limit. `c_owned_out` is the unconditional policy; the conditional
forms do not add an unconditional `always` spelling.
Releases must not fail, suspend, or re-enter Meo; directly invoking the
registered release on its owner is rejected, and library entry rejects
reentry. No general detach, callbacks, or concurrency is introduced; the
explicit transfer contract below is the only implemented additional
ownership-transfer form.

## Conditional native ownership transfer (pilot)

Inside `unsafe`, transfer a matching open local owner. Never transfer a
weak borrow. If a call returns 1 to signal failure, `c_take_always` still
consumes the handle while `c_take_if_zero` leaves it with Meo. The raw
return controls consumption before any wrapper translates the result.
See [explicit close](native-resources.md#status-returning-releases).

Synchronous external C declarations may annotate one or more parameters with
an explicit transfer policy. For example, `c_take_if_true` uses the exact
Meo `bool` / C `_Bool` result:

```meo
extern "C" struct Item { c_int idValue as "id"; }
extern "C" c_owned Item item_acquire();
extern "C" void item_release(c_inout Item itemValue);
extern "C" bool queue_take(c_take_if_true Item itemValue);

void submit() {
    unsafe {
        own NativeResource itemOwner = new NativeResource(item_acquire(), item_release);
        bool taken = queue_take(transfer itemOwner);
        if (taken) {
            // C now owns the item; itemOwner is closed and will not release it.
        } else {
            // Meo still owns the item; it can be used or explicitly closed.
            itemOwner.close();
        }
    }
}
```

The matching C declaration is `_Bool queue_take(struct Item *item);`.
`transfer` is required at the call site and is accepted only for an open
`NativeResource` local whose native pointee type and constness exactly match
the parameter; a closed owner is rejected before native entry. The pointee
must be a supported scalar or C struct pointee (a complete header-backed
struct or a declared incomplete opaque tag). Transfer parameters cannot be
nullable or arrays; calls require `unsafe` and the default C calling convention.
Other ordinary, borrowed and owned-output parameters may accompany them.

| Parameter annotation | Owner consumed when | Required raw C result |
| --- | --- | --- |
| `c_take_if_true`, `c_take_if_false` | `_Bool` is true, false respectively | `bool` / `_Bool` |
| `c_take_if_zero`, `c_take_if_nonzero` | integer is zero, nonzero respectively | supported integer, not `bool` or `char4` |
| `c_take_if_eq(N)`, `c_take_if_ne(N)` | integer equals, differs from `N` respectively | supported integer, not `bool` or `char4` |
| `c_take_if_null`, `c_take_if_nonnull` | pointer is NULL, non-NULL respectively | pointer result, including `NativePtr`, `NativeConstPtr`, `cstring`, `c_ptr`, `c_borrow`, or `c_owned` |
| `c_take_always` | on every return | any supported result, including `void` |

`N` is a decimal integer literal, optionally preceded by `-`, in the range
`-9223372036854775808` through `18446744073709551615`. It must also be
representable by the target C result type; target header validation and
generated C reject out-of-range literals. Named constants, expressions, masks,
and ranges are not supported. The comparison uses the exact raw result type,
without converting a signed result to an unsigned comparison.

Each annotation also permits `const` before it for a const pointee. Policies
are independent: all conditions refer to the **same exact raw result**, not
a converted or success-shaped value. Opposite policies or `always` may be
combined where their result requirements agree. For example:

```meo
extern "C" c_int exchange(c_take_if_zero Item firstValue,
                          c_take_if_nonzero Item secondValue,
                          c_take_always Item third);
// exchange(transfer firstOwner, transfer secondOwner, transfer thirdOwner)

extern "C" c_int submit(c_take_if_eq(42) Item itemValue);
// submit(transfer itemOwner) consumes itemOwner only if the raw result is 42.
```

The binding author guarantees each condition's meaning on every return; zero,
true, or NULL does not inherently mean success. Arguments are evaluated in
source order; after their side effects the owners must still be open. The
external C call itself remains positional; an enclosing Meo call may use
named arguments and evaluate a transfer call as an argument value. If argument
evaluation throws or fails before native entry, no transfer has occurred. The
same owner cannot appear as another argument of the call. Distinct resource
owners with the same handle, when at least one is transferred, are rejected
before native entry; fatal cleanup releases that handle once. This check is
limited to owners visible in the call, not arbitrary native aliases.

The call executes once. Immediately on return all consumed owners are cleared
without releasing or reading their pointees, before output acquisition,
result conversion, validation or other fallible work. C may already have
freed them. Retained owners remain responsible for release and their applicable
`char4` and nested-struct invariants are validated. Owned outputs and direct
factory results are acquired independently on every return under their own
unique-ownership contract. Aliases are checked against *current* owners,
not old addresses of consumed inputs: C may free and immediately reuse those
addresses. Scope exit, close, exceptions and fatal cleanup release each
remaining owned handle once; native contract violations outside detectable
aliases remain unsafe.

The C implementation must honor the binding's contract on every call. Meo
cannot infer, enforce, or roll back native ownership behavior; a mismatched
binary, invalid pointer, or native contract violation can still leak, corrupt
memory, or crash. This pilot adds no general `forget`/`detach`, no managed
object or `NativePtr` transfer. Other ownership predicates, asynchronous
transfers and other C calling conventions need an API-specific adapter or
remain unsupported.

## Owned native strings

The owned operation covers NUL-terminated UTF-8 data owned by a `NativeResource`. A resource may be acquired through the documented `NativePtr` or typed `c_owned T` factory, with a matching release declaration. If a native API's factory or release signatures do not match those declarations, the caller must supply a compatible C adapter.

`resource.copyUtf8Z(maxBytes)` is a synchronous operation requiring `unsafe`. The receiver can be a strong local `NativeResource` or an owning field. Worker access must have finished before copying. `maxBytes` is a positive `int64` count of bytes guaranteed readable from the native address, **including** the terminator. It is an actual accessibility guarantee supplied by the native API, not a guessed scan limit. The native allocation must stay readable and unchanged throughout the copy. A bad pointer, incorrect bound, concurrent mutation, or other native contract violation can still cause memory corruption or a crash.

The operation searches no further than the supplied bound for the first NUL, strictly validates the preceding bytes as UTF-8, and returns a separately owned immutable Meo `string`. An initial NUL produces the empty string; a terminator at the final byte of the bound is valid. The result does not alias native storage and remains valid after the resource is closed. No native pointer escapes into the result.

Conversion failures are catchable through `std.native.NativeStringError`, imported explicitly to avoid global naming conflicts. The import is only required when naming the exception type. It has `string reasonValue` and `int64 offsetValue`:

| Reason | Meaning | Offset |
| --- | --- | --- |
| `closed` | The resource is closed, including a null factory result. | `-1` |
| `bound` | The bound is nonpositive or cannot be represented by the runtime. | `-1` |
| `unterminated` | No NUL occurs within the bound. | The supplied bound. |
| `utf8` | The bytes before NUL are not valid UTF-8. | The start of the invalid sequence, in bytes. |

Validation rejects overlong encodings, surrogates, out-of-range scalars and truncated sequences. A failing conversion produces no string and does not close or consume the resource. The existing owner remains responsible for exactly-once release on explicit close, scope exit, return, exception propagation and allocation failure. If an error is caught while the owner remains in scope, the resource remains open until closed or the scope exits. Exception storage and string allocation failures raise `OutOfMemoryException`. Native release retains its non-failing, non-reentrant contract.

For example, `native_capacity` must return the actual readable extent of the returned allocation.

```meo
// requires: matching C header and native provider
module app;
import std.console { print };
import std.native as native;

extern "C" NativePtr native_result();
extern "C" void native_release(NativePtr pointerValue);
extern "C" c_size_t native_capacity(nativeresource resourceValue);

void main() {
    unsafe {
        own NativeResource resultOwner = new NativeResource(native_result(), native_release);
        if (resultOwner.isOpen()) {
            int64 boundValue = native_capacity(resultOwner).toInt64();
            try {
                string textValue2 = resultOwner.copyUtf8Z(boundValue);
                print(textValue2);
            } catch (native.NativeStringError errorValue) {
                print(errorValue.reasonValue);
                print(errorValue.offsetValue);
            }
        }
    }
}
```

Regression tests cover empty and multibyte strings, terminator boundaries, invalid UTF-8 and bounds, closed resources, independent result lifetime, source-file and package imports, exceptions and allocation failures. Native allocation/release accounting checks exactly-once release, including conversion and exception-storage failures; guarded-memory tests check bounded reads. These checks are regression evidence, not proof of safety against arbitrary native code.

## Borrowed native strings

`extern "C" cstring native_text();` declares a function returning exactly
C `const char *`; the supplied header must agree. The call requires `unsafe`
and produces an inherently nullable `NativeConstPtr` (`NULL` maps to `null`).
There is no automatic string copy or ownership transfer. The pointer is
non-owning: Meo does not retain or free the native storage, and the caller
must respect the provider's constness and lifetime rules.

Inside `unsafe`, `pointerValue.copyUtf8Z(maxBytes)` synchronously copies the
first NUL-terminated UTF-8 sequence into an independent Meo `string`. The
positive `int64` bound is the actual readable byte extent, including the NUL;
the first NUL must occur within it. The pointer and bytes must remain readable
and unchanged throughout the copy, but need not remain valid afterward. The
result remains valid independently. Invalid pointers, incorrect bounds or
concurrent mutation can crash or corrupt memory; the runtime cannot verify
the native contract. The operation neither retains nor frees the pointer.

`std.native.NativeStringError` reports `null` with offset `-1` for a null
pointer, `bound` with `-1` for a nonpositive or unrepresentable bound,
`unterminated` with the supplied bound when no NUL is found, and `utf8` with
the byte offset of the invalid sequence for malformed UTF-8. Null is checked
before the bound. A failed conversion produces no string; allocation and
exception-storage failures are fatal with normal cleanup. This does not change [owned native strings](#owned-native-strings).
`c_owned c_char` results can be wrapped in a `NativeResource` with a matching
release function; automatic conversion of an owned `char *` result to a Meo
string is not supported.

```meo
// requires: matching C header and native provider
import std.console { print };
import std.native as native;
extern "C" cstring native_text();

void main() {
    unsafe {
        NativeConstPtr textValue2 = native_text();
        try {
            string copyValue = textValue2.copyUtf8Z(64); // only if 64 bytes are readable
            print(copyValue);
        } catch (native.NativeStringError errorValue) {
            print(errorValue.reasonValue);
        }
    }
}
```

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
