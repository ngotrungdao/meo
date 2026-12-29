# Bounded concurrency in desktop programs

> **Status:** current · **Authority:** package and verification guide · **Owner:** compiler and runtime

The [audit](concurrency-audit.md) describes the revision 65 baseline.
Revision 66 uses the existing [task and isolate rules](../language/concurrency.md).
The [socket handoff experiment](socket-handoff.md) explains why V1 keeps
strong locals in their declaring scope. The [static map trial](#static-stream-map-trial)
constructs a stream directly in its final owner.

## Choose a pattern

* [Pipeline](../../examples/concurrency/README.md). A producer task sends
  64 jobs to two isolates. Four slots in each direction limit buffering.
  Drain progress while producing, check the budget on an empty poll, close
  input after the producer finishes, then await both workers. Dropping a
  task or isolate owner requests cooperative cancellation. A blocked native
  call may still have to return.
* [File search](../../examples/regex_search/README.md). Keep traversal and
  regex state local. Overlap up to two bounded reads and consume results
  in input order. A direct call to `writeTextAsync` suspends the task.
  A started write can reach disk after delivery is cancelled. Use a
  temporary path and a separate publication step when rollback matters.
* [Pipe example](../../examples/concurrency/src/concurrency/main.meo).
  A parent waits for readiness and handles partial transfers. The child
  uses suspending console calls. Keep a single monotonic budget with
  `remainingMillis` when retrying. A timeout and a completed zero-byte
  attempt have different meanings.
* [REST pair](../../examples/rest_client/README.md). One task per client
  owns its requests. Collect both replies before reporting in argument
  order. Each file publishes independently when its transfer succeeds.
  The local test server waits for both requests before releasing either response.
* [Notebook and workbench](application-validation.md). The notebook runs
  its operation in a database isolate. The workbench sends a copied
  [command](../../packages/notes/src/notes/api.meo) and polls for a
  snapshot. Only that isolate opens and uses the two connections. The
  display thread owns SDL and Nuklear. At most one command is outstanding.
  Closing the input lets the worker finish and return its last result
  without needing another frame.
* [Service](../../applications/note_service/src/note_service/main.meo).
  The accepting task owns both streams, closes the listener before
  processing, and alternates reads in 15 ms slices. Each slot has its own
  parser. Two-entry channels connect the socket owner to one database
  isolate. A client timeout cannot roll back a committed transaction.
* [Inference](../../applications/inference/src/inference/main.meo). Copy
  the network weights. Each isolate constructs and releases its own Genann
  model and checks 5,000 predictions against pure Meo.

Ordering, idempotency, deadline policy and thread affinity differ across
these examples. The common mechanisms are bounded channels, explicit owners
and time budgets. No generic executor or implicit handle sharing is needed.

## Reproduce the checks

From the repository root with a matching installation, run

```text
python -B tests/harness/phase28.py --compiler dist/meo.exe --cc dist/llvm/bin/clang.exe
python -B tests/harness/phase26_search.py --compiler dist/meo.exe
python -B tests/harness/phase26_rest.py --compiler dist/meo.exe
python -B tests/harness/phase26_data.py --compiler dist/meo.exe --gui applications/workbench/vendor --data dist/data
```

On POSIX use Python 3, the installed compiler and system Clang. Install
GNU time on Linux. Prepare [external dependencies](application-validation.md#build-the-examples)
locally. Keep hosts and builds sequential. Live checks require explicit
approval. The POSIX handoff experiment uses `--only handoff --loopback`.
The REST and data harnesses opt into local requests separately with
`--loopback` and `--live`, respectively.

The [runtime cases](../../tests/harness/runtime_cases.json) exercise
one and two workers, a full channel, two consumers, implicit checkpoints,
a cyclic await, task failure, cancellation, delayed acknowledgement and
shutdown. The scheduler check requires both consumers to report readiness
and all 64 messages to be counted. It also requires an independent task
to run during a bounded loop without an explicit yield. This checks
progress under these workloads. It supplies no hard fairness guarantee
for arbitrary code or a blocked foreign function.

## Static stream map trial

The [example and syntax](../language/syntax.md#static-tcp-stream-maps)
use a static strong map of embedded streams. The [project fixture](../../tests/fixtures/phase28/streams.meo)
uses a copied integer ID in a local task. A handler can read and write
through the index without ever acquiring a strong pointer to the socket.
The application must remove entries promptly. An isolate can run long
after its last client has disconnected.

Run the [regression](../../tests/harness/stream_map.py) with a compiler
built from this tree. For example, on Windows run

```text
python -B tests/harness/stream_map.py --compiler dist/meo.exe
```

The default run creates a real project, verifies optional access with a
missing key and checks that rejected programs preserve the previous build.
It opens no sockets. On Linux or macOS only, with explicit permission,
append `--loopback` to run release, debug and instrumented local tests.
The [ledger](../../tests/fixtures/phase28/stream_ledger.c) also denies
allocation after native acceptance during entry and table creation.

Windows x64, WSL Linux x64 and experimental macOS arm64 passed the
offline project, diagnostics and rollback checks. Windows opened no
sockets. On both POSIX hosts, release and debug runs exercised echo,
accept timeout and cancellation, rejection of a conflicting operation,
independent progress on a second stream, removal during a parked read
and shutdown with a live entry. Reusing a key during argument evaluation
returned `null` and left the replacement intact.

Each POSIX instrumented success and retry closed all 15 acquired sockets.
Each of the two forced allocation failures closed all three acquired
sockets. These totals include listeners and test clients. Every run
finished with zero tracked bytes, live sockets, outstanding watches,
deferred closes and pending I/O. The sanitizer caveat below applies.

## Resource checks

The [project runner](../../tests/harness/phase28.py) creates a CLI project,
checks and builds it, runs the pipeline, file and pipe cases and checks
the debug build. The separate instrumented executable uses the thread-safe
allocation ledger. Denying each of the first 20 allocations once and then
persistently exercises 40 failure paths before a clean retry. The file
case includes a Unicode write, readback, truncation, a rejected path
and a rejected negative delay. The [search runner](../../tests/harness/phase26_search.py)
samples 38 additional failures and checks cancellation and output.

The [data harness](../../tests/harness/phase26_data.py) covers 102 managed
allocation failures, two native creation denials and a retry. The
[owner-loss fixture](../../tests/fixtures/phase28/resources.meo) cancels
an isolate holding a model, an uncommitted transaction and a statement.
The ledger checks Meo bytes, wrapper owners and SQLite bytes independently.
These counts cover the instrumented paths. They exclude unrelated OS and
GUI allocations. See the [handoff experiment](socket-handoff.md#cleanup-experiment)
for accepted descriptor and readiness checks.

## Measurement method

Use three fresh release processes per workload. The table gives medians in
milliseconds. The task column covers 256 launches with await, switching
covers 8,192 explicit yields across two tasks, and channel time covers
4,096 ordered rendezvous. Cancellation sums 64 intervals from owner drop
through observing the child's cleanup message. Serial and parallel run the
same million integer iterations with an exact result check. Parallel
includes starting and joining two isolates. Speedup divides serial time
by parallel time. Zero indicates a measurement below clock resolution.
Windows often advances in steps of 15 or 16 ms on this machine.

| Host | Task | Switching | Channel | Serial | Parallel | Speedup | Cancellation |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 0 | 0 | 0 | 109 | 63 | 1.73× | 0 |
| WSL Linux x64 | 6 | 12 | 7 | 116 | 185 | 0.63× | 5 |
| Experimental macOS arm64 | 1 | 2 | 2 | 54 | 42 | 1.29× | 1 |

The channel samples correspond to approximately 585,000 and 2,048,000
rendezvous per second on WSL and macOS. The Windows interval cannot
support a rate estimate. Two isolates were slower than serial execution
on WSL in all three runs. This small workload cannot identify the cause
or justify a scheduler change. Use serial computation as a baseline and
measure representative batches on the target machine.

The file sample records process start to the first ready line, time
between ready and file completion, then time until exit. This includes
pipe delivery, scheduling, a one-millisecond timer and error handling.
The separate compute process includes all timed loops plus setup,
reporting and teardown. Values are wall-clock medians in milliseconds.

| Host | Launch | File workload | Exit | Entire compute process |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 | 17.185 | 26.809 | 2.059 | 209.284 |
| WSL Linux x64 | 1.321 | 2.918 | 0.852 | 336.661 |
| Experimental macOS arm64 | 1.923 | 1.904 | 0.253 | 104.664 |

The [process sampler](../../tests/harness/phase26_profile.py) records
one separate peak per workload in bytes. The OS reports working set on
Windows and resident memory on POSIX. The ledger columns come from
separate instrumented runs and exclude stacks and provider-private memory.

| Host | Empty process | Compute process | Ledger file peak | Ledger pipeline peak | Ledger compute peak | Ledger final |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Windows x64 | 4,591,616 | 4,694,016 | 5,884 | 10,697 | 10,224 | 0 |
| WSL Linux x64 | 2,506,752 | 2,760,704 | 6,892 | 15,737 | 16,272 | 0 |
| Experimental macOS arm64 | 1,916,928 | 2,129,920 | 5,972 | 11,537 | 11,472 | 0 |

## Verification results

All three hosts passed the 11 targeted runtime cases, the CLI project,
the file and search failure checks, the five application builds in both
profiles, rollback checks and the database and model resource probes.
Cancelling the database owner left zero SQLite bytes, zero live wrappers
and zero tracked Meo bytes. The demo used the software renderer with
dummy video. No physical display or interactive session was required.

WSL and macOS also passed the bounded service, paired HTTP and HTTPS
requests, TLS failure and recovery cases and all 11 handoff trials each.
Each tracked pair returned 32,864 borrowed bytes, completed six operations
and released both connection owners. POSIX probes used ASan and UBSan.
Linux ASan reports limited support for context switching. Apple Clang
warned about the deprecated spawn directory action during CLI rebuilds.
Windows live requests, stress testing and the 10.10 rerun were excluded.
