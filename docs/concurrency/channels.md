# Channel messages and endpoints

> **Status:** current · **Authority:** concurrency rules · **Owner:** concurrency

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — Use a concrete message record for explicit missing data. Prove delivery on the same immutable local before reading its payload. Empty, Closed and Expired never contain messages. The earlier examples below describe the Phase 47 baseline.

## Using channels

```meo
// stdout: ready
import std.console { print };
void main() {
    own Channel<string> jobsOwner = new Channel<string>(0, 1024);
    Sender<string> tx = jobsOwner.sender();
    Receiver<string> rx = jobsOwner.receiver();
    own Isolate<void> workerOwner = isolate {
        tx.send("ready");
    };
    final ReceiveResult<string> resultValue = rx.receive();
    if (resultValue.status == ChannelStatus.Received) {
        final string itemValue = resultValue.value;
        print(itemValue);
    }
    await workerOwner;
    jobsOwner.close();
}
```

The strong local owns the channel. Give other tasks or isolates copies of
the sender or receiver, not the owner. Only the owner can close it.
The channel owner must be a strong local. Static channel fields are
prohibited. Sender and receiver tokens can be copied through generic
functions and used as keys. Equality and hashing use the token, so lookup
remains stable after owner destruction. A copy cannot keep a channel alive.

`close()` returns `ChannelStatus.Closed` even on repeated calls. Receivers
drain accepted messages before seeing `Closed`. Destroying the owner instead
discards buffered messages and wakes pending operations with `Expired`.

`send(value)` and `receive()` suspend only the calling task when
necessary. Neither is allowed in `finally`. The `trySend` and `tryReceive`
variants never suspend. Sends return `ChannelStatus`. Both receive methods
take zero arguments and return `ReceiveResult<T>`. Its `status` field reports
the outcome.

| Status | Meaning |
| --- | --- |
| `Sent`, `Received` | The message was accepted or delivered, respectively. |
| `Full`, `Empty` | A nonblocking operation could not proceed immediately. |
| `TooLarge` | One message exceeds the byte limit, even for a rendezvous. |
| `Closed` | Sending has ended, or the closed channel has drained. |
| `Expired` | No live owner exists for the endpoint. |

Bind the result to an initialized value local. The binding is immutable
even when `final` is omitted. Check that same local's `status` against
`ChannelStatus.Received` in an `if` or `switch` before reading `value`.
For a record payload, call `receive()` or `tryReceive()` in a top-level
function. The result contains the record even when only status is used.
Methods can pass an endpoint to that function and consume a scalar result.
The proof belongs to the same immutable local. Inside
`if (resultValue.status == ChannelStatus.Received)` or the corresponding
`switch` arm, `resultValue.value` is available. Checking another result or
reading after the branches merge with an undelivered path fails analysis.

Reading `rx.tryReceive().status` directly is allowed. Reading
`rx.tryReceive().value` directly fails because a fresh receive has no proof.
A local copy needs its own status check. Generic functions can take the
checked payload when its type satisfies their constraints. The result
wrapper itself cannot be a generic argument.

A received `T?` can itself be null. `Empty` is specific to `tryReceive()`.
`Closed` follows draining and `Expired` indicates loss of the owner.
None of these three statuses supplies a payload.

Use explicit assignment inside the success branch to update an existing
mutable local. The old `receive(destination)` and `tryReceive(destination)`
forms are rejected. Keep the wrapper local and copy an eligible payload
before capture. Leaving scope releases any unread message.

Send snapshots eligible primitive, enum, flags and string values. For a message with multiple fields declare a `record`.
Its public value fields can include nested records. Its `embed` collections
are copied recursively. The entire message must be free of object
references, endpoints, callables, exceptions and native handles. Snapshot
allocation failure raises a runtime fault.

Both `send` and `trySend` take one positional value matching the message
type. Receivers take no arguments. Channel owners provide `sender()`,
`receiver()` and `close()`. The compiler checks the endpoint direction,
argument count and message type before generating C.

The sender can reuse a record after sending. This example prints `42`
even though the sender clears its list before the receiver reads it.

```meo
// stdout: 42
import std.console { print };

record Batch {
    string nameValue;
    embed List<int64> rows;
}

void main() {
    own Channel<Batch> batches = new Channel<Batch>(1, 65536);
    Sender<Batch> tx = batches.sender();
    Receiver<Batch> rx = batches.receiver();
    Batch batch = Batch("scores", new List<int64>());
    batch.rows?.add(42);
    if (tx.send(batch) == ChannelStatus.Sent) {
        batch.rows?.clear();
        ReceiveResult<Batch> deliveryValue = rx.receive();
        if (deliveryValue.status == ChannelStatus.Received) {
            Batch resultValue = deliveryValue.value;
            print(resultValue.rows?.[0] ?? 0);
        }
    }
    batches.close();
}
```

See the [nested collection fixture](../../tests/concurrency/channels/runtime/channel_collections.meo)
for an isolate producer, a cancelled sender and destination replacement.

The first constructor argument bounds buffered message count; zero requires
a sender and receiver to rendezvous. The second is a positive queued-byte
limit. Strings use UTF-8 length; other values use the generated value size
plus charged deep-copy allocations. Pending sends hold snapshots against
runtime heap limits, outside the accepted queue. Waiters are FIFO. A send
commits when buffered or paired; a receive commits when assigned a message.
Cancellation before commitment removes the waiter. After commitment it
cannot retract a send or return a delivery to the queue.

---

[Concurrency](README.md) · [Documentation index](../README.md)
