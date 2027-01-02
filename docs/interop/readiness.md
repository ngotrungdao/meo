# Readiness providers and worker lifetimes

> **Status:** current · **Authority:** native contracts · **Owner:** native interoperability

## Native readiness declarations

A named module with a native provider can declare its owner types and
operations in one module-level block. The following [Signal fixture](../../tests/concurrency/tasks/runtime/ready_source.meo)
uses a [private C provider](../../tests/concurrency/tasks/providers/ready_signal.h).

```meo
extern "C" readiness {
    provider signal_provider;
    owner Signal;
    open Signal empty() signal_empty;
    openWait Signal waitFor(int64, bool, string) signal_create;
    query Signal value signal_value;
    close Signal close;
}
```

The clause names are contextual. Declare the provider first, then owners,
then operations. Owner and operation names are public. C symbols remain
private. Keep the module's private error adapter and the manifest's inline
native inputs. Do not repeat the block in `native.readiness`.

The seven operation shapes
determine result type, receiver, buffer access and suspension. Use a direct
strong local initializer such as
`sig.Signal watchOwner = sig.waitFor(42, true, "abc", 5000);`.
The final optional timeout is in milliseconds. Typed factories take
positional int64, bool or counted string arguments. Empty parentheses
declare zero parameters. Omitting the list preserves the legacy string
and int64 pair. Keep the owner and cleanup rules.

## Asynchronous completion and acknowledgement

**Delivery** decides whether the caller may receive a result.
**Acknowledgement** establishes that native code has finished accessing
the operation's storage and handles. Cancellation can revoke delivery
while native access continues. Reclaiming storage requires proof of final
access and disposal of any unclaimed result.

### Ordinary package path

Use [scoped package operations](#package-operations)
for bounded blocking work. A strong local `NativeBuffer` supplies
the request. The direct C adapter takes `c_inout uint8` and `int64` length
and returns `int64`. Each `c_in T` argument requires a distinct
live strong local owner in the same isolate. The
current resource path excludes dependency-linked handles and concurrent
reuse. The call requires `unsafe` and may suspend through wrappers.
Never reach it from atomic blocks or cleanup.

The runtime reserves capacity and copies input to staging before handoff.
The adapter finishes all native access before returning. It cannot retain
the staging pointer or launch work that outlives the call. The runtime
publishes completion for it. Ordinary packages need no private backend
registration. The owner validates identity, epoch and range before copying
a successful prefix. Commit and count publication must not suspend or
allocate. A failed or revoked delivery leaves the destination unchanged.
Effects already performed by the host, such as a transmitted prefix,
can persist.

### Races and shutdown

| Event | Required outcome |
| --- | --- |
| Admission or submission fails | Unwind partial reservations. A rejecting provider retains no access. |
| Completion arrives before parking | Record readiness so the caller cannot miss the wakeup. Accept at most one result for the operation identity. |
| Queued work is withdrawn | Remove under the queue lock. Once execution is impossible the remover can dispose of the record. |
| Running work loses its waiter | Revoke delivery, request cancellation once and retain storage. Discard late output after final access. A cancellation hook may acknowledge synchronously. |
| Ready result loses its waiter | Dispose of the unclaimed result once. Ignore duplicate or stale notifications. |
| Readiness watch is withdrawn | Unregister before local acknowledgement. Later events may carry only a stale operation ID. |
| Owner closes or unwinds | Block new uses. Keep the retired handle until the last dependent operation is disposed of, then release on the original isolate. |
| Runtime shuts down | Stop admission, unwind waiting tasks, request provider stops before draining and joining workers, and finish deferred releases. Never free live worker storage to meet a timeout. |

A worker blocked in native code can delay shutdown. Preserve the existing
fail-stop safeguards if safe retirement cannot be established. See
[cancellation and shutdown](../concurrency/cancellation.md#cancellation-and-shutdown),
[operation accounting](../../runtime/async/async_operation_runtime.h)
and [scoped worker execution](../../runtime/async/async_library_runtime.h).

Exercise early completion, rejection, timeout, cancellation before and
after worker start, late completion, invalidated destinations and shutdown.
Check outstanding jobs, reserved bytes, handles and release counts. The
[package fixture](../../tests/language/modules/projects/async_library/main.meo)
and [backend probe](../../tests/concurrency/tasks/providers/async_backend_probe.h) cover
different layers. Internal backend hooks remain private.

## Local readiness registrations

In an unsafe block, a strong local `NativeResource` owning a uint8
registration can call `watchOwner.waitReady(adapter, timeoutMs)`. This
suspending call is forbidden during atomic execution and cleanup.
The adapter signature is `extern "C" int64 adapter(c_inout uint8 stateValue, uint64 idValue)`.
It runs synchronously on the isolate. A nonzero ID arms the watch and
zero requests withdrawal, even after partial registration. Return zero
on success or a negative adapter error. Withdrawal must finish all
access before returning. The adapter may publish readiness from another
thread using `meo_ready_notify(id)`. Never pass a managed receiver or
borrowed Meo data to that thread.

The runtime installs cleanup before arming, uses the same operation
budget and deadline queue as the network provider and abandons the ID
after withdrawal. A wake returns 1, a timeout returns 0 and an invalid
timeout below -1 or admission refusal returns -1. The calling package
rechecks actual state on wake and translates errors. The
[child adapter](../../stdlib/process/native/process.h) detaches all
registrations before closing watched handles, including when the owner
expires before a waiting task resumes.

Revision 21 adds internal one-shot OS watches. A provider owns stable,
zeroed `MeoEventWatch` storage per handle and calls
`meo_event_arm(watch, id, handle, events)`. Several handles may share an
operation ID. On Windows the handle must support thread-pool waits and
events is zero. On POSIX pass a descriptor and poll interests. Both arm
and `meo_event_disarm(watch)` return zero or an OS error code. Withdraw
every successful arm, including the successful prefix on setup failure,
before reusing storage or closing a handle. The POSIX loop acknowledges
removal under the scheduler lock. Windows drains in-flight callbacks.
No callback runs provider I/O or touches managed state. The shared POSIX
wake pipe and poll storage are released when the runtime joins the loop.

Revision 20 adds three internal helpers for native readiness providers.
`meo_ready_reserve(id, bytes)` charges extra staging to a live registration.
Withdrawal refunds its operation charge. `meo_ready_cleanup(entry, release)`
registers a static entry once, without allocating. The runtime calls
`release` after joining scheduler workers and before final heap accounting.
Only package-owned native state may survive to this point. Withdraw
all jobs before teardown. A reusable pool must synchronously join its
workers in the cleanup hook. No managed pointer or borrowed buffer may
survive withdrawal, and no live thread may survive cleanup. Report allocation
failure on the calling isolate with `meo_ready_oom()`, never from the
background thread. The console
uses this contract to join its pool and release unclaimed input.

## Network readiness

Revision 18 moves the public owners, operations and reactor into the
[network package](../../stdlib/net/meo.toml). The compiler has no TCP type
tags or operation names. The CLI reads the contract at build time.
Revision 47 puts the [TCP contract](../../stdlib/net/src/net/ready.meo)
in source. Resolver-free embedders use the generated snapshot of both
source units and the native include fallback. Revision 48 selects
ordered TCP inputs from the same manifest
for both paths. Select socket and reactor headers using the C target.
Keep registration, withdrawal, drain and release reachable together.

### Package readiness declarations

See the readiness migration guide for the mapping from V1 manifests to source, mixed distributions and compatibility checks.

Since 10.5 a named module can declare the same contract in a
[Meo source block](#native-readiness-declarations). Choose one
source block or one manifest declaration per provider module. Keep inline
C input paths in the manifest. Both forms use the same operation checks,
selection and runtime. See the memory gate.

An ordinary package can use `native.readiness` with `native.source` in
its entry module. The string declares a native provider, any number of
distinct owner types and their operations. For example, a subset of
the legacy contract with an ordinary package header is

```toml
[native]
source = "native/adapter.h"
readiness = """
provider meoNet;
owner TcpListener;
owner TcpStream;
open TcpListener listen meoNetListen;
derive TcpListener acceptAsync TcpStream meoNetAccept;
query TcpListener localPort meoNetPort;
read TcpStream readAsync meoNetRead;
close TcpListener close;
"""
```

The first name after an operation kind denotes the created owner for
factories and the receiver for methods. Next comes the public Meo name.
A derive operation adds the created type. The final name is the C step
function except for close, which uses the provider release callback.

| Kind | Arguments in Meo | Result | Can suspend |
| --- | --- | --- | --- |
| `open` | string, int64 | Fresh owner | No |
| `openWait` | string, int64, optional timeout | Fresh owner | Yes |
| `derive` | Optional timeout | Fresh owner | Yes |
| `query` | None | int64 | No |
| `close` | None | void | No |
| `read` | Mutable buffer, offset, length, optional timeout | int64 | Yes |
| `write` | Read-only buffer, offset, length, optional timeout | int64 | Yes |

Each owner belongs to the declaring module and requires a direct strong
local initializer. No copying, weakening, capturing, embedding or generic
storage is allowed. A renamed copy has distinct types even when it uses
identical native code. All failures use the module's private
[error adapter](native-packages.md). Declaration names must be
public and C symbols must be portable. Identical providers can share one
native implementation. Different implementations in one program require
distinct C names and provider symbols. Only reachable owners require
their adapter. Existing source syntax and the public C ABI are unchanged.

### Typed opening factories

A package can put a positional type list after an `open` or `openWait`
factory name in `native.readiness`. This is manifest metadata. The Meo
caller uses an ordinary direct initializer.

```text
provider signal_provider;
owner Signal;
open Signal empty() signal_empty;
openWait Signal waitFor(int64, bool, string) signal_create;
query Signal value signal_value;
close Signal close;
```

An omitted list keeps the original string and int64 signature. An empty
list means zero arguments. Typed factories accept any ordering of
`int64`, `bool` and `string`. The optional final `openWait` timeout is
separate from that list. The compiler evaluates operands once from left
to right. A step receives the list through `MeoReadyCall.arguments` and
`argument_count`. The tags `MEO_READY_INT64`, `MEO_READY_BOOL` and
`MEO_READY_STRING` select `value.number`, `value.boolean` and
`value.text` respectively. Text is a counted bytes/length pair. Zero
arguments use NULL and count zero. The pointers are borrowed for the
current step only. Do not retain them or give them to worker threads.
The runtime provides the values again on retry. Original factories
continue to use `text`, `size` and `number`.

The same strong-local, suspension, cancellation and cleanup rules apply.
See the host review and the
[non-network provider](../../tests/concurrency/tasks/providers/ready_signal.h).

### Readiness provider contract

The [runtime](../../runtime/async/readiness_runtime.h) emits the
internal adapter types before including native source. A
`MeoReadyProvider` supplies an invalid handle sentinel, error codes,
a cleanup diagnostic label, release, arm, disarm and drain callbacks.
A `MeoReadyStep` is a synchronous nonblocking call. It can inspect the
handle, counted input or scoped output only for that call. Set `created`
for every acquired output handle, including on partial failure. The
runtime installs cleanup before the first step. Return a static operation
label and code for failure, or a value on success. Native code must never
retain argument pointers, access managed objects or unwind through Meo.

A nonzero interest requests a wait and retry. Phase zero starts an
operation. Setting `arm` also requests a phase-one call immediately after
registration. Phase two follows readiness. The armed case keeps the watch
through its completion step so Windows can consume the connect event.
A transfer can request another write step after positive progress.
A read commits its successful prefix once. Retries share one deadline.
A watch stores an integer handle and a unique operation ID. The reactor
publishes only the ID via `meo_ready_notify` outside the scheduler lock.
Disarm synchronously removes the registration. Closing a watched owner
defers physical release until disarm. Shutdown drains each provider once.

The std.net adapter owns address parsing,
Winsock startup, platform event handling, socket calls, the 64 KiB receive
cap and short-send policy. The scheduler owns cancellation, ID validation,
deadlines and [buffer leases](../concurrency/async.md#exclusive-buffer-leases-r32).
Readiness is a retry signal. Native code must honor bounds, acknowledge
withdrawal and avoid blocking. Child-process readiness remains separate.

## Package operations

An ordinary module defines the public types, encodes its input in a strong
local `NativeBuffer` and decodes the completed prefix. See the
[byteops package](../../tests/language/modules/projects/byteops/byteops.meo) and its
[native provider](../../tests/stdlib/packages/providers/async_library_provider.c). Neither
needs scheduler headers, registration or an operation-specific compiler hook.

```meo
extern "C" int64 increment(c_inout uint8 dataValue, int64 lengthValue);

public int64 nextByte(int64 valueData) {
    own NativeBuffer dataOwner = new NativeBuffer(1);
    dataOwner[0] = valueData;
    unsafe {
        int64 resultValue = dataOwner.runAsync(increment, -1);
        if (resultValue != 1) { return resultValue; }
    }
    return dataOwner[0];
}
```

The receiver must be a strong local and can be empty. The first two
parameters of a direct `extern "C"` adapter are the staged bytes and their
length. Never dereference a zero-length range. Fixed-output adapters can
then take, in order,

1. Zero or more `c_in T` handles. Supply one distinct strong local
   `NativeResource` or [owning field](native-resources.md#direct-resource-field-construction)
   per handle with the matching pointee type. Each must
   be open, independent, idle and owned by this isolate. Each remains
   unavailable to synchronous borrows and moves until final access ends.
2. An optional `c_inout uint8` and `int64` pair for error bytes and capacity.
   Supply one distinct strong local `NativeBuffer` of at least four bytes.
   The worker receives a zeroed staging area. Only a package failure
   (`-6` or lower) commits it, after identity, epoch and bounds checks.
3. After handles or error storage, an optional final `NativePtr` supplies
   a runtime cancellation probe. In C, read the first slot as
   `typedef int (*Poll)(void *);` and call `(*(Poll *)context)(context)`.
   Zero means stop work, release provider temporaries and return. Neither
   the context nor its callback may escape. The runtime supplies this
   parameter automatically.

For example, the [pair fixture](../../tests/language/modules/projects/byteops/byteops.meo)
uses `dataOwner.runAsync(pair_step, firstOwner, secondOwner, error, msValue)`.
The timeout is always last. Failed admission unwinds any handles already
attached. A close revokes delivery and defers physical release of each
handle independently. Cancellation never releases storage under a worker.

For a field argument, the calling isolate observes the original resource
and its generation before evaluating later arguments. It checks the field
again before admission. For a valid nonzero timeout, an expired receiver,
closed field or changed generation returns `-3` without starting the worker.
The worker cannot access the parent. A pending worker also blocks synchronous
access through an existing native view or bounded string copy. Closing and
reopening the field cannot deliver an earlier operation's bytes to the new
generation.

A lone third `NativePtr` preserves the [streaming contract](native-packages.md).
It accepts an optional local error buffer before the timeout for worker
startup errors only. Both forms write a failed worker creation code as
four little-endian bytes and clear any remaining error bytes. The runtime
does this before any suspension. Success, timeout, cancellation, admission
failure and invalid adapter counts leave the error buffer unchanged.

This call is a suspension point, including through wrappers. Atomic blocks
and cleanup cannot reach it. Use `-1` to wait indefinitely, zero to expire
without submitting or a positive cooperative timeout in milliseconds.
Task cancellation unwinds the caller and revokes delivery.

| Result | Meaning |
| --- | --- |
| 0 through buffer length | Commit this many leading bytes after checking destination identity and epoch. |
| -1 | Resource or admission capacity busy. |
| -2 | Timeout. |
| -3 | Resource closed or delivery lost. |
| -4 | Invalid request, oversized result or reserved adapter result. |
| -5 | Worker submission failed. |
| -6 or lower | Package-defined native failure. |

Errors leave the primary buffer unchanged. Allocation failure uses the existing
`OutOfMemoryException` path. The unsafe adapter must respect the byte
bound, retain no pointers, never reenter Meo and return only after all
native access ends. All handles must support off-thread reads.
Timeout cannot undo native effects. A provider that never returns can
delay shutdown indefinitely. Readiness and external completion registration
remain private. See the 7.8 checklist.

---

[C and native interoperability](README.md) · [Documentation index](../README.md)
