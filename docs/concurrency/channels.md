# Channel messages and endpoints

> **Status:** current · **Authority:** concurrency rules · **Owner:** concurrency

## Using channels

```meo
// stdout: ready
import std.console { print };
void main() {
    Channel<string> s_jobs = new Channel<string>(0, 1024);
    Sender<string> v_tx = s_jobs.sender();
    Receiver<string> v_rx = s_jobs.receiver();
    Isolate<void> s_worker = isolate {
        v_tx.send("ready");
    };
    final ReceiveResult<string> v_result = v_rx.receive();
    if (v_result.status == ChannelStatus.Received) {
        final string v_item = v_result.value;
        print(v_item);
    }
    await s_worker;
    s_jobs.close();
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

Bind the result to an initialized `v_` local. The binding is immutable
even when `final` is omitted. Check that same local's `status` against
`ChannelStatus.Received` in an `if` or `switch` before reading `value`.
For a record payload, call `receive()` or `tryReceive()` in a top-level
function. The result contains the record even when only status is used.
Methods can pass an endpoint to that function and consume a scalar result.
The proof belongs to the same immutable local. Inside
`if (v_result.status == ChannelStatus.Received)` or the corresponding
`switch` arm, `v_result.value` is available. Checking another result or
reading after the branches merge with an undelivered path fails analysis.

A received `T?` can itself be null. `Empty` is specific to `tryReceive()`.
`Closed` follows draining and `Expired` indicates loss of the owner.
None of these three statuses supplies a payload.

Use explicit assignment inside the success branch to update an existing
mutable local. The old `receive(destination)` and `tryReceive(destination)`
forms are rejected. Keep the wrapper local and copy an eligible payload
before capture. Leaving scope releases any unread message.

Send snapshots eligible primitive, enum, flags, string
and nullable values. For a message with multiple fields declare a `record`.
Its public `v_` fields can include nested records. Its `e_` collections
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
    string v_name;
    List<int64> e_rows;
}

void main() {
    Channel<Batch> s_batches = new Channel<Batch>(1, 65536);
    Sender<Batch> v_tx = s_batches.sender();
    Receiver<Batch> v_rx = s_batches.receiver();
    Batch v_batch = Batch("scores", new List<int64>());
    v_batch.e_rows?.add(42);
    if (v_tx.send(v_batch) == ChannelStatus.Sent) {
        v_batch.e_rows?.clear();
        ReceiveResult<Batch> v_delivery = v_rx.receive();
        if (v_delivery.status == ChannelStatus.Received) {
            Batch v_result = v_delivery.value;
            print(v_result.e_rows?.[0] ?? 0);
        }
    }
    s_batches.close();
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
