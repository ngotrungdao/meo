# Native resource ownership and transfer

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Initialize embedded resources before publication and preserve dependency-ordered cleanup. Explicit close is a resource state, never an empty child slot.

## Native resource ownership

For unconditional or success-only handle transfer, see [consumption on native return](native-results.md#conditional-native-ownership-transfer-pilot). For a failed explicit close, see [why cleanup cannot retry](#status-returning-releases).

A `NativeResource` owner is a strong local, a supported owning instance
field or a temporary root used during a move or return. Each open owner
holds one unique native handle and its matching release contract.
A closed owner holds no handle. An uninitialized resource field is closed
even before its wrapper is allocated.

| Operation | Ownership and failure behavior |
| --- | --- |
| Acquire | Prepare a tracked owner before calling C. Register each distinct eligible result before fallible validation. A null result leaves the owner closed. |
| Borrow | Check the handle after evaluating arguments. The owner retains responsibility for release. |
| Move within Meo | Prepare a closed replacement before detaching the source. Move the wrapper with its release contract and view identity. The source becomes closed. |
| Replace a field | Stage the incoming owner first. Publish the new child before destroying the old child. A failure before publication leaves the old field installed. |
| Return | Keep the result rooted across finalizers. If a finalizer throws, release the pending handle before forwarding the exception. |
| Transfer to C | Only a matching native transfer predicate consumes the handle. Consumption closes the owner and invalidates its views without invoking its release function. |
| Close or destroy | Invalidate the handle and its views before calling the release function once. Closing a closed owner does nothing. |

A move that fails while allocating the closed replacement leaves the source
intact. These guarantees apply to each ownership transition. They do not
undo side effects of evaluating arguments, native calls, or finalizers.
A moved-from owner and an explicitly closed owner have the same runtime
state. A matching owned output can reopen either without reviving old views.

### Compile-time resource flow

Within a function, the compiler tracks open, closed and transferred owners.
It rejects a borrow, view construction or move when every path reaching
that use has a closed or transferred source. A definitely open owner cannot
receive a native owned output. Repeated `close()` and `isOpen()` remain valid
after close or transfer. A matching owned output can reopen the source.
The string conversion `copyUtf8Z` retains its catchable closed-resource error.

An `isOpen()` guard narrows the state on each branch. For example, after
`if (rOwner.isOpen()) { rOwner.close(); }` both paths leave the owner closed.
The compiler combines paths through branches, loop back edges, breaks,
continues and exception handlers, including exits through `finally`.
It uses native success predicates to distinguish conditional transfers
and eligible outputs. A result saved directly in a declaration can refine
the owner until the result or owner changes. An eligible output can still
be null.

The compiler tracks fields separately on owners it can prove unexposed.
A weak local that only tests for null or calls a resource field's
`isOpen()` shares the original field's facts. A direct internal helper
can inspect a weak parameter under the same restrictions. The weak
reference never extends the owner's lifetime.

For example, if `boxOwner` owns `itemChild`, the test below refines that field.

```meo
weak Box checkView = &boxOwner;
bool readyValue = checkView?.itemChild.isOpen();
if (readyValue) { boxOwner.itemChild.close(); }
```

Closing, replacing or transferring the field invalidates a saved test.
Reassigning a weak local changes its target. It does not change the
original field or a saved test of that field. At a branch or loop join,
a new test through the alias refines a field only when every incoming
path identifies the same live owner. Leaving scope still expires weak
references to that owner.

The compiler follows forwarded arguments, recursive helpers and actual
weak captures when it can check all relevant bodies. For virtual and
interface calls, every possible target must preserve the field. An
unknown callable, a reference stored outside the analyzed scope or a
possible mutation through an alias prevents the proof for the affected
field. Other independent resource fields can still be checked. Runtime
checks remain in place, including when a factory can return null. Successful
local replacement marks the destination open and the source transferred.

### Weak resource parameters

An internal function or concrete class method can receive a native resource
by weak reference. The caller retains ownership. Use `weak` before the
parameter and `?.` to call its methods. Generic declarations can use
the same weak parameter with a fixed typed release function. For example,
`void inspect<T : value>(const weak NativeResource<release> item, T label)`
can infer `T` from the label. The release contract supplies no inference
evidence. Each specialization enforces the ordinary restrictions on
aliases, mutation, escape and suspension. A read-only parameter cannot be
forwarded to a mutable parameter. Calling a generic helper that may yield
is forbidden while the weak resource parameter is in scope. The caller
can yield after the helper returns and that access ends.

```meo
extern "C" void release(c_inout uint8 p);
extern "C" c_int read_byte(c_in uint8 p);
extern "C" void clear_byte(c_inout uint8 p);

int64 inspect(const weak NativeResource<release> itemView) {
    if (itemView?.isOpen() == true) {
        unsafe { return read_byte(itemView); }
    }
    return -1;
}

void clear(weak NativeResource<release> itemView) {
    if (itemView?.isOpen() == true) {
        unsafe { clear_byte(itemView); }
    }
}

void reset(weak NativeResource<release> dataView) {
    if (inspect(dataView) > 0) { clear(dataView); }
}
```

- `const NativeResource<release>` permits shared reads, including
  read-only views and native `c_in` access.
- `NativeResource<release>` permits exclusive access to the pointee.
  It requires a mutable release contract. It can be forwarded for reading
  or writing. A read-only reference cannot be forwarded for writing.
- Pass a compatible weak resource parameter or `null`. Direct owner
  arguments and local `NativeResource w_` aliases are rejected.
  Non-null arguments must match the exact typed release declaration. A local
  can appear in multiple resource positions only if all are read-only.
- Neither form permits closing, reopening, replacing, transferring, capturing
  or storing the reference. Functions with these parameters cannot suspend
  directly or through a callee. Ownership transfers to native C functions
  retain their existing explicit contracts.

`itemView?.isOpen()` yields
`false` for a live closed owner and `null` for a missing or expired target.
Access to native data still requires an open handle. Unsafe C functions must
honor the declared access mode and must never retain the pointer.

Argument evaluation finishes before the callee registers weak references.
If registration fails, unwinding releases any earlier references. Earlier
argument side effects remain in effect. A reference follows resource identity
across a move. It expires when its target is destroyed or the observed handle
generation changes. Reopening a slot cannot revive a previous reference,
even if the native address is reused. Each call releases its weak references
on all supported exits.

Resource field arguments, virtual dispatch and exported C signatures are outside
this parameter form.

### Local resource construction

A strong local can own an opaque pointer returned by a native factory.

```meo
// requires: matching C header and native provider
import std.console { print };
extern "C" NativePtr native_open(cstring nameValue);
extern "C" void native_close(NativePtr handleValue);
extern "C" c_int native_use(nativeresource handleValue);
void main() {
    unsafe {
        own NativeResource handle = new NativeResource(native_open("example"), native_close);
        if (handle.isOpen()) {
            print(native_use(handle));
            handle.close();
        }
    }
}
```

The constructor requires a direct external factory call and a matching external release declaration with one pointer parameter and either a `void` result or the status-release contract below. A `NativePtr` factory uses a `NativePtr` release; a `c_owned T` scalar or complete/incomplete native-struct pointer factory uses a release with matching pointee type and constness. Typed `c_in`/`c_inout` resource borrows use that same exact declared pointee, with const resources restricted to read-only borrows. The release name is a constructor-only declaration reference, not a callable value. Owner storage is allocated and tracked before the factory runs, and its result is registered immediately. A null result creates a closed resource. `isOpen()` checks it; `close()` invalidates it and releases an open handle once, and repeated close is harmless. Scope exit, return, exceptions and Meo runtime failures also release open handles. These operations do not guarantee flushing.

### Status-returning releases

The implemented status slice is a C `int` result (`c_int`) with a
binding-specific nonzero failure predicate:

```meo
// requires: matching C header and native provider
extern "C" NativePtr native_open();
extern "C" c_int native_close(c_release_if_nonzero NativePtr handleValue);
void main() { unsafe {
    own NativeResource resource = new NativeResource(native_open(), native_close);
    int64 statusValue = resource.close() ?? 0;
    // This caller treats an already closed resource as success.
} }
```

Typed owners instead use `c_release_if_nonzero c_inout T` or
`c_release_if_nonzero c_in T`, matching the factory's pointee and constness.
The release declaration must have exactly this one non-nullable parameter and
a `c_int` result; the annotation is only usable as a `NativeResource` release,
not as a directly callable C function. Typed `T` must match the factory's exact
pointee type and constness. An initially closed owner can use
`new NativeResource(null, native_close)`. The generated C verifies that target
`int` fits `int64`; normal C header signature checks apply. Other result types
and release predicates are not implemented.

**Binding contract:** the C release consumes the handle on **every return**,
including nonzero failure. It must return normally and must not abort, longjmp,
suspend, or re-enter Meo. Meo invalidates the owner and its views before the
call. Explicit close returns the raw status, or null if already closed, and
does not report failures. A zero status emits no automatic-cleanup diagnostic;
each nonzero status prints a fixed failure line to stderr. Automatic scope,
replacement, exception, cancellation, fatal and library cleanup continues after each such failure,
without allocating or replacing a primary exception, fatal outcome, or
library-call result. See [release and failure priority](../memory/lifetime.md#release-and-failure-priority).
Stderr reporting is best effort, not a structured library
diagnostic channel; failures of the diagnostic sink itself cannot be reported.
The binding is unsafe: Meo cannot verify that native code fulfills these
promises.

`nativeresource` is an external-only parameter mapped to C `void *`; it accepts an open strong `NativeResource` local or supported owning field and supplies a synchronous borrowed handle. Passing a closed resource fails explicitly with normal cleanup. Resource owners cannot be implicitly copied, aliased, captured or stored in collections. The [worker adapter](readiness.md#package-operations) permits checked asynchronous access to an independent handle. Factories and borrowed calls require `unsafe`: the factory must return a uniquely owned handle, and native code must not retain, return, or release a borrowed handle or otherwise invalidate it. A void release must not fail, suspend, or re-enter Meo. Such native contracts cannot be enforced by Meo; crashes, contract violations and process termination are outside the cleanup guarantee. Deferred release belongs to internal runtime operations only. It does not extend the lifetime of a C argument.

### Explicit resource transfers

See the [raw return predicates](native-results.md#conditional-native-ownership-transfer-pilot).
A borrow cannot transfer a handle. A failed explicit status-returning
`close()` still consumes the handle.

Every `transfer` expression must appear inside an explicit `unsafe` block
in the current function, method, constructor, closure, task or isolate.
This applies to transfers between Meo slots, typed returns and arguments
to native transfer parameters. An enclosing caller's block or a block
around the creation of a closure, task or isolate cannot authorize its body.
The compiler reports `transfer requires an unsafe block` at the keyword.

Use the smallest block that covers the transfer and any use of a new
local declared in that block. Leaving the block cleans up its local owners.
An ordinary caller can use a wrapper that performs the transfer internally.
Standard packages use [direct field construction](#direct-resource-field-construction)
instead and keep each handle with one owner throughout its lifetime.
Managed strong bindings remain permanent, including inside `unsafe`.

Use `transfer` to move a native resource to one owner. The source and destination
must use the same resolved release declaration, including its pointer type,
constness and release policy. The compiler infers the contract of a new local.
A weak parameter can never supply or receive ownership. An owning field can
be reached through a live weak parent.

| Source | New local | Existing local | Owning instance field | Typed return |
| --- | --- | --- | --- | --- |
| Open strong resource local | Yes | Yes | Yes | Yes |
| Open resource field, including nested fields | Yes | Yes | Yes | Yes |
| Internal resource function result | Yes | Yes | Yes | Yes |
| Concrete resource method result | Yes | Yes | Yes | Yes |
| Weak resource parameter | No | No | No | No |

```meo
unsafe {
    own NativeResource dst = new NativeResource(transfer srcOwner);
    dst = transfer boxOwner.itemChild;
    dst = transfer makeItem();
    dst = transfer boxOwner.take();
    pairOwner.rightChild?.itemChild = transfer pairOwner.leftChild?.itemChild;
}
```

The source becomes closed. Its resource object, handle and live views move
together. Views of the replaced destination expire, even if that wrapper is
later reopened through an owned output. Replacing an open destination invokes
its automatic release once. A nonzero status is reported and replacement
completes. Direct local self-transfer is rejected at compile time. A closed
source or overlapping field slots detected at runtime fail with cleanup.

Existing locals and populated fields can exchange wrappers without allocating.
A field-to-field move relinks the resource directly and clears the source slot.
A first move from a local into an empty field needs a closed replacement for
the local. Resolving nested weak receivers can also allocate.

A call result is staged under a separate owner until return and cleanup
succeed. An allocation failure, exception or cancellation before commit
leaves the destination unchanged by the transfer. Side effects of evaluating
the source still apply. Scope exit releases all remaining owners. Native C
factory results still require the existing explicit construction and release
contract. The native parameter transfer policies are unchanged.

Internal functions and concrete class methods can declare a typed release contract, and
instance class fields can use the same contract:

```meo
NativeResource<release_item> makeItem() {
    unsafe {
        own NativeResource itemOwner = new NativeResource(acquire_item(), release_item);
        return transfer itemOwner;
    }
}
class Holder { embed NativeResource<release_item> itemChild; }
// With a strong local holder:
unsafe {
    holder.itemChild = transfer makeItem();
    own NativeResource itemOwner = new NativeResource(transfer holder.itemChild);
}
```

The contract must name the same external release declaration as the source,
with a non-nullable exact `c_in T` or `c_inout T` pointer, including constness.
Both `void` and the documented `c_int` status release are supported.
Return expressions require explicit `transfer` of a local, supported field,
or direct resource-returning call. A pending return remains owned through
`finally`; if a finalizer throws, it is released before propagation.
Resource fields start closed.

### Direct resource field construction

Use `new NativeResource` inside `unsafe` to initialize a closed, independent
resource field in its owning object. Constructor code uses `this.file`.
An ordinary method uses `this?.file`.

```meo
class Reader {
    embed NativeResource<closeFile> file;
    constructor(string pathValue) {
        unsafe { this.file = new NativeResource(openFile(pathValue), closeFile); }
    }
}
```

The factory must be a direct external call with an owned result. The
release declaration must match the field exactly. A factory returning a
null pointer leaves the field closed. A literal `null`, a transferred owner,
a dependent field, and factories with owned outputs, consuming parameters
or callback registration are outside this construction form.

The compiler rejects a field known to be open. At runtime, a missing weak
receiver skips the arguments. After argument evaluation Meo rechecks the
original receiver and skips the factory if it expired. A still-open field
fails before entering C and receives normal cleanup. Close the field before
opening it again. Meo prepares the field's tracked storage before acquisition
and registers the result there immediately. Constructor failure releases
every acquired handle.

### Resource-owning classes

A resource field belongs to its enclosing object. A constructor can use
`this.itemChild` directly. Instance methods use the ordinary weak receiver
`this?.itemChild`. An embedded receiver also requires guarded access, as in
`outerOwner.box?.itemChild.close()`. Destroying a partially constructed derived
object releases acquired fields, including those in its base class.

```meo
class Box {
    embed NativeResource<release_item> itemChild;
    constructor() { unsafe { this.itemChild = transfer makeItem(); } }
    void replace() { unsafe { this?.itemChild = transfer makeItem(); } }
    void close() { this?.itemChild.close(); }
    NativeResource<release_item> take() {
        unsafe { return transfer this?.itemChild; }
    }
}
```

The old field remains owned until the replacement is ready. If the destination
expires while evaluating the source, cleanup releases the staged result.
A missing weak method receiver skips its arguments. If it expires during
argument evaluation, the method is skipped. A skipped resource call leaves a
new local closed and an existing destination unchanged. A return still
requires an open resource.

On an expired parent, `isOpen()` reports false and `close()` does nothing.
Operations requiring a live field, including a native borrow or an explicit
move from that field, fail with cleanup. Fields support compatible synchronous
C borrows, [worker access](readiness.md#package-operations), explicit
native transfers and owned outputs. A new `NativeView`
still requires a local owner or compatible weak parameter.

Resource signatures support concrete instance and static methods. Virtual,
override, interface and exported C resource signatures remain unsupported.
The library C ABI and C ownership contracts are unchanged.

### Resource dependencies

A dependent resource must close before the resource it uses. Declare
`dependsOn` on an instance field to enforce that order within one object.

```meo
class Session {
    embed NativeResource<release_db> dbChild;
    embed NativeResource<release_stmt> stmtChild dependsOn dbChild;
    embed NativeResource<release_row> rowChild dependsOn stmtChild;
}
```

Here a row needs an open statement, and a statement needs an open database.
The object owns all three. Automatic cleanup releases the row first, then
the statement, then the database. No additional strong reference is created.

- A field may name one earlier resource field on the same object, including
  an inherited one. Several fields may depend on the same provider. The
  declaration order excludes self-dependencies and cycles.
- Acquire the provider first. Transfer an open resource into the dependent
  field or use an existing owned-output binding. The provider must be open
  at transfer commit or before native entry for an output. A null or
  ineligible output establishes no dependency.
- The dependency lasts from publication until close or replacement. While
  it is live, closing, moving, replacing or passing the provider to a
  consuming native parameter fails with cleanup. A native call cannot
  consume a provider and create a dependent on it in the same call.
  These checks include weak aliases. They run before native consumption.
- A dependent can be read, closed, reopened or replaced when it has no
  live dependents of its own. Reading an open field remains valid while
  it has dependents. Moving a declared dependent out of its field is a
  compile-time error, including a return or a native transfer.
- A failed result or interrupted replacement leaves the old relationship
  intact unless evaluating the source explicitly changed it. Before
  publication, native code and the caller remain responsible for any
  lifetime requirements of a staged handle.

The declaration enforces release order. It cannot verify which native
handles a C library actually uses. Existing C signatures, pointer lifetime
rules and release contracts still apply. See the
[composition fixture](../../tests/interop/providers/runtime/native_composition.meo).

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
