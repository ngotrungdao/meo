# Addresses, sockets, TLS and HTTP

> **Status:** current · **Authority:** package API · **Owner:** standard library

> [Phase 48 migration](../language/nullable.md#phase-48-contract) — An incomplete read needs an explicit outcome. An empty HTTP body is complete. Never retry a protocol or transport failure as missing data. The earlier examples below describe the Phase 47 baseline.

## Addresses and sockets

- `address.parse(name, ip)` accepts numeric IPs. Pass a caller-owned
  `address.Ip`. Use `address.endpoint(name, port, endpointOwner)` with an
  `address.Endpoint` for a checked port and direct IP fields.
  `address.resolveAsync(name, family, ms, ip)` writes the first unscoped address for
  family 4 or 6. Provide an ASCII name of at most 253 bytes and a positive
  timeout. The existing blocking pool owns the private 256-byte request.
  Timeout or cancellation withdraws delivery. OS resolution may still run
  until acknowledgement, including during shutdown.
- `std.net` keeps strong local sockets.
  Use `noDelay()`, `keepAlive()` and `shutdownWrite()` on TCP streams.
  Close the listener before draining active connections. For a total deadline,
  subtract elapsed monotonic time before each read or write. Never replay a
  timed-out write blindly.
- Fill a bounded `std.io.Buffer` with `writeAll`. Call
  `readUntil("\r\n\r\n", eof)` for a UTF-8 head. It returns null while
  incomplete and consumes through the separator on success. A full queue
  without a match or premature EOF raises StreamError. A separator is 1–64
  UTF-8 bytes. Drain known body lengths with `readExact`.
- `net.bindUdp(host, port)` creates a receiving Datagram. Use port zero and
  `localPort()` for an ephemeral port. `net.peerUdp(host, port)` connects a
  peer for sending and receiving. `sendAsync` and `receiveAsync` take the
  same buffer range and timeout as TCP. Use nonempty ranges. One send carries
  at most 65,507 bytes. A short destination discards the datagram and raises
  NetworkError with operation `truncated`. A timeout leaves the endpoint
  available. Scope cancellation withdraws the wait and releases the owner.
  Sender addresses and unconnected replies are outside this API.

## TLS sessions

Use `tls.Session` from `std.tls` when you need a byte stream. Supply a host
without IPv6 brackets, a port, a boolean selecting verified TLS or plain TCP,
a CA file path (empty selects system defaults) and a positive millisecond
deadline to `connectAsync`. Preserve the original hostname for verification.
Use a single task per session. Each operation takes its own remaining time
budget. The [client example](../../tests/stdlib/network/loopback/live.meo) also
shows a WebSocket upgrade with a caller-owned inbox.

- `readAsync(queue, maximum, ms)` appends at most 16 KiB to an
  `io.Buffer`. Reserve room for the full request before reading. Zero
  indicates EOF. Drain the queue before the next read.
- `writeAsync(queue, count, ms)` consumes a positive prefix of up to
  16 KiB before suspension. Do not mutate either queue during a wait or
  replay a failed write. A peer may already have received a prefix.
- `shutdownAsync(ms)` initiates provider shutdown and retires the session.
  A successful local shutdown does not guarantee peer receipt. `close()`
  discards the session. Cancel the owning task to interrupt a pending wait.
  Closing during a wait invalidates delivery when the worker returns.
- The [session](../../stdlib/tls/src/tls/api.meo) keeps its native owner
  in a field and weakly observes an operation-local marker. The worker
  holds a runtime lease. Cancellation revokes delivery. Native cleanup
  follows final acknowledgement, including after a slow OS lookup. Blocking
  operations occupy bounded worker slots. Waiting for provider teardown can
  extend physical cleanup beyond the application deadline.

| Host | Default backend | Deployment |
| --- | --- | --- |
| Windows x64 | [Schannel](https://learn.microsoft.com/en-us/windows/win32/secauthn/performing-authentication-using-schannel) | System security and certificate libraries |
| Linux x64 | [OpenSSL 3](https://docs.openssl.org/3.0/man3/SSL_set1_host/) | Host libssl.so.3, libcrypto.so.3 and CA roots |
| Experimental macOS arm64 | [Network.framework](https://developer.apple.com/documentation/network) | System Network, Security and CoreFoundation frameworks |

Keep providers and roots current through OS or distribution updates. Meo
does not bundle these libraries. A missing Linux provider fails closed.
OpenSSL code remains mapped for thread-local cleanup. Explicit CA paths
should point to one PEM certificate under 16 KiB for portability. Windows
uses a private chain engine. The Mac provider owns its connection and drains
callbacks on a serial queue. Neither changes the system trust store.

## HTTP client

Use the same constructor on all three hosts.

```meo
own http.Client client = new http.Client();
```

The client uses a single Meo HTTP/1.1 implementation over `std.tls`.
Replace both `new http.Client("")` and `new http.Client(pathValue)` with
`new http.Client()`. Passing any provider argument is a compile-time
arity error. Remove DLL setup from applications that used it only for
this client. The CA argument to `start` is unchanged.

1. Use `http.component` for individual UTF-8 query values. Use `resolve`,
   `host` and `query` for ASCII HTTP(S) URLs up to 8 KiB. Escape non-ASCII
   bytes. Userinfo, invalid percent escapes and implicit proxy settings are
   excluded.
2. Call `start(method, url, ca, uploadBytes, responseLimit, timeoutMs, redirects)`.
   Methods are GET, HEAD, POST, PUT, PATCH and DELETE. GET alone allows up to
   16 redirects. HTTPS redirects stay on HTTPS. Pass an empty CA path for
   provider defaults or a trusted CA file. Certificate chain and hostname
   verification remain enabled. The TLS surface is client HTTPS.
3. Without redirects, add up to 64 headers via `header` before polling.
   Accept, Content-Type, Authorization and X- fields are supported. Each
   serialized field is bounded to 4 KiB and the client accepts
   at most 16 KiB of extra fields in total. Keep one consumer per client.
4. Repeat `nextAsync()`. On Upload, supply 1–16,384 bytes with `upload`
   up to the declared total. On Download, drain a positive-sized buffer
   with `download` and use its returned count. The client stages one
   16 KiB chunk per direction and pauses when necessary. Done makes
   `status()` and `headers()` available. The 32 KiB response header
   budget includes intermediate responses. Header conversion expects UTF-8.
5. The total deadline includes caller pauses, resolution, transfers and
   redirects. Use `stop()` if leaving between calls. Errors and cancellation
   during polling discard the connection. One fully drained connection is
   eligible for reuse on the same origin for 15 seconds, checked on the
   next request. Custom CA connections are closed after use. There is no
   automatic replay if the peer closed an idle connection.

The default accepts ASCII HTTP/1.1 response heads, fixed, bodyless, chunked
and EOF-delimited responses. It rejects conflicting lengths, chunk
extensions and unsupported transfer codings. Trailer lines share an 8 KiB
budget. Use `http.parseUrl(url, urlOwner)` with a caller-owned `http.Url` and
`http.resolveUrl` for URL work without a
client. The parser accepts ASCII hostnames and bracketed numeric IPv6,
with explicit percent escapes for non-ASCII path and query bytes.

## HTTP server and WebSocket

`http.parseHead(head, limit, request)` consumes the head without its
final separator. Pass the maximum body length and a caller-owned `http.Request`. It supports ASCII HTTP/1.1 origin-form GET, HEAD and
POST with one Host, at most 64 headers, a 32 KiB head and an 8 KiB request
line. Duplicate lengths, transfer coding and Expect are rejected. Close on
parse failure. Drain the declared body before dispatch. `route` compares
the exact target and builds a bounded 200 or 404 response with Connection:
close. Use one request per stream. The fixture drains two outstanding requests
sequentially. This is a small protocol layer for application-owned listeners.

For incremental input, feed `http.RequestReader` bounded chunks, poll
`head(eof, request)` until it returns true and drain `body(out, eof)` until
`complete()`. The input queue holds 48 KiB. Use `responseHead(length, limit)`
before streaming exactly that many bytes. The application controls admission,
socket timeouts and drain policy.

For a client upgrade use `http.upgradeAsync(session, inbox, url, ca, ms)`
with an empty inbox of at least 48 KiB. Supply an HTTP or HTTPS URL to
select plain or verified transport. The inbox preserves any frame bytes
received with the response head. Use a fresh session for each upgrade.

For a version 13 upgrade with Connection set to Upgrade, use `upgrade`.
The handshake uses `std.hash.sha1Legacy` with system SHA-1 (Linux libcrypto.so.3, Windows Crypt32,
macOS CommonCrypto). Keep one `Frames(server)` decoder per direction and
reuse distinct wire, message and control buffers. Supply the available wire
length and a caller-owned `http.Event` to `receive(wire, n, message, control, eventOwner)`.
Zero used bytes means more data is needed. Otherwise
consume exactly the reported bytes. Opcode zero means a fragment was staged.
Only read completed messages. Close on error. Data frames are at most
65,535 bytes each. The message buffer bounds reassembly. Control frames
are at most 125 bytes. Use `frame` with the client flag to generate a fresh
mask. The application echoes close, answers ping with pong and enforces the
shutdown deadline. Extensions and compression are excluded.

## Legacy protocol digest

The [hash package](../../stdlib/hash/src/hash/api.meo) exposes
`sha1Legacy(dataOwner, offsetValue, nValue, outOwner)` for protocols that require SHA-1.
Both buffers belong to the caller. The selected range must fit the input
and the length must fit an unsigned 32-bit provider count. Empty input
is valid. Success replaces the first 20 bytes of the output with the raw
digest. It leaves any remaining bytes alone. A `HashError` with operation
`range`, `capacity` or `provider` leaves the whole destination unchanged.
Use the existing SHA-256 functions for package digests.

WebSocket key validation, the protocol GUID, Base64 and accept comparison
stay in HTTP. A provider failure maps to `HttpError("handshake", -1)`.
Masking uses [checked flags](../language/types.md#flags) with all eight
bits declared and no integer operator changes.

### TCP connections

Desktop executables can open TCP connections using `std.net`. Its
[readiness block](../../stdlib/net/src/net/ready.meo) declares both
owners and their operations. This
example binds an ephemeral loopback port, connects a client, and sends one
byte to the accepted stream:

```meo
// requires: network service and host configuration
module example;
import std.console { print };
import std.net as net;

void main() {
    try {
        own net.TcpListener server = net.listen("127.0.0.1", 0);
        own net.TcpStream client = net.connectAsync("127.0.0.1", server.localPort(), 5000);
        own net.TcpStream peerOwner = server.acceptAsync(5000);
        own NativeBuffer dataOwner = new NativeBuffer(2);
        weak NativeBuffer dataView = dataOwner;
        dataOwner[0] = 42;
        client.writeAsync(dataView, 0, 1, 5000);
        int64 countValue = peerOwner.readAsync(dataView, 1, 1, 5000);
        if (countValue == 1) { print(dataOwner[1]); }
    } catch (net.NetworkError errorValue) {
        print(errorValue.operationValue);
        print(errorValue.codeValue);
    }
}
```

Use numeric IPv4 or IPv6 addresses, such as `"127.0.0.1"` or `"::1"`.
Zone IDs are unsupported. See the
[address and socket overview](#addresses-and-sockets) for hostname lookup,
UDP, TCP options and half-close, HTTPS and WebSocket framing.
`listen(address, port)` binds synchronously to the specified interface;
`"0.0.0.0"` and `"::"` bind all interfaces of their respective family.
IPv6 listeners are IPv6-only. Ports are `int64` from 1 to 65535; among TCP operations only
`listen` accepts 0 to request an OS-assigned port. `localPort()` on the
listener returns the bound port.

`TcpListener` and `TcpStream` can be strong locals, initialized directly by
`listen`, `connectAsync` or `acceptAsync` as shown. They have one owner,
cannot be copied, and close automatically on scope exit, including on
exceptions or cancellation. Explicit `close()` is idempotent. Closing the
listener does not close accepted streams.

`connectAsync(address, port)`, `acceptAsync()`, `readAsync(buffer, offset, length)`
and `writeAsync(buffer, offset, length)` accept an optional final `int64`
timeout in milliseconds. Omit it or pass `-1` to wait indefinitely. `0`
does not wait for a future readiness notification. The deadline covers the
whole operation, not each retry. These calls suspend the current task as
needed and return their result directly, not a `Task`. Do not call them
in `finally`. For concurrent work, start a separate `async` block and
create its socket inside that block, or use the experimental indexed
access below for a stream accepted directly into a static map.

Use a strong `NativeBuffer` local with a nonnegative byte offset and a
positive length within its bounds. Both transfers return an `int64` count.
A read returns available bytes, possibly fewer than requested, or zero at
EOF. Only the returned range changes. A write borrows the stable range for each send and
returns its full length once accepted by the local TCP stack. This is not
confirmation of receipt. A failed or timed-out write may already have sent
a prefix; retrying the whole message can duplicate bytes.

Catch `net.NetworkError` for invalid input, timeout, resource limits and OS
failures. `string operationValue` identifies the step (`address`, `port`,
`range`, `timeout`, `startup`, `socket`, `bind`, `listen`, `localPort`,
`connect`, `accept`, `watch`, `read`, `write` or `close`). `int64 codeValue`
is platform-specific. Exhausting [shared capacity](../internals/runtime.md#asynchronous-operation-limits)
reports `watch` when a watch slot is unavailable. Out-of-memory remains fatal with cleanup. See the
[runtime limits and cancellation rules](../internals/runtime.md#public-tcp).

#### Static TCP stream maps

The static stream map supports one additional construction site for an
accepted connection. The isolate owns a strong class static map. The map
owns each stream as an embedded child from construction. A same-isolate
task can use a copied key. No function-local strong binding changes owner.

```meo
import std.net;

class Server {
    static own Map<int64, embed net.TcpStream> peers = new Map<int64, embed net.TcpStream>();
}

void serveOne() {
    own net.TcpListener listener = net.listen("127.0.0.1", 8080);
    int64 idValue = 1;
    Server.peers.insert(idValue, listener.acceptAsync(3000));
    try {
        own Task<void> job = async {
            own NativeBuffer bytesOwner = new NativeBuffer(1024);
            weak NativeBuffer bytesView = bytesOwner;
            int64 nValue = Server.peers[idValue]?.readAsync(bytesView, 0, 1024, 1000) ?? 0;
            if (nValue > 0) {
                Server.peers[idValue]?.writeAsync(bytesView, 0, nValue, 1000);
            }
        };
        await job;
    } finally { Server.peers.remove(idValue); }
}
```

Only `insert(key, listener.acceptAsync(...))` constructs a stream entry.
An already bound stream cannot be inserted. The map checks the key before
acceptance and at publication. A duplicate fails under the ordinary map
rules. Failed construction, cancellation or allocation failure releases
any unpublished socket. Other entries remain accessible while accept waits.

Use `map[key]?.readAsync(...)` or `map[key]?.writeAsync(...)`. Resolve the guarded
byte count with `??` or `?? throw`. A missing key skips argument evaluation.
If argument evaluation removes the original entry, the fallback also runs
even if the key has been reused. Reserve zero for a read that reached EOF.
A conflicting transfer while a wait is parked raises `NetworkError` with
operation `busy`. Removing a parked connection wakes its operation with
`watch` and defers native close until the wait registration is removed.

The map supports `count`, `isEmpty`, `containsKey`, `remove` and `clear`.
It cannot expose a stream through iteration, a standalone index, a weak
binding or a copy. Use a fresh ID per client until all tasks holding the
old ID have finished. A later lookup by number sees the current entry.
Keep admission bounded and remove entries in cleanup. A handler finishing
or being cancelled does not remove its map entry. Remaining entries close
at isolate shutdown. Static maps are separate in each isolate.

---

[Standard library](README.md) · [Documentation index](../README.md)
