# L8.8 TCP lifecycle evidence

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

**Offline checkpoint only.** The forced Windows reboot remains unexplained.
The [incident record](v1-library-baseline.md#windows-test-safeguards) identifies
no failing TCP call. Keep the [execution hold](../../history/legacy-roadmap.md#l88-execution-gates)
in place. No live TCP workload was launched for this checkpoint.

## Release and withdrawal

Preserve [direct ownership](../../language/ownership.md), [the provider contract](../../language/native-packages.md#readiness-provider-contract)
and [final access](../../language/async-runtime.md#cancellation-and-shutdown-785). The eleven
manifest inputs, V1 declarations, public ABI and package identity are unchanged.

| Path | Owner and retirement |
| --- | --- |
| Listen or connect | [Open](../../../stdlib/net/native/address.h) obtains one descriptor. Setup counts it before flags can fail. Windows phase one rebuilds only the address. The step copies the descriptor to the created field even on setup failure. |
| Accept | [Take](../../../stdlib/net/native/accept.h) leaves the listener with its original owner. A successful accept gives the output guard a separate descriptor, including on subsequent setup error. A retry has no new descriptor. |
| Create or transfer | [Create](../../../runtime/async/readiness_runtime.h) copies the created field to the guarded output before testing for errors. Unwind releases a failed output. Success transfers that single owner to the caller. Reads and writes borrow the existing stream. |
| Explicit close and scope exit | Invalidate the handle before calling [release](../../../stdlib/net/native/lifetime.h). Repeated close is inert. Explicit close returns the saved OS error. Unwind reports the cleanup error and restores ambient error state. An uncertain close retires ownership once. Never retry it. |
| Close with a watch | Detach both owner links and publish a wake by ID. Only the watch retains the handle. Its guard synchronously disarms, abandons the ID and then releases the descriptor. A deferred failure is a cleanup diagnostic. |

Validation counts acquisitions, current and peak logical owners, attempts,
successful closes, failed closes, cleanup errors and active registrations in
std.net. The runtime separately counts deferred handles across providers.
Clean drain requires zero live owners, deferrals, watches, errors and workers.
Acquisitions must equal attempts, and attempts must equal successes plus errors.
The [single-isolate ledger](../../../tests/harness/check_tcp_split.py) assigns one
slot per acquisition and retires the live generation before observing the OS
result. Duplicate retirement of A while B is missing fails even if two calls
were made. The fake test also reopens A with a new generation. Raw descriptor
numbers alone cannot identify a caller using an obsolete owner after reuse.
Invalidation, synchronous disarm and fresh operation IDs prevent that path.

## Windows event decisions

[Connect](../../../stdlib/net/native/connect.h) requests pre-arm at phase zero.
[Registration](../../../stdlib/net/native/windows/reactor.h) reserves index zero
for stop and selects FD_CLOSE with FD_CONNECT, FD_ACCEPT, FD_READ or FD_WRITE.
Phase one initiates connect. Immediate success or error withdraws the guard.
A pending connect waits for phase two under the same guard.

| Phase two observation | Result |
| --- | --- |
| Enumeration fails | Return the immediate Winsock error for connect. |
| FD_CONNECT alone or with FD_CLOSE | Read only the connect slot. Zero completes connect. A nonzero code fails connect. Later I/O observes peer closure. |
| FD_CLOSE alone or no connect bit | Fail connect with WSAECONNRESET. No error slot is read. |
| Cancellation or expiry | Withdraw without consuming a future owner's event. Timeout remains a timeout. |

Under the scheduler lock, recheck the selected event and read the current ID.
A timeout skips both reset and publication. Resetting at that point could erase
a replacement signal arriving after the recheck. Publish a scalar ID outside
the lock. Disarm removes selection, clears the event and retires the slot
under the lock. An old ID cannot satisfy the new registration.

The fake event table has one stop slot and one usable slot. Partial creation
and failed thread start close all created events. Failed selection and a full
table install no registration. The shared reactor stays owned until drain.
A partially registered provider that returns an error still unwinds its guard.

## Shutdown and cancellation

Dynamic registration reserved worker zero and advanced the backend number.
Static installation did neither. A readiness-only program could have no
reporter during a blocked drain. The first provider creation or local watch
now reserves an existing or new scheduler worker before native work. Failure
returns the busy status before acquisition. This can add one scheduler thread
to a single-isolate program. Measure its cost before release.

[Shutdown](../../../runtime/concurrency/isolate_runtime.h) closes admission and wakes
workers. [Backend progress](../../../runtime/async/async_operation_runtime.h)
records stop, join/drain, one-based provider ordinal and acknowledgement.
Worker zero warns once after the configured deadline even with zero pending
operations. It snapshots elapsed time, pending count, bytes and up to eight
operation IDs and ages. Logging and provider joins run outside the scheduler
lock. A warning never permits early disposal. Define VO4_SHUTDOWN_TRACE for diagnostic builds to record
admission stop, cumulative cancellations and disposals, elapsed-clock stamps,
request and byte totals, provider drain and final acknowledgement. The
package emits ordered wake, join and disposal markers. Trace output is flushed
outside the scheduler lock. Leave tracing off for timing.

| Backend | Wake and disposal order |
| --- | --- |
| Windows | Signal slot zero, wait for worker exit, close thread handle, close events, then shut down Winsock. |
| Linux | Write eventfd with reserved ID zero, join, then retire stop fd and epoll queue. |
| macOS | Trigger EVFILT_USER with zero user data, join, then retire kqueue. |

Interrupted POSIX waits and stop signals retry on EINTR. Never retry close.
Failed setup releases partial queues. A failed wake or join aborts before
disposing resources a worker may still use. Repeated clean drain has no
worker to join. Cleanup failures are reported and fail validation.

Connect watches its output and accept watches its listener. Read and write
watch the stream. Each suspension has one ID and request reservation.
The guard precedes arm. Denied admission has no ID to retire. Publication
before park remains visible. Deadline collection accepts an already published
result. Cancellation removes delivery permission. A late notice previously
could remove the cancelled record before synchronous disarm. The internal
await_disarm flag now defers reclamation to guard abandonment even if a
notification races cancellation. Retained callbacks keep their existing policy.

Each transfer checks cancellation before resolving the weak buffer, isolate,
range and resize epoch. Only a synchronous step sees the pointer. A partial
write advances the prefix once. A retry resolves the buffer again. Expiry
prevents another native call. The fake probe covers these decisions with
controlled callbacks. Its simulated abandonment and stack-backed operations
cannot prove real heap, lease and reservation balance during shutdown.

## Resource gates

[The offline checker](../../../tests/harness/tcp_safety.py) accepts a single
explicit plan and validates an ordered stream of synthetic samples. It has
no launch path. A failed sample latches a stop. Missing final recovery also
fails. Keep a separate supervisor outside the future workload tree.

| Host | Required sources and outstanding permission checks |
| --- | --- |
| Windows | Job accounting and process handles, per-process threads, TCP owner table, physical and commit headroom, kernel pools and dynamic port range. Verify owner visibility and pool access before launch. |
| WSL | User cgroup memory, CPU and task counters, procfs descriptors and socket inodes, TCP states, local port range, MemAvailable and slab. Require independent Windows headroom and pool readings throughout. |
| macOS | Per-process resource usage, descendants, open descriptors, threads and sockets, VM and kernel memory, TCP states and ephemeral range. Verify visibility, independent tree termination and containment before launch. |

Read-only inventory under the configured accounts gave these results.

- Windows exposed GetPerformanceInfo and job counters. GetExtendedTcpTable
  sizing returned access denied (5) inside the sandbox for IPv4 and IPv6.
  Outside, both returned the expected insufficient buffer (122) for a null
  buffer. Both dynamic TCP ranges were 49152–65535. Sizing does not verify
  full owner visibility. Block live runs in the restricted context.
- WSL x64 allowed reads of procfs meminfo, self/status, self/fd, net/tcp,
  net/tcp6 and cgroup v2 memory.current, pids.current and cpu.stat.
  The local port range was 32768–60999. Check the actual child cgroup and
  namespace when attaching a supervisor.
- macOS ARM64 exposed vm_stat, netstat, ps and lsof. The account could read
  its own RSS and descriptor zero. ps rejected thcount. proc_pidinfo with
  PROC_PIDTASKINFO returned 96 bytes and one thread for the probe process.
  The ordinary port range was 49152–65535. Verify descendant visibility
  separately. Do not infer system-wide access from self-query success.

The [host collectors](../../../tests/harness/tcp_host_counters.py) feed the
[fixed idle-child supervisor](../../../tests/harness/check_tcp_guard.py).
Live containment, coordinated WSL supervision and an independent
telemetry-loss watchdog remain unverified.
Never substitute zero for a missing reading. Preserve bounded, flushed logs
with stage, baseline, samples, peaks, drain, recovery and first failure.
Stop the isolated test tree on any trip. Never automatically retry.

| Future live limit per invocation | Ceiling or requirement |
| --- | --- |
| Runtime only | 10 s wall, 2 s CPU, 128 MiB tree memory, one process, eight threads, 256 handles or descriptors, three live sockets |
| Host | At least 8192 MiB available and Windows commit headroom where applicable, at most 50% ephemeral port use, kernel growth at most 64 MiB, at most four additional live TCP entries and eight additional TIME_WAIT entries |
| Sampling | Baseline before launch, at most 250 ms between samples, drain then 5–30 s recovery. Final live TCP count at baseline or lower, kernel growth at most 16 MiB, available memory loss at most 128 MiB |
| Cleanup | No descendants, handles, allocations, leases, watches, charges, pending IDs or live sockets at drain. Zero denied allocations and unexpected close failures. Count TIME_WAIT separately. |
| Traffic | One connection per second maximum, one pair per invocation, 500 ms maximum per operation, one application payload counted once on send |

[Prepared sources](../../../tests/harness/tcp_stage_source.py) produce one unit
for tcp_stage/main.vo4. Start with one byte only after clearance. Timeout
and cancelled accept use no connection. Cancelled read uses one pair with
zero payload. A buffered signal coordinates withdrawal. Require evidence
that the wait actually armed and cancellation won. Use the C guard probe
for close during wait to preserve direct-owner restrictions. Review each
invocation before another. Reuse is capped at four separate one-byte rounds
with recovery between rounds. Flow is one invocation up to 4096 bytes.
The old 64-round comparison requires explicit stress opt-in and remains
outside these budgets. Larger batches and fault positions remain disabled.

## L8.8.5A adaptive resource safety

The original 1302 MiB pool baseline and 1318 MiB recovery ceiling below
belong to the earlier incident. Preserve those logs. For a new offline
session use the following procedure. Never adjust a running session to
admit a failed stage. The [supervisor](../../../tests/harness/check_tcp_guard.py)
only admits the fixed idle Python child. Stress and live TCP remain paused.

1. Collect at least 60 seconds of idle samples, at most 250 ms apart.
   Require 8192 MiB physical headroom and, on Windows or during WSL,
   8192 MiB Windows commit headroom. Reject incomplete or inconsistent
   readings. Record Windows paged, nonpaged and combined pools in MiB.
   Round the combined page count independently of the components.
2. Freeze the lower median for each field in a [session](../../../tests/harness/tcp_safety.py).
   Reject any idle five-second pool median above the session median plus
   64 MiB. Compare the first and
   last five-second medians for drift above 16 MiB of pool growth or 128 MiB
   of headroom loss. Before launch require five consecutive quiet seconds
   within recovery bounds. A transient resets only the quiet interval.
   Wait at most 30 additional seconds without changing the baseline.
   During workload and recovery even a single reading more than 64 MiB
   above the frozen pool median stops the session.
3. Reject four strictly worsening observations spanning at least 8 MiB of
   pool growth or 64 MiB of lost headroom. Use five-second medians during
   calibration, one-second medians during a stage and successive final
   readings across stages. These are conservative project heuristics.
   Also compare each stage directly to the frozen session baseline.
4. The child waits on a pipe. An independent watchdog thread terminates it
   on a missed 250 ms heartbeat. Job closure or POSIX process-group cleanup
   still verifies zero active members. The POSIX child has a three-second
   alarm and two CPU seconds. WSL's supervisor has a separate eight CPU
   seconds and 130 s service deadline for calibration, observation and
   recovery. Keep 128 MiB, zero swap, eight tasks and 50% of one CPU.
   Each guest sample requests fresh Windows host pressure over the pipe.
5. Require zero remaining tree resources on drain. Keep observing for 5–30 s
   with the same sampling deadline. Require live TCP counts at or below
   baseline, each pool within 16 MiB and headroom within 128 MiB. A failure
   latches a hold. Save the first failed reading and cleanup evidence,
   investigate and confirm independent recovery before a new session.

Run `python -B tests/harness/check_tcp_safety.py` for synthetic controls.
Use `python -B tests/harness/check_tcp_guard.py` on Windows or macOS.
Use the Windows interpreter with `--wsl` for the WSL service. Keep separate
timestamped or uniquely named JSONL files. The supervisor flushes each
marker. On Windows the account must be able to read both TCP tables.
Never use an unmonitored guest launch as a substitute.

### Calibration stops and controls

The retained logs in `tiny/` use the prefix `l885a-`. The earlier logs
below remain historical evidence. No stage was retried automatically.

- WSL `wsl-d669d6f2-c5a8-455f-9eed-f2f5a2f3c7ed.jsonl` ended during
  calibration at 49.577 s. The user service reported SIGKILL after 1.994 CPU
  seconds and 10.6 MiB peak memory. Applying the child's two CPU seconds to
  the supervisor prevented a full idle minute. Separate the sampler budget
  from the child budget. The guest CPU rate and memory limits stay fixed.
- Mac `mac-guard5a-MkQrlR.jsonl` recorded a decline in wired memory from
  an initial five-second median of 2415 MiB to 2183 MiB. The original
  calibration rejected it before admission. A separate reading confirmed
  recovery. The second Mac log `mac-guard5a-DNszxa.jsonl` showed two brief
  spikes to 2261 MiB with no child and twelve five-second medians within
  1 MiB of one another. It also stopped before admission. Applying the
  workload ceiling to raw readings during passive calibration was stricter
  than the median design. The final rule checks the five-second medians
  and requires a quiet interval before arming the per-reading workload guard.
- The [synthetic suite](../../../tests/harness/check_tcp_safety.py) checks
  all host schemas, missing fields, 8191 MiB headroom, invalid pool sums,
  stale samples, sustained growth, an elevated idle window, a transient
  resetting admission, a single 65 MiB workload increase, cumulative loss
  across stages and a deliberately expired watchdog with a fake child.
  It also retains the original timeout, denied allocation, excess handles
  and descendant alarms. These controls require no actual resource pressure.

### Three-host L8.8.5A evidence

The checks were sequential. Each successful run recorded one idle child
and zero child sockets. All three logs replayed through the final session
logic with identical peaks. The recorded Windows and WSL passes predate
the quiet-window refinement. Their last 50.6 s and 14.3 s respectively
already met the new quiet rule. The Mac pass used the final rule directly.

| Host | Idle samples | Baseline → final MiB | Peak child memory, handles or descriptors, threads | Final time after admission |
| --- | ---: | --- | --- | ---: |
| Windows | 425 | Combined pool 1491 → 1492, paged 761 → 761, nonpaged 730 → 730 | 6 MiB, 73, 4 | 5386 ms |
| WSL | 412 | Slab 93 → 93, Windows pool 1544 → 1543 | 9 MiB, 3, 1 | 5232 ms |
| macOS | 366 | Wired 2184 → 2183 | 13 MiB, 3, 1 | 5304 ms |

Successful logs under `tiny/` are `l885a-windows-8a6abe73-1053-4482-ab35-b44a93e55b69.jsonl`,
`l885a-wsl-22332480-2f90-436b-86bf-fe47c41c5de6.jsonl` and
`l885a-mac-guard5a-aokw2X.jsonl`. The Mac waited until 63154 ms for
5113 ms of quiet samples without changing its median. WSL's recorded
service deadline was 105 s. The final wrapper allows 130 s to include
up to 30 extra seconds of passive observation. The child limits did not
change. The synthetic suite ran on all three hosts. The added idle-window
cases ran on Windows and macOS. WSL's successful trace was replayed locally.

**Latest decision — hold.** In `l885a-windows-d7972b7e-fc21-48bc-aa0a-666ad890e85f.jsonl`
four successive idle medians dropped from 22417 to 22341 MiB available.
Admission failed. Independent readings showed recovery. With the same
thresholds and a quiet workstation, the final Windows verification
(`l885a-windows-9223712a-c238-426e-b4bc-9b8bf3961793.jsonl`) admitted
the child at 60012 ms. It drained after 335 ms. At 9086 ms host commit
headroom had dropped from 21768 to 21427 MiB and its trend tripped the
guard. Pool growth was 4 MiB. Cleanup verified zero active processes.
The later 21736 MiB commit reading was outside the terminated session.
It cannot turn this stop into a pass. The trigger is host-wide and
does not establish a child leak. Review the pressure source before a
new session. Keep L8.8.5A.6 acceptance, live workloads and 10.10 on hold.

## Offline guard evidence

The following historical checks preceded L8.8.5A. Each invocation admits only a fixed Python process that
waits on a pipe. It cannot accept a program, a TCP stage or an arbitrary
command. The supervisor samples host counters before launching, while the
child is present, after drain and through recovery. It writes flushed JSON
lines and records a terminal hold on failure. The idle schema omits Vo4
allocation, lease and traffic fields because no Vo4 runtime exists in this
check. It rejects any child socket. Retain the full schema for future stages.

| Host | Evidence and decision |
| --- | --- |
| Windows | The job guard negative controls covered exit codes, memory refusal, time, handles, telemetry loss and a surviving descendant. Both new controls verified zero active processes after termination. See `tiny/l88-guard-d83df4eb-9613-4811-88ef-24541987c9b7.log`. |
| Windows recovery | A text handshake mismatch in `tiny/l885-windows-e969b6ad-99c9-48eb-9ff7-972eb80e76be.jsonl` was corrected with a binary handshake. In `tiny/l885-windows-fbef564a-44df-4b30-a310-d3ffff9e24fa.jsonl` the idle job peaked at 6 MiB, 73 sampled handles and four threads. It owned zero TCP sockets. At 495 ms the job was empty. At 5574 ms available memory was 19822 MiB against 20484 MiB at baseline. The 662 MiB loss exceeded 128 MiB. TCP live entries returned to 179, TIME_WAIT went from 85 to 90 and kernel pools went from 1302 to 1309 MiB. Cleanup confirmed zero processes. **Hold.** |
| Linux WSL | Deferred after the Windows stop. The proposed service limits are 128 MiB, no swap, eight tasks, 50% of one CPU, 256 descriptors, two CPU seconds and 20 s maximum service duration. Confirm the actual cgroup and Windows pressure exchange before accepting any result. |
| macOS | Logs on the Mac are under `~/vo4-baselines/l88-offline/tests/harness/`. In `guard-Cw3YKr` wired memory rose from 2185 to 2263 MiB after the child exited, tripping the 64 MiB limit. A separate read later confirmed 2184 MiB and recovered headroom. In `guard-RabM6u` omitting the handle count stopped the process group and left zero members. In `guard-AUCudl` the child peaked at 13 MiB RSS, three descriptors, one thread and zero sockets. At 5347 ms the final reading showed 19387 MiB available, 2185 MiB wired, 18 live TCP entries, zero TIME_WAIT and zero remaining processes. Synthetic alarms also passed. |

The Windows job uses a one-process limit and 128 MiB commit cap. On macOS
the POSIX process group and independent child alarm bound the idle fixture.
RSS is sampled. Wired memory is a pressure indicator that also includes
non-network uses. Linux reads slab and procfs. Windows reads kernel pools
and aggregate IPv4 and IPv6 owner tables. Logs contain no endpoint addresses.
TCP states include other applications. Port use counts distinct local ports
in the configured ephemeral range.

The Windows recovery stop occurred with no test process left. A later
snapshot showed eight cpptools-srv2 processes with about 6.6 GiB of summed
working sets. Shared pages can be counted more than once. This observation
does not identify the cause of the pressure or the earlier reboot. Leave
unrelated processes untouched. The original stop required at least 20356 MiB
available, at most 1318 MiB in kernel pools, adequate commit headroom and
recovered TCP counts relative to the recorded baseline. L8.8.5A replaces
these historical absolute values for new sessions. Review manually.
Do not retry automatically or relax limits. Keep each host separate.

### Editor indexing precautions

The [workspace settings](../../../.vscode/settings.json) lower C/C++ parsing
priority and exclude generated output from extension indexing and file
watching. The existing CMake source path remains intact. The exclusions
matched no tracked files in the repository inventory. The per-process
IntelliSense setting is 2048 MB. On this workstation the installed C/C++
extension 1.35.6 declares the concurrency, cache and aggregate memory
settings at machine scope. The local user settings request two processing
threads, two cached processes and a 2048 MB memory threshold. These are
extension controls. OS containment remains necessary. Other workstations do not inherit
the user settings from the repository.

VS Code remained closed during configuration. A subsequent read found zero
editor or C++ service processes, 22800 MiB available, 22057 MiB commit
headroom, 90 live TCP entries and 51 TIME_WAIT entries. Kernel pools were
1492 MiB, still above 1318 MiB. Windows and WSL were held at that point.
No measurement establishes that the extension indexed generated files
during the incident or caused the freeze.

### Windows pool investigation

With VS Code closed, GetPerformanceInfo reported 762.52 MiB paged and
731.50 MiB nonpaged, equalling the 1494.02 MiB kernel total. The guard
sums these two page counts before converting to MiB. The Windows memory
performance counters independently reported about 762 and 733 MiB.
The [Windows counter definitions](https://learn.microsoft.com/en-us/windows/win32/api/psapi/ns-psapi-performance_information)
separate these pools from the system cache and available physical memory.

Aggregate pool-tag snapshots in `tiny/l885-pools-1798051173.json` and
`tiny/l885-pools-1798051205.json` were 32 seconds apart. Using the
[pool-tag catalogue](https://github.com/winsiderss/systeminformer/blob/master/SystemInformer/resources/pooltag.txt),
the largest identifiable file-related entries in the first snapshot were
Filter Manager name-cache nodes (FMfn, 158.19 MiB), section contexts
(FMsc, 71.87 MiB), stream-list controls (FMsl, 35.00 MiB) and NTFS
file control blocks (Ntff and NtfF, about 109.58 MiB combined).
Each changed by less than 20 KiB over that interval. Tagged bytes do
not reconcile to the entire pool total. The original 1302 MiB baseline
contains no tag breakdown, so these observations cannot attribute the
increase to a specific component, process or test.

The final snapshot in `tiny/l885-pools-1798051226.json` extended the
observation to 53 seconds. FMfn was up 39.3 KiB from the first reading.
Available physical memory was 22641 MiB and commit headroom was 21954 MiB.
Both later readings showed 1495 MiB in pools against the project recovery
ceiling of 1318 MiB. This ceiling is a relative test safeguard, not a
Windows health threshold. Preserve the
original baseline. Follow [Microsoft's guidance on comparing pool tags over time](https://learn.microsoft.com/en-us/windows-hardware/drivers/debugger/using-poolmon-to-find-a-kernel-mode-memory-leak)
before drawing conclusions about a leak.

## Evidence and rollback

The [offline C probe](../../../tests/fixtures/tcp_lifecycle_probe.c) compiles
selected production functions against fake Winsock, clock and scheduler
dependencies. All hosts exercise the same simulated Windows events. No OS
socket, reactor thread or real delay is needed.

| Sequential check | Result |
| --- | --- |
| Windows x64 | Passed under windows_test_guard.py with the bundled LLVM root. Last run used 114.7 MiB peak job commit, 353 sampled handles and zero remaining processes. |
| Linux WSL x64 | Passed under the [L8.7 service limits](v1-library-baseline.md#windows-test-safeguards). Peak 201.6 MiB, zero swap. |
| macOS ARM64 | Passed with CPU limit 15 s, descriptor limit 256 and harness subprocess timeouts. |
| Windows offline checks | Synthetic budget checks passed for all three host schemas. Retained revision 49 emitted the five source variants. Clang syntax-checked a TCP translation unit with current package sources, substituted runtime strings and the reuse ledger. Embedded metadata matched the generator. |

From the repository root use Python with bytecode writes disabled. On Windows
prefix the lifecycle command with the job guard and a second Python interpreter.
Use the capped service on WSL and the limits above on macOS.

```text
python -B tests/fixtures/windows_test_guard.py python -B tests/harness/check_tcp_lifecycle.py --llvm-root tiny/phase9/9.5/windows
python3 -B tests/harness/check_tcp_lifecycle.py
python -B tests/harness/check_tcp_safety.py
```

The separate [withdrawal probe](../../../tests/fixtures/readiness_withdraw_probe.c)
passed on Windows using the L8.7 emitter with current package sources and the
three updated runtime strings substituted before compilation. To reproduce
with a rebuilt candidate, emit tcp_async as program.c in a scratch include
directory and compile the probe with VO4_RUNTIME_VALIDATE and VO4_SHUTDOWN_TRACE.
Link Winsock on Windows. Only the probe entry runs. It uses a fake descriptor,
starts shutdown during disarm and injects a late notification. The real runtime
retains the 17-byte charge until abandonment. The expected release diagnostic
reports code 73 once. One cancellation and one disposal leave zero requests,
charges, watches, leases and tracked process, main and operation heap bytes.
Repeat this allocator check on POSIX before release.

These checks provide no live leak or OS rollback proof. Keep the candidate
unreleased. Retain the matched L8.7 revision 49 compiler and stdlib together
under tiny/phase10/l87/windows, tiny/phase10/l87/linux and the Mac's
~/vo4-baselines/l87/install. Restore that pair and regenerate application C
if withdrawal, worker startup or shutdown regresses. Do not mix snapshots.
Before acceptance collect the [three-host evidence](../../history/legacy-roadmap.md#l887-three-host-verification)
including parity, full accounting, bounded fault coverage, sanitizer and leak
results. Do not infer a freeze diagnosis from a passing probe.

## L8.8.5B Memory attribution and recovery

After the 23 December Windows reboot, combined pools fell from 1495 MiB
to 870 MiB and settled near 827 MiB. Compare the retained tiny/ snapshots
`l885-pools-1798051226.json` and `l885b-pools-1798052750.json`.
FMfn fell from 158.23 to 33.64 MiB, FMsc from 71.87 to 2.94 and Ntff
from 86.30 to 29.63. The cache reductions do not establish the cause of
the freeze or identify who consumed the earlier 341 MiB of commit.

On Windows, run `python -B tests/harness/check_tcp_guard.py --passive`
for a childless profile. Keep the same sampling, admission and recovery
limits. The Windows supervisor also records commit limit and total during
WSL checks. [Process observations](../../../tests/harness/tcp_attribution.py)
separate the supervisor and child from accessible external private bytes
by PID and creation time. Missing processes, kernel charges and sampling
skew limit attribution. A classification never clears a stop.

The first passive attempts stopped at 372 and 370 ms sampling gaps.
The retained `tiny/l885b-passive-b8cf3142-4f49-458f-b617-13fee04efc4b.jsonl`
recorded 425 samples with a maximum gap of 145 ms. Median available
memory was 26166 MiB, commit limit 34717, committed 7177 and headroom
27539. Four successive five-second headroom medians fell from 27563
to 27555, 27505 and 27492 MiB with no child. Replay of the alarm window
selected observations at 31.774 and 45.385 seconds. Committed memory
grew 72 MiB at a fixed limit. Matched external processes grew a net
54.8 MiB including 42.3 MiB in Explorer. The supervisor was flat and
111 and 108 processes were inaccessible at the endpoints. This explains
part of this separate observation only. Recovery was checked independently
before the Windows child ran.

### Sequential offline verification

`python -B tests/harness/check_tcp_safety.py` passed on all three hosts.
The fixed idle guard recorded zero child sockets and zero remaining
processes. No live TCP workload or stress suite ran.

| Host and retained log | Result |
| --- | --- |
| Windows `tiny/l885b-windows-08e02f65-2785-49b8-8cd7-862ee934b4b3.jsonl` | Passed. Peak 6 MiB, 73 handles, four threads. Final pool 827 MiB and commit headroom 27600 MiB. |
| Supervised WSL `tiny/l885b-wsl-164b10b7-1295-43bc-973b-66768c253079.jsonl` | Passed. Peak 9 MiB, three handles, one thread. Final slab 87 MiB, Windows pool 885 MiB and commit headroom 25452 MiB. |
| Mac `guard5b-zJiTme` | Held. Child drained at 279 ms. Wired memory rose from a 2185 MiB median to 2260 MiB at 3817 ms, exceeding the 64 MiB limit. |
| Mac `guard5b-Rvji8z` | Held before launch at 90023 ms. No five-second quiet interval. |

Both Mac logs remain in `~/vo4-baselines/l88-offline/tests/harness/`.
Two independent readings showed 2183 MiB wired and 18 live connections
before the second session. Its fixed median was 2183 MiB wired, 19421 MiB
available and 18 live connections. All 183 subsequent readings had 19
live connections. Nine also exceeded the wired recovery bound. Wired
memory peaked at 2276 MiB without a child. Inspect the extra connection
and background wired variation before any further probe. Preserve both
stops and the original limits. Both steps remained open at that checkpoint.

## L8.8.6.2 One-byte stage preparation

The user subsequently closed L8.8.5 including A.6 and B.7 with the two
Mac stops recorded as exceptions. The last passive Mac snapshot showed
15 listeners and four established entries including SSH. This cannot
identify the earlier extra entry or explain the wired spikes. Require
fresh recovery evidence and authorization before any live stage.

The offline source check verifies the default byte plan, loopback address,
ordered calls and explicit closes. When admitted, compare the listener,
client and accepted peer generations against the release ledger and OS
close results. Require one byte received with value 71, successful exit,
zero outstanding resources and independent host recovery after cooldown.
An early exit or missing ledger blocks advancement even if the host is quiet.

## Windows compilation and runtime measurement

The interrupted Windows 10.10 examples run is retained in
`tiny/phase10/rerun-1798053837975/`. The temporary wrapper combined an
idle second with three active seconds. Median commit headroom fell from
27545 to 27520, 27498 and 27475 MiB. The final sample was 27502 MiB.
The commit limit stayed at 34717 MiB. Output timestamps fit two build
bursts. The old trace cannot attribute bytes to particular processes.

Use [run_suite](../../../tests/fixtures/windows_test_guard.py) with
`VO4_WINDOWS_GUARD_LOG` set to a new file per measured invocation.
The standalone guard accepts the command as arguments. The Windows
standard package fixture already invokes run_suite internally. Without
the setting the original job guard runs alone. Do not double-wrap or
reuse the historical scratch wrapper. Keep the separate TCP runtime
guard and its stricter workload limits in place.

The [monitor](../../../tests/harness/windows_build_monitor.py) calibrates
for 60 seconds and requires five quiet seconds. Idle samples never enter
active trend windows. Only observed vo4c.exe, clang.exe, ld.lld.exe and
lld-link.exe alongside Python launchers qualify as builds. Unknown,
mixed and incomplete observations use runtime treatment. Track complete
one-second medians separately for each phase. Compare build medians by
observed tool set and check the first complete launcher-only or empty
observation immediately after a build when available. Preserve the
four strictly worsening readings and 64 MiB headroom threshold. Pool
trends remain continuous across active phases with the 8 MiB threshold.

Keep 8192 MiB minimum headroom, 250 ms maximum sampling gap, 64 MiB
pool growth ceiling, 16 MiB pool recovery allowance and 128 MiB
headroom recovery allowance. Require five quiet seconds within 30
seconds after job cleanup. All job limits remain unchanged, including
512 MiB default job commit and 12 processes. A stop ends the run.

Records include job peak commit and each sampled member's basename,
PID plus creation time, private bytes and current and peak working set.
Private peaks are sample maxima. Processes can start and exit between
samples. Count mismatches are flagged. The log cannot explain all
system commit changes or prove successful runtime resource cleanup.

Verification used `tests/harness/check_windows_build_monitor.py` with
ten synthetic tests, then with the saved `examples.jsonl` as its only
argument. The replay treated active samples as unknown runtime and
excluded idle readings. It did not reconstruct missing recovery.
`tests/fixtures/windows_test_guard_tests.py` passed with separate launcher
and child accounting. The measured half-second sleep recorded 7528448
and 5996544 private bytes, 13524992 bytes peak job commit, zero active
members at cleanup and successful recovery in
`tiny/windows-guard-1798054214354.jsonl`. No 10.10 case was rerun.

## Windows background memory and TCP ownership

The measured 10.10 invocation in `tiny/phase10/measured-1798054335500/`
stopped without a quiet admission window. It has aggregate readings only.
The following observations belong to a separate guard check.

The [build monitor](../../../tests/harness/windows_build_monitor.py) and
[Windows idle guard](../../../tests/harness/check_tcp_guard.py) now emit
`attribution` rows during calibration and recovery. The WSL supervisor
records the Windows host separately from guest procfs. For native Windows
samples the owner counts and guard totals use the same IPv4 and IPv6
tables. Refresh on a phase or owner/state-count change, otherwise once
per second during calibration and every 250 ms in recovery. Sampling
deadlines, fixed medians, trend alarms and all safety caps still apply.

Join `external` private bytes, `images` basenames and `tcp_by_owner`
state counts on PID@creation FILETIME. Supervisor private bytes are
separate. Count listeners and other non-TIME_WAIT entries as live.
No addresses, ports, full paths or arguments are included in attribution.
Unreadable processes contribute to `unavailable`. Unresolved TCP owners
including PID zero and identities created after the table read began
use PID@unknown. Missing image names are counted in `unnamed`. Snapshots
are sequential and can miss short-lived activity. Attribution does not
change admission, subtract bytes or excuse an alarm.

Twelve offline build-monitor tests and the synthetic TCP safety checks
passed. The Windows sleep-only guard check saved
`tiny/windows-background-1798054667891.jsonl`. All 74 ownership snapshots
reconciled to the corresponding live and TIME_WAIT totals. The 588 idle
readings had a maximum gap of 112 ms and reported attribution collection
times up to 9 ms. The guard stopped before launching a child. Four
five-second commit headroom medians fell from 27455 to 27451, 27374 and
27367 MiB. Comparing snapshots near the first and last medians at 36703
and 50201 ms, total committed memory rose 92 MiB at a constant limit.
ChatGPT.exe processes grew about 72 MiB in aggregate private bytes and
released about 62 MiB by 59195 ms. Supervisor private bytes were flat.
Both endpoints had 109 inaccessible processes. These observations do
not establish the source of all system commit changes. Recovery logging
passed synthetic checks only. No retry or 10.10 execution followed.
