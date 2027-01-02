# Synchronous replies and retained callbacks

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Preserve callback lifetime, capture restrictions and revalidation across reentrant calls. The earlier examples below describe the Phase 47 baseline.

## Synchronous scalar replies

A C provider may ask a named Meo handler for an immediate scalar answer
during one unsafe call. The two type arguments to `c_reply<Input, Output>`
specify the handler's positional input and return type. For example, this
predicate returns a Boolean for an integer input. The explicit symbol
mapping avoids the system socket function named `accept`.

```meo
extern "C" bool accept(int64 seedValue, c_reply<int64, bool> policyValue) as "scalar_accept";

bool positive(int64 inputValue) {
    return inputValue > 0;
}

bool permitted() {
    unsafe { return accept(42, positive); }
}
```

Each type may independently be `int8`, `int16`, `int32`, `int64`, `uint8`,
`uint16`, `uint32`, `uint64`, `float32`, `float64`, `bool` or `char4`.
All 144 pairs have exact C signatures. Nullable types, strings, C integer
aliases, pointers, resources, records and collections are excluded.

The marker can appear only as the second and last parameter of an ordinary
`extern "C"` declaration. Its input must match the first parameter by value.
Its output must match the provider result. An `atomic_safe` declaration is
invalid. The first argument evaluates once before entry. The second names
a visible, non-generic, top-level Meo function taking one positional input
and returning exactly the declared output. Locals, closures, callable
aliases, methods and external functions cannot supply this argument.

The compiler checks the entire direct helper graph. Handlers may use scalar
parameters and locals, scalar literals, checked integer arithmetic, ordinary
floating-point operations, comparisons, branches, direct scalar helper
calls, returns and throws of empty exceptions. Helpers take zero or more
scalar inputs and return a scalar. Recursion, loops, indirect calls, unsafe
or atomic blocks, shared state, managed captures, tasks, waits and other
operations outside this subset are rejected. Reply providers cannot be
entered from `finally`, including through helpers. The
C ABI and cleanup rules below
distinguish a successful `false` answer from a request to stop.

### Synchronous integer replies

The existing declaration remains valid.

```meo
extern "C" int64 query(int64 seedValue, c_reply_int64 policyValue);
```

`c_reply_int64` and `c_reply<int64, int64>` select the same C signature,
runtime guard and handler checks. Existing packages need no migration.

## Ordered synchronous replies

Parenthesize one or more positional inputs when the provider chooses
their values. The provider can take zero or more seeds and returns an
independent scalar. Each expanded C prototype has at most 32 parameters,
including the function pointer, ticket, counts and output slots where
applicable. This allows 30 scalar seeds and 30 scalar inputs independently.
The unparenthesized forms retain their original constraints.

```meo
extern "C" int64 decide(int64 seedValue, c_reply<(int64, int64), bool> policyValue);

bool less(int64 aValue, int64 bValue) { return aValue < bValue; }

int64 checkOrder() {
    unsafe { return decide(2, less); }
}
```

The provider can compare the seed with a computed value, make another
comparison or stop. Only the provider arguments are expressions. Evaluate
each once in order before entering C. Pass a visible non-generic top-level
function or an enclosing `own` callable local initialized directly by a
closure literal. Parameter types and order must match exactly. A scoped
closure can capture scalar, string and verified record copies or weak class
observations. The invoking task owns the closure for the entire call.
Indirect calls, recursion, suspension, unsafe handler code and entry
from `finally` remain invalid. The provider call requires `unsafe`.

| Marker slot | Handler binding | Permitted answer |
| --- | --- | --- |
| Any scalar from the scalar form above | Ordinary value | Scalar, approved record or copied string |
| Complete pointer-free `extern "C" struct` | Independent record, including nested records and checked fixed fields | Same choices as scalars |
| `copy string` | Owned UTF-8 string value, with local copies and comparisons | Use `copy string` to return text |
| `borrow bytes` (sole input) | `const NativeView bytesOwner`, read only during dispatch | Scalar only |
| `copy List<T>` | Read-only `weak` snapshot of scalars, verified C records, strings or plain text records | Scalar or explicit collection output |
| `copy Map<K, V>`, `copy Set<K>` | Hashable scalar keys and scalar map values | Scalar or explicit collection output |
| `copy List<embed List<T>>` | One level of embedded scalar rows | Scalar or explicit collection output |
| `weak Item`, `copy List<weak Item>` | Existing weak observations via call-only IDs | Scalar or explicit collection output |

An ordered handler may use `for (int64 itemValue in values)` on a direct
`copy List<int64>` input, and likewise for other primitive scalar elements.
The snapshot is private and read-only. Ordinary labels, `break`, `continue`,
return and throw retain their cleanup rules. Sequential loops are allowed.
Each site visits at most the admitted element count once per invocation.
The copy is paid once per input. A membership scan inside a loop can still
make work quadratic. Helpers must form an acyclic graph without loops.
Nested loops, iteration over captures or outputs, and other loop forms
are rejected. These bounds apply per dispatch, not to C provider behavior.

A borrowed view permits only `bytesOwner.count()` and checked `bytesOwner[i]`
reads. Never assign, pass on, capture or store the view. A failed range
check stops publication. See the [ABI](#ordered-reply-abi).

Use count, checked indexing, lookup and membership where defined. The
usual `?.` and `??` rules apply. Input snapshots are read-only. Supply
`weak List<weak Item>` or `weak List<embed Item>` as a provider parameter
to authorize a list of observations. Expired entries disappear. Aliases
and the relative order of live entries are preserved.

A text record is a nonempty `record` with only non-null
`string` fields and no explicit constructor. In `copy List<Label>` the
bridge constructs a private value for each complete group of UTF-8 views.
The field order is declaration order. A handler may copy an element into
a local and compare its fields. A missing field, nullable field, nested
record, weak reference or owner is ineligible. This encoding is input-only.
See the [complete example](../../tests/interop/replies/reply18_text/main.meo).

A collection answer adds a final `weak` parameter to a Boolean handler.
The bridge owns this initially empty list, map or set. Only its handler
may populate it by guarded addition or insertion. Returning `true`
requests publication. Returning `false` discards all staged changes.
The caller supplies separate writable storage. Flat scalar collections,
verified record lists and lists of individually authorized weak IDs are
eligible. Nested, string and embedded-object results need explicit
adapters. Construct fresh children under their destination owner.

```meo
extern "C" int64 collect(c_reply<(int64), copy List<int64>> limits(2048, 64) policyValue);

bool fill(int64 nValue, weak List<int64> outView) {
    outView?.add(nValue);
    return true;
}
```

A guarded call on a single weak class observation may invoke an exactly
resolved nonvirtual method with scalar arguments and scalar or void
result. The compiler verifies the method and its direct helpers. Only
scalar writes through the method's own `this` can be staged. Aliases
read the staged value immediately. Publish it after the handler and
answer checks and final cancellation checkpoint succeed. A later callback
is a separate transaction. Direct weak assignment and shared static
mutation remain invalid.

```meo
class Item { int64 numberValue; }
extern "C" int64 consult(weak Item sourceView, c_reply<(weak Item), int64> readValue);
int64 number(weak Item itemView) { return itemView?.numberValue ?? -1; }
```

Pass a matching existing local owner or weak local. Observe an embedded
child through a weak local. An expired observer reads as null. An unknown
ID stops dispatch before any field read. See the [C layouts and ownership rules](#ordered-reply-abi) and the [working examples](../../tests/interop/replies/reply17/main.meo).

## Retained native callbacks

Desktop executables can register a named `void(int64)` Meo function for
notifications from C. The native thread posts a copied integer, not a call
into Meo. Each `dispatchAsync()` consumes **one** notification on the owning
task. There is no background Meo handler.

```meo
// requires: matching C header and native provider
import std.console { print };
extern "C" NativePtr subscribe(c_callback_int64 postValue, NativePtr contextValue, c_callback_done done);
extern "C" void unsubscribe(NativePtr handleValue);

void onValue(int64 valueData) {
    print(valueData);
}

void main() {
    unsafe {
        own NativeCallback events = new NativeCallback(subscribe, unsubscribe, onValue);
        if (events.isOpen()) {
            events.dispatchAsync();
            events.close();
        } else {
            print("registration failed");
        }
    }
}
```

The matching C header must declare the following signatures (names may vary):

```c
#include <stdint.h>
void *subscribe(int (*post)(void *context, int64_t value),
                void *context, void (*done)(void *context));
void unsubscribe(void *handle);
```

`NativeCallback` is a strong local, not a copyable function pointer. Construct
it in `unsafe` with the start and stop declarations and either a named
Meo handler or an enclosing strong local initialized with a
`void Function(int64)` closure. Only the Meo owner borrows this local.
The registration never receives the environment. Close disconnects the
handler before stop. The native queue remains valid until acknowledgement.
See the [two-subscription example](../../tests/interop/events/events162/api.meo).
The external-only types `c_callback_int64` and `c_callback_done` describe
the adapter and acknowledgment, not general-purpose C function pointers.
Use a native shim for other provider signatures.

- If shared request or queue capacity is exhausted, construction leaves a closed callback and skips the native start call.
- Start may post immediately. Return a non-null native handle for success.
  A null result means failure: all calls must have returned, no pointers
  may be retained, and neither stop nor `done` will run. The owner is closed.
- `post(context, value)` may run on any thread. It returns `0` for queued,
  `1` for full (four pending values), or `2` for closed. A full queue does
  not overwrite earlier values. Acceptance does not guarantee delivery.
- `dispatchAsync()` waits if needed, calls the handler and returns `true`
  on normal completion. It returns `false` when closed. The handler may
  suspend or throw; errors propagate to the dispatch caller, never to C.
  A thrown notification is consumed. Dispatch is not allowed in `finally`.
- `close()` is idempotent. Owner cleanup also closes delivery and discards
  pending values. Stop receives the native handle and must request
  unregistration without blocking the scheduler. Call `done(context)`
  **exactly once** after all posts have returned and future calls are
  impossible. This can happen inside stop or later on another thread.
  Do not touch the context afterward. Shutdown waits for acknowledgment.

See the [Meo fixture](../../tests/interop/callbacks/providers/callback_int64.meo) and
[C provider](../../tests/interop/callbacks/providers/callback_int64_provider.c) for a working pair.

### Ordered reply ABI

For `c_reply<(borrow bytes), int64>` the callback type is
`int (*)(uint64_t, const uint8_t *, uint64_t, int64_t *)`.
The provider keeps storage readable, stable and free of concurrent writes
through dispatch. A zero count permits null. Length must fit `int64`,
address addition must fit the target, and the answer must be aligned and
disjoint from the input. Only the provider can guarantee the actual extent.
The stack descriptor references the original bytes and active ticket.
No payload is allocated or freed by Meo. Invalid input or indexing stops
the reply and discards its answer and edits. The descriptor expires before
C regains control. Choose an explicit copy when stability cannot be
guaranteed across the handler. Never use either mode with invalid storage.


The [ordered form](#ordered-synchronous-replies) keeps the same
ticket, task, thread, atomic guard, cleanup and failure rules. For example,
a provider returning its own status can ask a two-input predicate.

```c
int64_t decide(int64_t seed,
               int (*policy)(uint64_t ticket, int64_t left, int64_t right, _Bool *out),
               uint64_t ticket);
```

The final provider parameters are always the exact function pointer
and ticket. The callback receives the ticket first, the following input
groups in order and one output group last. No variadic arguments or
generic function pointer casts are permitted.

| Logical slot | Input group | Output group |
| --- | --- | --- |
| Scalar | Exact C value as above | Writable pointer to that C type |
| Verified record | Native struct by value | Writable pointer to that struct |
| Copied text | `const uint8_t *, uint64_t length` | `uint8_t *, uint64_t capacity, uint64_t *written` |
| List or set | `const T *, uint64_t count` | `T *, uint64_t capacity, uint64_t *written` |
| Map | Separate key and value arrays, each with a count | Key buffer and capacity, value buffer and capacity, one `uint64_t *written` |
| List of plain text records | `const struct meo_utf8_view *, uint64_t view_count` | Unsupported |
| Embedded scalar rows | Flat scalar array and count, then `const uint64_t *lengths, uint64_t rows` | Unsupported |
| Weak class | `uint64_t` ID originally supplied to this provider | Only as an element of an authorized ID array |

The 32-position limit applies to each expanded prototype separately.
List elements use their scalar or verified native record layout. String
elements use `struct meo_utf8_view` with `const char *bytes` and
`size_t length`. ID arrays use `uint64_t`. A provider list becomes a
read-only ID array and count. Row lengths sum exactly to the flat count.
Empty rows are valid. No descriptor can point to another descriptor.

A [plain text record](#ordered-synchronous-replies) uses an
`record` declaration with non-null `string` fields. This
special input form is available to an ordered reply as a list of rows.
The C prototype takes a flat array of views in row order, then field
declaration order. The ordered reply carries no record headers or
per-row counts. Count every view against the entry limit. Reject an
incomplete final group. A null
pointer with zero length denotes an empty string. No field can be absent.
Charge the view array, logical Meo record storage and UTF-8 bytes to
one budget, including any other arrays and text in the dispatch.
This form shares 1 MiB by default. Validate all ranges and UTF-8 before
construction. Put each zeroed record in the tracked list before the first
field copy so the ordinary record destructor can release a partial row.
No managed struct layout crosses the C interface.

1. Validate records against the actual target headers. A complete record
   may occupy at most 8,192 bytes. The sum of direct input records and
   the answer is at most 20,480 bytes. Larger data needs an explicit
   adapter. A build-time task stack check covers the bridge estimate.
   The provider and handler are responsible for their own call depth. Existing member, extent, offset,
   alignment and identity checks apply recursively. Pointers, bitfields,
   unions, flexible arrays, managed fields in a direct C value and
   unverified layouts need adapters. Field copies never use padding as data.
2. By default the combined text input and answer budget is 1,048,576 UTF-8
   bytes per callback. Preserve embedded NUL. Validate and materialize
   independent inputs before the handler. A zero-length range can use
   null. The caller owns the output buffer and a separate aligned length
   slot. Stage the complete answer, check capacity and cancellation, then
   publish bytes and length. Capacity failure leaves both untouched.
   There is no length probe, implicit retry or truncation. Input and
   output bytes may overlap because all input reads finish first.
3. By default copy at most 1,024 elements per array, with a separate
   1,048,576-byte aggregate array budget unless the dispatch includes
   a plain text record list as described above. Optional `limits(bytes, entries)`
   immediately after the ordered marker sets a single payload allowance
   shared by arrays, text and staged answers per dispatch. Each argument
   is a positive integer literal. The maxima are 16,777,216 and 65,536.
   The separately live provider ID arrays share a call-level byte allowance
   of the same size. Metadata, managed storage capacity and weak controls
   use additional memory. These are payload limits, not heap quotas. Map
   counts must match. Reject duplicate map keys and set entries.
   Count and address arithmetic, alignment and null checks precede
   array reads. Native code guarantees readable, stable ranges through
   the copy and writable output storage through completion. The runtime
   cannot verify the actual extent of foreign storage.
4. Each weak provider argument registers a separate call-only ID in
   the typed stack frame. IDs and tickets share a non-recycling serial.
   C may echo an ID for a matching input during this call. It must never
   retain or forward it. Matching resolves only a weak observation.
   Normal weak reads revalidate the target. Neither a managed address
   nor its control block is a native argument. Stale, wrong-class and
   unknown IDs cannot reach the handler.
5. The dispatch scratch scope tracks materialized strings, snapshot
   owners and weak controls. Drop them on normal and rejected paths
   or unwind to the callback boundary on failure. The entry owns any
   staged string answer until commit or discard, including cancellation
   at the exit checkpoint. Retire the active ticket before releasing
   argument observations or forwarding a pending exception. No cleanup
   step needs another allocation.
6. A Boolean output handler receives a fresh private collection. The
   bridge stages all elements in order before publication. Map capacities
   are independent. All output buffers and the written count must be
   disjoint, correctly aligned and writable. On rejection, throw or
   cancellation every buffer and the count retain their prior contents.
   An ID output selects a live matching individual registration. C cannot
   keep it beyond the provider call.
7. For larger streams use an explicit [chunk adapter](../../tests/interop/replies/reply18/provider.c).
   Submit complete UTF-8 scalars only. The provider must handle a split
   scalar between reads, require forward progress, stop at the first error
   and commit its own unpublished staging only at end of input. A successful
   individual reply cannot roll back an earlier one.

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
