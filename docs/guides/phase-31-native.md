# Native state across isolates

> **Status:** current · **Authority:** implementation audit · **Owner:** runtime and packages

Each Meo isolate initializes and releases its own [static roots](../language/io-and-native.md#12-static-state-events-timers-and-io).
Native globals, file descriptors and the process environment can still be
shared. A Meo `atomic` block suppresses task switches within one isolate.
It cannot protect a native global used on another thread. Main runs on the
entry thread and child isolates may share a [pinned worker](../architecture/runtime.md#pinned-isolate-workers).
Blocking that worker can delay other isolates, cancellation and shutdown.

Use the [capture rules](../language/type-capabilities.md#capture-suspension-and-communication)
when moving work to a child. Copy eligible values and pass direct channel
endpoints. Create the native owner where it will be used. A fresh task or
isolate body needs its own `unsafe` block for native calls.

## Standard packages

This review covers the native adapters declared by the revision 70
[standard packages](../../stdlib/). Packages without native code inherit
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
| [Text](../../stdlib/text/native/), [format](../../stdlib/format/native/meo_format.h), [math](../../stdlib/math/native/meo_math.h), [time](../../stdlib/time/native/meo_time.h) and [native stream helpers](../../stdlib/native/native/stream.h) | Synchronous calls use input slices, caller outputs, local working data and read-only tables. These adapters need no shared mutable worker registry. | The call returns a value, status or error to its wrapper. Call-scoped buffer access ends on return. There is no pending worker to acknowledge. |

For [asynchronous operations](../language/async-runtime.md#operation-lifecycle),
withdrawing a waiter and freeing the provider's input can happen at different
times. A retained callback has a similar [native contract](../language/io-and-native.md#unsafe-responsibilities).
Stop admission and wait for final acknowledgement before freeing registration
storage. A provider that never acknowledges final access can delay shutdown
indefinitely.

## External packages

| Adapter | Owner and synchronization | Initialization failure and last access |
| --- | --- | --- |
| [SDL](sdl.md#ownership-and-api) and [bridge](../../packages/sdl/native/bridge.c) | The application chooses the actual entry thread and serializes window operations there. The client list and texture IDs are process state. Error snapshots are thread-local. | The first open requires an uninitialized subsystem. Failure destroys partial window and renderer state and releases acquired video references. Last release shuts down SDL. The [mobile adapter](../../packages/sdl/native/mobile.h) uses atomic editor tickets, copies text inline and waits for admitted senders before removing the event watch. |
| [Nuklear](nuklear.md#frame-and-ownership-rules) and [SDL integration](../../packages/nuklear_sdl/src/nuklear_sdl/session.meo) | Serialize calls and release on the creating thread. The integration uses the display thread. The [adapter](../../packages/nuklear/native/ui.c) assigns atomic context IDs. Each context owns its own mutable storage. | Construction uses [local owners](../../packages/nuklear/src/nuklear/api.meo) for partial acquisition. Release the dependent context before storage. Buffer loans end when the call returns. |
| [Typography](../../packages/typography/native/line.c) | The face owns font data, raster and editor state. A shared atomic counter supplies IDs. Render and edit calls use the local owner's state synchronously. | Opening duplicates input bytes and releases partial font objects on failure. Dropping the owner releases the mask, fallback, editor and font. |
| [SQLite](../../packages/sqlite/native/db.c) and [notes](../../packages/notes/src/notes/api.meo) | A connection has one active statement. The [workbench](phase-28.md#choose-a-pattern) gives the database isolate the connections and sends copied commands and results. Calls on a connection stay serialized. | The [constructor](../../packages/sqlite/src/sqlite/api.meo) owns a candidate locally until open succeeds. Drop finalizes the statement before closing the connection. Losing a waiting task cannot undo a committed transaction. |
| [Genann](../../packages/genann/native/model.c) and [dense](../../packages/dense/src/dense/api.meo) | An atomic flag serializes initialization of the shared sigmoid table. Each inference isolate creates a model with private scratch. Dense uses Meo values. | Initialization clears the flag even on allocation failure. The [wrapper](../../packages/genann/src/genann/api.meo) owns the model locally during weight validation. Predictions complete synchronously and drop frees the model. |

## What the offline checks measure

Run the [Phase 31 harness](../../tests/harness/phase31_channels.py) against
the matching compiler and installed packages. Follow the
[verification guide](verification.md) and run the two hosts sequentially.

```text
python -B tests/harness/phase31_channels.py --compiler dist/meo.exe
```

* The [static root fixture](../../tests/fixtures/phase31/channels/roots.meo)
  gives the parent and each child a separate managed list and a unique
  native token. The [provider](../../tests/fixtures/phase28d/provider.c)
  holds the last token across cancellation. The probe checks each release,
  descendant drain and native operations independently of tracked bytes.
* [Channel transitions](../../tests/fixtures/phase31/channels/transitions.meo)
  exercise a cancelled waiter before and after commitment, close, draining
  and unread data on owner loss. The [queue probe](../../tests/fixtures/phase31/channels/account.c)
  checks both ends of each queue while holding the pool lock. It reports
  the largest sampled accepted and pending payload charges separately.
  The samples describe those transitions. Peak process memory requires
  a separate measurement.
* A [copying child](../../tests/fixtures/phase31/channels/transfer.meo)
  has a parked sender and receiver during each fault window. The harness
  denies allocations during construction and delivery separately and
  repeats each denial persistently. Enqueue links an existing operation.
  The [channel runtime](../architecture/runtime.md#channel-ownership-and-delivery)
  counts accepted data against the queue limits. Pending snapshots still
  consume heap space, including on a zero-capacity channel. Bound the
  number of producers as well as the size of each message.

The probe observes the generated runtime and its test provider. It opens
no network connections and creates no windows. Separate provider checks
remain necessary for host resources and platform-specific behavior.
