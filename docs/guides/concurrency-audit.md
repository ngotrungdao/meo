# Concurrency for package authors

> **Status:** current · **Authority:** implementation audit · **Owner:** compiler, runtime and packages

[Phase 28.1](../roadmap.md#phase-28--concurrency-and-asynchronous-programming)
reviews desktop executables at standard library revision 65. The
[V1 rules](../language/specification.md#which-rule-governs) govern.
This audit introduces no language, ownership or ABI changes.

## Choosing how work runs

An ordinary Meo call can suspend its caller all the way up the stack.
For example, the [jobs package](../../tests/fixtures/modules/jobs/jobs.meo)
returns a string from a bounded file read. Its caller can wait inline or
own a task to overlap the read with other work.

```meo
module example;
import jobs;
import std.console { print };

void main() {
    Task<string> s_read = async { return jobs.loadAsync("async-input.txt"); };
    print("started");
    print(await s_read);
}
```

| Need | Mechanism | Lifetime and limits |
| --- | --- | --- |
| One operation before the next step | Call a suspending helper directly | Keep owners alive across the call. Check weak destinations again before writing. |
| Independent work in one isolate | Own an `async` block and observe its result | Same scheduler and isolate. Capture values or eligible weak references. Dropping the owner cancels unfinished work. |
| Parallel computation | Launch a bounded number of isolates | Construct mutable state inside each worker. Pass eligible values or channel endpoints. No guarantee of a dedicated thread. |
| I/O with readiness notification | Use the existing provider or a reviewed `waitReady` registration | Recheck readiness after waking. Keep registration storage valid until disarmed. |
| Blocking foreign call | Use a [bounded native adapter](../language/native-results.md#36-async-completion) where the library permits worker threads | Stage owned input, validate the output length and retain leases through final access. A deadline can expire while C is still executing. |
| Thread-affine GUI work | Keep event dispatch and rendering on the required thread | Send copied work and results through bounded queues. Drain only a bounded amount per frame. |

An `async` block cannot make a synchronous native call interruptible.
A blocked call can stall every isolate on its pinned worker. The entry
thread runs the main isolate. Worker migration remains a design goal.

## Rule and evidence review

| Rule | Implementation and evidence | Consequence for packages |
| --- | --- | --- |
| [Task ownership](../language/concurrency.md#using-tasks) | [Capture and result checks](../../compiler/src/sema/sema_capabilities.c), [await and cancellation](../../runtime/concurrency/task_runtime/00_meo_task_runtime.inc), [lifetime](../../tests/fixtures/task_lifetime.meo) and [failure](../../tests/fixtures/task_failure.meo) | A strong local or embedded field owns the task. No detach or owner return. Await copies the retained result or raises the stored failure. An expired weak observation differs from cancellation during a wait. |
| [Suspension through calls](../language/concurrency.md#suspension-in-cleanup) | [Effect analysis](../../compiler/src/effects/sema_effects.c) follows helpers to `runAsync`, `waitReady`, blocking channels and other suspension points. The [CLI regression](../../tests/harness/async_smoke_tests.py) crosses a package boundary. | Put suspending shutdown in ordinary control flow. Keep `finally` and `atomic` nonsuspending even when data is already available. Atomicity applies within one isolate. |
| [Isolate separation](../language/concurrency.md#using-isolates) | [Worker assignment and scheduling](../../runtime/concurrency/isolate_runtime/02_meo_isolate_scheduler.inc), [one-worker fixture](../../tests/fixtures/channel_isolates.meo) and [invalid capture](../../tests/fixtures/reject_isolate_capture.meo) | Isolates use separate heaps and statics. Ordinary objects, handles, native pointers and C records cannot cross. Unhandled worker failure arrives as `IsolateException`. |
| [Channel snapshots](../language/concurrency.md#using-channels) | [Queue, cancellation and close](../../runtime/concurrency/channel_runtime/01_meo_channel_runtime.inc), [record collections](../../tests/fixtures/channel_collections.meo), [lifetime](../../tests/fixtures/channel_lifetime.meo) and [rendezvous](../../tests/fixtures/channel_rendezvous.meo) | Keep the strong local owner alive. Capture the endpoint and send a record to copy its fields and embedded collections. Close to drain accepted messages. Destroying the owner discards queued messages and expires endpoints. Committed delivery survives cancellation. |
| [Native final access](../language/async-runtime.md#operation-lifecycle) | [Revocation and retirement](../../runtime/async/async_operation_runtime/00_meo_async_operation_runtime.inc), [operation](../../tests/fixtures/async_operation_probe.h) and [backend](../../tests/fixtures/async_backend_probe.h) probes | Revoking delivery detaches the waiter. Reclaim queued work only when removal proves it cannot start. Running work retains storage until acknowledgement. A late result must never update a new owner. |

## Package and application findings

This table describes the revision 65 baseline. The [revision 66 follow-up](phase-28.md)
records which gaps have since been addressed.

The review covered the Meo sources in `stdlib`, `packages`, `applications`
and `examples`. None of the eight external packages currently launches a
Meo task or isolate. A suspending API can still be useful without launching
its own task. The gaps below concern how callers make progress.

| Area | Current behavior | Next verification |
| --- | --- | --- |
| [Filesystem](../../stdlib/filesystem/src/filesystem/api.meo), [I/O](../../stdlib/io/src/io/api.meo) and [time](../../stdlib/time/src/time/api.meo) | `readTextAsync` uses a worker and supports a byte limit. Writes, traversal and the [search example](../../examples/regex_search/README.md) use synchronous work. Buffering and monotonic time alone provide no scheduling. | 28.3 and 28.6. Check bounded file fan-out, ordered output, deadlines, partial writes and cancellation. |
| [Console](../../stdlib/console/src/console/api.meo) and [process](../../stdlib/process/src/process/api.meo) | Console reads and writes and child `waitAsync` use readiness. Starting a process and transferring bytes are separate calls. | 28.3. Check competing waits, pipe capacity, exit, close and cancellation with a sibling task still progressing. |
| [Address](../../stdlib/address/src/address/api.meo), [TCP](../language/syntax.md#built-in-tcp), [TLS](../../stdlib/tls/src/tls/api.meo) and [HTTP](../../stdlib/http/src/http/api.meo) | Resolution and TLS use bounded workers. TCP has readiness operations. TLS sessions and HTTP clients guard against overlapping operations on the same owner. The [REST client](../../examples/rest_client/README.md) advances one exchange at a time. | 28.3 and 28.6. Test independent clients, end-to-end time budgets and cancellation during partial transfer. |
| [SQLite](../../packages/sqlite/src/sqlite/api.meo) and [notes](../../packages/notes/src/notes/api.meo) | A connection owns one active statement. Synchronous transactions run on the caller. | 28.4. Serialize whole transactions per connection, including rollback and statement finalization. Distinguish cancelled delivery from a write already committed. |
| [SDL](../../packages/sdl/native/bridge.c), [Nuklear](../../packages/nuklear/src/nuklear/api.meo), [integration](../../packages/nuklear_sdl/src/nuklear_sdl/session.meo) and [typography](../../packages/typography/src/typography/api.meo) | The [workbench](../../applications/workbench/database.meo) waits up to 50 ms for an event and refreshes SQLite synchronously after a frame. Drawing and font operations use local native state. | 28.4 and 28.6. Keep UI handles local. Delay a query, switch databases, reject stale results and quit with a request pending. |
| [Dense](../../packages/dense/src/dense/api.meo) and [Genann](../../packages/genann/src/genann/api.meo) | Sequential predictions. Genann owns mutable native scratch and checks cancellation between calls. | 28.4. Compare bounded batches against sequential predictions, preserve order and release a worker-local model on every exit. |

### Why the note service alternates reads

The [service](../../applications/note_service/src/note_service/main.meo)
accepts up to two peers, closes admission and alternates timed reads using
one scratch buffer. A stalled peer can delay the other. The current
[capability table](../language/type-capabilities.md) restricts TCP streams
and listeners to strong locals. The compiler requires a
[direct factory initializer](../../compiler/src/sema/sema_specialization.c).
The [compile-only check](../../tests/harness/async_smoke_tests.py) accepts
a peer in the source and then tries
`Task<void> s_handler = async { s_peer.close(); };`. As required, the
compiler rejects the capture of the strong owner. The generic diagnostic
suggests a weak reference or copied value, neither of which can represent
this socket under V1. Review that diagnostic in 28.3. The check never
executes the program.

For 28.3, test independent socket progress with the existing provider and
explicit ownership first. If the service needs a new way to hand off an
accepted peer, present its lifetime, failure and close rules for a design
decision before implementation. Keep the two-client limit, separate parser
state and listener-first drain. No networking is needed to check capture.

## Package review checklist

1. Document the owner, thread affinity, inputs copied, suspension points
   and capacity limits. Follow the existing `Async` naming convention for
   I/O helpers. The suffix has no compiler effect.
2. Bound both outstanding jobs and bytes. A full channel can leave blocked
   senders holding snapshots outside its accepted queue. Handle `Full`,
   `TooLarge`, `Closed` and `Expired` separately where applicable.
3. Carry a monotonic deadline through retries. State what can already have
   been written or committed if the caller stops waiting.
4. Stop admission, cancel or drain pending work, observe failures and
   release owners after final access. Keep mandatory native release in the
   owner. A finite cancellation cleanup budget can end user cleanup early.
5. Exercise a real project and a tracked low-level probe. Require zero live
   tracked allocations on success and rejection, and measure adapter-owned
   handles independently when present.

## Verification

Run the [quick tier](verification.md#lightweight-development-suite) with a
matching [installation](installation.md). The focused command on Windows is

```text
python -B tests/harness/async_smoke_tests.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe --scratch dist/phase28/smoke
```

On Linux use the Linux compiler, Clang and a separate scratch directory.
The [project fixture](../../tests/fixtures/modules/async_package/main.meo)
uses a local dependency, a copied result, a channel to an isolate and a
second task cancelled by scope exit. A channel signals entry into the
protected region without sleeps. The same sources run with one worker
under the [allocation probe](../../tests/fixtures/allocation_probe.c).

At `fb463fca`, the old `--smoke` branch reported success after C emission, before linking
and executing the normal probe. Separate file-read checks did run. The
[corrected runner](../../tests/harness/run_runtime_cases.py) checks output,
status, allocation accounting and targeted lifecycle controls before
skipping allocation sweeps. Earlier smoke logs alone cannot establish
runtime coverage. The full fault audit, sanitizers, live network tests and
scaling measurements are separate.

### Verification results

Windows x64 and WSL Linux x64 passed sequentially with the revision 65
installations. The default Windows installation had older bindings.
The distribution checks used a staging tree with the original build's
line endings after comparing the sources. The working runtime, compiler
and standard library were unchanged.

| Check | Result on each host |
| --- | --- |
| Quick tier | Passed, including 25 executed offline runtime probes with balanced tracked allocations. |
| CLI package | Created, checked, built and ran. Both check and build rejected suspension in `finally` and `atomic`. The previous executable stayed byte-identical. Check rejected the socket capture without running it. |
| Smoke negative control | A temporary case file replaced the expected `async_package` output with an incorrect string. The runner failed on the actual program output. |
| [Compiler cleanup probe](../../tests/harness/run_phase9_compiler_probe.py) | Repeated a task, channel and isolate build between seven concurrency rejections. The compiler released tracked allocations after each generation, including single and persistent failures at five allocation positions in the accepted example. |

These checks cover the tested paths and tracked allocations. They do not
establish scheduler fairness, resource balance inside foreign libraries or
performance under load. macOS, live TCP, stress, 10.10 and full runtime
fault sweeps were outside this audit. The Windows 24A hold remains in force.
