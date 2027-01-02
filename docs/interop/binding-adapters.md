# Generate owners, workers and events

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

## Generate records and checked accessors

See the [review decisions](../../tests/interop/providers/native_types_tests.py),
[provider](../../tests/interop/bindings/types164/vendor.h) and
[Meo caller](../../tests/interop/bindings/types164/api.meo). The examples below
are offline author decisions. The consumer uses ordinary V1 imports.

- For a named, naturally laid out C struct passed or returned by value,
  use `{"kind":"record"}` and list the reviewed entry header before
  `bindings.h` in the template, for example
  `headers = ["vendor.h", "bindings.h"]`. Use a guarded header suitable
  for every selected C unit. The generator emits nested records before
  their parents, names `struct Point` as `Bound_Point` and maps `x` to
  `xValue`. Use supported scalars, complete named records or one-dimensional
  [fixed array fields](native-types.md#fixed-arrays-in-c-records)
  of `uint8_t` or `int`. A record declaring an array uses a zero-argument
  constructor. Keep pointers, other arrays, packed records, unions and
  bitfields behind adapters. See [layout limits](native-types.md#scoped-pointers-to-c-structs).
- For a call-scoped array use `kind` of `buffer`, `units` of `elements`,
  `storage` of `scoped`, `owner` of `caller`, `retention` of `borrow`,
  `release` of `return`, a direction, explicit nullability and a separate
  `capacity` such as `{"parameter":1}`. The original C parameter must be
  a scalar pointer or an unsized array. The generated declaration uses
  [typed array pointers](native-views.md#typed-byte-array-pointers).
  The author must check that the supplied count fits the actual storage.
  The call cannot retain, resize or release the storage.
- For a function with a non-null mutable borrowed handle, an `accessors`
  list can expose named fields separately. Each entry names a zero-based
  handle parameter. Here are three entries for the sample.

```json
[
  {"parameter":0,"name":"readSlot","mode":"get","path":["part","slots"]},
  {"parameter":0,"name":"writeLevel","mode":"set","path":["part","level"]},
  {"parameter":0,"name":"readNumber","mode":"get","path":["data","number"],"tag":"kind","equals":2}
]
```

The private functions return 1 on success and 0 on rejection. Pass the
live owner, a `c_size_t` index for a fixed one-dimensional array, then
a mutable output for `get` or a value for `set`. Rejection preserves
the destination. Leaves are C `int` values or named `unsigned int`
bitfields of 1 through 32 bits on a 32-bit unsigned representation.
Bitfields use C field access, never an address or an assumed bit order.
A direct union member needs the outer C `int` discriminator and the
reviewed value that makes that member active. The provider must guarantee
that relationship and exclude concurrent mutation. No field pointer
escapes the call.

A function declared `int formatValue(const char *, ...)` may use a
`variadic` decision of
`{"format":"%d %u %.1f","arguments":["short","unsigned int","float"]}`.
Supply one `{"kind":"value"}` per listed argument and for the result.
The wrapper supplies the literal and promotes the arguments to `int`,
`unsigned int` and `double`. Only space-separated `%d` (signed char,
short or int), `%u` (unsigned int) and `%.1f` (float or double) are
available, with 1 to 16 arguments. Review the provider's actual format
semantics. Other formats and dynamically supplied call shapes require a
manual adapter.

## Generate resource owners

Use the [review decisions](../../tests/interop/resources/native_resources_tests.py)
and [provider](../../tests/interop/resources/resources156/vendor.h) as a complete
example. The author JSON is consumed offline. These options do not change
`meo.toml` or add language syntax.

For a group of resources with fixed dependencies, add the following
`owner` object to the root factory decision, here `functions.open_root`.

```json
{
  "class": "Session",
  "fields": [
    {"name": "root", "factory": "open_root"},
    {"name": "branchChild", "factory": "open_leaf", "parent": "root"},
    {"name": "tip", "factory": "open_leaf", "parent": "branchChild"}
  ]
}
```

Each factory returns C `int` with a nonzero error and takes one owned
output (transfer `always` or `zero`), optional C `int` arguments and at
most one non-null borrowed mutable parent. The output decision names
the parent parameter by zero-based index. The field names its matching
earlier owner. A factory can be used more than once. This form requires
a typed void release. Review which failures can leave a non-null handle
before selecting a transfer predicate.

The generator writes a private class with `NativeResource` fields and
[`dependsOn`](native-resources.md#resource-dependencies). Its `acquire`
method takes the remaining scalar arguments in field and parameter order.
It returns zero on success, the original C status on failure,
`-2147483649` for a missing successful output or `-2147483650` if any
field is already open. A failed attempt unwinds newly acquired fields
in reverse order in `finally`. An already-open group stays intact.
Call `close()` explicitly or let Meo destroy the owner. The
[example caller](../../tests/interop/resources/resources156/api.meo) also tests
scope exit after an exception.

For independent owners, the existing `take` decision emits `c_take_always`
or the matching `c_take_if_…` predicate on a typed handle. Call explicitly
with `transfer itemOwner` inside `unsafe`. A rejected transfer leaves the original owner
responsible. On acceptance only C may release the item. The generator
never moves a dependent field out of its owner.

## Stage a synchronous byte transform

For a function of the following shape, add `"byte_adapter": {"alignment": 4}`
to its decision. Extra trailing C `int` arguments are optional.

```c
int transform(const unsigned char *src, int n, unsigned char *dst,
              int capacity, int *written, int mode);
```

Use non-null, caller-owned `buffer` decisions with units `bytes`,
storage `scoped`, retention `borrow` and release `return`. Set direction
to `in` and `out` respectively. Set their capacities to `{"parameter":1}`
and `{"parameter":3}`. Mark `written` as a non-null `output` with
`commit` set to `zero`. The function reports errors on nonzero. Choose
1, 2, 4, 8 or 16 for the required address alignment in bytes.

```meo
weak NativeBuffer srcView = srcOwner;
weak NativeBuffer dstView = dst;
own Result_transform result = new Result_transform();
int64 status = result.transform(srcView, 4, 1, dstView, 4, 2, 0);
```

The first two numbers specify source offset and byte count. The next
pair specifies destination offset and writable capacity. Only the scoped
helper should call the private raw binding. It passes both actual buffer
sizes after argument evaluation. Meo rejects conflicting scoped aliases.
The C adapter checks ranges by subtraction, C integer limits, overlap and
alignment before provider entry. Even an empty range has a non-null
address and zero available bytes. The provider must respect both bounds.
Nothing may retain, free or return a borrowed address.

Read `status` first. Zero publishes exactly `result.written` bytes. A native
error preserves its original status. The adapter returns `-2147483649` on
invalid input, `-2147483650` on staging allocation failure and `-2147483651`
on a missing or impossible count. On failure the result count is zero
and the destination stays unchanged. The temporary stage is always freed.

## Generate a deferred worker

Use [runAsync](../internals/scheduler.md) with an independent native
resource for each worker. The [example decisions](../../tests/interop/events/native_deferred_tests.py)
wrap [six fixed hooks](../../tests/interop/events/deferred165/provider.h). On
`reserveSlot` supply the following `worker` object. Each other hook needs
`{"worker_for":"reserveSlot"}`. Inspect all six in the same review.

```json
{
  "submit": "submitSlot", "step": "nextSlot", "cancel": "cancelSlot",
  "drain": "drainSlot", "retire": "retireSlot",
  "limit": 16, "alignment": 8, "steps": 4096,
  "final_access": "drain-return",
  "workers": {"work": "inout", "sendBytes": "in", "receiveBytes": "out", "nativeOnly": "native"}
}
```

Inside `unsafe` call `dataOwner.runAsync(work, port, -1)`. Use a strong
local buffer and a distinct open, independent resource. Set the byte
limit and step budget to positive integers and alignment to a power of
two. All three fit a positive signed 32-bit integer. The provider must
bound each step and guarantee that drain returns after the last access,
even after cancellation. A poll budget alone cannot enforce that promise.
An unsound C contract must be rejected during review.

| Direction sent to submit | Initial slot | Successful delivery |
| --- | --- | --- |
| 1, `in` | Copy the input snapshot | Return zero |
| 2, `out` | Clear the slot | Copy the reported prefix |
| 3, `inout` | Copy the input snapshot | Copy the reported prefix |
| 4, `native` | Provider-owned initialized storage of `limit` bytes | Require an empty receiver and return zero |

Reservation gives an exclusive writable range and a fresh nonzero ID.
Zero refuses the operation without retaining anything. Submission returns
zero only when no work started, one on success. Other statuses require
cancel and drain. Step returns zero for pending or one with a matching
ID and byte count. Stale IDs are ignored within the budget. Other statuses
or budget exhaustion request cancellation. Drain must tolerate inline
acknowledgement. Retire returns the reservation exactly once. The slot
stays valid through the copy after drain. Never retain the poll context,
a pointer to an output argument or an address from Meo. See the
lifetime review.

## Generate private native helpers

Run this command **before inspection**. The generated header belongs
inside the package and is included by its independent C provider unit.
The ordinary review pins it as a transitive input. Regenerate it and
inspect again when the configuration changes.

```text
meo-bind --root . generate-support resources/support.h --prefix ui --slots 64
```

Use one prefix and one translation unit per registry domain. The example
uses the `meo_ui_` prefix. Keep both structures zero-initialized, at a
stable address, inside a native owner. Serialize all access on that owner.
Never copy a live structure or send it across threads. The helpers reject
copies at different addresses. Only the session counter is atomic.

- **Dynamic children.** Choose 1 through 65,536 slots. Call `start`, then
  `track` with the native child and a nonzero package type ID. Keep the
  returned key. On failure the parent still owes cleanup. `lookup` checks
  domain, session, type, slot and generation. The [native deletion hook](../../tests/interop/resources/resources156/registry.h)
  calls `deleted` synchronously before freeing or reusing storage, even
  with event delivery disabled. A full registry refuses new keys.
  Exhausted slots stay retired for the session. Session exhaustion blocks
  fresh sessions. `stop` retires all keys before parent destruction.
  Only the native parent destroys the children.
- **Retained copies.** Use `init` with allocator, disposer, install and
  detach functions. `replace` allocates and copies the supplied bytes
  before installation. A successful install ends access to the old bytes.
  Failure must leave the old address installed and retain no new address.
  `access` permits one synchronous native operation. During that operation,
  cancellation requests `close`. New access and replacement are refused.
  On return, detach ends all outstanding use before the copy is freed.
  Detach and disposal must be allocation-free and cannot fail. Keep the
  enclosing owner alive until the outer call returns. [Example hooks](../../tests/interop/resources/resources156/storage.h)
  cover failed replacement, embedded zeros and cancellation.

The author supplies the library-specific hooks. An ordinary Meo borrow
always expires on return. Only an independently allocated native copy
can be retained. These helpers do not authorize a direct call passing
temporary memory to a retaining function. Asynchronous access remains
outside this contract.

## Generate bounded events

Use this desktop executable profile for notifications that can wait
until the owning task polls. Keep decisions requiring an immediate
answer in C. The version 1 example below uses four integer snapshots.
For larger queues or counted data, see [version 2](#configure-a-larger-queue-or-a-counted-payload).
Both profiles use three ordinary C provider functions. See the [example header](../../tests/interop/events/events157/vendor.h).

```c
struct Stream;
struct Notice { int slot, generation, code, value; const char *temporary; };
typedef void (*Notify)(void *, const struct Notice *);
struct Stream *listen_events(Notify receive, void *context);
void detach_events(struct Stream *stream, void (*done)(void *), void *context);
int current_object(struct Stream *stream, int slot, int generation);
```

Inspect all three names together. In the schema 1 decisions, use this
`functions` object. These are author-tool settings. A standalone
`callback` lifetime review does not select an event adapter.

```json
{
  "listen_events": {
    "events": {
      "name": "Feed", "handler": "receive",
      "stop": "detach_events", "validate": "current_object",
      "identity": ["slot", "generation"], "fields": ["code", "value"],
      "thread": "main", "posts": "any", "delivery": "queued",
      "capacity": 4, "coalesce": "none", "overflow": "reject-new",
      "failure": "null-quiescent", "release": "stop-then-ack"
    }
  },
  "detach_events": {"event_for": "listen_events"},
  "current_object": {"event_for": "listen_events"}
}
```

Run `review` and `generate-package` as above. The tool checks the
signatures, context and callback types, provider handle and selected
record fields. Select at least two identity fields including generation,
followed by at least one payload field. In version 1, each is a distinct plain
C `int`. Field names and order come from the decision. The callback
copies only these fields. For example, `temporary` never enters the
queue. The provider must guarantee that the selected fields are
initialized and readable until its callback returns.

The package author writes a named Meo handler. The first parameter is
a token valid only during this dispatch. The remaining values follow
the identity and payload lists in order.

```meo
void receive(int64 turn, int64 slotValue, int64 generation,
             int64 codeValue, int64 valueData) {
    if (codeValue == 7) { unsafe { FeedCancel(turn); } }
}
```

Use the generated start, stop and dispatcher with a strong local
[`NativeCallback`](callbacks.md#retained-native-callbacks).
Keep it on the entry thread and owning task for the session. Use the
following pattern inside an `unsafe` block. The
[complete consumer](../../tests/interop/events/events157/api.meo) exercises
a throwing handler, a suspended handler and task cancellation.

```meo
own NativeCallback feed = new NativeCallback(FeedStart, FeedStop, FeedDispatch);
if (feed.isOpen()) {
    // Run the native operation, then poll once after it returns.
    if (FeedPending() == 1) { feed.dispatchAsync(); }
    feed.close();
}
```

- `FeedPending()` reads readiness without waiting. It returns 1 for a
  committed ticket, 0 for empty, -1 for wrong thread, reentry or an
  active handler and -2 for inactive delivery. Check it before each
  dispatch. Calling `dispatchAsync()` on an empty open callback waits.
  An accepted ticket can become stale, so a successful dispatch does
  not guarantee a handler ran. Only the generated dispatcher should
  consume tickets or use the private take and finish helpers.
- Each version 1 registration has four fixed snapshots. Admission order is FIFO.
  Each snapshot has a unique integer ticket in the existing four-slot
  runtime queue. There is no coalescing or overwrite. `FeedOverflow()`
  reports sticky bits for full or exhausted capacity (1) and a competing
  producer (2). Both reject the incoming event. Inspect the flags before
  closing. There is no retry loop or per-post allocation.
- Object deletion must invalidate the provider's identity immediately,
  independently of queue capacity. `current_object` must return exactly
  1 only for a live object belonging to the current registration with
  the expected generation and type. Registration, validation and detach
  run on the executable entry thread. The provider owns its deletion
  hook and registry. See [private native helpers](#generate-private-native-helpers).
- `FeedCancel(turn)` lets the current handler revoke delivery before
  it returns. The token is private to that invocation. Do not share it.
  A suspended handler keeps the dispatch turn. Reentry and overlapping
  turns are rejected. A throw consumes the current event. Close the
  callback owner to discard any remaining tickets and release its charge.
- A null start result promises all native access has ended. No stop or
  acknowledgement follows. Successful start permits immediate posts.
  Stop must revoke delivery and request unregistration without waiting
  or allocating. The provider calls `done(context)` exactly once after
  every post has returned and no future access is possible. It may call
  from a worker. The adapter waits for both stop and that final release
  before acknowledging the runtime. Missing acknowledgement prevents
  shutdown. Early acknowledgement violates the storage lifetime.
- Versions 1 and 2 permit one active registration per binding in an executable,
  including the interval awaiting final acknowledgement. Other bindings
  have independent queues. There is no managed closure, event address
  or provider object pointer in a queued snapshot. The public C ABI and
  the integer callback contract are unchanged.

### Configure a larger queue or a counted payload

Existing event decisions default to version 1. To select version 2,
keep the outer review schema at 1 and replace the `events` object.
This example uses the [counted notice](../../tests/interop/events/events161/vendor.h).
Keep the same `event_for` entries for detach and validation.

```json
{
  "version": 2, "name": "Feed", "handler": "receive",
  "stop": "detach_events", "validate": "current_object",
  "identity": ["slot", "generation"],
  "fields": [
    "code",
    {"name": "value", "type": "unsigned int"},
    {"name": "text", "type": "utf8", "length": "length", "max_bytes": 8}
  ],
  "thread": "main", "posts": "any", "delivery": "queued",
  "capacity": 8, "byte_budget": 1024, "overflow": "reject-new",
  "coalesce": {"field": "code", "equals": 2, "replaceable": true},
  "failure": "null-quiescent", "release": "stop-then-ack"
}
```

- Use `"coalesce": "none"` for ordinary notifications. The example
  explicitly declares code 2 to be replaceable state. It can replace
  only the last queued sample of that code with exactly the same identity
  and generation. No earlier event is moved. A different object or code
  starts a new entry. Never declare clicks, deletion or completion
  replaceable. The author must ensure keys stay unique across object
  lifetimes. Invalidate deleted keys immediately and check liveness
  again on the entry thread before delivery.
- Choose 1–1,024 snapshots and a per-binding `byte_budget` of 1–1,048,576
  bytes. The generator checks the charge and the target compiler verifies
  the layout. This example needs 1,024 bytes including a dispatch copy
  and alternate storage for merges. The runtime separately accounts for
  its ordinary [four-ticket queue](callbacks.md#retained-native-callbacks).
  A single outstanding ticket signals the front of the adapter queue.
  Check `FeedPending()` before each call to `dispatchAsync()` as above.
- Select at most 32 fields including the identity and optional final
  length. Identity and bare field names require C `int`. Typed scalar
  entries match a C base type of `int`, `unsigned int`, `short`,
  `unsigned short`, `signed char`, `unsigned char`, `_Bool` or `long long`.
  The generated dispatcher passes their values as Meo `int64`.
- The last field can be one counted `utf8` (`const char *`) or `bytes`
  (`const unsigned char *`) input with a separate signed C `int` length.
  Choose `max_bytes` from 1 through 4,096. A null pointer is valid only
  with length zero. Native code must provide that many stable readable
  bytes through callback return. Raw bytes may contain any value. UTF-8
  is validated over the exact length, including embedded zero bytes.
- The [handler](../../tests/interop/events/events161/api.meo) receives the
  length as its final argument. Inside `unsafe`, `FeedByte(turn, indexValue)`
  reads a copied byte as 0–255. A wrong or expired turn, wrong thread or
  invalid index yields -1. Copy explicitly into owned storage for later
  use. No native payload address or managed reference crosses the queue.
- `FeedOverflow()` keeps the full or exhausted (1) and competing producer
  (2) bits. Version 2 adds invalid payload (4) and unexpected runtime
  wakeup failure (8). Check flags before closing. On a wakeup failure
  close the registration and report the fault. Only the generated
  dispatcher may consume its tickets. Admission does not guarantee delivery.
  Close discards pending snapshots. The provider must still acknowledge
  exactly once after final access, even when the queue is full.

Reinspect and review with the updated author tools before regenerating.
Previously generated packages remain usable. See the
three-host checks for limits,
accounting and the LVGL burst example.

### Use independent registrations

For a provider that can hold several subscriptions, use version 3 of
the offline event decision. In the version 2 example above, change
`version` to 3, add `"registrations": 2` and set `capacity` to 4 and
`byte_budget` to 1232. The [sample provider](../../tests/interop/events/events162/provider.c)
uses the same object key on both streams. The provider must validate
each key against the supplied stream and keep each context separate.

`registrations` ranges from 2 to 1,024. The byte limit still applies to
the entire binding. It includes 24 bytes per table record plus every
configured channel, even though channels are allocated only on open.
The example needs two 592-byte channels and a 48-byte table. Each open
also consumes its own runtime request and 64 bytes of message capacity.
These limits exclude storage internal to the provider.

Keep the following pattern inside `unsafe` in a function returning
`int64`. Each callback is a strong local on its owning task.

```meo
own NativeCallback aOwner = new NativeCallback(FeedStart, FeedStop, FeedDispatch);
if (!aOwner.isOpen()) { return -1; }
int64 aValue = FeedClaim();
own NativeCallback bOwner = new NativeCallback(FeedStart, FeedStop, FeedDispatch);
if (!bOwner.isOpen()) { return -2; }
int64 bValue = FeedClaim();

if (FeedPending(aValue) == 1) { aOwner.dispatchAsync(); }
if (FeedPending(bValue) == 1) { bOwner.dispatchAsync(); }
bOwner.close();
aOwner.close();
return 0;
```

- Call `FeedClaim()` exactly once immediately after each successful
  open, before suspending, calling other code or opening another stream.
  It returns the new positive session key. It returns zero without an
  available handoff. A second open fails while a claim is outstanding.
  Closing an unclaimed callback still releases it. Keep the integer key
  with its local owner. It cannot extend the owner's lifetime.
- The named handler receives `int64 sessionValue` before `int64 turn`,
  then the same fields as version 2. Only the generated dispatcher may
  consume tickets. It checks the live session and head ticket, then
  validates the object with that stream's provider handle. A slot's
  generation and a channel's ticket sequence can exhaust. Neither wraps.
- Poll `FeedPending(sessionValue)` before dispatching on the matching owner.
  A closed or stale key gives -2. A busy turn gives -1 on that stream.
  `FeedOverflow(sessionValue)` reports only that stream's flags and returns
  -1 for inactive or invalid access. Give each ready owner one turn per
  round. A handler that suspends also suspends its polling task. Use
  separate owning tasks if the other handler must run during that wait.
- Use `FeedByte(sessionValue, turn, indexValue)` and `FeedCancel(sessionValue,
  turn)` inside the handler. Cancellation revokes new delivery.
  The current copy remains valid until the turn ends. Close the owner
  after cancellation. Final native acknowledgement may arrive before
  or after close. A delayed acknowledgement keeps that slot and its
  charge reserved without blocking the other owners.

See the [two-owner Meo example](../../tests/interop/events/events162/api.meo)
and verification record.
Generated dispatch requires an executable scheduler. Exporting a callback
owner across the C boundary remains unsupported.

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
