# Concurrency hardening and scaling checks

> **Status:** current · **Authority:** verification guide · **Owner:** compiler and runtime

Phase 28B tests the existing [concurrency contract](../language/concurrency.md)
and the [revision 66 applications](phase-28.md). A strong task or isolate
owner stays in its declaring scope. The worker receives copied values and
channel endpoints. No test needs an accepted stream to change owners.

## Reproduce

Use the [installed toolchain](installation.md). Run one host and command
at a time. The manual checks below require explicit bounded stress approval.
Use the installed compiler path in place of `dist/meo.exe` on POSIX.

```text
python -B tests/harness/phase28b.py --compiler dist/meo.exe --stress
python -B tests/harness/phase26_search.py --compiler dist/meo.exe --exhaustive
```

Only with separate live loopback approval on Linux or macOS, run
`python3 -B tests/harness/phase26_rest.py --compiler dist/meo --loopback --rounds 4`.
Use temporary test certificates. Keep the Windows networking hold and
10.10 exclusion in place.

## What the checks measure

The [harness](../../tests/harness/phase28b.py) accepts `--only` with
`project`, `runtime`, `faults` or `scaling`. Each probe has a deadline.

- **Progress.** A [CLI project](../../tests/fixtures/phase28b/main.meo)
  runs four yielding tasks for 512 turns each. Each records the largest
  number of peer turns between its own turns. The threshold of 32 is a
  regression guard for this workload. V1 specifies FIFO round robin.
  Four isolates each deliver a distinct sequence of 256 messages through
  rendezvous channels. The test checks every message without assuming
  an order between competing isolates.
- **Cancellation.** Check reciprocal awaits, worker overlap, child shutdown,
  task failures and cancellation during channel admission. The project
  cancels a pending sender and drops a receiver after delivery. Its cleanup
  counters must advance exactly twice per round. Initialize any lazy static
  used by a cleanup handler before starting the task.
- **Backpressure.** Fill a two-item, six-byte channel by bytes and by item
  count. Reject oversize messages, prevent bypass, preserve waiter order,
  wake a blocked sender on close and drain the last accepted value once.
  Only the Received branch assigns the payload to the destination.
- **Stability.** After the debug and release CLI checks, a temporary
  instrumented copy takes a locked ledger sample after each of 20 batches
  in one process per worker limit. Each batch runs 128 pressure rounds,
  four isolate sequences and four tasks writing, reading and deleting
  32 UTF-8 files each. After warm-up the live block and byte counts must
  stay constant. The exit check requires zero blocks, zero bytes and equal
  allocations and frees. The ledger excludes native stacks and allocations
  made privately by providers.
- **Faults.** Measure the successful trace, then fail each allocation
  ordinal once and persistently in separate processes. Require evidence
  that the denial occurred, check cleanup and run a fresh successful retry.
  The [copy fixture](../../tests/fixtures/phase28b/copies.meo) repeats
  awaits and compares their results with the channel snapshot. A slot
  lets the producer complete before the parent attempts a receive.
  Exhaustive coverage is limited to measured ordinals on the selected
  paths. Schedules and allocations unique to recovery can vary.
- **Applications.** Directory search checks ordered JSON, interruption,
  timeout and absence of partial output. The REST server waits at a
  two-party barrier to demonstrate overlap. Each round runs release and
  tracked pairs over both HTTP and HTTPS and checks both output files.

## Scaling method

The [compute fixture](../../tests/fixtures/phase28b/scaling.meo) evaluates
the same one million integer terms in one loop or in two or four isolates.
The harness computes the expected sum independently. Clang builds each
worker limit at `-O2` without sanitizers. Each cell below is a median of
five fresh processes in milliseconds, including startup and shutdown,
after one warm-up per configuration. Trial order alternates. These
measurements use a different timing boundary from the in-process
[Phase 28 measurements](phase-28.md).

The [Linux control](../../tests/fixtures/phase28b/thread_clock.c) substitutes
thread CPU time for process CPU time in a separate diagnostic binary. It
keeps the checkpoint locations and tick threshold fixed. The production
[scheduler](../../runtime/concurrency/task_runtime/00_meo_task_runtime.inc)
checks time every 16 ticks and yields at 256 ticks or when its time budget
expires. Changing the clock can affect both the cost of reading time and
when the scheduler yields.

| Host and build | Worker limit | Serial | Two isolates | Four isolates |
| --- | ---: | ---: | ---: | ---: |
| Windows x64 before | 1 | 60.051 | 74.683 | 76.127 |
| Windows x64 before | 2 | 65.943 | 56.637 | 53.473 |
| Windows x64 before | 4 | 64.767 | 51.290 | 40.346 |
| Windows x64 after | 1 | 53.326 | 53.652 | 54.269 |
| Windows x64 after | 2 | 54.056 | 36.685 | 36.907 |
| Windows x64 after | 4 | 54.086 | 37.214 | 29.382 |
| WSL Linux x64 before | 1 | 62.808 | 129.156 | 120.554 |
| WSL Linux x64 before | 2 | 62.915 | 207.820 | 203.685 |
| WSL Linux x64 before | 4 | 62.941 | 203.918 | 87.548 |
| WSL Linux x64 after | 1 | 63.245 | 63.718 | 63.278 |
| WSL Linux x64 after | 2 | 63.686 | 33.947 | 34.065 |
| WSL Linux x64 after | 4 | 62.980 | 33.755 | 20.624 |
| Experimental macOS arm64 after | 1 | 29.648 | 29.529 | 29.473 |
| Experimental macOS arm64 after | 2 | 29.575 | 20.984 | 20.835 |
| Experimental macOS arm64 after | 4 | 29.642 | 20.746 | 20.631 |

For this workload, four isolates on four workers gave 1.84× the serial
throughput on Windows, 3.05× on WSL and 1.44× on the Mac. On the Mac,
four isolates took nearly the same time with two and four workers.
Only the updated runtime was timed there. Windows serial timings also
varied between runs. Use the within-build comparison when choosing
parallelism and measure the application on its target host.

## Linux wakeups

On WSL, two workers running two isolates originally took 207.820 ms.
The thread-clock control took 201.812 ms. That left most of the slowdown
unexplained. A [separate instrumented run](../../tests/fixtures/phase28b/scheduler_cost.c)
showed that both workers broadcast to the pool after almost every turn.
The scheduler takes the pool lock to update queues. Each broadcast could
wake the waiting parent, which also needed that lock.

The [worker loop](../../runtime/concurrency/isolate_runtime/02_meo_isolate_scheduler.inc)
now appends its own runnable job to the tail under the same lock. Only
that awake worker can consume its pinned queue. It checks the queue again
before sleeping. The [notification helper](../../runtime/concurrency/isolate_runtime/01_meo_isolate_runtime.inc)
still signals on new work, cross-worker delivery and parent notification.
The duplicate check, scheduling budget and lifetime rules are unchanged.

| Two workers, two isolates | Before | After |
| --- | ---: | ---: |
| Context switches per worker | 3,908 | 3,908 |
| Broadcasts per worker | 1,954 | 1 |
| Time acquiring the lock per worker | 98.5–99.5 ms | 0.14–0.19 ms |

The trace measures elapsed time in calls, including descheduling and
instrumentation overhead. Worker intervals overlap. The regression test
checks for at least 1,000 context switches and at most 16 broadcasts in
each compute-only process. It does not gate on wall time.

## Verification results

Windows x64, WSL Linux x64 and experimental macOS arm64 passed the
distribution check, quick tier, release and debug project, ten selected
offline runtime cases and all three worker limits. The largest gap
observed for each yielding task was three peer turns. Each worker limit
completed 2,560 pressure rounds, 20,480 isolate messages and 2,560 file
round trips in one process. All three hosts returned to three tracked
blocks between batches and zero at exit.

| Worker limit | Steady bytes | Windows peak | WSL peak | Mac peak |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 101 | 17,341 | 25,405 | 19,117 |
| 2 | 125 | 17,365 | 25,429 | 19,141 |
| 4 | 173 | 17,413 | 25,477 | 19,189 |

These are tracked bytes during the 20-batch runs. The POSIX project
and copy probes also used ASan and UBSan. ASan has limited support for
context switching. A bounded run can detect retained allocations on the
exercised paths without establishing leak freedom for every schedule.

Each host exercised 121 allocation positions in stream operations, 295
in asynchronous file reads, 32 in backend lifecycle, 108 in operation
handling, 42 in copied results and 66 in the file example. Directory
search added 1,634 positions on Windows and 1,610 each on WSL and the
Mac. Both modes and successful retries passed. The seven sweeps on
the updated runtime covered 4,596 injected failures on Windows and
4,548 each on WSL and macOS, totaling 13,692. This excludes earlier
baseline runs and the separate loopback failure checks.

WSL and macOS each passed four rounds of simultaneous HTTP and HTTPS
pairs with ordered reports, timeout, rejection and recovery checks.
Each tracked HTTPS pair released both connection owners, completed
six operations and returned 32,864 borrowed bytes.
Windows live networking and 10.10 were excluded.
