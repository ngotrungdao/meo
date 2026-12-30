# Networking with standard library revision 64

> **Status:** current · **Authority:** package contracts and verification · **Owner:** language implementation

**Revision 64 is a development candidate.** [Release verification](../roadmap.md#24a-verification-checkpoint)
remains blocked on Windows following a Defender quarantine. The earlier revision
60 client used libcurl on every host.

Use explicit imports. The [loopback project](../../tests/fixtures/phase24/live.meo)
and [protocol checks](../../tests/fixtures/phase24/protocol.meo) form one CLI.
All owners follow the existing [ownership rules](../language/ownership.md).
No additional syntax or regex package is required.

## Addresses and sockets

- `address.parse(name, s_ip)` accepts numeric IPs. Pass a caller-owned
  `address.Ip`. Use `address.endpoint(name, port, s_endpoint)` with an
  `address.Endpoint` for a checked port and direct IP fields.
  `address.resolveAsync(name, family, ms, s_ip)` writes the first unscoped address for
  family 4 or 6. Provide an ASCII name of at most 253 bytes and a positive
  timeout. The existing blocking pool owns the private 256-byte request.
  Timeout or cancellation withdraws delivery. OS resolution may still run
  until acknowledgement, including during shutdown.
- `std.net` keeps [strong local sockets](../language/syntax.md#built-in-tcp).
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
budget. The [client example](../../tests/fixtures/phase24/live.meo) also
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
- The [session](../../stdlib/tls/src/tls/api.meo) transfers its private
  native owner to a strong local during I/O. The worker borrows through
  the existing runtime lease. Cancellation revokes delivery. Native cleanup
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
http.Client s_client = new http.Client();
```

Since revision 63 the client uses a single Meo HTTP/1.1 implementation over `std.tls`.
Replace both `new http.Client("")` and `new http.Client(v_path)` with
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
budget. Use `http.parseUrl(url, s_url)` with a caller-owned `http.Url` and
`http.resolveUrl` for URL work without a
client. The parser accepts ASCII hostnames and bracketed numeric IPv6,
with explicit percent escapes for non-ASCII path and query bytes.

## HTTP server and WebSocket

`http.parseHead(head, limit, s_request)` consumes the head without its
final separator. Pass the maximum body length and a caller-owned `http.Request`. It supports ASCII HTTP/1.1 origin-form GET, HEAD and
POST with one Host, at most 64 headers, a 32 KiB head and an 8 KiB request
line. Duplicate lengths, transfer coding and Expect are rejected. Close on
parse failure. Drain the declared body before dispatch. `route` compares
the exact target and builds a bounded 200 or 404 response with Connection:
close. Use one request per stream. The fixture drains two outstanding requests
sequentially. This is a small protocol layer for application-owned listeners.

For incremental input, feed `http.RequestReader` bounded chunks, poll
`head(eof, s_request)` until it returns true and drain `body(out, eof)` until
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
length and a caller-owned `http.Event` to `receive(wire, n, message, control, s_event)`.
Zero used bytes means more data is needed. Otherwise
consume exactly the reported bytes. Opcode zero means a fragment was staged.
Only read completed messages. Close on error. Data frames are at most
65,535 bytes each. The message buffer bounds reassembly. Control frames
are at most 125 bytes. Use `frame` with the client flag to generate a fresh
mask. The application echoes close, answers ping with pong and enforces the
shutdown deadline. Extensions and compression are excluded.

## Legacy protocol digest

The [hash package](../../stdlib/hash/src/hash/api.meo) exposes
`sha1Legacy(s_data, v_offset, v_n, s_out)` for protocols that require SHA-1.
Both buffers belong to the caller. The selected range must fit the input
and the length must fit an unsigned 32-bit provider count. Empty input
is valid. Success replaces the first 20 bytes of the output with the raw
digest. It leaves any remaining bytes alone. A `HashError` with operation
`range`, `capacity` or `provider` leaves the whole destination unchanged.
Use the existing SHA-256 functions for package digests.

WebSocket key validation, the protocol GUID, Base64 and accept comparison
stay in HTTP. A provider failure maps to `HttpError("handshake", -1)`.
Masking uses [checked flags](../language/syntax.md#flags) with all eight
bits declared and no integer operator changes.

## Phase 24B compatibility inventory

The [loopback project](../../tests/fixtures/phase24/live.meo) now uses
`Client()`. The independent [C interop fixture](../../tests/harness/native_curl_tests.py)
remains separate. No native source or foreign declaration is required
in the HTTP package. Its lower-level dependencies still provide system
services.

Each client embeds one Exchange. `nextAsync` clears its busy flag on
every exit. A pending upload or download keeps the request active. A
completed exchange may keep one eligible idle connection. Cancellation,
timeout and transfer errors abort the request. Call `stop()` to abandon
a request or close an idle connection. Repeated calls are safe.

The [REST client example](../../examples/rest_client/README.md) combines
these calls with bearer authentication, a JSON writer and atomic file
publication. Its [recovery fixture](../../tests/fixtures/phase26/rest_recovery.meo)
reuses a single client after a silent peer close, interrupted upload and
partial download timeout. The caller starts each follow-up request explicitly.

The two masking sites use four repeating key positions. Encoding draws a
new client key. Decoding uses the wire key. The key and message buffers
never cross a native ownership boundary for masking. Frame assembly is
caller scratch until a complete event is returned. Discard the stream and
scratch on invalid data. For upgrades the server and client share
websocketAccept. A failed client upgrade closes its session in finally.

## Verification

Use [phase24_tests.py](../../tests/harness/phase24_tests.py) with
`--compiler` and `--offline --sanitize` on Linux or macOS for the mask oracle,
digest vectors and provider failure tests. Add `--baseline` only with the
revision 61 compiler to measure the shared workload.

Live tests require explicit loopback approval. Supply `--compiler` and `--loopback`. Windows uses PowerShell 7
and POSIX uses openssl for a temporary localhost certificate. No trust store
is modified. POSIX accepts `--sanitize`. The harness checks tracked bytes
after real transfers, protocol allocation failures, an admission test
with four requests and eight retained bytes, and a one-worker stalled backend
with queue rejection, timeout and exactly one late acknowledgement.

On Linux and macOS the [scripted transport](../../tests/fixtures/phase24/fake.meo)
uses the installed Session source with a private test provider. It delays
acknowledgement after connect, read, write and shutdown timeouts. It checks
that a late byte never reaches the caller and all six owners drain after
repeated close. A failed connect also closes the owner if staging fails
before the worker starts.

The offline gate compares the source and installed HTTP packages and
rejects native files, foreign declarations, native manifest entries and
legacy helpers. It checks the first compiler diagnostic for both old
constructor forms and verifies rollback before retrying.

On Linux and macOS the loopback suite separately inspects link dependencies
and loader traces for fresh HTTP, HTTPS, WebSocket and unrelated projects.
On the tested Mac, a program using Network.framework alone loaded
`/usr/lib/libcurl.4.dylib`. The harness checks the system image path and
UUID against an independent framework control. It reports that observation
separately and rejects other curl images. No application-supplied curl
library or provider argument is required. On Debian-layout Linux x64 with working unprivileged bubblewrap, set
`MEO_HTTP_MINIMAL_LINUX=1` for the same loopback command to repeat these
four programs in a fresh filesystem containing only the target executable,
the test CA where needed, host resolver files, device nodes, dynamic loader,
libc, libm, libgcc, OpenSSL 3 and its zlib and zstd dependencies. This tests the deployed programs.
The compiler runs outside that filesystem.

Audit builds count native transport connections, worker calls and bytes
borrowed by those calls through return. Linux and Windows count sockets
including unsuccessful dial attempts. The audit tracks provider references
to OpenSSL modules, contexts and sessions, Schannel credentials, contexts,
tokens, certificate objects and Winsock startup, and macOS dispatch,
Network.framework and trust objects. It counts releases at the adapter
boundary. A nonzero balance fails the test. The
[failure fixture](../../tests/fixtures/phase24/faults.meo) denies the first
tracked allocation at handshake, masked frame, request setup and active
download boundaries, then retries in a fresh process. Digest failure after
provider execution is tested separately.

The live suite checks interrupted uploads, stale peers, framing rejection,
two admitted streams, listener shutdown and masked close replies over plain
and verified connections. The server rejects repeated Connection fields.
The harness inspects direct dependencies of the service, scripted transport
and a separate CLI. This leaves host libraries installed. Native owner counts
exclude provider-private caches and allocations.
