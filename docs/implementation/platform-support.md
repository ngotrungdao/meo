# Platform support

Linux source and package builds use Clang/LLD, including native-library
validation and linking. Linux source and package builds can select
`--target linux-x86_64` or `--target linux-arm64`; the default is the
compiler's build architecture. A matching Clang toolchain and target sysroot
are the user's responsibility. See the
[ARM64 test command](../../README.md#experimental-linux-source-builds).

The primary Vo4 build and executable pipeline target Windows. Experimental
Linux and macOS drivers do not establish full platform support.

## Current platform matrix

**Current scope summary.** For current build and test commands use the
[installation guide](../installation.md). Revision-specific details below are
historical evidence and do not override the current guide.

| Target | Current status | Evidence / limits |
| --- | --- | --- |
| Windows x64 | Primary verified host; source, package, native library and native provider paths | Compiler/package/native regression workflows and Windows distribution |
| WSL/Linux x64 | Experimental, supported source/package and native-library paths | WSL CLI/package/native tests and Linux CI jobs |
| Linux arm64 | Experimental target, including native-runner CI evidence | `run_linux_arm64_tests.py`, cross/QEMU and native ARM64 CI jobs |
| macOS arm64 | Experimental source/package and native-header/library paths | Apple Clang workflow and platform records below |
| Android x86_64 / arm64 | Feasibility targets through Android NDK Clang/sysroot, not a general product-support claim | Android feasibility workflow; emulator/ARM translation availability varies |
| iOS simulator / Apple clang smoke | Feasibility smoke path | macOS workflow artifacts and smoke tests |
| Pico 2 / RP2350 | Feasibility experiments only | No validated target support |

Cross-target builds require a separately configured matching C compiler and
sysroot; the target selector does not install a toolchain. Allocation-failure
and sanitizer evidence is regression evidence for the exercised paths, not a
formal memory-safety proof or a general platform claim.

### Coroutine platform feasibility

The standalone [probe](../../tests/fixtures/coroutine_platform_probe.c) is
experimental; it does not implement Vo4 concurrency or select a backend.
It checks an independent stack, same-thread `setjmp`/`longjmp` across a
suspension, floating-point rounding state, and a synchronized handoff to a
second thread. It never jumps across threads. A separate child checks that a
protected page faults. A second child recursively exhausts the actual
alternate stack and verifies the platform's overflow fault. Neither child
demonstrates recovery from a hardware stack overflow.

On Windows x64, bundled Clang 23.1.5 and Windows fibers passed the mechanical
checks at `-O0` and `-O2`. After migration, a fresh TLS lookup returned the
new thread's value in both builds, but at `-O2` a read in the resumed frame
returned the original thread's value. This demonstrates that switching fibers
successfully is not sufficient to make optimized C frames migration-safe.

On WSL Linux x86-64, Clang 21.1.8 and GCC 15.2 passed the corresponding
`ucontext` experiments at `-O0` and `-O2`. At `-O2`, a thread-identity
comparison in the resumed frame returned the original identity while a fresh
call observed the new thread. The fresh TLS lookup and direct TLS read both
returned the new value in these runs; that observation is not a portability
guarantee. Cross-thread `ucontext` handoff is an experiment, not an endorsed
portable contract. POSIX removed these interfaces because of portability
issues; see the [Linux manual](https://man7.org/linux/man-pages/man3/makecontext.3.html).

On Apple Silicon macOS with Apple Clang 21.0.0, the `ucontext` candidate
compiled with Apple's "no longer supported" deprecation warnings. At `-O0`,
the first return to the original stack left the child context's downward
rounding mode active instead of restoring the original upward mode. The probe
failed at that check. The replacement probe uses experimental arm64 assembly,
not `ucontext`, and is restricted to non-arm64e Apple Silicon. It saves the
stack pointer, frame and link registers, `x19`–`x28`, the ABI-preserved low
64 bits of `d8`–`d15`, and FPCR/FPSR. A sentinel frame terminates the new
stack's frame chain; reserved `x18` is not used.

On the same Mac, the new candidate passed at `-O0` and `-O2`, including
same-thread `setjmp`/`longjmp`, preserved integer and floating registers,
rounding mode and floating-point exception flags. Separately disabling FPCR
or FPSR restoration, or corrupting one saved integer or floating register,
made the corresponding checks fail. A synchronized cross-thread handoff
also ran, but this does not establish migration safety. The guarded-page
negative control received `SIGBUS`; it is not an overflow-recovery test.

The same-thread macOS candidate also passed ASan/UBSan with fiber-switch
hooks and separate heap-use-after-free and switched-stack overflow controls.
Apple LSan was disabled, and migration was not sanitized. The assembly is a
feasibility probe only: arm64e pointer authentication, other Apple
architectures, asynchronous signal/unwind behavior, thread-stack metadata,
native calls, ThreadSanitizer, and production stack-overflow handling remain
unverified. Do not adopt it as a production backend based on these checks.

With `--compiler` or `--program`, the probe also runs the generated
[Vo4 exception fixture](../../tests/fixtures/coroutine_runtime_exception.vo4)
on the alternate stack. It suspends through a test native call while a strong
object, weak reference, and nested exception frames are live, resumes on the
same thread, throws, runs `finally`, verifies weak expiration, and checks
runtime ownership and weak-control counters return to zero.

The fixture then recursively owns objects and manually calls a test-only stack
check before recursing. On the tested Windows x64, WSL Linux x64 and Apple
Silicon hosts, the check triggered after more than 32 calls with between
768 and 896 KiB remaining in the 1 MiB test stack. A test exception unwound
the owners and ran `finally`; disabling the check in a separate process
produced the expected stack fault. Both Linux and macOS also passed this
same-thread fixture with ASan/UBSan; Linux enabled LSan, while macOS did not.
The fixture's C was emitted by the Windows compiler and compiled on each
host. This is a manually inserted test check and a catchable test exception,
not compiler-inserted capacity checks, an approved overflow contract, an
emergency-stack implementation, or recovery after a guard-page fault.

The separate [interleaving probe](../../tests/fixtures/coroutine_interleaved_probe.c)
runs two generated Vo4 call stacks on one OS thread. Its test-only scheduler
swaps owner, exception-frame, pending-exception and catch-context pointers
while the tasks share the same runtime heap. It verifies both suspended catch
contexts, then separately verifies that one task can finish while the other
still has a live owned object and weak reference. A pointer-tracking allocator
checks the generated fixture's allocations return to zero; state-swap and
missed-release controls fail as expected. Windows x64, WSL Linux x64 and
Apple Silicon macOS passed at `-O0` and `-O2`; Linux and macOS also passed
the ASan/UBSan lane. LSan was disabled on macOS, and Linux ASan warned that
`ucontext` support is incomplete.

The generated [interleaved fixture](../../tests/fixtures/coroutine_interleaved.vo4)
also suspends inside nested `try` scopes, resumes on the same OS thread, then
throws through a helper. It checks the inner `finally`, the matching catch
value, a second suspension while in that catch, the outer `finally`, weak
expiration after owner cleanup, and a subsequent independent throw. The
pointer-tracking allocator rejects unknown or duplicate frees and verifies no
tracked allocations remain. Windows x64, WSL Linux x86-64 and Apple Silicon
macOS passed the success and cleanup-order cases at `-O0` and `-O2` with
runtime validation, and at `-O2` without it. Negative controls detected lost
owner, exception-frame and catch-context state, skipped release and invalid
suspended-root state. WSL and macOS also passed ASan/UBSan; Linux enabled
LSan but ASan warned that `makecontext`/`swapcontext` support is incomplete,
and macOS disabled leak detection. The Windows and Linux runs used freshly
built compilers; macOS compiled C emitted by the Linux compiler, not a
macOS-built Vo4 compiler. Fatal allocation failure and cross-thread migration
were not tested by this fixture. The scheduler and stack-state swapping remain
test-only, not production concurrency.

The debug validator can now include a per-runtime registry of suspended owner
stacks. The test-only scheduler registers each suspended stack and removes it
before resumption; its validated runs passed on Windows, WSL Linux and macOS
at `-O0` and `-O2`, and with ASan/UBSan on Linux and macOS (LSan disabled on
macOS). Separate negative controls detect a missing suspended stack, duplicate
owner entries and strong owners across stacks or statics, a cyclic registry,
and an incorrect weak count. The newly verified fixture's C was emitted by a
Linux compiler and compiled on all three hosts in those earlier validator
runs.

This debug registry is not a production scheduler: future task lifecycle
management must register only suspended stacks, keep their entries and stack
memory valid, and unregister before resuming or destroying them. The probe does
not test cancellation, non-null pending exceptions at suspension, cross-thread
migration, concurrent registry access or all allocation sources.

The Linux Clang same-thread switch also ran with ASan/UBSan and sanitizer
fiber hooks, with separate heap and switched-stack fault controls. ASan warned
that `makecontext`/`swapcontext` support is incomplete. Migration was not
sanitized. These tests do not establish safe cross-thread `longjmp`, complete
ABI/register preservation, native-call migration, stack-overflow recovery,
or safe migration of arbitrary optimized C. In particular, a fresh TLS lookup
alone is not a general solution. Windows sanitizer results have not been
established; an unsupported candidate build or runtime failure is reported
rather than counted as a pass.

The [current exception runtime](../../runtime/memory/object_runtime.h)
uses `setjmp`/`longjmp`. C and POSIX make a `longjmp` to a context saved on
another thread undefined; see the [Linux manual](https://man7.org/linux/man-pages/man3/longjmp.3.html#CAVEATS).
The probes deliberately do not perform that jump. A mechanically successful
handoff therefore cannot establish safe migration of a suspended Vo4
exception frame; the runtime needs a separately justified design for that
case.

#### Migration and exception design investigation

The issue is not limited to a source-level `try`: the
[function lowering](../../compiler/src/lowering/emit_c_functions.c) emits a
`setjmp` exception frame for each generated function. `try`, `catch` and
some `finally` paths add further frames, and the C export wrapper has its
own exception and fatal boundaries. Consequently, simply avoiding migration
inside an explicit `try` would not solve the general problem. POSIX specifies
that a `longjmp` using an environment initialized in another thread is
undefined; it also requires the function containing `setjmp` to remain
active ([POSIX longjmp](https://pubs.opengroup.org/onlinepubs/9799919799/functions/longjmp.html)).

Candidate approaches, none selected or established:

- **Explicit generated exception propagation.** Internal Vo4 calls could
  return an exception status and propagate it through generated cleanup and
  handler paths, instead of jumping to older C frames. This can preserve
  ordinary stackful calls and need not introduce async function coloring.
  It would require changes across direct and indirect calls, runtime helpers,
  owned and managed returns, nested catches, rethrows, `finally`, statics,
  and C export/fatal boundaries. Existing C-facing signatures would need
  suitable adapters. Exactly-once cleanup and secondary exceptions remain
  essential; this does not by itself make migrated C stacks or TLS safe.
- **A platform-specific exception transfer primitive.** Replacing `jmp_buf`
  with a custom, compiler-supported mechanism could retain nonlocal
  propagation, but must establish valid optimizer semantics as well as ABI,
  saved-register, unwind, sanitizer, security and platform behavior. A
  register-switch assembly routine alone is not evidence that these
  requirements are satisfied.
- **Return to the frame's original worker before jumping.** This avoids
  deliberately jumping from a different thread, but would need worker
  lifetime and synchronized handoff guarantees for every active frame, and
  still needs a supported contract for suspended C stacks and thread state.
  Its effect on scheduling and resource use is not yet evaluated; it is not
  a demonstrated portable solution.

Windows documents synchronized switching to a fiber created on another
thread, but also says fiber operations run in the scheduling thread's
context and access that thread's TLS
([Microsoft fibers](https://learn.microsoft.com/en-us/windows/win32/procthread/fibers)).
[Boost.Context](https://www.boost.org/doc/libs/1_85_0/libs/context/doc/html/context/overview.html)
describes migrating a continuation, but that is not a guarantee for Vo4's
`setjmp` frames, native calls, or the optimizer-sensitive observations above.
Its documented exception restrictions also need independent assessment; it
is not an adopted backend.

A [test-only propagation prototype](../../tests/fixtures/coroutine_propagation_probe.c)
manually models status returns through nested C calls using the emitted Vo4
ownership, weak-reference and exception-record runtime. It does not execute
`setjmp` or `longjmp` on its prototype paths. Rethrow, a secondary exception
in `finally`, weak expiration and managed return output were compared with
four existing generated Vo4 fixtures on Windows and Linux, including their
allocation-failure sweeps. The existing managed-return fixture uses a static
literal and exercised zero allocation failures.

The prototype also checks cleanup of allocated managed and owned returns on
success and on an exception from the modeled `finally`. Its pointer ledger
checks each run for leaks and rejects unknown frees; a deliberately skipped
cleanup verifies the ledger. All seven prototype cases passed at `-O0` and
`-O2` on Windows, WSL Linux and Apple Silicon macOS. Each case also passed
one-at-a-time allocation-failure sweeps: respectively 2, 4, 4, 1, 3, 2 and
4 failures. Linux and macOS passed the same success and failure cases with
ASan/UBSan; Linux enabled LSan, macOS did not. The Mac run used C emitted
by the Windows compiler; the current Linux compiler was rebuilt and used for
the Linux reference and prototype runs.

The [alternate-stack variant](../../tests/fixtures/coroutine_propagation_stacks.h)
uses the same hand-written propagation helpers with the interleaving probe's
test scheduler. Two tasks suspend inside nested calls and again with separate
exception records live in their modeled catches. Both then rethrow, run
modeled `finally` cleanup, expire weak references and release their tracked
allocations. A second schedule finishes one task while the other remains
suspended. Windows, WSL Linux and Apple Silicon macOS passed both schedules at
`-O0` and `-O2`; Linux and macOS also passed ASan/UBSan, with LSan disabled on
macOS and the usual Linux `ucontext` warning. The C runtime for these tests
was emitted by the current Linux compiler and compiled on all three hosts.

An allocation-failure control exposes an unresolved cleanup gap: if the
second task's object allocation fails while the first task is suspended, the
current fatal-exit path cleans only the active owner stack. The first task's
object and weak block remain in the allocation ledger when the process exits.
This intentionally failing control was observed on all three hosts; process
termination reclaims OS memory, but it does not demonstrate deterministic
cleanup or `finally` execution for suspended tasks. Production task lifecycle
and fatal cleanup must address this before concurrency is enabled.

An opt-in test-only variant explores coordinated cleanup instead. Its
hand-written propagation paths use checked object, weak-control and exception
allocations that return a fatal status rather than calling the existing fatal
exit path. After a failure, the test scheduler resumes the suspended task to
unwind its modeled scopes. It checks per-task owner destruction and weak
expiration, pending exception release, and exactly-once inner and outer
modeled `finally` actions. It also checks that a suspended catch does not
resume normal handling. Injected failures cover object and weak allocation
while the other task is suspended, and exception-record and payload
allocation with either task suspended, including a suspended catch.

These six failure points passed at `-O0` and `-O2` on Windows, WSL Linux and
Apple Silicon macOS; Linux and macOS also passed ASan/UBSan, with LSan
disabled on macOS and the Linux `ucontext` warning. The test rejects further
allocation attempts made through its instrumented allocator after fatal
cleanup starts. Negative controls deliberately skip a modeled finalizer,
attempt a cleanup allocation, or lose a pending exception; all are detected.
This checks only the test's tracked allocation paths, not all libc,
operating-system or sanitizer activity.

Another opt-in variant models two independent cleanup actions per task: one
allocates and releases an object, and the other constructs and drops a
secondary exception. The model preserves the primary exception record, payload
and code, releases partially constructed secondary records, and proceeds to
the other action if one fails. Recovered allocation and persistent failure
were tested after fatal failures at three scheduling points; each of the six
cleanup allocations was also failed individually while a catch was suspended.
These cases passed at `-O0` and `-O2` on Windows, WSL Linux and Apple Silicon
macOS, and with ASan/UBSan on Linux and macOS (with the same sanitizer caveats
above). A deliberately leaked finalizer object was detected by the ledger.

These are hand-written modeled actions, not arbitrary Vo4 `finally` code or
an approved rule for handling a secondary exception or continued failure.
Persistent out-of-memory conditions cannot guarantee successful allocation;
native calls and other failure modes are not covered. The variant does not
change `vo_cleanup_and_exit`, generated allocation paths or the language's
out-of-memory behavior. The original fatal-exit leak diagnostic still
reproduces: this experiment does **not** close the production cleanup gap.

#### Generated-code integration assessment

The current compiler was used to emit the existing nested-finally, rethrow,
secondary-exception and managed-return fixtures. Inspection of their generated
C and the corresponding emitters shows that the model is not a drop-in
replacement:

- Every generated function installs a `setjmp` frame. Each `try` and `catch`
  adds a frame and an owner boundary; a throw cleans to the selected boundary
  before jumping. A rethrow transfers the caught record out of its tracked
  owner before forwarding it. An explicit-status design would need to retain
  that ownership and boundary ordering across calls, nested handlers and
  rethrows, rather than only adding a status to the scheduler.
- While forwarding a primary exception, generated `finally` code tracks that
  record, runs the body under another exception frame, reports and drops a
  secondary exception, then restores the primary. On a return, managed or
  native-resource results also need their existing cleanup if `finally`
  throws. Normal completion, `break` and `continue` have their own unwind
  paths. These ordinary-exception behaviors are distinct from any proposed
  policy for an additional failure during fatal cleanup.
- Generated exception constructors allocate both a record and a payload,
  release either partial allocation and any managed exception value on
  failure, then invoke fatal cleanup. Other runtime helpers and emitted checks
  also invoke fatal cleanup directly. Today that path releases active owners
  and statics and exits, or jumps to the library fatal boundary; it does not
  traverse generated `finally` bodies or resume suspended tasks. Changing
  only object allocation or exception construction would therefore leave
  other fatal paths outside the modeled protocol.
- Status propagation would also have to cover calls made by generated
  expressions, constructors, virtual and callable dispatch, built-ins and
  static initializers. Return values, ownership transfers and C export
  adapters would require compatible success, exception and fatal paths.
  Native calls and release functions introduce additional boundaries; a
  scheduler cannot assume a task blocked in native code will promptly resume
  to unwind.

On WSL Linux the emitted nested-finally fixture produced `inner finally`,
`15`, `outer finally` at `-O0` and `-O2`. The existing comparison harness
also passed its generated rethrow, secondary-exception, cleanup and
managed-return references and allocation-failure sweeps, plus the hand-written
model and its ASan/UBSan sweeps. These checks do not compare a generated
coordinated-fatal implementation: none exists. In particular, they do not
establish behavior for a fatal failure in arbitrary generated `finally` code,
a partially initialized static, native code or a library export.

The [generated-code adapter fixture](../../tests/fixtures/coroutine_generated_cleanup.vo4)
explicitly checks a test helper's status and returns through nested generated
`try`/`finally` paths. Its helper constructs and drops a separate modeled
exception record and payload; failures are injected individually at both
allocations before the primary exception and while it is saved during
`finally`. Another case rejects every allocation attempted by that helper.
This is not a global persistent-OOM simulation: other runtime allocations
remain enabled. The harness checks the generated primary record and payload
identity, exactly-once finalizer and catch events, and its tracked allocations.
It also exercises an actual secondary Vo4 exception and an allocated managed
return whose `finally` throws. Leak and skipped-finalizer negative controls
are detected.

The adapter passes at `-O0` and `-O2` on Windows, WSL Linux and Apple Silicon
macOS; Linux and macOS also pass ASan/UBSan, with LSan disabled on macOS.
When the modeled status fails inside `finally`, the generated catch is still
entered: the fixture explicitly guards its ordinary catch action and returns
the status afterward. This is an experimental choice, not a fatal-handling
policy. The helper's partial allocation failures do not alter the generated exception
constructor. A separate control fails its first allocation: the existing
fatal exit runs, both generated finalizers are skipped, and this single-task
probe's allocation ledger is empty at exit. That diagnostic was observed at
`-O0` and `-O2` on all three hosts; it does not demonstrate suspended-task
cleanup. The adapter fixture does not resume another task.

The [two-task generated fixture](../../tests/fixtures/coroutine_generated_tasks.vo4)
combines manually checked statuses with the test-only alternate-stack
scheduler. Each task holds an object, weak reference and allocated managed
return. One task suspends inside a generated catch while the other encounters
a modeled failure constructing a helper-owned exception record or payload.
The scheduler resumes the suspended task; the fixture explicitly checks the
shared test status and returns through generated `finally` paths. The test
checks the caught record and payload across suspension, each finalizer and
result exactly once, suspended-root registration and the allocation ledger.
The success path and both modeled failures passed at `-O0` and `-O2` on
Windows, WSL Linux and Apple Silicon macOS, and with ASan/UBSan on Linux and
macOS (with the sanitizer caveats above). Deliberate partial-record leaks and
skipped finalizers were detected.

A separate control fails the actual generated exception constructor while
the other task is suspended in its catch. The ledger records which test task
was executing when each allocation originated, and the control checks the
peer is still suspended when the actual generated exception-record allocation
fails and at exit. Windows, WSL Linux and Apple Silicon macOS each reported
six live allocations originating in that peer at both `-O0` and `-O2`. A
negative control hides the peer's allocation origins while leaving the global
count positive; the attribution check rejects it. Origin is not a general
proof of current ownership or reachability. The macOS run used C emitted by
the Windows compiler. The actual-fatal control was not sanitized.
The checked-helper failures are simulated locally and do not change actual
allocation-failure behavior; the scheduler and shared status are test-only.
This is not a production cleanup fix.

An additional [fixture-specific source transformation](../../tests/harness/coroutine_auto_fixture.py)
inserts explicit status checks into a small
[Vo4 test program](../../tests/fixtures/coroutine_auto_tasks.vo4) before it is
compiled normally. It recognizes only the exact marked calls and cleanup
return in that fixture; it is not a general compiler lowering. The test
propagates a modeled failure across nested calls and generated `finally`
blocks with a peer suspended in a catch. Its allocation ledger and event
checks cover owned objects, weak references, an allocated managed return,
and two `NativeResource` handles released once each. It injects record and
payload failures in the body, in cleanup after a catch, and in cleanup while
a primary exception is pending. It also exercises a
secondary Vo4 exception while a primary is pending and an explicitly caught
secondary exception during modeled fatal cleanup.

The success case and six injected-failure cases, with and without secondary
exceptions, passed at `-O0` and `-O2` on Windows, WSL Linux and Apple Silicon
macOS. Linux and macOS also passed ASan/UBSan, with the sanitizer caveats
above. Negative controls detect omitted status transformation, skipped
finalization, a partially constructed record leak, and missing native release
accounting or cleanup. Actual generated exception-allocation failure still
takes the existing fatal-exit path and leaves suspended allocations behind.
The cleanup-time exception case explicitly catches its secondary exception,
and its allocations are allowed to succeed; it does not define behavior for
arbitrary failing `finally` code or sustained global OOM.

The [blocked-release probe](../../tests/harness/run_coroutine_blocked_release_probe.py)
uses a worker thread and a test-only stack record around the current runtime's
list-clear path. It blocks the first of two `NativeResource` releases and
observes both detached objects, invalidated weak references, the disarmed
first handle, and the still-pending second release. After unblocking, it
checks one release attempt per dummy handle and zero live runtime objects or
weak controls. Missing-detached-object and early-retirement negative controls
are detected. Windows x64, WSL Linux x64 and Apple Silicon macOS passed at
`-O0` and `-O2`. WSL passed ASan/UBSan with leak detection; macOS passed
ASan/UBSan with leak detection disabled. Both passed ThreadSanitizer, and a
test-only relaxed-atomic negative control produced the expected data-race
report on both. The macOS run used C previously emitted by the Windows
compiler, not a macOS compiler build. It ran from an isolated snapshot and
the probe inputs were removed afterward.

A second case directly invokes the current application
`vo_cleanup_and_exit` with two owned native resources. While the first release
is blocked, it observes the disarmed resource and the still-owned second
resource; after unblocking, an exit handler verifies both release attempts,
static cleanup and zero live runtime objects or weak controls before the
expected fatal exit. It passed the same Windows, WSL and macOS optimization
and negative-control lanes, as well as WSL and macOS ASan/UBSan and
ThreadSanitizer. This calls the fatal helper directly; it does not inject a
generated fatal failure or exercise a library fatal boundary.

A third case runs a [generated Vo4 fixture](../../tests/fixtures/coroutine_blocked_release_generated.vo4)
whose out-of-bounds `NativeView` access triggers the actual runtime fatal path.
While its generated cleanup is blocked in native release, the observer checks
the first resource is disarmed and the second remains owned; after release,
the fatal-exit handler checks both release attempts and zero live runtime
objects or weak controls. Another generated path injects a single `calloc`
failure in the runtime's actual object allocation after both native resources
are acquired, and checks that the injection occurred before release blocked.
The harness inserts a fixture-only type-observation hook into temporary
emitted C; the allocator shim verifies `vo_allocate_object`, the
`BlockedProbeObject` type and allocation size before failing. A wrong-target
negative control is detected for both application and library cases.
Windows, WSL and macOS passed both paths at `-O0` and `-O2`, including both
missing-record controls; WSL and macOS also passed ASan/UBSan and
ThreadSanitizer.
This is a targeted allocation failure, not sustained global OOM, suspended
tasks or generated `finally` execution.

A fourth case compiles the emitted code with `VO4_LIBRARY_RUNTIME` into a
[test executable](../../tests/fixtures/coroutine_blocked_library_probe.c)
and invokes its generated C export. While native release is blocked, the
affected context returns `VO4_BUSY` and a separate context can run an
unrelated export. Once release returns, the fatal export reports `VO4_FATAL`
without changing its output; the affected context rejects reuse, the other
context remains usable, both release attempts complete, and both contexts
can be destroyed. Both the generated bounds failure and the injected object
allocation failure were exercised. Windows, WSL and macOS passed at `-O0`
and `-O2`, including both missing-record controls; WSL and macOS also passed
ASan/UBSan and ThreadSanitizer.
This tests the generated wrapper and runtime boundary in one executable,
not shared-library packaging, suspended tasks or general concurrent access.

A separate [retirement probe](../../tests/fixtures/coroutine_retirement_probe.c)
holds a manually arranged reader lease on a two-resource record across the
return from the first blocked release. A fixture-only hook immediately before
that resource's debug unregistration and free waits for the lease to end.
While the hook waits, the reader checks the record and both objects; after it
finishes, cleanup releases both resources and leaves no live runtime
allocations. An unguarded negative control confirms reclamation completes
while the lease is held without dereferencing reclaimed memory. Windows, WSL
and macOS passed at `-O0` and `-O2`; WSL and macOS also passed ASan/UBSan
and ThreadSanitizer.

Two later cases use a test-only publication lock and reader count to force
actual lock contention in both orders. If acquisition wins, retirement
withdraws the record and confirms it observed an active lease before the
reader inspects both objects; if retirement wins, the waiting reader finds no
record. A separate test-only safety guard prevents freeing before the reader
finishes and reports attempts to bypass an active lease. A broken-wait
negative control exercises that same acquisition path without dereferencing
freed memory; a separate late-registration control detects registration after
withdrawal. Windows, WSL and macOS passed these cases at `-O0` and `-O2`;
WSL and macOS also passed ASan/UBSan and ThreadSanitizer, including the
broken-wait control.

The two-reader case has two threads acquire leases before retirement. The
worker observes two readers, then one after the second reader finishes; the
last reader checks the protected objects before releasing its lease. A
negative control stops waiting at one reader and is caught by the independent
safety guard. Windows, WSL and macOS passed at `-O0` and `-O2`; WSL and
macOS also passed ASan/UBSan and ThreadSanitizer, including the negative
control. These controlled list-clear interleavings do not cover fatal cleanup,
arbitrary reader counts or a production publication and reclamation protocol.

The fixed two-object record is manually populated before clearing the list;
the fatal and library cases likewise populate it manually before failure.
None is production tracking or covers map clearing, nested reclamation or
arbitrary native handles. The earlier early-retirement control clears
publication before the native call; the separate retirement probe covers
held-reader and acquisition races. The observer does not resume a coroutine
or mutate the runtime while release is blocked. ThreadSanitizer covers only
this probe's synchronization. These checks do not establish safe task
resumption, cross-thread runtime access, general allocation-free cleanup or
native resource reclamation.

#### Step 1 feasibility assessment

- The same-thread exception and interleaving fixtures passed on Windows,
  WSL and macOS, with WSL and macOS ASan/UBSan caveats described above.
  Stack-switching and blocked-release probes, including their documented
  controls, provide bounded platform and lifetime evidence.
- Independent static reviews examined the platform and generated-exception
  probes, suspended-root and blocked-release controls, and the subsequent
  allocation-origin ledger change. The retirement wait and the observed
  reclamation records are fixture-created, not production mechanisms.
  Some diagnostic-based negative controls accept any nonzero exit after the
  expected marker; they do not distinguish a later abnormal termination.
  These reviews did not rerun historical platform tests or prove safety.
- An initial scheduler still needs a supported stack/lifetime model,
  coroutine-local runtime state and root registration, cancellation and
  failure-path cleanup. The actual-fatal probe leaves peer-origin allocations
  live; its cleanup gap belongs to step 2. Guard-page faults do not establish
  overflow recovery. Worker migration is a separate design decision and is
  not required to complete step 1.

The earlier propagation paths are hand-written C, not compiler lowering or a
full language implementation. The generated fixtures still use the existing
`setjmp`/`longjmp` machinery; their status checks are either written in Vo4
or inserted by the fixture-specific transformation, not by the compiler.
These experiments do not establish full
runtime-helper coverage, migration safety, cancellation, native callback
behavior, production out-of-memory semantics or stack-overflow recovery. No
production exception redesign or migration restriction is approved here.
A [candidate coordinated-fatal design](../design/functions-and-closures.md#candidate-coordinated-fatal-cleanup--unapproved)
records the remaining production decisions.

#### Step 2 coroutine-state groundwork

The [coroutine-state probe](../../tests/harness/run_coroutine_state_probe.py)
enables experimental runtime bookkeeping and runs two generated Vo4 stacks
through a test-only scheduler on one thread. It checks lifecycle transitions,
owner and exception-state isolation, suspended-root validation, ordinary
finalizers, weak expiration and one release attempt per native handle,
including an intentionally failing release status. Besides a synthetic
pending-pointer check, the fixture cancels inside a generated `finally`
while a thrown record is saved. The scheduler, not the helper, ensures
completion is off-stack.

Windows x64, WSL Linux x86-64 and Apple Silicon macOS passed at `-O0` and
`-O2` with validation and at `-O2` without it. WSL and macOS also passed the
ASan/UBSan runs including cancellation and protected fatal cases; Linux ASan warned about incomplete `ucontext`
support and macOS leak detection was disabled. The final macOS run used C
emitted by a fresh Windows compiler, not a macOS-built Vo4 compiler. State
swap, missed release and allocation-origin negative controls were detected.

All three hosts passed 13 additional scenarios per build: cancellation
before entry, in a nested try, in a catch and with a saved exception;
secondary throws; allocation failure at entry, while throwing and during
cleanup; a fatal overtaking cancellation; and persistent allocation denial.
Protected fatal runs required failure status after both stacks retired,
exact finalizer output, weak expiry, one release per opened handle and
zero live tracked blocks. Cancellation alone allowed the peer to finish.

L34 reran the probe with host-built compilers on all three platforms.
The unprotected stack control now records peer allocations before the
fault and verifies emergency exit 125 without an exit hook. Seven other
controls cover damaged ownership and exception state. Only protected
paths assert zero live blocks after cleanup.
The experiment rejects library-runtime builds and does not establish a
production scheduler, off-stack enforcement or safe migration.

#### Step 3 single-isolate task programs

Windows x64, WSL Linux x86-64 and non-arm64e Apple Silicon passed the
[task](../../tests/fixtures/tasks.vo4), [lifetime](../../tests/fixtures/task_lifetime.vo4),
[failure](../../tests/fixtures/task_failure.vo4) and
[cleanup budget](../../tests/fixtures/task_cleanup_budget.vo4) programs.
The allocation ledger checked 51, 37, 25 and 6 injected failures respectively
on each host. This includes a caught result-copy failure followed by a
successful retry. The budget fixture checks that checkpoint 10,000 still
runs and the next one stops user cleanup.

Linux and macOS also ran all four programs at `-O2` with validation and
ASan/UBSan. Linux ASan warns that `makecontext`/`swapcontext` support is
incomplete. macOS used Windows-emitted C with leak detection disabled;
Windows sanitizers were not run. The allocation sweep is separate from
the sanitizer runs and does not measure OS stack reservations. These are
same-thread results, not evidence for migration or overflow recovery.

After independent review, all three hosts also passed
[capture unwind](../../tests/fixtures/task_capture_unwind.vo4) including
11 injected failures (130 total across five sweeps), the
[two-stack budget](../../tests/fixtures/task_stack_budget.vo4) and
[recursive capacity](../../tests/fixtures/task_stack_capacity.vo4) tests.
The latter two require fatal exit, the expected diagnostic and finalizers,
and a clean allocation ledger. The budget case reuses a completed stack's
capacity while retaining its result. All seven programs passed optimized
ASan/UBSan on Linux and Apple Silicon with the same caveats above.

#### Step 4 pinned isolate workers

Windows x64, WSL Linux x86-64 and Apple Silicon passed seven isolate
fixtures with allocation accounting, including 12 injected failures in
[isolate_fault](../../tests/fixtures/isolate_fault.vo4). The
[overlap probe](../../tests/fixtures/isolate_overlap.vo4) requires two
workers to reach a barrier and checks thread-local markers after yielding.
The [nested case](../../tests/fixtures/isolates.vo4) uses only one worker.
Other cases cover owner cancellation, isolate and heap limits, and
[shutdown](../../tests/fixtures/isolate_shutdown.vo4) while a descendant
is blocked in native code.

Optimized Linux and Apple Silicon ASan/UBSan runs used the synchronized
allocation probe and Windows-emitted C, with the step 3 sanitizer caveats.
Linux also passed Clang ThreadSanitizer with explicit fiber-switch hooks
and a Linux-built compiler. The Linux two-worker cancellation case passed
500 repeated runs. These checks do not establish migration safety, freedom
from all races or support for arbitrary native calls.

#### Step 4.5 stack accounting

The [growth probe](../../tests/fixtures/task_stack_growth.vo4) measured
64, 128, 144 and 64 KiB on Windows x64, WSL Linux x86-64 and Apple Silicon:
root alone, child admitted, child after deeper recursion and suspension,
and root after child retirement. This measures accounting, not physical
pages. Tests also exercised a 512 KiB maximum with a 1 MiB reservation
cap, initial and growth denial, and [process budget reuse](../../tests/fixtures/isolate_stack_charge.vo4)
after a worker failed. Windows and Linux passed 18 task/isolate cases
including 147 injected allocation failures each.

Six stack cases plus nested isolates, worker overlap and shutdown passed
at `-O2` with ASan/UBSan on Linux and Apple Silicon and with TSan on Linux,
using Windows-emitted C and the sanitizer limitations above. Mobile and
embedded policy defaults have not been validated on devices.

#### Step 5 typed channels

Eight executable fixtures passed on Windows, WSL Linux and Apple Silicon
macOS with runtime validation and synchronized allocation tracking. Four
deterministic sweeps exercised 281 failures per host (11 buffered, 36
lifetime, 200 nested collection, 34 rendezvous). Other cases cover a
single-worker rendezvous, fatal cleanup, two-worker cancellation and FIFO
delivery. The Windows rejection suite passed 342 checks.

Optimized Windows-emitted C passed Linux and Apple Silicon ASan/UBSan and
Linux TSan. Each sanitizer configuration repeated the isolate rendezvous,
100-iteration cancellation race and 2,000-message FIFO test ten times.
Fault sweeps ran under ASan/UBSan, not TSan. Linux ASan warns about partial
`makecontext`/`swapcontext` support. macOS leak detection was disabled;
the allocation probe still checked for live blocks. No Windows sanitizer
result is claimed.

#### Step 6.1 simulated async operations

The `async_operation` runtime fixture passed on Windows and WSL Linux
with the synchronized allocation probe. Optimized Linux ASan/UBSan,
Linux TSan and Apple Silicon ASan/UBSan each passed 100 normal runs,
47 injected allocation failures and a clean run at allocation 48.
Apple Silicon used Windows-emitted C with leak detection disabled;
the allocation ledger remained active. No Windows sanitizer run is claimed.

Each normal run exercises early and duplicate completion, stale IDs,
failed and oversized transfers, 32 cross-thread handoffs alternating
delivery and cancellation, and a parked task unwound during shutdown.
The simulated backend writes after owner cleanup before relinquishing
the buffer. This original run predates the scheduler wakeup integration.

#### Step 6.2 scheduler wakeups and deadlines

The expanded `async_operation` fixture passed on Windows and WSL Linux
with 61 injected allocation failures per host. Optimized Windows-emitted
C passed Linux ASan/UBSan, Linux TSan and Apple Silicon ASan/UBSan. Each
configuration ran 100 normal iterations, all 61 faults and a clean run
at allocation 62. The synchronized allocation ledger remained enabled;
macOS ASan leak detection was disabled.

The fixture checks timed condition waits on both entry and worker threads,
an earlier deadline inserted ahead of a parked receive, cancellation of a
long wait, peer progress, cross-thread completion, timeout followed by late
native access and shutdown with an indefinite wait. These results cover
the simulated backend, not asynchronous files, sockets or public timers.

#### Step 6.3 bounded file reads

Windows and WSL Linux passed the real `async_file` allocation sweep
(67 failures), `async_file_pool` and the simulated operation regression.
The Windows driver also compiled and ran the public API outside the probe.
All 344 Windows compiler rejection checks passed. Optimized Windows-emitted
C passed Linux ASan/UBSan, Linux TSan and Apple Silicon ASan/UBSan. Each
configuration ran both real file fixtures 50 times each plus the 67-fault
read sweep. macOS used allocation tracking with ASan leak detection disabled.

The fixtures cover the one-argument overload, a small file with an
`INT64_MAX` limit, an exact fit, a four-byte UTF-8 character split across
chunks and budget exhaustion after partial growth. The pool fixture
holds one native worker before its read, tests independent
byte and request saturation, cancels a queued read, reuses its capacity,
reads from a child isolate and releases a final blocked worker only during
shutdown. This simulates a blocked call, not OS-level interruption.
The synchronous filesystem regressions passed on Windows and Linux;
the Linux probe required `_GNU_SOURCE` for POSIX signal declarations.

#### Step 6.4 internal TCP loopback

`async_socket` passed on Windows IOCP and WSL Linux epoll with 45 injected
allocation failures each. Optimized Windows ran 100 times. Windows-emitted C
passed 50 runs and the 45-failure sweep per configuration on Linux
ASan/UBSan, Linux TSan and Apple Silicon macOS kqueue ASan/UBSan. macOS
used allocation tracking with ASan leak detection disabled.

The fixture forces small transfer slices, mutates the write source, resizes
and expires read targets, and checks cancellation before and after commit.
It also exercises a child isolate, partial EOF, a full send window with a
deadline and shutdown with a parked read. This is not a public networking
API or a test of asynchronous connection setup.

#### Step 6.4.1 public TCP

The `tcp`, `tcp_async` and `tcp_flow` fixtures passed on Windows and WSL
Linux. They cover IPv4 and IPv6 loopback, ephemeral ports, short reads,
EOF, refusal, invalid input, deadlines, explicit and automatic close,
cancellation of a parked accept and an 8 MiB write with a concurrent reader.
The Windows driver also linked and ran `tcp_async` outside the probe.

Optimized Windows-emitted C passed 30 runs per fixture per configuration
under Linux TSan, Linux ASan/UBSan and Apple Silicon ASan/UBSan.
The `tcp` and `tcp_async` allocation sweeps exercised 21 and 39 failures
on Windows and Linux, and 24 and 39 on macOS in the recorded runs. Counts
can vary with readiness timing. The probes checked heap and socket
accounting. macOS ASan leak detection was disabled. These checks use
loopback, not remote networks.

#### Step 6.5 retained callback pilot

The [retained callback fixture](../../tests/fixtures/retained_callback.vo4)
passed on Windows and WSL Linux. Optimized Windows, Linux TSan, Linux
ASan/UBSan and Apple Silicon ASan/UBSan each passed 100 runs, 26 injected
allocation failures and a clean run at allocation 27. The sanitizer runs
used Windows-emitted C. macOS ASan leak detection was disabled.

The native provider checks early copied messages, FIFO saturation, failed
registration, synchronous acknowledgment and dispatch to a parked child
isolate. Separate foreign threads hold adapter frames open across task
cancellation and shutdown. Both calls must report closed before the provider
acknowledges and the runtime frees their registrations. This does not test
arbitrary third-party providers or synchronous invocation of Vo4 from C.

#### Step 6.5.1 public retained callbacks

On Windows x64, the [public fixture](../../tests/fixtures/callback_int64.vo4)
and [C provider](../../tests/fixtures/callback_int64_provider.c) passed runtime
validation, 24 injected allocation failures and a clean run at allocation 25.
The fixture checks failed registration, queue saturation, signed limits,
foreign-thread wakeup, cancellation, handler suspension, exceptions caught
inside and outside the owner scope, repeated close and rejected posts during
stop. The provider acknowledges inline. The separate internal pilot covers
delayed acknowledgment.

WSL Linux x86-64 (Clang 21.1.8) and Apple Silicon macOS (Apple Clang
21.0.0) each built the compiler locally and emitted C on the host. Both
passed all seven callback rejection cases. On each host, both fixtures
passed 100 runs per configuration at `-O2` and at `-O1` with ASan/UBSan,
using one worker and runtime validation. Each configuration also passed
the allocation sweep through the first clean run (25 for the public
binding, 27 for the internal pilot).

These focused runs used a temporary runner with the repository allocation
probe and expected outputs. Linux ASan warned that support for
`makecontext` and `swapcontext` is incomplete. The runner excluded that
warning from output comparisons. ASan leak detection was enabled on Linux
and disabled on macOS. Both hosts used the probe's allocation accounting.

On Windows, run both with `python tests/harness/run.py --test-case callback_int64 retained_callback`.

#### Step 7.1 suspension analysis

WSL Linux x86-64 (Clang 21.1.8) and Apple Silicon macOS (Apple Clang
21.0.0) each built the compiler locally and passed all 371 rejection
checks, including the 15 new suspension and cleanup cases. Both passed
the 15 focused runtime cases below with their configured allocation sweeps.
The macOS run enabled the Unix C99 compiler flags in a temporary copy of
the runtime harness. Expected diagnostics and outputs were unchanged.

```text
suspension_cleanup tasks task_cleanup_budget task_lifetime channel_cancel
channels callback_int64 retained_callback exception_finally exception_nested_finally
generic_interface_methods generic_callable_aliases bound_methods tcp_async async_file
```

On each host, the [cleanup fixture](../../tests/fixtures/suspension_cleanup.vo4)
also passed 100 runs at `-O2` and 100 at `-O1` with ASan/UBSan, runtime
validation and one worker. The temporary runner allowed the Linux ASan
warning about incomplete support for `makecontext` and `swapcontext`.
ASan leak detection was enabled on Linux and disabled on macOS.
Both hosts used the allocation probe.

#### Step 7.1.1 callable target analysis

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed all
384 rejection checks, including 13 new callable flow cases. All three
passed the 15 runtime cases above and the new
[callable flow fixture](../../tests/fixtures/suspension_flow.vo4), including
its seven injected allocation failures. The macOS run used the temporary
Unix compiler flag adjustment described above.

Linux and macOS each ran both suspension fixtures 100 times at `-O2`
and 100 times at `-O1` with ASan/UBSan. The allocation probe, runtime
validation, worker count and sanitizer caveats were the same as for 7.1.
These checks cover the generated programs. They do not instrument the
compiler itself.

#### Steps 7.1.2 and 7.2

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed all
395 rejection checks and 20 focused runtime cases. The 16 cases from
7.1.1 were joined by `suspension_fields`, `atomic_blocks`, `atomic_channels`
and `atomic_native`. These cover distinct field targets, nested blocks,
implicit scheduling, early exits, cancellation, nonblocking channels and
an explicitly marked native function. The rejection suite includes
mutation through aliases and implicit native release after transfer.

On Linux and macOS, each of `atomic_blocks`, `suspension_fields`,
`suspension_flow` and `suspension_cleanup` passed 100 optimized runs
and 100 ASan/UBSan runs. The temporary macOS harness adjustment and
sanitizer caveats from 7.1 apply here too.

#### Step 7.3.1 static initialization

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed 400
rejection checks and 30 focused runtime cases. The 20 cases from 7.2
were joined by `static_atomic`, `static_cancel`, `static_cleanup`,
`static_initializer_cycle`, `static_initializer_failure`, `static_members`,
`static_collections`, `generic_methods`, `generic_type_methods` and `isolates`.
The new cases exercise competing tasks, independent isolate state,
exception and cancellation unwinding, and first access during cleanup.
The static member and collection probes passed 5 and 129 injected
allocation failures respectively on each host.

On both Linux and macOS, `static_atomic` and `static_members` each passed
100 runs at `-O2` and 100 at `-O1` with ASan/UBSan. The macOS harness
adjustment and sanitizer caveats described for 7.1 apply.

#### Step 7.3.2 static initialization exceptions

The revised `static_initializer_cycle` case catches a cycle across two
properties, checks both failed states and verifies that a self-referential
initializer can catch a cycle and publish a fallback. The
`static_initializer_failure` case checks the original exception payload
and two subsequent reads with a single constructor attempt. The
`static_cancel` case catches a later read from a surviving task.

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed the
400 rejection checks and 30 runtime cases from 7.3.1. The cycle and failure
cases each passed nine injected allocation failures on every host with
no tracked leaks. Linux and macOS each also passed 100 runs
per revised case at `-O2` and 100 at `-O1` with ASan/UBSan. The temporary
macOS harness adjustment and sanitizer caveats from 7.1 apply.

#### Step 7.3.3 static initialization cycles

Eight rejection cases check the exact dependency chain for direct,
cross-class, argument, helper, constructor, local construction, condition
and shared-branch cycles. The 7.3.2 constructor cycle now depends on a
mutable flag so the runtime still exercises recovery. The new
`static_cycle_paths` case checks short-circuit operands, an early return
and shared acyclic dependencies.

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed 408
rejection checks and 31 focused runtime cases. On Linux and macOS, `static_cycle_paths`,
`static_initializer_cycle` and `static_initializer_failure` passed 100 runs
each at `-O2` and 100 each with ASan/UBSan at `-O1`. The temporary macOS
harness adjustment and sanitizer caveats from 7.1 apply.

A separate Windows compiler check accepted a 1,000-property chain and
reported every link when the last property referred back to the first.

#### Step 7.3.4 pending returns

Before the fix, the Windows allocation probe reported one live 32-byte
block and exit status 98 for each of `pending_return_fatal_text` and
`pending_return_fatal_struct`. A separate build using the previous return
handling reproduced both leaks and the same 32-byte leak in
`pending_return_library` on Linux and macOS.

With the fix, the executable probes report the expected arithmetic fault
and exit with status 1 with no tracked leaks. The C export returns
`VO4_FATAL`, leaves the output untouched and rejects reuse of its context.
The probe checks allocation balance after destroying that context.
`pending_return_nested` covers successful delivery, an outer finalizer
throwing and a replacement return from a catch. `pending_return_cancel`
cancels a task during its inner finalizer and checks the outer cleanup.

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed 408
rejection checks and 38 focused runtime cases. Linux and macOS each ran
all five new probes 100 times at `-O2` and 100 times
at `-O1` with ASan/UBSan. The temporary macOS harness adjustment and
sanitizer caveats from 7.1 apply. These checks cover ownership of pending
results. They do not establish that every fatal exit executes all enclosing
user finalizers.

#### Step 7.3.5 fatal unwinding

Before the fix, Windows skipped enclosing finalizers in `fatal_unwind`,
`fatal_priority` and the updated `pending_return_library` case. A scheduled
task already reached its enclosing finalizer during fatal cancellation.

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed 408
rejection checks and 44 focused runtime cases. The 7.3.4 set gained
`fatal_unwind`, `fatal_priority`, `fatal_cancel`, `fatal_secondary_limit`,
`fatal_isolate` and `channel_fatal`. Windows repeated the seven affected
cases after moving the library cleanup marker ahead of the first release.
On Linux and macOS those seven cases each passed 100 optimized runs and
100 ASan/UBSan runs. The stress runner checked finalizer output order
separately from diagnostics. The temporary macOS harness adjustment and
sanitizer caveats from 7.1 apply.

The generated coroutine state and blocked native release probes also
passed on all three hosts, including sanitizer modes on Linux and macOS.
Header validation initially exposed missing callback entries in both native
type tables, shifting `c_int` to C `long`. The corrected tables have
compile-time size checks. The blocked C export stayed busy while waiting,
preserved caller outputs and poisoned only the failed context. The
unprotected alternate-stack negative control still demonstrates incomplete
cleanup outside the supported scheduler boundary.

#### Step 7.3.6 cleanup budgets

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed 408
rejection checks and 51 focused runtime cases. Seven new cases cover zero,
the maximum, malformed and overflowing settings, exhaustion at checkpoint
10,000 with a 9,999 limit, independent task allowances across nested
finalizers, and [isolate termination](../../tests/fixtures/isolate_cleanup_budget.vo4).
Allocation accounting checked mandatory releases, including a pending
string return at zero budget and owned values in interrupted worker cleanup.

On Linux and macOS, `isolate_cleanup_budget`, `task_budget_independent`,
`task_budget_zero`, `task_budget_nested`, `task_cleanup_budget` and
`fatal_cancel` each passed 100 optimized runs and 100 ASan/UBSan runs.
The generated coroutine state and blocked release probes also passed
with sanitizer coverage. The temporary macOS harness adjustment and
sanitizer caveats from 7.1 apply. The stress runs used the allocation
ledger on both hosts and enabled LeakSanitizer on Linux only.

#### Step 7.3.7 emergency allocation failures

Before the change, failing the first object allocation inside a Windows
`try` skipped the catch, ran cleanup and exited with status 1. With the
same injection the catch and finalizer both ran and the program returned 0.

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed 408
rejection checks and 68 distinct focused runtime cases across the main
and supplemental runs. The [allocation probe](../../tests/fixtures/allocation_probe.c)
can keep denying allocations after the first injected fault. Cases cover
repeated recovery, rethrow, zero-allocation explicit throw, failure of
exception record and payload allocation, constructor rollback, repeated
await, C export recovery and poisoning, and fatal exhaustion while four
records are live. The channel collection sweep injected 200 failures on
each host. The coroutine state and blocked release probes passed on all
three hosts. The state probe checks that a secondary allocation failure
preserves cancellation or the original pending exception.

Linux and macOS each ran all eight new cases 100 times at `-O2` and
100 times under ASan/UBSan, with allocation accounting. Both coroutine
probes also passed their sanitizer modes. LeakSanitizer was enabled for
Linux stress runs only. The temporary macOS harness adjustment and
alternate-stack sanitizer caveats from 7.1 apply. These tests inject
runtime allocation failures and do not simulate an OS killing a process.

#### Step 7.3.8 exception traces

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed 408
rejection checks and 77 distinct focused runtime cases across the runs.
Eight new trace fixtures cover new throws of caught values, rethrow after
nested catches, async propagation through cleanup, multiple waiters,
constructor and static initializer frames, loop conditions, recursion
and await truncation. The existing unobserved task test also checks
the original frame. The [waiter test](../../tests/fixtures/trace_waiters.vo4)
suspends a catch while observing another task and checks that rethrow
restores the first failure's await site.

After fixing the empty binding for caught emergency exceptions, the
21 affected and trace cases were repeated on each host. The explicit
out-of-memory test rejects any heap allocation. Linux and macOS ran the
eight trace fixtures, unobserved task test and explicit emergency throw
100 times each at `-O2` and 100 times under ASan/UBSan. The trace fixtures
checked diagnostic line order. The generated coroutine state, interleaved
task and blocked release probes also passed. The unprotected alternate
stack controls intentionally reproduce incomplete cleanup outside the
scheduler boundary. The temporary macOS harness adjustment and sanitizer
caveats from 7.1 apply. Linux stress runs enabled LeakSanitizer. Both
hosts used allocation accounting.

The configurable trace limits were verified on the same three hosts
with 408 rejection checks and 77 runtime cases. The same binaries were
run with disabled, reduced, increased and maximum settings, plus malformed
and overflowing values. The recursion fixture retained all 42 frames and
the await fixture retained all 11 sites with sufficiently high settings.
Three injected failures extending the await history preserved the original
exception and reported truncation. Linux and macOS each passed 400
additional optimized and ASan/UBSan configuration runs, plus the three
faults under both builds. The same sanitizer and macOS harness caveats
apply.

Windows x64, WSL Linux x86-64 and macOS arm64 passed 408 rejection
checks and 78 runtime cases with configurable emergency await storage.
The `oom_await_limit` fixture injects persistent allocation failure and
checks that propagation makes no further allocation attempts, including
across rethrow and repeated observation. It also checks failed reservation.
A separate probe filled and reused the pool 10,000 times on each host.
Linux and macOS each passed 600 optimized and ASan/UBSan runs covering
emergency history, isolate shutdown and fatal isolate cleanup. Allocation
accounting on all hosts and LeakSanitizer on Linux detected no leaks in
these tests. The coroutine sanitizer and macOS harness caveats above apply.

#### Step 7.3.9 cleanup control flow

The [finalizer jump fixture](../../tests/fixtures/finally_jumps.vo4) checks
local loop and switch exits during normal completion, a pending string
return and exception propagation. Weak references verify that iteration
owners release on both jumps. The fixture checks nested cleanup order and
the original exception after a jump from a catch. Five rejection cases
cover escaping jumps, nested finalizers, return and unreachable code.

macOS arm64 and WSL Linux x86-64 each ran 413 rejection checks, 79 selected
runtime cases and the coroutine state, blocked release and interleaving
probes. Each host ran the new fixture 100 times at `-O2` and 100 times
with ASan/UBSan. The allocation probe also exercised all 13 allocation
failure points on both hosts and Windows x64. The macOS harness adjustment
and sanitizer caveats from 7.3.8 apply.

#### Step 7.4.1 resource ownership

The [owner and field fixture](../../tests/fixtures/native_owner_returns_tests.py)
checks native handle identities and release counts independently of the
allocation probe. A throwing finalizer interrupts a replacement result.
A separate allocation failure interrupts a local-to-field move before the
source is detached. Both paths check the previous field and a view of its
handle. The second path also checks that the source remains open.

Windows x64, macOS arm64 and WSL Linux x86-64 passed the owner fixture,
including 83 injected allocation failures and six compile-time rejections.
A Windows negative control freed the backing allocation directly and
the handle check reported one acquisition and zero releases. macOS and
WSL repeated the fixture with ASan/UBSan, with LeakSanitizer enabled on
Linux. Both hosts passed 413 rejection checks, 79 selected runtime cases
and the coroutine state, blocked release and interleaving probes. The
macOS runtime harness adjustment from 7.3.8 applies.

The native alias and transfer library probes distinguish an allocation
failure before the export body runs from a fatal error inside it. Failing
to allocate call storage must leave the result untouched, make no native
calls and allow the next export to succeed. The fatal cases must preserve
the result and poison the context. Both paths check release counts and
the runtime allocation balance after context destruction.

The original resource and transfer runs on macOS and WSL reached two
library probes that assumed every failed allocation poisoned the context.
The corrected probes passed separately on both hosts and Windows,
including the simulated wide result checks. The combined transfer,
owned-output and factory cases also passed with pooled and allocated
handles. WSL additionally ran the immediate-free and combined library
sanitizer checks.

#### Step 7.4.2 resource flow

The [ownership flow fixture](../../tests/fixtures/native_resource_flow_tests.py)
passed 39 diagnostic and 19 accepted cases on Windows, Linux WSL and macOS.
The native runtime fixtures use uncertain paths to exercise checks that
remain necessary after compilation. Owner-return sanitizer tests, 413
compiler rejection cases and 79 selected runtime cases passed on Linux WSL
and macOS. The macOS regression run enabled the Linux Clang test path in
a temporary harness copy. The Windows guard-page string fixture ran on Windows.

For 7.4.2.3 the expanded flow fixture passed 45 diagnostic and 20 accepted
cases on Linux WSL and macOS. The [owner fixture](../../tests/fixtures/native_owner_returns_tests.py)
checked 1,000 replacements with exactly one release and zero allocation
attempts per open destination, plus closed destinations, nested scopes,
stale views and fatal cleanup. Both platforms ran ASan and UBSan with
native handle and heap accounting. LeakSanitizer was enabled on Linux only.
The separate owner-return and field sweep covered 83 allocation failures.

[L36](../../urgent_refactor.md#l36-verification) extended the flow fixture
to 62 diagnostics and 32 accepted cases on Windows, Linux WSL and macOS.
Resource wrapper checks now include a weak observer across close and
75 injected allocation failures. All three platforms passed the native
alias library probes and the owner-return and field sweep (450 failures).

[L36.1–L36.12](../../urgent_refactor.md#l361-through-l3612-verification)
expanded coverage to 81 diagnostic and 42 accepted cases on all three
hosts. The wrapper sweep now covers 98 failures including weak expiration
and expired closure invocation. The Linux and macOS runs also exercised
cancellation outside sanitizer mode.

#### Step 7.4.3 resource parameters

The [owner fixture](../../tests/fixtures/native_owner_returns_tests.py)
ran on Linux WSL and macOS with AddressSanitizer, UndefinedBehaviorSanitizer,
runtime validation, native handle accounting and heap allocation tracking.
Linux also enabled LeakSanitizer. Tests cover shared reads, exclusive writes,
null and closed inputs, forwarding, exceptions, fatal cleanup and 1,000
repeated two-resource calls. Failure injection at both weak registrations
checks that the caller retains both owners. The suite includes 27 rejection
cases across parameters, returns and fields.
The cancellation test checks that a caller can suspend after the weak call
returns and that cancellation releases its owner. This coroutine case uses
the native and heap ledgers without ASan. Both platforms also passed 413
compiler rejections and 79 selected runtime cases. The macOS run used
the Clang test path in a temporary harness copy.

The [runtime probe](../../tests/fixtures/native_view_runtime_probe.c) checks
weak identity across moves, invalidation of replaced and destroyed targets,
and reopening at the same address. It checks that no weak controls or
runtime allocations remain at exit.

#### Ownership compliance audit

For 7.4.3.11, WSL Linux x86-64 and Apple Silicon macOS passed 418 compiler
rejection checks and 99 selected runtime cases. The five new rejections
cover strong closure reassignment from an empty handle, an inner closure,
a named function, a fresh literal and a generic callable alias. Before the
fix, the WSL compiler accepted all five. The [scope fixture](../../tests/fixtures/closure_owner_scope.vo4)
keeps copies assignable and checks expiration after loop exits and a throw.

Both hosts ran the scope fixture, nested closures, generic callable aliases,
strong scope cleanup and generic embedded scope with runtime validation,
allocation accounting, ASan and UBSan. Linux also enabled LeakSanitizer.
The resource owner, view and native buffer suites passed, including their
allocation-failure checks. The macOS runtime harness used the existing
Clang path in a temporary copy.

The supported paths tested showed no allocation imbalance. The coroutine
negative controls deliberately bypass scheduler cleanup and still reproduce
retained peer allocations on unprotected alternate stacks. This remains a
limit of the runtime guarantee.

#### Step 7.4.4 resource-owning classes

The [wrapper fixture](../../tests/fixtures/native_resource_wrapper.vo4)
runs with the declarations and native provider in
[native_owner_returns_tests.py](../../tests/fixtures/native_owner_returns_tests.py).
WSL Linux x86-64 and Apple Silicon macOS passed the wrapper under ASan and
UBSan with runtime allocation accounting and an independent native handle
ledger. Linux also used LeakSanitizer. The tests cover a throwing derived
constructor, nested fields, weak receiver loss during method arguments,
replacement and native transfer, repeated close and 100 repeated moves.
They include 23 wrapper allocation failures, 83 other owner allocation
failures and 32 rejection cases. No supported case reported a leak or
duplicate release.

Both hosts passed the native transfer, resource, view, owned-output,
opaque pointer and release-status suites, including application and
library ABI checks. Linux also passed immediate-free ASan checks for
direct and nested struct transfers.

Both hosts passed 45 resource-flow diagnostics, 20 accepted flow cases,
418 compiler rejection cases and 99 selected runtime cases. The macOS
runtime cases used the existing Clang path in a temporary harness copy.
The known unprotected alternate-stack negative controls remain outside
the cleanup guarantee.

#### Step 7.4.5 explicit resource transfers

WSL Linux x86-64 and Apple Silicon macOS ran the
[transfer matrix](../../tests/fixtures/native_transfer_matrix.vo4)
with runtime validation, ASan, UBSan and independent heap and handle
accounting. Linux also enabled LeakSanitizer. For populated direct slots,
the provider checks that each replacement releases the old handle exactly
once with no allocation. The tests follow a view across nested moves,
destroy the former parents, and exercise 200 local and field round trips.
A separate coroutine test cancels a suspended result producer and checks
the original destination in cleanup with the heap and handle ledgers active.

Both hosts passed 33 wrapper and 81 other owner allocation failures,
34 owner rejection cases, 48 flow diagnostics and 21 accepted flow cases.
The owner sweep has two fewer allocation points after wrapper reuse.
The wrapper sweep includes ten additional points for new transfer paths.
No supported test reported a handle imbalance, duplicate release or leak.
The native transfer, resource, view, owned-output, opaque pointer and
release-status suites passed on both hosts, including application and
library ABI checks. The 418 compiler rejection cases and 99 selected
runtime cases passed.
As in 7.4.4, the macOS runtime harness used its Clang path in a temporary
copy. The alternate-stack negative controls retain their existing limits.

#### Step 7.4.6 resource composition

The [composition fixture](../../tests/fixtures/native_composition.vo4)
uses [a native test provider](../../tests/fixtures/native_owner_returns_tests.py)
that records release order and aborts on an early provider release.
WSL Linux x86-64 and Apple Silicon macOS verified child-first cleanup,
including inherited fields, a throwing constructor, a failed replacement,
reopening under a replacement provider and 100 repeated tree destructions.
The trace for a partially constructed session was row, statement, database.
Cancellation produced the complete session order of peer, row, statement,
database. A mixed transfer and output probe also checked that an invalid
call never reached C.

Both hosts passed 14 composition, 33 wrapper and 81 other owner allocation
failures, 43 owner rejection cases, 48 flow diagnostics and 21 accepted
flow cases. Runtime validation and the allocation and native handle
ledgers ran on both hosts. The composition tests ran under ASan and
UBSan with LeakSanitizer on Linux. The cancellation test ran separately
with accounting enabled outside ASan. No supported case reported a leak,
premature release or double release.

Both hosts passed native transfer, resource, owned-output, view, opaque
pointer and release-status suites, including application and library ABI
checks. They also passed 418 compiler rejection checks and 99 selected runtime
cases. The macOS runtime runner used its Clang path in a temporary copy.
The existing unsupported alternate-stack negative controls remain outside
the cleanup guarantee.

#### Step 7.4.7 release and failure semantics

WSL Linux x86-64 and Apple Silicon macOS passed
[native release tests](../../tests/fixtures/native_release_status_tests.py)
with 16 injected allocation failures and seven declaration rejections.
The tests disable allocation across replacement and scope exit, count
releases, and verify the raw explicit status, repeated close and automatic
diagnostics. A failing release preserved the original exception, cancellation,
fatal outcome and poisoned library result.

The [runtime probe](../../tests/fixtures/native_release_probe.c) forces a TCP
close error, checks the logical live count, verifies that a second close
does nothing and checks error-state preservation for both native release
forms. Both hosts ran the probe normally and with ASan and UBSan, including
a broken stderr pipe. Linux enabled LeakSanitizer. Cancellation ran separately
with native handle and heap accounting. No supported case showed a leak or
duplicate release.

Both hosts passed 418 compiler rejection checks and 99 selected runtime
cases. The temporary macOS harness used the Clang path. Linux passed
filesystem and child-stream cleanup tests, including 77 filesystem and
nine process allocation failures. Windows also passed native status,
file read, directory, staged save and child-process checks. The Windows
pipe probe simulates a failed input close after the OS has retired the
handle and rejects any second attempt. The existing unsupported
alternate-stack controls remain outside the cleanup guarantee.

#### Native handle accounting

The provider in `tests/fixtures/native_owner_returns_tests.py` checks handle
identity before access and release. At exit it checks both the live slots and
the acquisition and release totals. Four controls use a static token so heap
accounting cannot mask a missing native release. A balanced run must succeed.
An omitted release, duplicate release or stale read must each exit with code
97 and the corresponding provider diagnostic. Run with and without `--asan`.
These checks cover the test provider. External providers remain responsible
for honoring their declared ownership contracts.

With `VO4_COUNT_ATTEMPTS` enabled, passing `count` to the allocation probe
reports the successful path's allocation count. Composition, wrapper,
owner-return and status-release tests inject a failure at each measured
position, including positions after a recoverable allocation failure.
These sweeps cover the measured paths. They cannot exhaust all possible
programs, schedules or allocations inside arbitrary native libraries.

The [scratch library](../../examples/96_scratch_library/README.md) is built
by both native header harnesses. Its consumer alternates 256 exceptions and
256 successful calls under a 64-descriptor limit. The fixture's `--leaks`
option runs the consumer with LeakSanitizer on Linux or `leaks` on macOS.

#### Asynchronous resource lifetime probes

The `async_operation` runtime case exercises early completion, cancellation,
reopening, stale delivery, foreign isolates and shutdown under allocation
failure injection. The native release status suite runs a POSIX probe with
512 threaded completion races and 1,024 socket pairs. It destroys owner storage
before draining operations and checks callback identity, descriptor lifetime,
release counts and empty operation storage. Use `--asan` for AddressSanitizer
and UndefinedBehaviorSanitizer. Linux also supports LeakSanitizer here.

#### Running the coroutine probes

Run the probe with a host Clang (the Windows command expects the existing
Clang/MinGW bundle); on Linux, `--cc gcc` also works. Use a freshly built
Vo4 compiler for generated fixtures. The blocked-release and coroutine-state
probes' `--program` inputs must be C freshly generated from their respective
Vo4 fixtures and headers:

```powershell
python -B tests\harness\run_coroutine_platform_probe.py --cc dist\llvm\bin\clang.exe
python -B tests\harness\run_coroutine_platform_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe --propagation
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe --generated-tasks
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe --auto-tasks
python -B tests\harness\run_coroutine_propagation_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe
python -B tests\harness\run_coroutine_generated_cleanup_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe
python -B tests\harness\run_coroutine_blocked_release_probe.py --cc dist\llvm\bin\clang.exe --program C:\path\to\fresh-generated.c
python -B tests\harness\run_coroutine_state_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\vo4c.exe
```

```sh
python3 -B tests/harness/run_coroutine_platform_probe.py --cc /usr/bin/clang --sanitizers
python3 -B tests/harness/run_coroutine_platform_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --propagation --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --generated-tasks --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --auto-tasks --sanitizers
python3 -B tests/harness/run_coroutine_propagation_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --sanitizers
python3 -B tests/harness/run_coroutine_generated_cleanup_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --sanitizers
python3 -B tests/harness/run_coroutine_blocked_release_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --sanitizers --thread-sanitizer
python3 -B tests/harness/run_coroutine_state_probe.py --cc /usr/bin/clang --compiler /path/to/vo4c --sanitizers
```

The sanitizer option enables LSan on Linux and disables it on macOS.

### Reentrant weak invalidation cleanup

Focused runtime-validation and allocation-probe runs for the
[cleanup guard](runtime.md#reentrant-cleanup-during-weak-invalidation) passed
on Windows x64 (without sanitizers), WSL Linux x64 (ASan/UBSan/LSan), and
Apple Silicon macOS arm64 (ASan/UBSan). The table counts injected allocation
failures exercised by each run.

| Fixture | Windows x64 | WSL x64 | macOS arm64 |
| --- | ---: | ---: | ---: |
| [`struct_collection_weak_expiry`](../../tests/fixtures/struct_collection_weak_expiry.vo4) | 33 | 33 | 33 |
| [`struct_collection_nested`](../../tests/fixtures/struct_collection_nested.vo4) | 59 | 59 | 59 |
| [`nested_collection_expiry`](../../tests/fixtures/nested_collection_expiry.vo4) | 25 | 25 | 25 |
| [`nested_collection_fault`](../../tests/fixtures/nested_collection_fault.vo4) | 11 | 11 | 11 |
| [`weak_key_maps`](../../tests/fixtures/weak_key_maps.vo4) | 58 | 59 | 59 |

All five fixtures also produced their expected results through the native
macOS CLI, including the expected fatal result for `nested_collection_fault`.
Apple Clang coverage confirmed execution of the deferral branch. No macOS
LSan or full platform suites were run for this fix.

### Generated C-export shared-library sanitizer lane

`python3 -B tests/harness/run_c_export_sanitizers.py --cc /usr/bin/clang
--sanitizers` is an optional focused Linux/macOS lane. It builds the compiler
API probe separately, generates C and builds the actual runtime as a shared
image with ASan/UBSan, checks instrumentation symbols, and compiles separate C
and C++ clients with the same sanitizers. Child-only use-after-free and signed
overflow controls execute inside that image. Linux also enables LSan and
requires a child leak control. The lane covers scalar/bool/string/NativeBuffer
outputs and release, exceptions, fatal poison/destroy, frozen ABI v2 clients,
and allocation-failure sweeps using a test-only allocation ledger in the
shared image. Each of the three independent sweeps now requires recorded
allocator NULL injection before accepting its final success, with error/fatal,
unchanged-output and zero-live-allocation checks for the failures. Focused
reruns on Windows, WSL and macOS also rejected disabled-injection child controls
for every sweep in both shared-image and standalone modes. The allocation sweep
starts after context creation; it is not exhaustive.
Each disabled-injection control must return its sweep's exit code and exact
`VO4 allocation ledger: missing injection in <sweep> sweep` diagnostic line,
emitted only at the actual ledger rejection after cleanup. All six controls
must also be free of ASan/UBSan/LSan diagnostics despite their nonzero exits.
Deliberate sanitizer-fault controls remain separate and require a nonzero exit
and their expected sanitizer report. Successful no-argument allocation probes
emit no ledger-mismatch diagnostic; expected native allocation-failure
diagnostics may still appear on stderr. Process-free result-validator regressions
reject missing/wrong or cross-stream diagnostic lines and reports from each
sanitizer on either stream:
`python3 -B -m unittest discover -s tests/harness -p test_c_export_sanitizers.py -v`.
The compiler itself and package-driver bundle build are not
sanitized by this lane.

The expanded lane additionally runs the `c_array_out` fixture at `-O2`,
including C and C++ linked and dynamically loaded clients against the actual
generated shared image, and a separate allocation-failure sweep including the
generated translation unit. WSL x86-64 passed with ASan/UBSan and Linux LSan
enabled for both image and clients; Windows x64 passed without sanitizers.
These checks include wrong-type releases for both nonempty and empty arrays.
They do not cover managed or nested dynamic collection outputs.
The updated output lane additionally checks wrong-context empty arrays in C
and C++, stale copies across context destruction, same-sized distinct scalar
and struct types, token exhaustion and partial-output cleanup, and token
uniqueness on separate context threads. It passed on Windows x64 without
sanitizers and WSL x86-64 with ASan/UBSan/LSan; this update has not been run
on macOS. These output checks do not resolve the independent input-array
review.

Separately, `tests/fixtures/library_stage_tests.py` builds the generated
struct fixture as an optimized shared image with a separate consumer. A WSL
Linux x86-64 run used ASan/UBSan with LSan enabled; an isolated Apple Silicon
run exercised the optimized image without sanitizers. The staging probe also
injects combined struct/buffer allocation failures and invalid nested output
scalars. These focused probes do not cover all struct ownership cases.

Focused runs passed on WSL x86-64 with ASan/UBSan/LSan and on an isolated
Apple Silicon macOS snapshot with ASan/UBSan. Apple ASan uses
`detect_leaks=0`; the ledger is not a substitute for general leak detection.
Windows x64 passed the same lane without `--sanitizers` using the bundled
Clang/MinGW; its bundled Clang ASan link probe failed because
`libclang_rt.asan_dynamic.dll.a` and
`libclang_rt.asan_dynamic_runtime_thunk.a` were absent. This lane explicitly
rejects Windows sanitizer mode; no Windows sanitizer result is claimed.
The diagnostic-validation fix and its process-free regressions were rerun on
Windows (Python 3.15.2, non-sanitized), WSL (Python 3.14.4, ASan/UBSan/LSan),
and an isolated snapshot on the authorized Apple Silicon Mac (Python 3.9.6,
ASan/UBSan, LSan disabled). No Python 3.8 runtime result is claimed.
These checks do not certify the experimental ABI or imply stability, general
leak freedom, callback or concurrency support.

### Status-returning native release slice

The `c_int` / `c_release_if_nonzero` contract is implemented for erased,
typed mutable, and typed const owners. Focused
`tests/fixtures/native_release_status_tests.py` runs passed on Windows x64,
WSL Linux x86-64 (ASan/UBSan application probe), and an isolated Apple Silicon
macOS copy. They cover raw status boundaries, repeated/closed close, view and
transfer interactions, owned-output reuse, multiple automatic failures,
exception/fatal and library cleanup, target-header mismatch, and 13 injected
allocation failures. The library bundle and compiler were not sanitizer
instrumented. Explicit zero is returned without a diagnostic; automatic cleanup
prints one stderr line for each nonzero status and continues. Other release
policies and result types remain planned; these checks are not ABI
certification or a full-suite pass. See the
[binding contract](../design/syntax.md#status-returning-releases).

### Bounded native view milestone

Fresh Windows x64, WSL Linux x86-64 and independent, user-authorized SSH
Apple Silicon macOS compiler builds passed
`tests/fixtures/native_view_tests.py --compiler <fresh-compiler>
--cc <host-clang>` (with `--asan` on Linux and macOS). The fixture covers
buffer/resource access, const reads and rejected writes, range/overflow/empty
views, resize/close/transfer/reacquire invalidation, retained conditional
transfers, unchanged resize, exceptions, fatal cleanup, allocation-failure
sweeps, unsupported escapes and independent exported-library contexts.
Internal C probes additionally exercise failed resize without invalidation,
weak backing destruction, same-address reacquisition and epoch exhaustion.
The final focused run swept 24 injected allocation failures, checked 19
language-level fatal cases and 14 compile-time rejections, and exercised seven
internal fatal identity/constness/overflow cases.
The current fixture also probes debug validation of duplicate strong-owner
registrations for one Vo4 object (local/local, local/static and static/static).
This is not a check for distinct resource objects holding the same native
handle. The historical Windows run covered those duplicate-registration probes;
the earlier Linux and macOS results above predate them. The fixture now also
contains local resource move checks; those historical results predate them.
The Windows harness now includes the `native_view` fixture; this focused
evidence does not represent a full harness run.
ASan/UBSan instrument generated application/allocation/identity probes, not the
compiler or the separately built library bundle. Linux runs with leak
detection enabled; Apple's ASan runs with `detect_leaks=0` (no macOS LSan
claim). Allocation probes independently track all fixture/provider
allocations and reject leaks/double frees. These are focused checks, not a
full-suite pass, ABI certification or proof of native memory validity.
Other status-release forms remain unimplemented. See the
[status-release contract](../design/syntax.md#status-returning-releases) and
[bounded view contract](../design/syntax.md#bounded-native-views).

The local-to-local resource move additions were separately checked with fresh
Windows x64, WSL Linux x86-64, and isolated Apple Silicon macOS compilers.
The view fixture exercised 32 injected allocation failures, 20 fatal cases,
17 rejections and internal library moves; the status-release fixture exercised
16 injected allocation failures. Linux and macOS application probes used
ASan/UBSan; those historical results predate resource returns and owning fields.

The typed internal return and owning-field pilot was checked with fresh Windows
x64, WSL Linux x86-64, and isolated Apple Silicon macOS compilers using
`tests/fixtures/native_owner_returns_tests.py` and `native_view_tests.py`.
The Windows regression harness and the Linux and macOS native-header harnesses
include the owner-returns fixture; the full harnesses were not run to completion.
The Windows owner-returns fixture and syntax checks passed, but a separate
Windows transfer-test invocation was interrupted, so no result is claimed for
that invocation.
The owner-returns fixture covered 71 allocation failures, six compile-time
rejections and five fatal cases; the view fixture also exercises internal moves
and fatal cleanup through primitive/status library exports. Linux and macOS
generated application probes used ASan/UBSan; the compiler and separately
built library bundles were not sanitizer-instrumented, and macOS leak detection
was disabled. These focused results do not certify the C ABI, establish full
platform support, or extend resource handles to host-language exports.

Final focused checks with fresh compiler builds passed on Windows x64, WSL
Linux x86-64, and native Apple Silicon macOS: both
`tests/fixtures/native_pointer_tests.py` (9 injected allocation failures) and
`tests/fixtures/native_borrowed_string_tests.py` (19) passed, including their
pointer/const rejection checks. The pointer fixture ran an archive and DLL on
Windows, an archive and shared object on Linux (using a process-local
`LD_LIBRARY_PATH` for the shared object), and a dylib on macOS without `DYLD_*`
environment variables. The borrowed fixture's direct macOS provider was a
dylib; its allocation probe used an archive. Each fixture was invoked with
`python3 tests/fixtures/<fixture> --compiler <fresh-compiler> --cc <host-cc>`
(`python` and the bundled Clang on Windows; GCC on Linux; Apple Clang on
macOS). Builds used `scripts/build.py --llvm-root <bundle> --output-dir <scratch>`
on Windows and `scripts/build.py --clang /usr/bin/clang --output <scratch>/vo4c`
on Linux and macOS. These are focused checks, not full-suite runs, ABI
certification, or proof of leak freedom.

Fresh compiler builds on Windows x64, WSL Linux x86-64, and native Apple
Silicon macOS passed `native_borrowed_string_tests.py` (19 injected allocation
failures), `native_resource_tests.py` (18 failures), and
`external_declaration_tests.py`, as well as their platform native-header
suites. Windows also passed the guarded owned `native_string_tests.py`;
that fixture uses Windows APIs and was not portable to the other two hosts.
The borrowed fixture checks exact const header signatures, null, bounded UTF-8
copies, independent results, unsafe rejection and cleanup. These focused
checks do not establish full platform-suite or C ABI support; see the
[borrowed string contract](../design/syntax.md#borrowed-native-strings).

### Conditional native ownership transfer pilot

The current implementation supports several binding-declared transfer
policies, including multiple transferred `NativeResource` parameters in one
call. Fresh Windows-focused runs passed
`tests/fixtures/native_transfer_tests.py`,
`tests/fixtures/native_transfer_outputs_tests.py`,
`tests/fixtures/native_resource_tests.py`,
`tests/fixtures/native_owned_out_tests.py`, and
`tests/fixtures/external_declaration_tests.py`. The added multi-transfer cases
exercise bool, integer, pointer/nullness and void-result policies, retained
and consumed owners, ordinary/borrowed and owned-output arguments, factory
results, argument-evaluation exceptions, validation and allocation-failure
cleanup, duplicate owners, and distinct owners with aliased handles.

On Ubuntu WSL2 Linux x86-64, a fresh Clang/LLD 21.1.8 compiler build
passed both `native_transfer_tests.py --asan` and
`native_transfer_outputs_tests.py --asan` with GCC 15.2.0. The transfer
fixture also invokes the combined fixture. The combined fixture's ASan
probe covers its real-allocation library cases, including multi-transfer
and owned outputs; the transfer fixture's separate ASan probes cover
selected single-transfer immediate-free cases, not its whole matrix.
The ordinary fixture runs include allocation-failure sweeps and the
multi-transfer cases listed above.

A later review found the combined fixture expected a fatal result for the
library wrapper's pre-body allocation failure. It now checks that this
specific failure returns `VO4_FAILED`, leaves the result unchanged and the
context usable, while later fatal failures still poison the context. Two
providers now populate their ineligible output slots before freeing the
referenced object, avoiding a read of an indeterminate pointer after free.
Both updated fixtures passed on Windows using the existing `dist` compiler
and on WSL with Clang; the WSL combined run included its selected ASan cases.
The combined library probe builds its generator from the current source.

The user reported a fresh Apple Silicon macOS compiler build and a passing
`native_transfer_tests.py` run, including its combined transfer-and-owned-output
fixture, using:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /tmp/vo4-multitransfer
python3 tests/fixtures/native_transfer_tests.py --compiler /tmp/vo4-multitransfer --cc /usr/bin/clang
```

The compiler build emitted warnings. This reported macOS result was not
independently verified here; it does not establish a full suite or ASan pass.

The later `c_take_if_eq(N)` / `c_take_if_ne(N)` changes passed fresh compiler
builds and `native_transfer_tests.py` on Windows, WSL Linux with `--asan`, and
Apple Silicon macOS over SSH. Windows also passed
`native_transfer_outputs_tests.py`, `native_resource_tests.py`, and
`external_declaration_tests.py`. The transfer fixture also
executes the combined owned-output fixture. Literal-predicate tests cover
matching and nonmatching results, signed/unsigned boundaries, target-type
rejections, multi-owner cleanup and allocation failures. WSL ASan covers only
the fixture's selected probes, including real-allocation owned-output cases,
not the complete matrix. These are focused results, not full suites or ABI
certification.

The predecessor allowed one explicitly `transfer`-marked `NativeResource`
parameter per call alongside other parameters, including owned outputs. Its
policies included `c_take_if_true`, `c_take_if_false`, `c_take_always`,
`c_take_if_zero`, `c_take_if_nonzero`, `c_take_if_null`, and
`c_take_if_nonnull`; it was not limited to a sole pointer parameter or to
`c_take_if_true`.
Implementation-team reports said the earlier focused transfer, resource,
owned-output, and external-declaration checks passed on Windows x64, WSL Linux
x86-64, and Apple Silicon macOS. Linux and macOS native-header suite passes
were also reported separately for those earlier checks; they do not establish
that the later combined transfer-plus-owned-output fixture was included in
those header runs. Separately, that later combined fixture was user-reported
passing on Linux with `--asan` and on macOS. These historical reports do not
exercise the current multiple-transfer changes, and were not independently
verified here. No full platform-suite run or C ABI certification is claimed.
The focused checks are not proof of leak freedom.
See the
[transfer contract](../design/syntax.md#conditional-native-ownership-transfer-pilot).

Earlier language primitive/runtime verification is separate from the native C
scalar ABI checks below and is focused evidence, not a platform-support claim.
On Windows, the full `python tests\harness\run.py` suite passed, including
allocation-failure cases.

On native Apple Silicon macOS, the compiler built successfully, and focused
primitive runtime tests and allocation-failure sweeps, the `char4` UTF-8 and
U+0000 probe, the rejection suite, adversarial UBSan checks, and earlier
focused CLI/package checks passed. The full macOS suite was not run.

On WSL Linux x86-64, a standard compiler build with Clang 21 and an isolated
extracted LLD 21 succeeded. Focused primitive runtime cases and
allocation-failure sweeps, the rejection suite, the `char4` UTF-8 and U+0000
probe, and Linux package tests passed. The standard Linux CLI harness did not
pass unmodified: one diagnostic expectation was stale, and that stale
expectation is present in HEAD. Changing only that expected string in memory,
without a repository edit, allowed the remaining CLI cases to pass; this is
not an unmodified harness pass. No full Linux suite was run.

Focused fixed-width scalar and C-struct tests, and the `char4` C ABI paths,
have been validated on Windows, WSL Linux x86-64, and native Apple Silicon
macOS. The corresponding native and package test subsets passed on all three
platforms; these are not full platform-suite passes. The generic
`tests/fixtures/library_package_tests.py` passed on Windows and Linux, and the
macOS native-header harness passed with 18 allocation-failure cases.
Persistent invalid-`char4` tests for exported-call cleanup and output
preservation were also run on all three platforms. Its macOS attempt failed
before consumer tests at line 138 because it expects `libexports.so`, while
the macOS artifact is a dylib; this is not a macOS generic-fixture pass. Full
platform suites were not run for this C ABI verification.

### C enum integer alias probe

Fresh compiler builds passed `native_integer_tests.py` and
`external_declaration_tests.py` on Windows x64, WSL Linux x86-64, and
Apple Silicon macOS. The macOS native-header harness also passed, including
the integer fixture. The probe used actual C enum headers and providers,
checked integer and function-type compatibility with C `_Generic`, compiled
the generated integer declarations with the header, and round-tripped both
values through manually linked and Vo4-linked executables. Wrong signedness
in either result or parameter was rejected without replacing the output.
Both `int` and `unsigned int` cases ran on all three hosts. The unsigned
`UINT_MAX` enumerator requires C23 or a compiler extension in older C modes;
it is not a portable C99 enum example.

This tests only these target/compiler combinations and known values, not all
C enum representations, unknown-value conversions at the native boundary,
or full platform suites. The existing integer fixture also exercises fatal
cleanup and allocation failures; the enum-specific probe is not an
allocation-failure sweep. See [C enum syntax](../design/syntax.md#c-enum-calls-through-integer-aliases).

### Exported bool ABI v2

The exported standalone-library `bool` ABI changed from `uint8_t` to C
`_Bool`, with generated-header type `vo4_bool` (`bool` in C++) and ABI version
`0x00020000` (major 2). Fresh Windows x64 and WSL Linux x86-64 compiler builds
passed `tests/fixtures/library_package_tests.py`: its dynamic C consumer
round-tripped true and false, C11 `_Generic` checks asserted the exact `_Bool`
parameter and result-pointer function type, and C++ header checks verified
`vo4_bool` and the C++ `bool` signature. It also checked ABI-version
compatibility and rejection, major-1/major-2 header conflict rejection,
context and existing export behavior, symbol isolation, failure preservation,
and provider cleanup paths. Windows required the harness's temporary
bundled-Clang target/sysroot/LLD configuration.

On Apple Silicon macOS, a fresh Apple Clang arm64 build passed
`run_macos_package_tests.py --compiler <fresh> --cc /usr/bin/clang --reference-cc /usr/bin/clang`.
Additional C11 and C++11 generated-header signature checks and linked/dynamic C
consumers passed for `_Bool` signatures, true/false values, ABI version
`0x00020000`, and rejection of the old major. At that time, C++ was
syntax-checked only. The separate generic fixture failure above does not
invalidate this platform-specific harness result, but it is not evidence that
the ELF-specific fixture is portable to macOS.

A subsequent fresh Windows x64, WSL Linux x86-64, and Apple Silicon macOS run
linked and executed the C++11 consumer against the generated shared library.
It checked the ABI version, integer and `bool` calls, string-buffer release,
exception reporting, and context destruction. Windows and Linux used
`library_package_tests.py`; macOS used `run_macos_package_tests.py`.
These checks do not establish full platform support or certify the C ABI.

The standalone library fixture also exercises unmanaged mixed-layout struct
values and copy-in `c_in` struct pointers using C and C++ clients, including
input/result aliasing, invalid nested `char4`, null input, exceptions and
private-helper name collisions. It passed on Windows x64 with bundled Clang
clients and WSL Linux x86-64 with GCC/G++ clients. Independent Tester also
ran a fresh native Apple Silicon build and `run_macos_package_tests.py`, plus
separate Clang C11 and Clang++ C++11 struct consumers in an isolated snapshot;
these passed without a struct-specific sanitizer run. This slice does not
cover owned nested collections.
The mutable `c_inout` slice has also been exercised by the standalone C and
C++ clients on Windows x64, WSL Linux x86-64, and an isolated Apple Silicon
snapshot; the allocation/fatal cleanup probe checks that its caller-owned
struct remains unchanged on failure. These are focused checks, not sanitizer
coverage or certification of the aggregate ABI.

The frozen `tests/fixtures/abi_v2` package, generated major-2 header, and
C/C++ client expectations additionally test old-header clients against fresh
libraries on Windows x64, WSL Linux x86-64, and Apple Silicon macOS (arm64).
The fixed header checks 64-bit pointer and `size_t` widths, status values,
struct layouts, and representative scalar, buffer, exception, cleanup, and
context-poisoning behavior. The version probe rejects a missing version
symbol and major 1 or 3, while accepting a higher minor in major 2. A
temporary package with the same version and symbols but intentionally changed
behavior verifies that both linked clients detect a mismatch. The clients
exercise a representative package contract, not every possible C signature.
Application developers may separately change their own export names,
signatures, and behavior; a matching library ABI version does not guarantee
application-level compatibility.

The package fixtures now add an end-to-end additive replacement check on
Windows x64, WSL Linux x86-64, and Apple Silicon macOS. Each fixture builds
the frozen-v2 package and a second build of that same package with one
additional, separately named export. It links the frozen C and C++ client
executables once against an isolated deployment of the first library, runs
both, exits those processes, replaces only the deployed library, verifies its
bytes and added export, and reruns the exact same executable files. SHA-256
checks ensure neither executable changed between runs. A separate test-only
helper object, linked into each executable once, observes the image containing
the imported ABI-version function from inside that process (`GetModuleHandleExW`
on Windows; `dladdr` on Linux/macOS). It reports the loaded image path and whether
the additive symbol resolves to that same image; the harness requires the canonical
isolated deployment path and the expected symbol absence/presence before/after
replacement. A Windows regression builds a DLL with a real forwarded additive
export and verifies that resolution into another DLL is not counted as same-image.
The POSIX probe uses `RTLD_NOLOAD`, not a load of the expected
library. The frozen client source and header are unchanged. The frozen client
checks cover scalar and string/buffer calls, void results, errors, fatal
status, cleanup, and destroy-only poisoned-context behavior. The major-version
rejection checks and deliberately behavior-incompatible negative control
remain in place.

The Windows fixture places the DLL beside the clients and replaces it only
after their processes exit; Linux uses a deployment-local
`LD_LIBRARY_PATH`; macOS links an explicit `@rpath` to the isolated deployment.
An intentional wrong-search control reruns both unchanged executables with a
child-only search path to the original build (`LD_LIBRARY_PATH`,
`DYLD_LIBRARY_PATH`, or Windows `PATH`). On Windows only, the deployed DLL is
temporarily moved aside because application-directory lookup precedes `PATH`;
it is restored in `finally`. The control requires successful client behavior
and in-process evidence of the original image with no additive symbol, then
requires the deployment-path assertion to reject it. Loader errors or ordinary
application failures cannot satisfy this control. Both clients must subsequently
pass again against the deployed replacement. No preload or global loader/tool
configuration changes are used.
Those additive-upgrade checks use two builds of the current compiler to
simulate a library release. By themselves they do not compare libraries
generated by different compiler revisions, advance a real minor version, or
certify the ABI. Application-specific signature, name, and behavior
compatibility still needs its own contract and validation; callbacks,
concurrency, and isolation are not part of this step.
This focused run passed with a fresh compiler and
`library_package_tests.py` on Windows and WSL Linux, and with a fresh compiler
and `run_macos_package_tests.py` on an isolated Apple Silicon source snapshot.

#### Historical compiler cross-generation probe

The separate, opt-in `tests/fixtures/abi_cross_generation_tests.py` compares
two caller-supplied compiler binaries for the frozen representative package.
**It does not verify either binary's source or revision.** The required
`--acknowledge-unverified-provenance` flag acknowledges that the revision and
compiler origins are caller-supplied, unverified metadata. Its local Git checks
inspect candidate sources, not how either executable was built. Different
compiler or library hashes do not prove provenance: even a current compiler
with an appended byte can pass. Ordinary suite runs do not invoke this lane or
perform its Git checks. The opt-in lane reads local Git metadata only; it does
not fetch or require network access. The ordinary README build/test commands do
not need Git or network access for these ABI checks.

Separately, the documented manual historical comparison used commit
`4218f7d4e18f711a4690970a803991694fd26f67` (`Fix: add C interopt`). That
revision's source contains the ABI major 2 marker, and its
`compiler/src/codegen/c/emit_c.c` differs from the current worktree source.
The later source adds native-C generation checks and release-thunk emission;
this makes the comparison a real code-generation change, but does not imply
that the historical compiler implemented every current inbound native-FFI
feature.
For each target in the recorded manual runs, both binaries were built separately: the historical compiler
from a local `git archive` of that exact commit, and the current compiler from
the current worktree. Independent Tester also performed a genuine documented
comparison and confirmed Windows, WSL and Mac behavior on the then-final code.
That manually established build provenance is separate from the generic
script's guarantees. The lane prints candidate source and compiler artifact
hashes and rejects equal compiler artifacts or candidate sources failing the
ABI-major/source-difference checks; none of those checks links a binary to source.
The historical and current emitter source SHA-256 values were
`bbec3e70119398aa31190969630f6d8ae4a893236451f0d5ff3475a9919bd261` and
`4428284b65580b37f031c20b357e0af505ccc06dfb4beb288a09236e19c42d32`.

On each platform, this lane builds the identical frozen package separately
with both compilers, checks the exact `0x00020000` runtime version, the
major-version rejection controls, and equality of the two libraries' export
sets. It compiles the frozen C11 and C++11 clients once against the supplied old-compiler
library in a private deployment, then runs those exact executable bytes again
after replacing only that library with the current compiler's output. Each
process reports the actual in-process library image containing the imported
version function; SHA-256 checks ensure the old clients remain byte-for-byte
unchanged. Both generated-library artifacts differed in the recorded manual
runs; this difference is not provenance evidence. To repeat those manual
steps, first build binaries on the
target OS from the specified archive and current worktree respectively. Make
`<scratch>/oldsrc`, `<scratch>/oldbin`, and `<scratch>/currentbin` under a
private temporary directory, then extract the historical sources:

```text
git archive --format=tar --output=<scratch>/old.tar 4218f7d4e18f711a4690970a803991694fd26f67
tar -xf <scratch>/old.tar -C <scratch>/oldsrc
```

On Linux or macOS build each compiler separately with that host's Clang:

```text
python3 <scratch>/oldsrc/scripts/build.py --clang <clang> --output <scratch>/oldbin/vo4c
python3 scripts/build.py --clang <clang> --output <scratch>/currentbin/vo4c
```

On Windows, point each build at the same installed LLVM/MinGW bundle and use
separate output directories:

```text
python <scratch>/oldsrc/scripts/build.py --llvm-root <llvm-mingw-bundle> --output-dir <scratch>/oldbin
python scripts/build.py --llvm-root <llvm-mingw-bundle> --output-dir <scratch>/currentbin
```

Then run:

```text
python3 tests/fixtures/abi_cross_generation_tests.py \
  --repo <local-repository> \
  --old-revision 4218f7d4e18f711a4690970a803991694fd26f67 \
  --old-compiler <historical-vo4c> \
  --current-compiler <current-worktree-vo4c> --cc <target-clang> \
  --acknowledge-unverified-provenance
```

On Windows use `python`, and provide `--sysroot <mingw-sysroot>`. The compiler
builds must each be made for the host being tested; an old header or foreign
target binary is not a substitute. Windows x64, WSL Linux x86-64, and the
authorized Apple Silicon macOS host passed the recorded manual comparison.
The originally recorded historical/current compiler artifact SHA-256 values
below identify those artifacts, not their source provenance:

| Target | Historical compiler | Current compiler |
| --- | --- | --- |
| Windows x64 | `83331ac50c71aa1e56ebe52fa18448b7615d35f61e6452fbaaa30f191996a3e7` | `21ff2968ef226c0c9b5a4dc3bfd9ca15d58fcf9097111b9fc7e7b62115f13090` |
| WSL Linux x86-64 | `e2ede8145f8638d11c0e8c9e0f4a2e339d954147133809c3209578af905488f9` | `ca47bc46648514f88a2c07da27d9d0ebaaab8fe2ab830ebe4dbbe4d0d0dd3f79` |
| Apple Silicon macOS | `9bcafb2ca06dc600e1d9d0696e4a41f1852193267491376247b4caac3a5ed3e5` | `54223c3ed4daf1f2747e45b47ef7849a2f0dcf9b46356153a7246f78bcbb4609` |

The opt-in regression `tests/fixtures/abi_cross_generation_provenance_tests.py`
takes `--compiler <current-vo4c> --cc <target-clang>` (and Windows `--sysroot`),
copies the compiler to private scratch and appends a byte, then verifies that
the lane requires acknowledgement, rejects identical compiler artifacts, and
that a successful comparison reports
unverified origins rather than certifying the impostor's revision.
Windows copies the compiler's adjacent LLVM/MinGW bundle into that scratch
directory. This regression passed on Windows using the existing `dist/vo4c.exe`,
on WSL with a fresh compiler, and in the final documentation review on the
authorized Apple Silicon Mac with a fresh compiler built in an isolated local
Git checkout. On each target, the lane rejected missing acknowledgement and
byte-identical compiler artifacts, then passed its appended-byte impostor only
with explicit acknowledgement; C and C++ frozen clients passed against both
generated libraries. This is not compiler-source provenance proof, a new
genuine historical-build comparison, or a full-suite result.

This is focused evidence for one compiler revision, one unchanged package/API,
and these target environments only. It does not certify
all signatures or future versions, and says nothing about an app changing its
own exports or behavior. The application author owns that compatibility
contract. Callbacks, concurrency, and isolation remain out of scope; poisoned
contexts remain destroy-only.

The loaded-image assurance fix was also checked with the focused
`tests/fixtures/abi_upgrade_tests.py` lane on Windows x64, WSL Linux x86-64, and
the authorized SSH Apple Silicon Mac using an isolated source snapshot and
own-scratch cleanup. All three passed both clients' original, replacement,
wrong-search rejection, and restored-deployment runs, plus the version and
behavior-incompatible controls. Windows used the existing `dist/vo4c.exe`;
Linux and macOS built fresh compilers. The focused command is
`python3 -B tests/fixtures/abi_upgrade_tests.py --compiler <vo4c> --cc <clang>`;
on Windows use `python` and add `--sysroot <mingw>`. Its private Windows Clang
copy/config does not modify the shared toolchain. This rerun was not a rerun of
the full package harnesses or an independent testing-stage review.

The Windows x64 and WSL Linux x86-64 focused package checks were independently
rerun after the successful-void and poisoned-context fixes. The implementation
rerun also passed on Apple Silicon macOS; Independent Tester separately
confirmed Windows and WSL and the real-forwarder check, but did not report an
independent Mac rerun. In this final review, an isolated source snapshot was
therefore rerun independently on an authorized Apple Silicon macOS host; it
passed the focused C and C++ original, additive
replacement, wrong-search rejection, and restored-deployment controls.
No sanitizer, full-suite, or 32-bit result is claimed. These checks do not
certify every signature, environment, or platform; the compiler ABI remains
experimental and does not promise universal ABI stability.

The 17 C integer aliases documented in the [syntax contract](../design/syntax.md#initial-c-interoperability-milestone)
were freshly built with the platform's Clang toolchain and checked on Windows
x86-64 (bundled Clang), WSL Linux x86-64 (Clang/LLD 21.1.8), and native Apple
Silicon macOS (Apple Clang 21). On each platform,
`native_integer_tests.py` passed its integer-boundary, native-call,
allocation-failure, and mismatched-header checks; `external_declaration_tests.py`
passed all 57 declaration, visibility, and rejection cases. The native-header
harnesses also passed: Windows `native_header_tests.py` reported 13 rejection
cases; Linux `run_linux_native_header_tests.py` passed with 11 allocation
failures; macOS `run_macos_native_headers_tests.py` passed header checks,
provider validation, and the dylib suite. The changed Windows package fixture
and examples passed, including a DLL round-trip of `SIZE_MAX`. The Windows
header harness used a temporary Clang configuration selecting the bundled GNU
target, sysroot, and LLD; this is a harness setup detail, not a separate
compiler installation claim.

The focused checks verified exact C declarations and header types, target
limits, unsigned maxima, native calls, rejection before the call for invalid
arguments, and fatal cleanup on unsupported or unrepresentable results. On
the tested Windows target, C `long` is 32 bits; on tested Linux x86-64 and
Apple Silicon macOS it is 64 bits. Plain C `char` is signed on these tested
targets, but its signedness remains target-dependent and it is not Vo4
`char4`. `c_size_t` round-trips the full `uint64` range including `SIZE_MAX`
on the tested 64-bit targets. The wider-result case simulates a value above
`UINT64_MAX` with `unsigned __int128`, exercising conversion and fatal cleanup;
the `c_int` result guard is also simulated with a wider result and verifies
fatal cleanup after the native call and exactly-once resource release. The
width-guard tests also simulate wider integer limits. Neither is evidence from
a real wider target or execution of the wider-target guard branch.
No 32-bit or greater-than-64-bit target was tested. These focused checks are
not full platform-suite passes or C ABI certification; other nullable C
boundaries, callbacks, broader exported struct pointers/arrays, general ownership
transfer beyond the typed `c_owned`/`c_owned_out` forms and the explicit
`NativeResource` transfer policies, automatic owned-string conversion, and
other incomplete interop work remain as described above.

Fresh current-worktree compiler builds passed `native_struct_value_tests.py`
on Windows x64, WSL Linux x86-64, and native Apple Silicon macOS. The fixture
exercises imported struct arguments and results, including mixed integer and
floating-point layouts, copy/evaluation order, header mismatches, invalid
returned `char4` fields, fatal cleanup and library context poisoning. The
platform native-header harness and the related `char4`, fixed-width and C
integer struct fixtures also passed on each platform. Linux used Clang for
the by-value fixture; macOS used Apple Clang and its header harness omitted
optional `--lld` checks. Windows used the bundled Clang/MinGW toolchain with
the harness's temporary probe configuration. These focused results are not
full-suite passes, ABI certification, or evidence for exported struct ABI.

### Nested by-value C structs

The nested struct fixture passed on Windows x86-64, and the native-header
harnesses including it passed on WSL2 Linux x86-64 and Apple Silicon macOS.
It exercises nested by-value arguments and results, aliased borrows, exact
nested type checks, and invalid nested `char4` in mutable borrows and returned
values. Its library cases check `VO4_FATAL`, unchanged output, and release of
the native owner; a simulated wider-than-64-bit result guard also checks
release after the call. The guard is forced in generated C, not tested on
real wider hardware. The fixture has no allocation-failure sweep.
These are focused results, not full platform or ABI certification: bare-metal
Linux, 32-bit, and real wider-than-64-bit targets were not tested in this
verification. See the [contract](../design/syntax.md#scoped-pointers-to-c-structs).

Fresh compiler builds and focused native-header runs also exercised all 17
aliases as C struct fields on Windows x86-64, WSL Linux x86-64, and native
Apple Silicon macOS. The field fixture checked construction, reads, writes,
mutable borrows, target limits, unsigned maxima, header mismatch rejection,
nullable rejection, and allocation failures. The fixed-width struct and
`char4` field fixtures passed on all three; the latter checks aliased mutable
borrows, invalid post-call scalars, and cleanup. Header checks compare member
types, offsets, size, and alignment, subject to the omitted-member limits in
the [struct contract](../design/syntax.md#scoped-pointers-to-c-structs).
The final focused run freshly built the compiler and passed
`native_integer_tests.py`, `external_declaration_tests.py`,
`native_struct_c_integer_tests.py`, `native_struct_char4_tests.py`, and
`native_struct_integer_tests.py` on all three platforms. The `c_int` result
width simulation passed on each platform, including the exact single-wrapper
check and cleanup after the native call. The native-header harnesses passed:
Windows reported 13 rejection cases, Linux reported 11 allocation-failure
cases, and macOS reported 18 allocation-failure cases. These focused runs do
not certify the C ABI, and wider targets remain unsupported; the syntax
contract documents the remaining wider-field-write limitations.

### Exported Vo4 struct values

The Windows x64 and WSL Linux x86-64 standalone-library package suites passed
generated C and C++ consumers for exported unmanaged Vo4 structs by value,
including nested structs and mixed `float`/integer/`double`/`bool` layouts.
Both checked header size, alignment and offsets, argument/result round trips,
nested `char4` validation, and unchanged output on invalid input. The
Windows suite used bundled Clang/MinGW for the library and consumers. WSL built
the library with Clang and compiled the C client with GCC and the C++ client
with G++, directly exercising mixed-compiler aggregate calls on that target.
The existing major-2 frozen C and C++ ABI clients also passed in both suites.
The [package suite](../../tests/fixtures/library_package_tests.py) also
exercised the implemented non-null `c_in` and `c_inout` struct-pointer forms:
copy-in, successful copyback, exception-failure output preservation, null
rejection, aliased read-only/mutable inputs, and overlapping mutable-output
rejection. The [staging regression](../../tests/fixtures/library_stage_tests.py)
additionally passed an optimized Windows Clang `-O2` shared-image run of its
caught, nested-catch, and uncaught `c_inout` cases. On WSL, the actual
`c_exports_structs.vo4` generated shared image and its separate C and C++
consumers passed with `-O2 -fsanitize=address,undefined`; Linux leak detection
was enabled. This sanitizer run covered the image and consumers, not the
compiler.

These are focused results, not ABI certification. The expanded standalone
library fixture now covers `c_array` and `c_array_inout` for primitive values
and unmanaged structs (including nested structs), with separate C and C++
clients. Windows x64 and WSL Linux x86-64 package runs checked null versus
present-empty inputs, null/length and overflow rejection, primitive and struct
copyback, exceptions and changed-length failure, nested `char4` rejection,
unchanged outputs on errors, and overlapping mutable-output rejection. The
Windows staging lane also passed allocation-failure sweeps. WSL ran the actual
generated shared image at `-O2` with ASan/UBSan/LSan, including array and
struct-array staging. On Apple Silicon macOS, the user ran a fresh compiler
build and `run_macos_package_tests.py`, including allocation-failure staging
and an optimized shared-image check, then built a separate struct-export
library and ran the C and C++ struct-and-array consumers. All passed; this
macOS run did not enable sanitizers. These focused results do not cover dynamic
nested collection handles/results, string array elements at that time, or
ownership-bearing struct results. Arbitrary struct pointers outside the
annotated `c_in`/`c_inout` forms remain unsupported.

An additional Windows x64 check with a fresh compiler build exercised the new
`c_array_out` ownership path in a generated DLL. C11 and C++11 consumers
compiled against its typed header; separate dynamically loaded C and C++
clients ran array creation, nested struct data, empty and exceptional results,
overlap rejection, wrong-context/double/stale release, a fatal call followed
by release while the context was poisoned, `VO4_BUSY` destruction with live
arrays, and final context destruction/unload. An optimized generated-image
allocation-injection probe swept failures through multi-array staging and
verified unchanged outputs and zero outstanding allocations after cleanup.
Independent Tester also ran the `c_array_out` C and C++ clients on WSL
Linux x86-64, compiling them with GCC/G++ against a Clang-built library.
Those Windows and WSL output checks were not output-specific sanitizer runs.
The earlier user-reported macOS C/C++ array checks cover the then-existing
array-parameter ABI only.
The additive array-output symbols advance generated library headers/runtime
versions to ABI `0x00020001`; frozen ABI `0x00020000` clients require the same
major and remain compatible with a library reporting the newer minor.

The string-array increment has focused Windows x64 C/C++ generated-DLL checks
and WSL Linux x86-64 C/C++ generated-shared-image checks with
ASan/UBSan/LSan, including allocation-failure sweeps. These are not an
independent review or a certification of array inputs. String array exports
report ABI `0x00020002`; mutable string-array copyback remains unsupported.

For the narrow nested int32 row increment, Independent Tester reported passing
the Windows x64 standalone package suite, including frozen clients and
allocation sweeps; WSL Linux x86-64 package checks using GCC/Clang, nested
C/C++ consumers, and an allocation probe with ASan/UBSan/LSan; and macOS
arm64 package checks and nested C/C++ consumers and allocation probe with
ASan/UBSan (LSan disabled). These are focused results, not full platform
suites or proof of leak freedom. See the
[nested export contract](../design/syntax.md#c-library-exports) and its
[fixtures](../../tests/fixtures/c_export_nested.vo4).

The earlier optimized regression for ordinary locals across caught exceptions
has been addressed for eligible unmanaged bindings by using durable generated
frame storage. The updated staging fixture verifies caught and nested-catch
local values in an actual `-O2` shared image; the WSL sanitizer run also covers
that image. This is focused evidence, not proof for every managed value or
exception-unwinding path.

Earlier focused details remain useful context: on WSL Linux with Clang/LLD
21.1.8, native library/provider checks passed with 22 allocation-failure
cases, and the baseline `native_struct_integer_tests.py` passed across the
three platforms. The specific counts and harness scopes differ between runs;
none establishes cross-platform ABI certification or proves leak freedom.

### Native pointer fields in C structs

Fresh compiler builds on Windows x64 (bundled Clang/MinGW), WSL Linux x86-64
(Clang/LLD with GCC probes), and native Apple Silicon macOS (Apple Clang)
passed `native_struct_pointer_tests.py`, `native_struct_tests.py`,
`native_struct_c_integer_tests.py`, `native_struct_char4_tests.py`, and
`native_struct_value_tests.py`. Each platform's native-header harness also
passed; the macOS run did not enable optional `--lld` checks.
The pointer fixture checks actual `void *` and `const void *` header member
types and mismatches, null and non-null reads and writes, repeated aliased
`c_in`/`c_inout` borrows, and rejection of unsafe pointer conversions and
ordinary class/struct pointer fields. It checks temporary-file cleanup, not
a pointer-field-specific allocation-failure sweep. Header harness allocation
probes cover their own paths. These are focused results, not full-suite
passes, a leak-freedom proof, or C ABI certification. Other targets were not
tested in this run.

### Borrowed `cstring` fields in C structs

Fresh Windows x64, WSL Linux x86-64, and native Apple Silicon macOS compiler
builds passed `tests/fixtures/native_struct_cstring_tests.py` and each
platform's native-header harness. The fixture accepts the exact C
`const char *` field and rejects `char *`, `const void *`, `void *`, and
`const unsigned char *`; it also rejects redundant `cstring?` and use as an
ordinary managed field. It checks default/null values, preservation of the
`NativeConstPtr` value, a bounded UTF-8 copy from provider storage with static
lifetime, and repeated aliased `c_in`/`c_inout` calls that update the field.
The fixture compiles its C provider directly into its test executable; it does
not test a cstring-field provider delivered as a package archive or dylib.

The bounded-copy runtime behavior was separately checked by
`native_borrowed_string_tests.py` on all three platforms, including null,
unterminated and invalid UTF-8 data, unsafe/type rejections, borrowed lifetime,
and 19 injected allocation failures. The field-specific fixture itself has no
allocation-failure sweep. Windows used bundled Clang/MinGW and
`native_header_tests.py` with the harness-managed Clang configuration;
WSL Ubuntu x86-64 used Clang/LLD 21.1.8 with GCC probes and
`run_linux_native_header_tests.py`; native Apple Silicon macOS 27.2.1 used
Apple Clang 21.0.0 and `run_macos_native_headers_tests.py` (without optional
`--lld` checks). The Windows compiler used bundled Clang 23.1.5/MinGW.
These focused checks are not full-suite passes, C ABI certification, or proof
of leak freedom.

External native declarations have mappings for non-null fixed-width integers,
`bool` as C `_Bool`, and `float32`/`float64` as C `float`/`double`;
and non-null `char4` as C `uint32_t`. Standalone-library exports support
fixed-width integers and `char4`, with exported `bool` using C `_Bool` under
ABI major 2. This export ABI change does not alter imported external `bool`
semantics. The checks above do not establish every mapping or target ABI. See
[external declaration behavior](../design/syntax.md#initial-c-interoperability-milestone)
and the [C library export contract](../design/syntax.md#c-library-exports).

Focused `char4` checks cover non-null external parameters/results as C
`uint32_t`, valid scalar round trips, mismatched header types, and nullable
declaration rejection. An invalid external result in an application triggers
fatal cleanup and the diagnostic `VO4 invalid Unicode scalar from native
function`; when reached inside an exported-library call it returns
`VO4_FATAL`, performs cleanup, and poisons that context. Persistent exported
library tests also verify that invalid C arguments return
`VO4_INVALID_ARGUMENT` before Vo4 is entered, preserving result and error
outputs and allowing subsequent context use. These focused checks are not ABI
certification. Nullable `char4` boundaries remain unsupported.

Fresh focused runs of `native_struct_char4_tests.py`,
`native_struct_integer_tests.py`, and the platform native-header harness
passed on Windows x86-64, WSL Linux x86-64, and native Apple Silicon macOS.
The char4 fixture checks `uint32_t` fields, multiple and duplicate mutable
borrows, invalid scalars, fatal cleanup, allocation failures, and library
output preservation, poisoned contexts, and exact resource release counts.
The library test uses a COFF archive and DLL on Windows, an archive and `.so`
on Linux, and a provider dylib and `liblib.dylib` on macOS. The macOS header
harness was run without its optional `--lld` checks. These focused results
are not full-suite passes or ABI certification.

Scoped `extern "C" struct` fields now also accept Vo4 fixed-width signed and
unsigned integers mapped to the matching C `intN_t`/`uintN_t`, and `bool`
mapped to `_Bool`, alongside the existing `c_int`, `float32`, and `float64`
fields. The baseline fixed-width/bool field fixture passed on Windows, WSL
Linux x86-64 with Clang/LLD 21.1.8, and native Apple Silicon macOS. Linux
native-header coverage also passed including 11 allocation-failure cases;
separate Linux scratch probes confirmed negative constructor and assignment
checks and two allocation-failure cleanup cases.

The fixture was then expanded with persistent-constructor and
persistent-assignment owner checks, nullable-field rejection cases, and an
allocation sweep. This expanded fixture passed on fresh builds for Windows,
WSL Linux x86-64, and native Apple Silicon macOS. In each run, injected
allocation failures at attempts 1–4 were followed by success at attempt 5;
the sweep also exercised a failure after the native call. For that Linux
fixture, Clang used its default linker; the compiler itself was built with
Clang/LLD. The later exact-exit-status assertion was also verified on all
three platforms in the fresh runs above. These checks are not cross-platform
ABI certification or proof of leak freedom. See the
[scoped struct contract](../design/syntax.md#scoped-pointers-to-c-structs)
for validation and native-code obligations.

### Borrowed scalar results

The supplied final-verification report states that fresh Windows x64 compiler
builds passed `external_declaration_tests.py` and
`native_scalar_pointer_tests.py`, and fresh WSL Linux x86-64 and Apple Silicon
macOS builds passed their full native-header harnesses. The fixtures cover
null versus zero, scalar and alias limits, const and mutable signatures,
header mismatches, argument order, copies from staged scalar arguments and
temporary strings, invalid `char4`, fatal cleanup, allocation-failure sweeps,
and library context poisoning. Wider-than-64-bit limits were simulated, not
tested on a real wider target. Full platform suites were not run. These are
focused results, not C ABI certification; exact invocation details for this
final verification were not supplied. The established harness commands and
prerequisites are in the [root README](../../README.md).
See the [result contract](../design/syntax.md#borrowed-scalar-results) for
native lifetime and ownership obligations.

### Typed arrays, opaque pointers, and owned outputs

The current worktree has focused native fixtures for typed arrays,
type-erased pointers, and owned `T **` outputs. The typed-array suite checks
signed/unsigned fixed-width values, `float32`, `float64`, `char4`, `bool`, and
the 17 C integer aliases; staging and mutable copyback use exact C types.
Optional array parameters cover `null`, present-empty lists/buffers,
present-empty identity, bounds, and native non-retention. Header-backed native
struct arrays cover nested layout validation and char4 validation.

The opaque-pointer fixture checks `c_ptr T` and `const c_ptr T` results,
pointer identity, mutable/const pointer-to-pointer slots (including outer
slot-const qualification), multi-level const, opaque incomplete C tags, exact
native-header types, and unsafe `copyToBuffer`/`copyFromBuffer` operations.
Copy tests cover exact half-open ranges, NULL only with zero count, invalid
negative/overflowing/out-of-range arguments, overlap-safe behavior, and an
exception from an argument expression before any copy. Invalid ranges and
NULL with nonzero count take fatal cleanup rather than a catchable exception.
The fixture does not verify the caller's actual pointee type, pointee
contents, readable/writable bounds, or native lifetime after type erasure;
those remain unsafe caller obligations.

The owned-output fixture checks pre-registration, NULL and present handles,
matching typed release functions, duplicate-owner guards, multiple distinct
outputs, and once-only releases. It checks that status is returned unchanged
and ownership is registered on success and error status, and that all distinct
owned outputs are registered before later native conversion/copyback failure.
It also exercises exception/fatal cleanup and context poisoning. The binding
contract requires every C return path to leave each output NULL or a unique
handle matching the registered release; Vo4 does not assume C releases an
output on error. These checks preserve the explicit restriction against
general ownership transfer and `detach`; API-specific `NativeResource`
transfer policies are documented and tested separately above.

Native-header harnesses and 32-bit/real-wider-than-64-bit coverage remain
platform- and target-specific limitations; no full suite or ABI certification
is claimed. These fixtures provide focused evidence only; exact invocations
are recorded per platform below where independently verified.

### Conditional owned outputs

The owned-output fixture exercises independently predicated outputs for bool,
integer zero/nonzero and exact literal equality/inequality, and pointer
nullness. It checks matching and nonmatching slots (including deliberately
invalid nonmatching values), const output typing, aliases, owned factory
results, transfer interaction, fatal validation, and allocation-failure
cleanup. Matching outputs are registered immediately upon native return,
before fallible post-call work;
nonmatching slots are not read or included in alias checks. Existing
unconditional `c_owned_out` behavior remains separately exercised.

Focused Windows and WSL Linux x86-64 compiler builds passed
`native_owned_out_tests.py` and `native_transfer_outputs_tests.py`; the WSL
`native_transfer_outputs_tests.py --asan` run also passed. Its ASan probe is
limited to selected real-allocation library cases, not the complete test
matrix or all ownership paths. A fresh Apple Silicon macOS 27.2.1 compiler build
passed both fixtures using Apple Clang. That validation ran from an isolated
temporary copy with:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /tmp/vo4-cond-owned-ZCJ1cU/vo4c
python3 tests/fixtures/native_owned_out_tests.py --compiler /tmp/vo4-cond-owned-ZCJ1cU/vo4c --cc /usr/bin/clang
python3 tests/fixtures/native_transfer_outputs_tests.py --compiler /tmp/vo4-cond-owned-ZCJ1cU/vo4c --cc /usr/bin/clang
```

The temporary copy and build output were removed after the checks. The macOS
compiler build emitted warnings; both fixtures passed. These are
focused checks, not full platform suites, macOS ASan coverage, C ABI
certification, or proof of leak freedom.

### Scalar pointer borrows

Fresh Windows x64, WSL Linux x86-64, and Apple Silicon macOS compiler builds
passed `native_scalar_pointer_tests.py`. The fixture covers fixed-width signed
and unsigned values, `float32`/`float64`, `char4`, staged C `_Bool`, and all 17
staged C integer aliases; repeated-address alias identity; exact C pointee and
const-qualified header signatures (including rejection of `uint8_t *` for
`_Bool *`); rejected nullable, mismatched and non-local arguments; and rejection
of incompatible native pointee types borrowing one local. Alias borrows use
matching `int64`/`uint64` locals, target input-range checks, checked output
conversion and once-per-call mutable copyback. Tests also cover argument
evaluation before staging, void/value/struct-result calls, native resource
factories, post-call invalid-`char4` rejection, allocation failures, fatal
cleanup/resource release, output preservation and poisoned library contexts.
This verifies the focused `c_in`/`c_inout` scalar subset, not the complete C ABI.

The follow-up widening of matching non-null locals to nullable scalar pointer
parameters was checked separately on Windows with the updated scalar pointer
fixture. It covers both parameter orders, mixed const/mutable borrows, shared
identity, staged aliases and bool, validation and cleanup. This follow-up has
not yet been verified on Linux or macOS.

On 2026-12-17, fresh builds passed all five focused fixtures on each host:
`native_scalar_pointer_tests.py`, `native_integer_tests.py`,
`external_declaration_tests.py` (57 cases plus module checks),
`native_struct_char4_tests.py`, and `native_struct_value_tests.py`.
Windows x64 used bundled Clang 23.1.5/MinGW; WSL Linux x86-64 used Clang/LLD
21.1.8 and GCC 15.2.0 for the explicit C fixtures; the authorized native Apple
Silicon Mac used Apple Clang 21.0.0 on macOS 27.2.1. No source or test files
were edited for these runs.

Build commands were `python scripts/build.py` on Windows and
`python3 scripts/build.py --clang /usr/bin/clang --output <unique-scratch>/vo4c`
on Linux and macOS. For each of the four C fixtures, run
`python tests/fixtures/<name>_tests.py --compiler <fresh-compiler> --cc <cc>`
(use `python3` on Linux/macOS); the declaration fixture takes only
`--compiler <fresh-compiler>`, not `--cc`. Linux/macOS used
`VO4_CLANG=/usr/bin/clang`. Windows used the bundled Clang; its header/probe
run installed and restored the harness helper's temporary GNU-target,
MinGW-sysroot and LLD configuration.

All three platform native-header harnesses passed as well:
Windows `native_header_tests.py --compiler <fresh> --cc <clang> --clang <clang> --sysroot <mingw>`
(13 rejection cases);
Linux `run_linux_native_header_tests.py --compiler <fresh> --clang /usr/bin/clang --cc /usr/bin/gcc`
(11 allocation failures, including registered integer/struct/scalar dependencies);
and macOS `run_macos_native_headers_tests.py --compiler <fresh> --cc /usr/bin/clang --reference-cc /usr/bin/clang`
(native-header/provider/dylib checks and registered fixtures).
The macOS optional `--lld` checks and all full platform suites were not run.
No 32-bit or real wider-than-64-bit target was tested. Native code still must
honor constness and non-retention; staged copyback is not transactional, and
fatal conversion does not undo native side effects. See the
[exact implemented contract](../design/syntax.md#scoped-pointers-to-scalar-values).

Earlier fixed-storage pointer verification (before staged bool/alias support)
is retained below as historical focused evidence:

On Windows, a fresh build with
`python .\scripts\build.py --llvm-root .\dist --output-dir .\dist` passed `native_struct_tests.py`,
`native_scalar_pointer_tests.py`, `native_struct_value_tests.py`,
`native_struct_char4_tests.py`, `native_struct_c_integer_tests.py`, and
`native_struct_integer_tests.py`. `native_header_tests.py` also passed with the
bundled Clang's temporary GNU-target configuration and reported 11 rejection
cases.

On WSL Linux x86-64, a fresh build using Clang 21.1.8 passed those same six
fixtures. `run_linux_native_header_tests.py` passed, including 11 allocation
failures, and reran its native integer/struct/scalar-pointer dependencies.

On Apple Silicon macOS, a fresh Apple Clang build passed
`native_struct_tests.py`, `native_struct_value_tests.py`,
`native_scalar_pointer_tests.py`, `native_struct_char4_tests.py`,
`native_struct_c_integer_tests.py`, and `native_struct_integer_tests.py`.
The native-struct application package now checks `process.argumentCount()`
on macOS as well as Windows and Linux. The library test loads the bundle,
calls its exported value function and destroys the context. The fixture uses dylib providers on macOS. The
`run_macos_native_headers_tests.py` harness also passed native-header,
provider, dylib, and registered scalar-pointer checks; it was run without
optional `--lld` checks. macOS static archive linking remains unsupported.

No full platform suite was run for this verification. Windows, Linux, and
macOS support remains experimental and these focused checks are not ABI
certification. Nullable scalar `c_in`/`c_inout` parameters are implemented
and tested on those three hosts. The supported typed-array elements include
fixed-width integers, floats, `char4`, bool, all 17 C aliases, and
header-backed native structs; only `uint8[]` also accepts `NativeBuffer`.
Bool and aliases use staged exact-C-type storage; compatible array borrows
preserve identity and empty lists supply non-NULL pointers. Explicit `c_ptr T`
results and pointer slots, including opaque incomplete tags, are also
implemented. These declared opaque pointer forms do not add arbitrary
dereferencing or pointer arithmetic. See the [typed array contract](../design/syntax.md#typed-byte-array-pointers)
and [opaque pointer contract](../design/syntax.md#native-opaque-pointer-types).

Fresh compiler builds on Windows x64, WSL Linux x86-64, and Apple Silicon
macOS passed `native_buffer_tests.py` and `native_struct_char4_tests.py`.
The latter includes mutable `char4[]` validation, aliasing, empty lists,
factory ownership, allocation failures, and library fatal-context checks.
These focused runs do not establish ABI certification or leak freedom.

## Pico 2 RP2350 feasibility experiments

Pico 2 remains experimental, not a supported platform. The USB fixture has
not completed a verified on-device run. Its current
[`capture_serial.py` helper](../../tests/platform/pico2_usb_serial/README.md)
only inspects an existing raw file; it does not open or capture from a device.
Automated Windows capture was removed because COM-name identity can change
between lookup and open, and previous readers had worker teardown and
byte-loss/completeness problems. No replacement capture method is established.
Inspection cannot establish stream completeness or leak freedom.

A [historical native-buffer and allocation-failure firmware](../../tests/platform/pico2_usb_serial/README.md#pico-2-w-historical-buffer-and-allocation-failure-firmware)
was host-tested, cross-built for Pico 2 W, and copied once with user
authorization to a different user-identified Pico 2 W. The user reported
repeated four short flashes, consistent with that firmware's synchronous
Vo4/C byte-buffer round trip and tracked cleanup after one injected
generated-runtime allocation failure. Physical timing was not independently
measured. That observation describes the earlier image, not the current
expanded source probes. The current [separate allocation and cleanup
probes](../../tests/platform/pico2_usb_serial/README.md#current-source-isolated-buffer-allocation-and-cleanup-probes)
have been host-tested and cross-built for Pico 2 W; the reported 20 host tests
included one skip and seven Pico 2 W cross-builds succeeded. The temporary
first-allocation image was copied with user authorization after an
interrupted attempt of unknown outcome; the copy API returned without
error. The user reported repeated five short flashes, consistent with the
first-allocation check succeeding; physical timing was not independently
measured. The resize-failure image was also copied with user authorization;
the user reported repeated six short flashes, consistent with its check
succeeding. The finite-batch image was also copied with user authorization,
and the user reported repeated seven short flashes, consistent with the
finite 128-lifetime batch succeeding. The LED pattern does not continue
testing. These probes intercept generated-translation-unit
`malloc`/`calloc`/`free`; the failure-mode exit hook does not test actual Pico
process termination, `atexit`, or normal shutdown. They do not cover all SDK
or native allocations, prove leak freedom, or establish platform support.

A separate [Vo4-to-SDK interop self-check](../../tests/platform/pico2_usb_serial/README.md#pico-2-w-vo4-to-sdk-interop-self-check)
has been host-tested, cross-built for Pico 2 W, and copied once with user
authorization. The user reported repeated three short flashes, consistent
with successful return after generated Vo4 called a C bridge that calls SDK
timer and delay functions and checked the result. Physical timing was not
independently measured. This narrow test does not establish peripheral
support, general target ABI compatibility, or leak freedom.

A separate [earlier `pico2` GPIO-25 LED self-check](../../tests/platform/pico2_usb_serial/README.md#earlier-pico2-gpio-25-led-self-check-copied-once-success-not-observed)
has been built from generated Vo4 for `pico2`, with host positive and negative
checks, and copied once to the earlier user-identified board after uniquely matching
the device and UF2. The copy API returned successfully. The user later
reported not seeing the repeating double flash; whether the startup pulses
were seen or the board was replugged is unknown. A subsequent read-only
Windows inspection found no enumerated Pico USB device or RP2350 volume. This
does not establish the board's power or physical-connection state, or whether
the firmware was executing; this LED image disables USB and UART stdio.
Execution and fixture completion therefore remain unverified, not a pass. It
checks a specific weak-lifetime subset without USB capture:
weak expiration across `continue` and `break`, live weak reads, null-safe
assignment and coalescing, and the expected 3 iterations/sum 5. The actual
wrapper's startup and normal-success LED timings are documented with the
fixture.
The helper's local object is destroyed on return, but no surviving weak
reference observes it; function-return expiration is not tested.
Faults, stalls, and nonzero returns are INCONCLUSIVE/FAIL-NOT-PASS, not
distinct LED outcomes. Its host regression tests genuine Vo4 faults and a
Vo4 stall with controlled subprocess bounds, plus stubbed entry behavior;
the prepared firmware has no runtime timeout. The
self-check does not establish leak freedom, allocation-failure behavior,
static-owner cleanup, or full platform support. The one authorized copy is
not evidence of a physical run; do not treat it as a pass or as evidence of
leak freedom.

The earlier board's actual variant is unknown. The newly connected replacement
is a Pico 2 W: its LED uses CYW43, not GPIO 25, so the earlier non-W image
cannot validate its onboard LED. The [W heartbeat](../../tests/platform/pico2_usb_serial/README.md#pico-2-w-heartbeat-copied-onboard-led-flashing-reported)
was copied once with user authorization; the copy API returned without error.
The user reported seeing the onboard LED flashing after the heartbeat was
copied. This is a user-reported physical LED/heartbeat observation on this
Pico 2 W, not confirmation of the nominal 1-second cadence or a platform
support guarantee. The heartbeat is host-compiled C, not Vo4 execution, and
does not establish that Vo4 ran. With separate authorization, the W Vo4
self-check was copied once after artifact and unique BOOTSEL target checks;
the copy API returned without error. The user subsequently reported repeated
double flashes on the physical Pico 2 W, but did not confirm seeing the
initial startup pulses. The observation was not independently measured or
captured and makes no exact timing claim. It is consistent with self-check
success: the wrapper repeats double flashes only after `vo4_generated_main`
returns normally with zero following the checks; the single startup triple
can be missed. The generated source uses `VO4_RUNTIME_VALIDATE` and checks
scope weak expiration across `continue` and `break`, live weak reads,
null-safe assignment and coalescing, and 3 iterations with sum 5. This narrow
on-device self-check does not prove leak freedom, fault or allocation-failure
handling, static root cleanup, or full board/PIO support. A heartbeat is not
a Vo4 pass. Further flashing requires separate authorization.
The W and non-W wrapper use the same nominal startup and success flash pattern;
only the LED backend differs: `pico2_w` uses
`pico_cyw43_arch_none`/`CYW43_WL_GPIO_LED_PIN`, while `pico2` uses
`PICO_DEFAULT_LED_PIN`/GPIO 25. The W build used SDK 2.3.1 and the SDK-pinned
CYW43 driver commit `055d64274b014dd7b1c2fc94d26e8a18face7124` in a temporary
workspace; the supplied SDK and repository were not modified, and no W driver
source or firmware binary is vendored by this repository. Third-party licenses
and binary redistribution conditions must be reviewed before redistribution.

A Windows build-only experiment used the existing `dist\vo4c.exe` to emit C
for `examples\01_hello\main.vo4` and `examples\05_weak_references\main.vo4`.
The installed Pico SDK 1.5.1 could not configure `PICO_BOARD=pico2`: it
does not contain that board definition and defaults to RP2040. A separate
temporary checkout of Pico SDK 2.1.1 (commit
`bddd20f928ce76142793bef434d4f75f4af6e433`) configured for
`PICO_BOARD=pico2`, `PICO_PLATFORM=rp2350-arm-s` and linked three generated
programs: hello, weak references, and weak references with
`VO4_RUNTIME_VALIDATE`. No Vo4 runtime changes were needed for these builds.

The experiment used the installed SDK bundle's GNU Arm Embedded 10.3.1,
CMake 3.25.2 and Ninja 1.11.1. With the temporary SDK as `PICO_SDK_PATH`,
from the repository root, the essential PowerShell setup and C-emission
commands were:

```powershell
$workspace = Join-Path $env:TEMP 'vo4-pico2-feasibility'
New-Item -ItemType Directory -Force $workspace | Out-Null
$env:PICO_SDK_PATH = 'C:\path\to\pico-sdk-2.1.1'
$env:Path = 'C:\path\to\arm-toolchain\bin;C:\path\to\ninja;C:\path\to\pico-sdk-tools\cmake\bin;' + $env:Path
dist\vo4c.exe --emit-c examples\01_hello\main.vo4 "$workspace\hello.c"
dist\vo4c.exe --emit-c examples\05_weak_references\main.vo4 "$workspace\weak.c"
# Save the CMakeLists.txt shown below in $workspace before configuring.
cmake -S $workspace -B "$workspace\build" -G Ninja -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s -DPICO_NO_PICOTOOL=1 -DCMAKE_BUILD_TYPE=Release
cmake --build "$workspace\build" --target vo4_hello vo4_weak vo4_weak_validate
```

Replace the SDK and tools placeholders with the actual locations. The three
directories added to `PATH` must contain the bundle's Arm compiler, Ninja, and
CMake, respectively. In this example CMake is in the SDK tools bundle's
`cmake\bin` directory. Alternatively, leave CMake off `PATH` and use its
fully qualified executable path in both `cmake` commands. The workspace
`CMakeLists.txt` used for these commands is:

```cmake
cmake_minimum_required(VERSION 3.13)
include("$ENV{PICO_SDK_PATH}/external/pico_sdk_import.cmake")
project(vo4_pico C CXX ASM)
pico_sdk_init()

foreach(target IN ITEMS vo4_hello vo4_weak vo4_weak_validate)
    if("${target}" STREQUAL "vo4_hello")
        set(source hello.c)
    else()
        set(source weak.c)
    endif()
    add_executable(${target} ${source})
    target_link_libraries(${target} pico_stdlib)
    pico_add_extra_outputs(${target})
endforeach()
target_compile_definitions(vo4_weak_validate PRIVATE VO4_RUNTIME_VALIDATE)
```

The compiler and Ninja from the installed bundle were put on `PATH`.
Generated C was compiled with the SDK's `-mcpu=cortex-m33 -mthumb
-march=armv8-m.main+fp+dsp -mfloat-abi=softfp -mcmse -g -O3 -DNDEBUG
-ffunction-sections -fdata-sections`; linking used `nosys.specs`, the SDK
RP2350 default memory map, and section garbage collection.

The linked ELF map and binary gave the following byte counts:

| Program | Flash image | Static RAM | Heap minimum | Stack reservation |
| --- | ---: | ---: | ---: | ---: |
| Hello | 43,280 | 5,436 | 2,048 | 2,048 |
| Weak references | 41,688 | 4,548 | 2,048 | 2,048 |
| Weak + validation | 48,336 | 4,572 | 2,048 | 2,048 |

Flash counts are the address span through `__flash_binary_end`, including
initialized RAM's flash copy and padding; static RAM sums vector table,
`.data`, and `.bss`. The heap minimum is a linker reservation, not a heap
limit or measured usage; the stack is in scratch RAM. No dynamic heap or
stack high-water mark was measured.

These are compile/link results only, not a Pico support claim or evidence of
ownership correctness or leak freedom: cleanup, allocation failure, leak
checking, and validator behavior were not executed. TinyUSB was not initialized
in the temporary SDK checkout; the generated entry point does not initialize
Pico stdio, so output is not established. Picotool was disabled, so no UF2 was
produced or validated. Nothing was flashed or run on the connected board.
Runtime behavior, 32-bit edge cases, I/O, failure paths and other embedded
platforms remain unverified. RISC-V targets and other hardware were not tested.

### Follow-up: SDK 2.3.1 on Windows

The same generated examples were cross-compiled with the SDK at
`C:\Program1s\pico\pico-sdk-2.3.1` (its version file says 2.3.1; this
directory is not a Git checkout). The existing tool bundle at
`C:\Program Files\Raspberry Pi\Pico SDK v1.5.1` supplied GNU Arm Embedded
10.3.1 20210824, CMake 3.25.2 and Ninja 1.11.1. The preceding CMakeLists and
commands are reproducible with that SDK path and these PATH directories:

```powershell
$bundle = 'C:\Program Files\Raspberry Pi\Pico SDK v1.5.1'
$env:PICO_SDK_PATH = 'C:\Program1s\pico\pico-sdk-2.3.1'
$env:Path = "$bundle\gcc-arm-none-eabi\bin;$bundle\ninja;$bundle\cmake\bin;" + $env:Path
$workspace = Join-Path $env:TEMP ('vo4-pico231-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $workspace | Out-Null
dist\vo4c.exe --emit-c examples\01_hello\main.vo4 "$workspace\hello.c"
dist\vo4c.exe --emit-c examples\05_weak_references\main.vo4 "$workspace\weak.c"
# Save the preceding CMakeLists.txt in $workspace.
cmake -S $workspace -B "$workspace\build" -G Ninja -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s -DPICO_NO_PICOTOOL=1 -DCMAKE_BUILD_TYPE=Release
cmake --build "$workspace\build" --target vo4_hello vo4_weak vo4_weak_validate
```

All three linked successfully. The generated-C flags included
`-mcpu=cortex-m33 -mthumb -march=armv8-m.main+fp+dsp -mcmse
-mfloat-abi=softfp -ftls-model=local-exec -g -O3 -DNDEBUG
-ffunction-sections -fdata-sections`. These are **not** USB-enabled builds:
the SDK's `lib\tinyusb` is empty and CMake warned that USB support was
unavailable. The generated `main` does not initialize Pico stdio.

The ELF sections (`arm-none-eabi-size -A`) and linker symbols
(`arm-none-eabi-nm -n`) for these builds give the following bytes. Flash is
`__flash_binary_end - __flash_binary_start`, also equal to the `.bin` length;
static RAM is `.ram_vector_table + .data + .bss`. The minimum heap and
scratch-Y stack are reservations, not dynamic high-water measurements.

| Program | Flash span | RAM vector / data / bss | Static RAM total | Heap minimum | Stack reservation |
| --- | ---: | --- | ---: | ---: | ---: |
| Hello | 43,408 | 272 / 4,592 / 640 | 5,504 | 2,048 | 2,048 |
| Weak references | 41,824 | 272 / 3,704 / 640 | 4,616 | 2,048 | 2,048 |
| Weak + validation | 48,472 | 272 / 3,704 / 664 | 4,640 | 2,048 | 2,048 |

Flash starts at `0x10000000` and ends at `0x1000a990`, `0x1000a360`,
and `0x1000bd58`, respectively. The span includes the flash copy of
initialized data and alignment, not ELF debug sections.

For UF2, SDK 2.3.1's `pico_add_extra_outputs` invokes picotool for RP2350
post-processing and conversion; `PICO_NO_PICOTOOL=1` disables both. The
bundle's picotool 1.1.2 is RP2040-era, while this SDK requests picotool
2.3.0 or compatible. A separate build directory with the same flags **except**
`PICO_NO_PICOTOOL` fetched picotool 2.3.1 (tag commit
`2041936441b48a3cc53ae3da9e805229fe8f4e18`) and built it inside that
workspace with existing MSVC 19.52.37029, without libusb. The first build
failed with `No CMAKE_C_COMPILER could be found` and the corresponding CXX
error because the host MSVC environment was not initialized. Running the
build in the same `cmd.exe` process as
`call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"`
fixed it. The SDK's picotool fetch uses explicit `FetchContent_Populate`:
the attempted `-DFETCHCONTENT_FULLY_DISCONNECTED=ON` did **not** prevent the
download. No SDK submodule or system installation was modified. Host
picotool compilation emitted MSVC warnings.

With the same `$workspace`, SDK and PATH as above, the actual configure and
build commands were as follows. The first command can access the network and
place fetched picotool sources and its local installation under the build
directory, even with the disconnected flag:

```powershell
cmake -S $workspace -B "$workspace\build-uf2-probe" -G Ninja -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s -DFETCHCONTENT_FULLY_DISCONNECTED=ON -DCMAKE_BUILD_TYPE=Release
# The initial build without the MSVC environment failed as described above.
$cmd = 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build "' + $workspace + '\build-uf2-probe" --target vo4_hello vo4_weak vo4_weak_validate'
& $env:ComSpec /c $cmd
Get-ChildItem "$workspace\build-uf2-probe\vo4_*.uf2" | ForEach-Object {
    & "$workspace\build-uf2-probe\_deps\picotool\picotool.exe" info -a $_.FullName
}
```

The resulting `vo4_hello.uf2`, `vo4_weak.uf2`, and `vo4_weak_validate.uf2`
were 87,552, 84,480, and 97,792 bytes, respectively. Local
`picotool info -a <file.uf2>` identified each as `rp2350-arm-s`, RP2350,
ARM Secure, SDK 2.3.1, board `pico2`, with matching flash start/end and an
image definition. This is offline file inspection, not proof of boot or
board compatibility. These are build-only sample UF2s, **not an
observability/cleanup test artifact ready for use**; no firmware was flashed.

A future explicitly test-only image would need a wrapper that initializes
stdio and reports an unambiguous start, expected sample output, completion,
and failures; for UART the Pico 2 board defaults are UART0 TX GP0, RX GP1,
115200 baud. Use a suitable 3.3 V serial adapter and common ground, not 5 V.
USB serial requires a separately provisioned TinyUSB and a USB-enabled build;
it was not tested here. For meaningful cleanup evidence, instrument generated
allocation calls (including failure and realloc semantics), track live
blocks/bytes and invalid frees, exercise normal and injected-failure paths,
and report after static cleanup as well as on fatal exits. Include deliberate
leak/double-free and allocation-failure self-tests so missing output or a
stopped device cannot count as success. The SDK itself wraps allocator symbols,
so a probe must avoid conflicting linker wraps or accidentally counting SDK
allocations as Vo4 allocations. `VO4_RUNTIME_VALIDATE` is useful additional
evidence but is not a leak detector. UART/SWD setup, runtime output, cleanup,
failure handling and heap/stack peaks remain unverified, and any flashing
requires explicit user approval.

### Follow-up: external TinyUSB and USB-serial test image

The supplied source tree at
`C:\Program1s\tinyUSB\tinyusb-0.21.0` reports TinyUSB 0.21.0 in
`src\tusb_option.h` and includes `hw\bsp\rp2040`, which SDK 2.3.1's
TinyUSB CMake integration requires. The SDK's `src\rp2_common\tinyusb\CMakeLists.txt`
documents `PICO_TINYUSB_PATH` as the supported external-source option; it
defaults to `lib\tinyusb`. The SDK `lib\tinyusb` directory is empty. The
provided SDK directory is not a Git checkout, so its TinyUSB submodule's
recorded commit cannot be inspected and no comparison to a pinned SDK revision
is claimed. SDK 2.3.1 and the supplied TinyUSB sources were not modified.

Added `tests\platform\pico2_usb_serial` as reproducible build boilerplate.
`stdio_wrapper.c` is the C program entrypoint: it initializes SDK stdio and
calls the C entrypoint generated from
`tests\runtime\weak_lifetime\weak_cleanup.vo4`. CMake renames only that generated
source's `main` to `vo4_generated_main`, enables `VO4_RUNTIME_VALIDATE` only
for it, links `pico_stdlib`, enables USB stdio, and explicitly disables UART
stdio. This is a USB CDC serial build, not a UART fallback.

The build sets `PICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=-1`, which makes SDK
USB-stdio initialization wait indefinitely for a host CDC connection before
the wrapper emits its first message. A future device run would need a host
connection before the image emits output; the current helper cannot provide
one. The CMake boilerplate does not encode this timeout itself: it is
supplied on the configure command line for this probe.
With the provided Windows paths and the existing Pico SDK tool bundle, the
build steps are:

```powershell
$bundle = 'C:\Program Files\Raspberry Pi\Pico SDK v1.5.1'
$env:PICO_SDK_PATH = 'C:\Program1s\pico\pico-sdk-2.3.1'
$env:Path = "$bundle\gcc-arm-none-eabi\bin;$bundle\ninja;$bundle\cmake\bin;" + $env:Path
$workspace = Join-Path $env:TEMP 'vo4-pico231-1c37a50847dd4d91bacb13902f27ac29'
$generated = (Join-Path $workspace 'weak-cleanup-usb-generated.c').Replace('\','/')
dist\vo4c.exe --emit-c tests\runtime\weak_lifetime\weak_cleanup.vo4 $generated
cmake -S tests\platform\pico2_usb_serial -B "$workspace\build-usb-serial" -G Ninja `
  -DVO4_GENERATED_C="$generated" -DPICO_BOARD=pico2 -DPICO_PLATFORM=rp2350-arm-s `
  -DPICO_TINYUSB_PATH='C:/Program1s/tinyUSB/tinyusb-0.21.0' `
  -DPICO_STDIO_USB_CONNECT_WAIT_TIMEOUT_MS=-1 `
  -DPICOTOOL_FETCH_FROM_GIT_PATH="$workspace\build-uf2-probe\_deps" `
  -DCMAKE_BUILD_TYPE=Release
$cmd = 'call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul && cmake --build "' + $workspace + '\build-usb-serial" --target vo4_pico2_usb_serial'
& $env:ComSpec /c $cmd
```

`PICOTOOL_FETCH_FROM_GIT_PATH` reuses the already built SDK-compatible picotool
in the earlier temporary workspace, avoiding another download. The output
`build-usb-serial\vo4_pico2_usb_serial.uf2` was produced and inspected with
that picotool; the SDK reported the external TinyUSB path as active during
configure. The artifact's concrete sizes and metadata are recorded in the
build record below; no board was flashed.

The picotool cache option is optional. On a fresh checkout, omit
`PICOTOOL_FETCH_FROM_GIT_PATH` to let SDK 2.3.1 use its normal CMake picotool
resolution (which may fetch picotool), or set it to a common directory that
already contains a compatible locally built picotool. The cache directory is
not part of the USB/TinyUSB build requirements. The supported USB source
selection is `PICO_TINYUSB_PATH`; a user working outside this Windows
machine should replace the SDK, tool-bundle, TinyUSB, and workspace paths
rather than copying the temporary absolute paths as requirements.

The generated UF2 is
`%TEMP%\vo4-pico231-1c37a50847dd4d91bacb13902f27ac29\build-usb-serial\vo4_pico2_usb_serial.uf2`
(128,000 bytes; SHA-256
`53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`).
Picotool 2.3.1 identified the family as `rp2350-arm-s`, target RP2350,
ARM Secure, SDK 2.3.1, board `pico2`, and feature `USB stdin / stdout`.
Its binary span is `0x10000000`–`0x1000f838` (63,544 bytes); the UF2 remains
128,000 bytes. ELF static RAM is 7,104 bytes
(`.ram_vector_table` 272 + `.data` 4,656 + `.bss` 2,176); linker heap
minimum and scratch-Y stack reservations are 2,048 bytes each. These are
static/linker measurements, not runtime high-water measurements.

The corrected UF2 was rebuilt with the same Pico SDK 2.3.1, external TinyUSB
0.21.0 source tree, and locally built picotool 2.3.1 described above. Picotool
inspection is file metadata only; no firmware was flashed or run.

The expected USB console sequence is:

```text
VO4_USB_TEST_BEGIN: weak_cleanup regression fixture
Expected Vo4 output:
true
true
2
true
3
0
VO4_USB_ENTRY_RETURNED_ZERO
```

`VO4_USB_ENTRY_RETURNED_ZERO` says only that the generated entrypoint returned
zero; it does not assert that fixture output was correct or that the test
passed. The nonzero counterpart is `VO4_USB_ENTRY_RETURNED_NONZERO: <code>`.
A valid fixture result would require the exact output above and zero marker,
with stream completeness independently established. Complete but different
fixture output is a failure, even when the zero marker appears. A nonzero
marker is a failure. Missing or incomplete output, a missing zero marker, or
unverified stream completeness is inconclusive; do not infer success from
partial output or the marker alone.

The fixture has no static owners: the strong and weak object variables in
`weak_cleanup.vo4` are function-local. For this configured build, the SDK
startup in `src/rp2_common/pico_crt0/crt0.S` calls `main` and then `exit`; the
SDK 2.3.1 newlib implementation in
`src/rp2_common/pico_clib_interface/newlib_interface.c` defines `exit()` to
call `_exit()` directly, and `_exit()` does not return. Thus this Pico SDK
exit path bypasses `atexit` processing; this image establishes no static-root
cleanup result. The fixture exercises weak expiration across loop,
`continue`, `break`, and function-scope cleanup, with `VO4_RUNTIME_VALIDATE`
enabled, but is not an allocation-leak, injected-failure, static-owner cleanup,
or complete on-device runtime result. A local marker regression check is
`python -B tests/platform/pico2_usb_serial/test_stdio_wrapper.py`. Set `CC`
to a host GCC-compatible compiler executable (not a command with arguments) to
override automatic selection; an invalid `CC` is an error. On Windows the
bundled Clang uses the bundled MinGW configuration. No
firmware was flashed at this build stage; any flashing requires explicit approval.

#### On-device attempt stopped at identification (2026-12-16)

The prepared UF2's `Get-FileHash -Algorithm SHA256` matched
`53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`.
Offline `picotool info -a <UF2>` again identified the image as `pico2`,
`rp2350-arm-s`, RP2350 ARM Secure with USB stdin/stdout; this describes the
image, not the connected board.

Windows showed one removable `D:` volume labeled `RP2350` (FAT), mapped to
one USB disk identified as an RP2350 BOOTSEL device (`VID_2E8A&PID_000F`).
The unique hardware serial is omitted here because it identifies this
individual board; it is not a credential. Reading
`D:\INFO_UF2.TXT` returned `UF2 Bootloader v1.0`, `Model: Raspberry Pi
RP2350`, and `Board-ID: RP2350`. These identify RP2350 BOOTSEL, but do
not explicitly identify the board as a Pico 2. Because the required board
identification was ambiguous, no UF2 was copied and no serial port was opened.
The board remains in BOOTSEL; the on-device test is inconclusive, and there is
no runtime output or evidence of leak freedom, allocation-failure behavior, or
static-root cleanup from this attempt.

#### On-device follow-up after user authorization (2026-12-16)

The user identified the connected board as a Raspberry Pi Pico 2 and
explicitly authorized replacing its firmware. Immediately before copying,
Windows still showed exactly one removable volume, `D:` (`RP2350`, FAT),
uniquely mapped to one RP2350 BOOTSEL USB disk (`VID_2E8A&PID_000F`); its
hardware identity matched the device observed later in CDC mode. Unique
hardware and volume serials are omitted because they identify this individual
device. The only other mounted volume was the system `C:` drive.
`D:\INFO_UF2.TXT` still identified
the chip as RP2350 (`Board-ID: RP2350`), not the retail board model; the
user's Pico 2 identification and the uniquely matching live RP2350 BOOTSEL
identity were used together, without treating the INFO file as proof of the
board model.

The source UF2 was 128,000 bytes and its SHA-256 was
`53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`.
Picotool 2.3.1 reported `rp2350-arm-s`, target RP2350, image type ARM Secure,
`pico_board: pico2`, SDK 2.3.1, and USB stdin/stdout. After re-enumerating and
rechecking the unique volume-to-disk mapping, matching device identity, BOOTSEL
metadata, artifact hash, and UF2 metadata, the UF2 was copied once to
`D:\vo4_pico2_usb_serial.uf2`; this was the single authorized flash, and the
copy call returned successfully. No additional flash attempt was made.

The same device then appeared as a USB CDC parent (`VID_2E8A&PID_0009`) with
one matching serial interface, `COM8`; unique PnP instance identifiers are
omitted. The interface's PnP parent matched the device identified in BOOTSEL
mode. COM8 was opened with DTR asserted. The captured output was:

```text
VO4_USB_TEST_BEGIN: weak_cleanup regression fixture
Expected Vo4 output:
true
true
2
true
3
```

The capture contains neither the expected final `0` nor
`VO4_USB_ENTRY_RETURNED_ZERO`. This result is **inconclusive**, not a pass and
not a confirmed fixture-output mismatch: required output and completion
evidence are missing. The first serial polling attempt had a nominal
35-second deadline, but its serial read did not return promptly and the host
command remained active beyond that deadline before yielding the partial
capture. A further attempt with a 10-second loop and 100-ms serial read timeout
also remained active for over a minute without returning output and was
stopped. Therefore a reliable bounded serial capture was not achieved, and no
additional output is claimed. This attempt provides no evidence of leak
freedom, allocation-failure behavior, or static-root cleanup.

#### Capture investigation (2026-12-16)

The same CDC parent and COM8 interface were still present, and the
interface's `DEVPKEY_Device_Parent` matched that parent. Unique PnP instance
identifiers are omitted. The reset interface `MI_02` also had that parent and
used WinUSB. The original UF2 on disk still had
SHA-256 `53AE651FDEF4A2935BC40842F4F2E45D5D694F9FAEFADF6FEE43DB6F3F60AEC5`.
No additional reset, flash, or device write was performed.

An independent Python `ctypes` Win32 `CreateFileW` probe of `\\.\COM8`
with read/write access, exclusive sharing, and overlapped mode returned
`INVALID_HANDLE_VALUE`, Windows error 5 (access denied). It therefore did not
assert DTR or read. A second probe verified the PnP parent again and launched
PowerShell's `System.IO.Ports.SerialPort` in a Python child with an eight-second
process timeout. It set DTR before opening at 115200 baud; `Open()` immediately
reported `Access to the port 'COM8' is denied`, and the child disposed the
port and exited 1. No data was captured. A process listing found no remaining
Python or picotool capture process, but did not establish who or what denied
access; an existing exclusive handle or a permission restriction are possible.
The port owner/cause remains unconfirmed. No unrelated process was disturbed
or terminated. Do not terminate unrelated processes or assume the port is free.
The local picotool 2.3.1 build supports file operations only, not device reset
commands; the Python environment has no `serial` module.

SDK inspection shows USB output calls `tud_cdc_write_flush()` and
`stdio_flush()` runs the driver's USB flush, but neither proves delivery to a
host. The wrapper already calls `fflush(stdout)` after each completion marker.
The configured newlib `_exit` loops on a breakpoint rather than performing
normal `atexit` processing or explicitly calling `stdio_deinit_all()`. A
pending USB transfer at return, a device fault/hang, and host capture failure
remain possible; their relative causes are unconfirmed. In particular, the
partial output is not proof of a Vo4 runtime bug. No diagnostic firmware was
built or flashed while the host could not open the port: it would not provide
a reliable comparison. The result remains **inconclusive**, with no new
evidence of leak freedom, allocation-failure behavior, or static-root cleanup.

The cause of the access restriction remains unconfirmed; do not disturb
unrelated processes or assume the port is free. Rechecking the PnP parent
before opening a COM name does not close the identity race. A diagnostic that
keeps USB service alive after flushing might investigate delivery timing, but
would not establish memory safety or replace a missing generated return.

#### Follow-up after unplugging and reconnecting (2026-12-16)

Present-device enumeration found the previously identified Pico USB parent
and its CDC interface; the interface's `DEVPKEY_Device_Parent` matched the
identified device. Windows again named that interface COM8. An exclusive
overlapped Win32 open succeeded and `EscapeCommFunction(SETDTR)` succeeded.
The capture child reported `OPEN_OK`, `DTR_ASSERTED`, and `READ_LOOP_ENDED`,
but no `RAW_HEX` lines: the recorded raw byte sequence was empty, not the
expected banner, fixture output, and zero marker.

This capture cannot establish that the board sent no data. The reader did not
set explicit COM read timeouts; it requested up to 4096 bytes and cancelled
pending overlapped reads after 500 ms. It did not retain any partially
transferred bytes when cancellation returned `ERROR_OPERATION_ABORTED`.
Moreover, the user had already reconnected the board before capture; connection
and firmware timing are not independently established. The child's intended
10-second read loop ended, but it did not report closing its handles. The
parent's 18-second subprocess timeout killed and reaped it; the outer command
itself remained pending beyond 30 seconds. A separate bounded open/close probe
also reported `OPEN_OK` but not `CLOSED`, and its 8-second subprocess timeout
likewise took over 30 seconds to return after killing and reaping the child.
The capture processes were no longer present afterward. No unrelated process
was touched, and no new firmware was flashed. The driver/close delay and the
first reader's cancellation handling are capture limitations, not evidence
of a runtime result.

Two targeted offline checks leave both device-side explanations open. Generated
non-Windows `vo_write` uses `fputs`; SDK 2.3.1's newlib `_write` reaches USB
stdio, whose output path calls TinyUSB's write flush but can stop on disconnect
or timeout. This does not prove host delivery, especially when the program
exits immediately. Conversely, in the actual ARM ELF,
`arm-none-eabi-objdump -d --disassemble=vo4_generated_main` shows a 552-byte
entry frame (36 bytes saved registers plus 516 bytes local stack), and
`--disassemble=vo_validate_runtime.constprop.0` shows an 80-byte frame.
The wrapper saves another 16 bytes. These individual frames do not include
all callees, interrupt nesting, or dynamic high-water usage; they neither prove
nor rule out exceeding the 2,048-byte reserved stack. The generated code after
the previously observed `3` includes weak-owner cleanup and validation before
printing `0`, so a 32-bit runtime failure or stack problem also remains possible.
No leak, allocation-failure, or static-cleanup conclusion follows.

Later experiments with a removed helper reported 88 partial bytes through `2`,
not a completed run; see the [historical capture record](../../tests/platform/pico2_usb_serial/README.md#historical-2026-12-16-attempts-removed-helper).
That report is distinct from the earlier firmware attempt's partial output
through `3` above and from the current offline inspector.

Further hardware investigation first needs a capture approach that addresses
device identity at open, byte retention and stream completeness, and worker
and driver teardown. No such approach is provided here. Larger-stack or staged
diagnostics remain possible future investigations, not established next-run
instructions; any flashing requires explicit user approval.

Windows native-header object inspection can
recognize x86-64 COFF declarations as well as legacy ELF objects.
The Windows build script compiles Vo4 itself with a supplied LLVM/MinGW
bundle. Windows source, application-package, and library-package builds use
Clang, including packages with non-ASCII names, with supported COFF archives
or DLL providers. Source `--emit-c` with headers also validates with Clang.
Windows linking rejects legacy ELF native archives; emit-C-only validation can
still inspect them.
A separately tested COFF archive inspector handles GNU and Microsoft linker
indexes, counts supported weak function aliases as providers, and rejects
embedded linker directives. An experimental generated-COFF object check rejects
native-symbol shadowing and permits only explicitly allowlisted DLL export
directives. Clang-native header validation includes Unicode paths, struct
layout checks, and fixed-arity validation. COFF/DLL provider accounting
is connected to production source and application-package builds. Windows Clang command construction has been tested
with bundled LLD and a MinGW sysroot, including paths with spaces and Unicode.
An isolated child environment excludes compiler search-path variables.
Separate generated-object and native-link commands have also been exercised
with real executable and DLL outputs. Export isolation has been checked against
a real Clang DLL, including removal of an unlisted ordinal export. A private
Clang DLL builder now compiles generated Vo4 library C, links supported native
provider snapshots, checks its object,
isolates exports to the generated header, and preserves the final DLL name for
linked consumers. It has passed dynamic, threaded, and directly linked C
consumer tests and allocation-failure sweeps. Library packages with no native
providers or supported COFF/DLL providers use private staging and inherit
normal output-directory permissions when published. Unicode package DLL names
must be representable in the active Windows code page for implicit linking;
unrepresentable names are rejected. Published DLLs load by wide path. Direct DLL
linking and import-provider matching have also been exercised with LLD; import
matching alone does not establish that every call uses the expected provider.
The DLL witness checks that the linked function thunk
targets the import slot for the expected DLL and symbol; tests include a
shadowed function under forced duplicate-symbol resolution whose import table
alone still looks correct, protected DLL snapshots, mixed static/DLL witnesses,
malformed images, and allocation failures.
Supplied headers and their transitive relative includes are still reopened by
path rather than protected across validation and generated-C compilation, so
the production native-link path is not yet safe against concurrent header
replacement. The tested Windows LLD 23.1.5 rejects relocatable
`-r` links, so the Linux partial-link provider witness cannot be reused directly.
COFF object aliases and PE witness checks have been tested with strong and weak
providers, including weak-provider substitution. Archive rewriting preserves
the original index entries and adds witness aliases. Marked snapshots remain
write-locked while Clang links, and failure cleanup has been tested. A private
Windows staging helper atomically creates a
user-restricted directory, locks its resolved ancestors against replacement,
and removes the directory by handle; restricted-token and cleanup probes pass.
It protects ordinary source and application package executable staging and
Clang native snapshots. COMDAT provider sections are currently rejected by the
marker.

## Experimental macOS Clang backend

The experimental macOS source-file and package driver uses Clang.
It accepts `--emit-c`, `--c-header`, `--native-lib`, source files, local
package builds, and the weak-collection feature flags. Native
executable builds require matching headers and explicit dylib providers;
`--emit-c` validates supplied headers and, when provided, libraries without
linking. Packages use manifest-declared native inputs and local source
dependencies. Standalone library packages publish a generated C header and a
shared dylib together in a new `.vo4lib` directory, preserving older bundles.
Their exported functions are checked against the generated header, and the
dylib's install name is `@rpath/lib<package>.dylib`.
The linked export-consumer test in the package harness supplies an explicit
`-rpath` to the generated bundle to resolve that install name; the harness
passed with `DYLD_LIBRARY_PATH` and `DYLD_FALLBACK_LIBRARY_PATH` unset. This
test setup does not guarantee that an arbitrary consumer or deployment has a
suitable runtime search path.
Process argument access and exit status are supported for ordinary and
scheduled macOS executables. Filesystem and child-process support are not
established. Set `VO4_CLANG` to the
backend path, or put `clang` on `PATH`. Build with:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /path/to/vo4c
```

The driver stages backend output under a fixed-prefix `/tmp` directory,
validates the resulting native Mach-O, and publishes it only after validation.
By default, the native-library linker does not pass dylib snapshots to Clang:
it binds deferred imports to inspected provider identities after linking. The
linked image's dependencies and chained imports are checked before publication.
Native source, package, and standalone library builds have passed local Apple
Silicon tests; the latest committed snapshot-based driver also passed the
Apple Silicon workflow.
The source loader and temporary stream helpers are reused
from the POSIX-compatible Linux implementation. Apple Silicon is the current
macOS target.
Intel macOS is deferred to day-two development. The source driver also has an
experimental `--target ios-arm64-simulator` path. It links an arm64 executable
against the iOS Simulator SDK and packages it as an unsigned `.app` with an
iOS 15.0 deployment floor. Set `VO4_IOS_SIMULATOR_SDK` to the output of
`xcrun --sdk iphonesimulator --show-sdk-path`; the macOS regression workflow
ad-hoc signs, installs, and launches a smoke app in an available iPhone
simulator. UIKit invokes Vo4 `main()` during launch and can dispatch the
optional entry-module hooks `application_did_become_active`,
`application_will_resign_active`, `application_did_enter_background`,
`application_will_enter_foreground`, and `application_will_terminate`.
Each hook must be a non-generic top-level `void` function with no parameters;
callbacks run synchronously on UIKit's main thread. Bundle identifiers are
generated as `com.vo4.<sanitized-source-basename>`.
For example, the Vo4 program can call UIKit through a C-compatible shim:

`UIKitBridge.h`:

```c
#include <stdint.h>

int64_t vo4_uikit_probe(void);
```

`UIKitBridge.m`:

```objc
#import <UIKit/UIKit.h>
#include "UIKitBridge.h"

int64_t vo4_uikit_probe(void) {
    return [UIApplication class] ? 42 : 0;
}
```

`main.vo4`:

```vo4
import std.console { print };
extern "C" int64 vo4_uikit_probe();

void main() {
    unsafe {
        print(vo4_uikit_probe());
    }
}

void application_did_become_active() {
    print(7);
}
```

Build from macOS with:

```sh
VO4_IOS_SIMULATOR_SDK="$(xcrun --sdk iphonesimulator --show-sdk-path)" \
  VO4_CLANG="$(xcrun --find clang)" \
  vo4c --target ios-arm64-simulator \
    --c-header UIKitBridge.h --native-source UIKitBridge.m main.vo4
```

The app prints `42` from the shim call and `7` when UIKit reports that it
became active. The iOS host line-buffers standard output so completed lines
are visible while the app remains running.
The C-compatible header is validated against Vo4 external declarations, and
the Objective-C shim source is compiled into the app with UIKit and Foundation.
This permits C ABI wrappers around UIKit; Vo4 does not call Objective-C methods
directly. Native libraries, package builds, arbitrary retained callbacks,
device targets, and device signing remain unsupported, so this is not a
production support claim.
The smoke test passed on an Apple Silicon Mac with an iOS 26.3 iPhone Simulator,
including the shim call and active lifecycle hook. The macOS workflow has not
yet completed successfully on its Apple Silicon runner.

### Historical TinyCC interoperability findings

The following observations describe earlier TinyCC experiments, not the
current production backend. On macOS 15 Apple Silicon and Intel runners, TinyCC built and ran generated
Vo4 C with a scalar provider, and its self-compiled C struct probe passed.
Apple Clang's self-compiled struct probe also passed. Cross-compiler tests
failed at object linking in both directions: Apple's linker rejected the
TinyCC object and TinyCC rejected the Clang object. On both architectures, a
separate scalar probe reproduced this: TinyCC produced ELF objects, while
Clang produced Mach-O objects. A separate scalar test using Mach-O shared
libraries passed across TinyCC and Apple Clang in both directions on both
architectures. On Intel, the shared-library mixed `int64_t`/`double` struct
probe failed across the two compilers in both directions; both same-compiler
combinations passed. The same shared struct probe passed all four compiler
pairings on Apple Silicon. On both architectures, a separate C-only pointer
bridge around the mixed struct call passed both cross-compiler shared-library
directions, including aliased pointers. These checks do not establish Vo4 struct
interop, general shared-library compatibility, or Apple ABI compatibility. The
initial workflow dispatch was cancelled because its `macos-14` runner was
no longer supported.

The historical iOS SDK experiment cross-built an ARM64 reference library with
Apple Clang and checked its Mach-O platform metadata. Its temporary probe has
been removed; the findings are retained here. On an Apple Silicon Mac with
Xcode 27.2 and iOS SDK 27.2, the tested
TinyCC rejects `-target`, `-isysroot` and `--sysroot`, produces macOS images,
and emits ELF objects that Apple's iOS linker rejects. Apple Clang compiled and
linked generated Vo4 C as an iOS ARM64 executable; TinyCC failed to compile it with iOS-only headers,
even with experimental compatibility feature macros. A CoreFoundation header
also failed; TinyCC rejects the framework search option `-F`.

TinyCC can read iOS SDK text stubs, but its tested parser accepted an
x86-64 macOS-only stub for an ARM64 build; Apple Clang's iOS linker rejected
the same stub. Its symbol list parsing does not filter stub target entries.
Do not treat these stubs as verified iOS providers without target-aware
validation. An isolated experiment changed the upstream TinyCC image platform
and version constants and linked a small C program against the iOS libSystem
stub. It produced an iOS-labeled, ad-hoc-signed image, but failed on generated
Vo4 C with iOS-only headers. Changing metadata alone is not an iOS toolchain.
The experiment was not integrated into Vo4. No TinyCC-generated iOS image has
been device-signed, installed, or executed.

The current driver now includes an experimental arm64 iOS Simulator source
target; the latest committed version passed its Apple Silicon workflow. Device targets,
SDK header compatibility, target-aware stub and native-provider validation,
broader ABI/runtime tests, and device signing remain future work. An isolated
Apple Silicon prototype combined Vo4, patched TinyCC, Clang and LLD 23.1.5, Clang headers,
and the upstream Apple-platform runtime files. It measured 392.1 MB uncompressed
and 118.6 MB as a gzip archive, excluding the separately installed Apple SDK.
The relocated bundle built and ran a macOS Vo4 program and linked generated Vo4
C to an iOS ARM64 executable with bundled Clang and LLD. The iOS executable was
not signed for a device or run. The prototype supports neither iOS native
declarations nor package builds, and is not a complete or supported iOS
toolchain; the tested upstream distribution did not include iOS sanitizer
runtimes. It did not change Vo4's default backend. Apple SDK and signing
requirements are separate from whether Vo4 bundles its C compiler.

Header validation checks declarations, types, scoped struct layout, external
linkage, fixed arity, and generated C using Clang. Manual linking is outside
the driver's provider checks and leaves library selection and deployment to
the user. The driver checks host-architecture macOS
dylibs without loading them, rejects re-exported dylibs, and requires one
externally exported code definition for each declared function. Standard
universal dylibs are supported when they have one compatible host slice; the
driver inspects that slice. For `--emit-c`, the driver can also inspect indexed
BSD-format macOS static archives, including supported universal slices, without
linking them. Thin archives, Fat-64 containers, and archive linking are not yet
supported. Static archive linking is rejected: safe archive staging and
final static-provider origin verification remain
unimplemented. On a local Apple Silicon Mac, Clang linked a regular archive
through `/dev/fd`, but its linker rejected an unlinked POSIX shared-memory
archive through `/dev/fd`, rejected an anonymous pipe because it could not
be memory-mapped, and rejected an archive on standard input. These
observations do not establish behavior for other linkers or macOS versions.
An isolated LLVM 21.1.8 `ld64.lld` probe linked two archives larger than 1 MiB
each through concurrent inherited pipes, and the resulting dylib returned the
expected result. The probe used a minimal system stub because that linker
rejected the tested macOS SDK's `arm64e.x1` architecture. A separate probe with
LLVM 23.1.5 linked the same two streamed archives against the installed SDK
and ran the resulting dylib successfully.

An isolated Mach-O object rewriting experiment added an alternate-entry
symbol at the archive provider's address, adjusted an external relocation,
and rebuilt the archive index. LLVM 23.1.5 linked it correctly; the alternate
entry and provider had the same final address. When a competing strong
definition replaced the archive's weak provider, their addresses differed.
An internal archive rewriter now inserts alternate-entry witnesses, adjusts
external relocations for a checked subset of Mach-O objects, and rebuilds the
BSD archive index; unsupported metadata is rejected. A regression using LLVM
23.1.5 streamed two rewritten archives larger than 1 MiB concurrently and
checked provider and witness addresses. A private-witness variant keeps marker
names out of linker arguments and survived dead stripping in tested Apple and
LLVM links. Its final-image checker requires each witness to remain a local
code symbol at its provider's address. A separate checker detects name
collisions in inspected Mach-O objects and archives. These checks do not yet
establish uniqueness across every linker input or prove origin by themselves.
An internal streaming runner
feeds multiple archives concurrently, checks complete consumption, and tests
early linker exits, interrupted builds, and resource cleanup. An internal
compiler runner also captures Clang object output in memory; a test checks the
object's symbol names and streams the same bytes to LLVM. Internal validation
can retain the inspected archive slice and track static and dylib providers
separately; mixed-image tests cover deferred dylib binding and reject static
providers resolved as imports. An internal preparer generates private
witnesses, checks object and archive snapshots for collisions, rewrites the
selected archives, and verifies the resulting image. Tests stream multiple
prepared archives through LLVM and reject competing providers and collisions.
The preparer also discovers strong references in inspected object snapshots;
weak-only and indirect references without an already-selected provider fail
closed rather than forcing extraction.
An archive scanner reports references across all members, but those results
cannot determine which members the linker will extract and are not used to
force providers. A member-specific query can instead inspect references from
the unique indexed member defining a selected provider, without considering
unused members. Transitive archive dependencies still need extraction and
provider verification. An experimental streaming path can capture an LLVM link
map through a bounded pipe alongside archive streams and report their descriptor
numbers. A test observes a transitive member in the map without extracting an
unused member. An internal archive rewrite also assigns unique, index-based
member names while preserving object bytes and index bindings; tests cover
duplicate and hostile original names. References can also be inspected by
original member index, including after witness rewriting. Map text alone is
not trusted as extraction proof. An internal parser checks the object table
against supplied input identities and rejects unknown paths, malformed records,
ambiguous member names, and omitted streamed ordinary objects or required
dynamic descriptors. Other allowlisted paths remain optional. Its callers must
still validate every allowed input and use the exact streamed bytes. An internal
collector checks archive identities and gathers references only from members
listed as extracted, without changing the called symbols or forcing unused
members. A two-link experiment uses these
references to add private witnesses for transitive providers, streams the same
captured object and system SDK stub bytes into both links, verifies that reported
archive selection is unchanged, checks their final addresses, and publishes the
staged test image only after verification. The experiment
disables Clang's implicit standard libraries, checks the streamed stub's
descriptor exactly once in the map and observes the system import in the final
image; LLVM also reports an explicitly supplied but unused stub. It
also succeeds after the original stub copy is removed or replaced between
links. On the tested Apple Silicon Mac, LLVM 23.1.5 also
accepted the system stub via an unlinked temporary file descriptor and via a
pipe, and both resulting executables ran. These observations do not validate
the stub's embedded reexports or establish that all indirect inputs are
controlled. The experiment is not yet integrated into production or sufficient
without controlling every linker input.
In particular, on that Mac the SDK's `libSystem.tbd` has 40 TAPI documents,
but an LLVM 23.1.5 `-t` link using the SDK as `-syslibroot` reported opening
39 separate `usr/lib/system/*.tbd` files for the reexports, before using the
embedded documents. With `-Z` and an empty temporary `-syslibroot`, the same
probe reported the embedded documents instead and its executable ran. This is
not a closure validation: missing embedded documents can still cause path
searches, and hostile documents, target mismatches, cycles, and alternative
search paths remain unchecked. LLVM's linker searches library and framework
paths and system roots before embedded documents, so merely snapshotting
`libSystem.tbd` or checking its link-map entry does not capture those external
inputs. In a separate probe, deleting one embedded install-name match caused a
missing-reexport error; adding `-L` let an external stub override a matching
embedded document, and an incompatible replacement failed the link.
Production must not rely on the experiment as proof of input identity.
An executable [LLD trace audit](macos-lld-trace-audit.md) now reproduces a
stronger blocker on that installed linker: an additional symlink reexport to
the same stub (not an embedded replacement) appears with its full bytes in
LLD's reproducer, while both `-t` and the link map remain byte-for-byte
identical to a link without that reexport. This and the linker's read-before-cache
behavior indicate a read without a trace/map record, not general reproducer
completeness.
Descriptor inputs also collapse all embedded document names to one repeated
trace line, and hostile install names can inject unescaped trace lines.
Consequently, a trace/map allowlist is not a fail-closed input-open control;
no production trace validator or static source integration is enabled.
These primitives are not yet connected to library builds. Global witness
uniqueness, including implicit linker inputs, end-to-end integration, and mixed
builds remain unimplemented. In particular, the tested Apple Clang invocation
implicitly links `libclang_rt.osx.a`; its universal archive contains multiple
subtypes for the host CPU. An internal capture path selects and inspects the
exact host slice, including macOS/Mac Catalyst multi-platform and empty
symbol-free objects. A test
disables implicit runtime linking, checks the captured archive for witness
collisions, streams it to LLVM, and executes code extracted from it. Production
linking does not yet use this path or control all other implicit inputs.
The system SDK stub is a dynamic-import source, not a Mach-O object whose
local symbols can supply witnesses. It can nevertheless compete with archive
providers: an LLVM `ld64.lld` regression runs both input orders, checks the
selected `getpid` against the archive's sentinel `-1` or the positive kernel
PID, rejects the opposite execution check, and checks the exact member in the
link maps. On the tested Apple Silicon Mac, the strong archive provider wins
when the archive precedes `-lSystem`; the system
import wins and the member is not extracted when `-lSystem` comes first. A
pathname allowlist for the stub therefore does not establish provider identity. A
production integration still needs to capture and validate the exact SDK
inputs (including any indirect inputs), explicitly control linker selection
and implicit inputs, and verify both archive witnesses and final imports
before publication. The existing map and witness routines alone cannot
establish that boundary.

For executable and standalone library builds, the default path inspects the
dylib in memory and asks Clang to leave declared native calls unresolved. It
inserts the validated provider install names and versions into the resulting
Mach-O and binds each
called symbol to its provider's two-level ordinal. The driver ad-hoc signs
the modified image with `/usr/bin/codesign` and verifies its chained
imports and dependencies before publication. This avoids staging dylib bytes
for Clang and therefore avoids the old snapshot race. It requires a compatible
Apple linker and chained-fixup format, and fails closed if they differ.
The driver emits import anchors for called native functions so that it can
verify their bindings even when the linker discards an unexported caller.
It also rejects a native call if the linker has already resolved that symbol
instead of leaving the requested deferred import.
It does not protect all other build files against a malicious same-user process.

The earlier linker used unlinked read-only regular-file snapshots through
`/dev/fd`; a same-user process could acquire a writable descriptor during
named-file setup and tamper with the snapshot after unlink. That path has been
removed. The compatibility flag `--allow-unsafe-macos-native-snapshots` warns
and uses deferred native linking instead; it no longer enables snapshots.
Distinct libraries with the same install name, the system runtime install
name, and a standalone output library's own install name are rejected. Deploy
the original dylibs separately using their install names; validating a link
does not pin the runtime file or prevent loader
interposition. On a local Apple Silicon Mac, a separate Clang-built probe
returned `7` from its original dylib, `9` after that dylib was replaced at the
same install name, and `11` with a `DYLD_INSERT_LIBRARIES` interposer. This
demonstrates loader behavior, not every signing policy. An ad-hoc
hardened-runtime executable in the same experiment could not load even the
ad-hoc-signed original dylib, so ad-hoc signing is not a drop-in solution.
Exact runtime identity requires a separately designed and validated
OS-enforced deployment policy; a same-user process able to replace the
executable itself is outside ordinary filesystem-permission protection.
Source and package builds can opt into `--require-pinned-native-libraries`.
It rejects every build declaring a native library until provider pinning is
implemented; builds without such libraries remain allowed. It does not claim
to pin system libraries or protect other build inputs. The option cannot be
combined with `--emit-c` or the iOS Simulator target. Ordinary builds continue
to use the unpinned runtime behavior above.

The local staging investigation also found that macOS `F_SETLEASE` failed with
`EPERM` without Apple's private file-lease entitlement. Neither this facility
nor advisory file locks are a generally available snapshot seal.
The inspected TinyCC source at revision
`6b8bc7fc03fc49d4bbf85bf675b17a3eba4ff634` emits flat-namespace bindings for
ordinary dynamic imports, so validating an input dylib cannot by itself
guarantee the function selected by the runtime loader. Its dylib reader also
follows re-exports; an untrusted input must be validated before handing it to
that reader. The snapshot-input path rejects re-exports instead.

The earlier TinyCC native driver and pointer bridge were exercised on Apple
Silicon; both Clang native-linking paths have passed local Apple Silicon source
and package tests. This does not establish
general ABI compatibility. The experimental iOS Simulator path
does not yet validate native providers or device signing; a successful macOS
build alone is not sufficient to claim iOS support.

## Linux x86-64 C struct ABI probe

On Ubuntu WSL2 x86-64, TinyCC 0.9.28rc `mob@6b8bc7f` and GCC 15.2.0
each passed the C-only struct probe when used for both caller and provider.
However, passing a struct containing `int64_t` and `double` by value failed
when the caller and provider used different compilers, in both directions.
An isolated probe observed the TinyCC provider receiving the wrong floating
field from a GCC caller. This is a demonstrated blocker for that by-value
interop combination, not proof that TinyCC is unsuitable for all targets.

The historical [probe](../../tests/harness/run_apple_clang_smoke.py) also checks struct
alignment, pointer aliasing, and other by-value layouts; it tests C callers and
providers, not Vo4 struct interop. Vo4 does not currently expose structs by
value, so this finding is not a regression in the supported FFI. Investigate a
TinyCC fix or another bundled backend before enabling the affected ABI. Apple
architectures and compilers require separate testing.

The checked-out current upstream revision was `6b8bc7f`, the same TinyCC
revision used in the test. Its x86-64 System V argument classifier merges the
classes of all struct fields into one class, rather than representing the two
eightbyte classes independently. A correct fix needs to account for mixed
register classes in arguments, returns, register exhaustion, and variadic
calls; fixing only the tested round trip would not establish ABI correctness.
The probe separately checks arguments and results as well as round trips.

## Experimental Android targets

Android is not a production-supported target. The Linux-hosted experimental
driver accepts `--target android-x86_64` and `--target android-arm64` for
source, local application packages, and experimental standalone library package
builds. Set `VO4_CLANG` to the corresponding
Linux NDK wrapper `x86_64-linux-android35-clang` or
`aarch64-linux-android35-clang`. API 35 is currently required. The driver
checks the generated executable's architecture and Android interpreter, and
rejects an incompatible backend without replacing the existing executable.
Library packages produce shared objects and C headers, not APKs.

The NDK uses Clang with an Android target
triple and minimum API level; Android's ARM64 ABI uses ELF but reserves register
x18. See the [NDK toolchain guide](https://developer.android.com/ndk/guides/other_build_systems)
and [ABI reference](https://developer.android.com/ndk/guides/abis).

The experimental driver builds both architectures with static and shared
native providers; source and package executables and C library consumers have run on an x86-64
emulator. A disposable Android application has also loaded a standalone Vo4
library through JNI and called numeric, string, buffer, and error-reporting
exports on that emulator.
Provider-linked standalone libraries have also been cross-built for x86-64 and
ARM64, and both provider kinds have run on an x86-64 emulator. This does not
establish their behavior on an ARM64 device. Provider-linked outputs disable the NDK's default packed
dynamic relocations so the existing origin verifier can inspect them.
The [stock example](../../examples/95_stock_library/) has also run through JNI
on an x86-64 emulator, both natively and through its ARM64 translation bridge,
using NDK-built generated C. That is not native ARM64 device validation.
Shared providers still use normal dynamic-loader resolution and must be
deployed separately; validation does not prevent runtime interposition.
Run the driver tests on a Linux host with:

```sh
python3 tests/harness/run_android_driver_tests.py --compiler /path/to/vo4c --ndk /path/to/linux-ndk
```

Add `--adb /path/to/adb --serial DEVICE` to execute target binaries on a
connected Android device or emulator.

The Android feasibility workflow has compiled generated C with the NDK for
API 35 ARM64 and x86-64, including static and shared C providers. An x86-64
emulator ran both provider variants and a filesystem read/write example.
It also ran child-process launch, error, descriptor-isolation and cleanup
probes as the adb shell user.
Separately, a disposable x86-64 emulator app loaded generated Vo4 code through
a test-only JNI wrapper, exercised its private filesystem and launched a child.
The same app also passed with an ARM64 library through the emulator's native
translation bridge. This is translated execution on an x86-64 Android OS, not
an ARM64 device or an ARM64 operating system. This wrapper
calls the generated executable entry point once; it is not a Vo4 C export or a
supported reusable library interface. Neither probe establishes production
Android support or native ARM64 device behavior.

The existing Linux driver seals snapshots with `memfd_create` and passes
`/proc/self/fd` paths to its linker; these are host-side requirements and must
be evaluated independently for each future compiler host. Generated Linux
process code for non-Android Linux requires `posix_spawn_file_actions_addclosefrom_np`
and reports a platform error if unavailable. Android API levels, app sandbox and
linker behavior, executable and shared-library packaging, native-provider
verification, and cleanup need further testing across Android devices.

Android's `POSIX_SPAWN_CLOEXEC_DEFAULT` is not a drop-in replacement for the
existing isolation contract: Bionic's fallback on kernels without
`close_range` can miss descriptors above a lowered file-descriptor limit.
Bionic also reports some child setup and exec failures as exit status 127
rather than a launch error. The generated Android process code uses a
close-on-exec error pipe and `close_range` instead; syscall errors are reported.
A sandbox that terminates the child for a forbidden syscall can instead expose
a signal exit status. The x86-64 emulator tests cover
descriptors above a lowered limit and injected setup and allocation failures.
They do not establish support on all Android kernels or devices.
See the [Android 15 Bionic spawn implementation](https://android.googlesource.com/platform/bionic/+/android-15.0.0_r1/libc/bionic/spawn.cpp).

## Linux

- Linux x86-64 on Ubuntu WSL2 has exercised source-file compilation with local
  modules, the compiler API, generated C, allocation accounting, runtime
  allocation failures, and compiler arena cleanup. The Linux filesystem backend
  supports file and directory operations, including staged saves. No-replace
  rename requires kernel and filesystem support for `renameat2`; otherwise it
  reports an error without a non-atomic fallback. Filesystem functions with
  value-only signatures can be used as callables. Process arguments, exit
  status, and child streams have been exercised on Ubuntu WSL2. Child launch
  requires `posix_spawn_file_actions_addclosefrom_np` and reports a platform
  error if unavailable. Local application package builds support scoped
  dependencies, lockfiles, `update`, `--locked`, and `--offline`. Git
  dependencies and targeted updates remain unsupported. On Linux x86-64,
  `--emit-c --c-header` validates native declarations for separate C
  compilation, and optional `--native-lib` inputs can inspect ELF shared-object
  providers without loading them. Source-file and local package executable builds
  can link indexed x86-64 ELF static archives and shared objects, requiring
  exactly one explicit provider per declaration. The driver links sealed
  snapshots. For static providers it checks final addresses, rejecting startup
  or runtime overrides. Shared providers instead use normal Linux dynamic-loader
  search and interposition, so the runtime library can differ from the inspected
  snapshot. Deploy each shared object under its SONAME, or under its input
  basename if it has no SONAME. Distinct shared inputs cannot use the same
  dependency name. Clang/LLD is the production backend. Linking requires
  `memfd_create` sealing, `/proc/self/fd`, a backend supporting relocatable links
  and assembler input, and supported ELF dynamic relocations; unsupported formats,
  including RELR, fail validation. Final executable dependency names are checked
  for malformed entries and `/proc/self/fd/` or `/dev/fd/` paths. These checks do
  not establish which shared object provides a symbol at runtime.
  Earlier TinyCC experiments covered per-thread library state and exposed
  backend-specific limitations in symbol-version metadata and unnamed shared
  library linking. These are historical findings, not requirements of the
  Clang/LLD path.
  When a backend ignores strict shared-link undefined-symbol checks, native
  library builds additionally require a successful non-executed dependency
  check; backends without the required options fail instead of publishing an
  unchecked library. Unresolved dynamic-symbol warnings in that check are
  treated as errors, even when a transitive runtime dependency might resolve
  them.
  Run the tests with Clang/LLD as the backend and GCC for auxiliary C probes:

  ```sh
  python3 tests/harness/run_linux_cli_tests.py --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_package_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_core_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_filesystem_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_process_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_archive_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_origin_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_shared_tests.py --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_header_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  python3 tests/harness/run_linux_native_library_tests.py --compiler /path/to/vo4c --clang /usr/bin/clang --cc /usr/bin/gcc
  ```

  GCC's `--asan` option on the package, native archive, shared, origin, and library test
  harnesses enables AddressSanitizer for their respective probes.
  The Linux compiler build requires an explicit output outside `dist/` and
  `tiny/`.
- [Experimental Linux build commands](../../README.md#experimental-linux-source-builds).
- [Build and test commands](../../README.md#build-on-windows).
- [Planned cross-platform work](../roadmap.md#16-implementation-roadmap):
  compiler and tooling, filesystem, process, native interop, and
  runtime validation all require platform-specific work and verification.
- [Compiler and tooling](compiler.md) and [runtime and verification](runtime.md).
