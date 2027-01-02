# Isolates and native state

> **Status:** current · **Authority:** concurrency rules · **Owner:** concurrency

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Keep result and snapshot restrictions. Distinguish expiry from cancellation, worker exceptions and failed result copies. The earlier examples below describe the Phase 47 baseline.

## Using isolates

```meo
// stdout: 42
import std.console { print };
void main() {
    int64 baseValue = 21;
    own Isolate<int64> workerOwner = isolate {
        return baseValue * 2;
    };
    baseValue = 0;
    print(await workerOwner); // 42
}
```

An isolate has its own statics and task scheduler. It may launch tasks and
child isolates. The parent copies eligible values, strings and
direct channel endpoints before launch. Class references, callables,
native pointers and header-backed C structs cannot cross this boundary.
To pass a group of values, capture a typed sender or receiver and use
the [channel](channels.md#using-channels) to copy a record. A raw record cannot
be a task or isolate capture or completion result.
Endpoints are permitted only as direct captures. Use `Isolate<void>` for no result.
Result restrictions apply to weak task and isolate declarations as well
as launches. A callable alias, sender or receiver cannot be a completion
result, even after generic substitution. A task can return a pointer-free
header-backed C record within the same isolate. An isolate cannot return
a C record. See the [type matrix](../language/type-capabilities.md#capture-suspension-and-communication).
`await` parks only the calling task. Multiple waiters and repeated awaits
receive independent copies. A result-copy failure raises
`TaskResultCopyException` locally and can be retried.

An `own` local or `embed` class field owns the isolate. A `weak` reference does
not keep it alive. As with tasks, an expired weak await yields null for
non-void results. Losing the owner before completion requests cooperative
termination of the subtree and wakes pending waiters with
`IsolateCancelledException`. Committed results survive owner loss.
Unhandled worker errors become `IsolateException` in the awaiting isolate;
the original exception object does not cross threads. Unobserved failures
produce a bounded diagnostic. Bare launches and ownership transfers are
not supported.

### Native blocking and shutdown

Workers do not migrate live stacks. A synchronous native call can stall
every isolate on its worker. Cancellation takes effect when control returns
to a runtime checkpoint. Neither `unsafe` nor `atomic_safe` makes a call
interruptible. Do not depend on another isolate running on a different worker.

An asynchronous deadline limits how long the caller waits. A completion
published before the scheduler checks expiry takes priority. After a
timeout or cancellation, the runtime retains storage still accessible to
the backend until it acknowledges final access. A late result is discarded.

The build setting `MEO_SHUTDOWN_WARNING_MS` defaults to 5000 milliseconds.
The scheduler can report a delay while it waits for isolates or backends.
It continues waiting so that it can release resources safely and join
workers. A native call that never returns or a backend that never
acknowledges cancellation can prevent shutdown indefinitely. A blocked
scheduler may also be unable to issue the warning. See
[worker limits and shutdown](../internals/runtime.md#pinned-isolate-workers)
and [backend cancellation](cancellation.md#cancellation-and-shutdown).

Each Meo isolate initializes and releases its own [static roots](../language/static.md).
Native globals, file descriptors and the process environment can still be
shared. A Meo `atomic` block suppresses task switches within one isolate.
It cannot protect a native global used on another thread. Main runs on the
entry thread and child isolates may share a [pinned worker](../internals/runtime.md#pinned-isolate-workers).
Blocking that worker can delay other isolates, cancellation and shutdown.

Use the [capture rules](../language/type-capabilities.md#capture-suspension-and-communication)
when moving work to a child. Copy eligible values and pass direct channel
endpoints. Create the native owner where it will be used. A fresh task or
isolate body needs its own `unsafe` block for native calls.

## Standard packages

This review covers the native adapters declared by the revision 72
[standard packages](../../stdlib). Packages without native code inherit
the obligations of providers they call. For example, an HTTP request uses
the session rules below. The inventory describes adapter code and documented
contracts. It cannot establish how an arbitrary vendor library handles
concurrent calls.

| Adapter | Owner and synchronization | Initialization failure and last access |
| --- | --- | --- |
| [Console](../../stdlib/console/native/console.h) | Standard input, partial lines and end-of-input state belong to the process. An atomic claim admits one reader across chunks. A native lock and condition variable protect the worker slots. | Busy admission or startup failure returns an error. Dropping a job stops its worker access before clearing reader state and freeing staged output. Shutdown wakes and joins workers. |
| [Process](../../stdlib/process/native/process.h) | Windows arguments come from startup or one-time initialization. One atomic flag claims the process interrupt handler and another records the signal. Each child owns its handles. A mutex and condition variable guard the POSIX reaper queue. | Failed registration refunds the handler claim. Launch cleanup retires partial handles. Windows drains pending pipe access before disposal. POSIX reserves a reaper slot before launch and releases it or queues the stopped child for reaping. |
| [Network lifetime](../../stdlib/net/native/lifetime.h), [reactor](../../stdlib/net/native/reactor.h) and [Windows events](../../stdlib/net/native/windows/reactor.h) | The caller owns the socket. The readiness lock covers reactor startup, Windows socket initialization and event registration. The reactor publishes IDs and the owner performs transfers. | Failed startup releases partial queue or event storage. Disarm the watch before reusing the slot. Shutdown signals and joins the reactor before freeing its queue or events. Validation builds count watches and socket close attempts. |
| [Address resolution](../../stdlib/address/native/address.h) | A worker operates on staged bytes and its own resolver results. Windows takes a per-call socket library reference. | Startup or lookup failure returns an error. Release the address list and any acquired library reference on return. A deadline cannot force a blocked resolver to return. |
| [TLS session](../../stdlib/tls/src/tls/api.meo) and [native owner](../../stdlib/tls/native/channel.h) | One task uses a session at a time. The session owns the native field and weakly observes the active operation. A worker borrows through the runtime lease. The [Linux provider](../../stdlib/tls/native/linux/provider.h) keeps code mapped for thread-local cleanup. The [Mac provider](../../stdlib/tls/native/macos/provider.h) drains callbacks on a serial queue. | Creation frees partial storage. Closing or cancellation revokes delivery. The lease lasts through final worker access. When cancellation skips user cleanup, close, reconnect or owner destruction retires the disconnected handle. Test-only owner counters assume serialized updates. |
| [Filesystem](../../stdlib/filesystem/src/filesystem/api.meo) and [paths](../../stdlib/paths/native/meo_paths.h) | Calls use local buffers, file or search handles and owner-local scratch trees. Async reads and writes use staged input on bounded workers. Names on disk remain visible across isolates. | Check both the operation and close errors. Creation unwinds partial handles. Worker completion ends access to staging. Cancellation can leave a started write on disk. |
| [TOML](../../stdlib/toml/native/toml.h) | Each document owns a copied source and parser result. The [parser options](../../stdlib/toml/native/parser.h) are global. The adapter leaves their initial allocator and mode unchanged. | The parser records parse errors in the result. Dropping the document frees the result and source. Changing global options while documents are live would require separate coordination. |
| [Hash](../../stdlib/hash/native/hash.h) and [random](../../stdlib/random/native/meo_random.h) | The digest owner holds provider state. Random input goes into private staging. Native calls run synchronously on the caller. | Dispose partial digest contexts and acquired library references on failure. Random fill reports a failed call to its wrapper and retains no buffer address. |
| [Text](../../stdlib/text/native), [format](../../stdlib/format/native/meo_format.h), [math](../../stdlib/math/native/meo_math.h), [time](../../stdlib/time/native/meo_time.h) and [native stream helpers](../../stdlib/native/native/stream.h) | Synchronous calls use input slices, caller outputs, local working data and read-only tables. These adapters need no shared mutable worker registry. | The call returns a value, status or error to its wrapper. Call-scoped buffer access ends on return. There is no pending worker to acknowledge. |

For [asynchronous operations](async.md#operation-lifecycle),
withdrawing a waiter and freeing the provider's input can happen at different
times. A retained callback has a similar [native contract](../memory/unsafe.md#unsafe-responsibilities).
Stop admission and wait for final acknowledgement before freeing registration
storage. A provider that never acknowledges final access can delay shutdown
indefinitely.

## External packages

| Adapter | Owner and synchronization | Initialization failure and last access |
| --- | --- | --- |
| [SDL](../../meow/docs/guides/sdl.md#ownership-and-api) and [bridge](../../meow/packages/sdl/native/bridge.c) | The application chooses the actual entry thread and serializes window operations there. The client list and texture IDs are process state. Error snapshots are thread-local. | The first open requires an uninitialized subsystem. Failure destroys partial window and renderer state and releases acquired video references. Last release shuts down SDL. The [mobile adapter](../../meow/packages/sdl/native/mobile.h) uses atomic editor tickets, copies text inline and waits for admitted senders before removing the event watch. |
| [Nuklear](../../meow/docs/guides/nuklear.md#frame-and-ownership-rules) and [SDL integration](../../meow/packages/nuklear_sdl/src/nuklear_sdl/session.meo) | Serialize calls and release on the creating thread. The integration uses the display thread. The [adapter](../../meow/packages/nuklear/native/ui.c) assigns atomic context IDs. Each context owns its own mutable storage. | Construction uses [local owners](../../meow/packages/nuklear/src/nuklear/api.meo) for partial acquisition. Release the dependent context before storage. Buffer loans end when the call returns. |
| [Typography](../../meow/packages/typography/native/line.c) | The face owns font data, raster and editor state. A shared atomic counter supplies IDs. Render and edit calls use the local owner's state synchronously. | Opening duplicates input bytes and releases partial font objects on failure. Dropping the owner releases the mask, fallback, editor and font. |
| [SQLite](../../meow/packages/sqlite/native/db.c) and [notes](../../meow/packages/notes/src/notes/api.meo) | A connection has one active statement. The [workbench](async.md#choose-a-pattern) gives the database isolate the connections and sends copied commands and results. Calls on a connection stay serialized. | The [constructor](../../meow/packages/sqlite/src/sqlite/api.meo) owns a candidate locally until open succeeds. Drop finalizes the statement before closing the connection. Losing a waiting task cannot undo a committed transaction. |
| [Genann](../../experiments/cli/ai/packages/genann/native/model.c) and [dense](../../experiments/cli/ai/packages/dense/src/dense/api.meo) | An atomic flag serializes initialization of the shared sigmoid table. Each inference isolate creates a model with private scratch. Dense uses Meo values. | Initialization clears the flag even on allocation failure. The [wrapper](../../experiments/cli/ai/packages/genann/src/genann/api.meo) owns the model locally during weight validation. Predictions complete synchronously and drop frees the model. |

## What the offline checks measure

Run the [Phase 31 harness](../../tests/concurrency/channels/check_channels.py) against
the matching compiler and installed packages. Follow the
[verification guide](../internals/verification.md) and run the two hosts sequentially.

```text
python -B tests/concurrency/channels/check_channels.py --compiler dist/meo.exe
```

* The [static root fixture](../../tests/memory/ownership/ownership_audit/channels/roots.meo)
  gives the parent and each child a separate managed list and a unique
  native token. The [provider](../../tests/interop/resources/permanent_fields/provider.c)
  holds the last token across cancellation. The probe checks each release,
  descendant drain and native operations independently of tracked bytes.
* [Channel transitions](../../tests/memory/ownership/ownership_audit/channels/transitions.meo)
  exercise a cancelled waiter before and after commitment, close, draining
  and unread data on owner loss. The [queue probe](../../tests/memory/ownership/ownership_audit/channels/account.c)
  checks both ends of each queue while holding the pool lock. It reports
  the largest sampled accepted and pending payload charges separately.
  The samples describe those transitions. Peak process memory requires
  a separate measurement.
* A [copying child](../../tests/memory/ownership/ownership_audit/channels/transfer.meo)
  has a parked sender and receiver during each fault window. The harness
  denies allocations during construction and delivery separately and
  repeats each denial persistently. Enqueue links an existing operation.
  The [channel runtime](../internals/runtime.md#channel-ownership-and-delivery)
  counts accepted data against the queue limits. Pending snapshots still
  consume heap space, including on a zero-capacity channel. Bound the
  number of producers as well as the size of each message.

The probe observes the generated runtime and its test provider. It opens
no network connections and creates no windows. Separate provider checks
remain necessary for host resources and platform-specific behavior.

---

[Concurrency](README.md) · [Documentation index](../README.md)
