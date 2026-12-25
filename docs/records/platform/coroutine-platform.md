# Coroutine platform feasibility

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

### Coroutine platform feasibility

The standalone [probe](../../../tests/fixtures/coroutine_platform_probe.c) is
experimental; it does not implement Meo concurrency or select a backend.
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
[Meo exception fixture](../../../tests/fixtures/coroutine_runtime_exception.meo)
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

The separate [interleaving probe](../../../tests/fixtures/coroutine_interleaved_probe.c)
runs two generated Meo call stacks on one OS thread. Its test-only scheduler
swaps owner, exception-frame, pending-exception and catch-context pointers
while the tasks share the same runtime heap. It verifies both suspended catch
contexts, then separately verifies that one task can finish while the other
still has a live owned object and weak reference. A pointer-tracking allocator
checks the generated fixture's allocations return to zero; state-swap and
missed-release controls fail as expected. Windows x64, WSL Linux x64 and
Apple Silicon macOS passed at `-O0` and `-O2`; Linux and macOS also passed
the ASan/UBSan lane. LSan was disabled on macOS, and Linux ASan warned that
`ucontext` support is incomplete.

The generated [interleaved fixture](../../../tests/fixtures/coroutine_interleaved.meo)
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
macOS-built Meo compiler. Fatal allocation failure and cross-thread migration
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

The [current exception runtime](../../../runtime/memory/object_runtime.h)
uses `setjmp`/`longjmp`. C and POSIX make a `longjmp` to a context saved on
another thread undefined; see the [Linux manual](https://man7.org/linux/man-pages/man3/longjmp.3.html#CAVEATS).
The probes deliberately do not perform that jump. A mechanically successful
handoff therefore cannot establish safe migration of a suspended Meo
exception frame; the runtime needs a separately justified design for that
case.

#### Migration and exception design investigation

The issue is not limited to a source-level `try`: the
[function lowering](../../../compiler/src/lowering/emit_c_functions.c) emits a
`setjmp` exception frame for each generated function. `try`, `catch` and
some `finally` paths add further frames, and the C export wrapper has its
own exception and fatal boundaries. Consequently, simply avoiding migration
inside an explicit `try` would not solve the general problem. POSIX specifies
that a `longjmp` using an environment initialized in another thread is
undefined; it also requires the function containing `setjmp` to remain
active ([POSIX longjmp](https://pubs.opengroup.org/onlinepubs/9799919799/functions/longjmp.html)).

Candidate approaches, none selected or established:

- **Explicit generated exception propagation.** Internal Meo calls could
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
describes migrating a continuation, but that is not a guarantee for Meo's
`setjmp` frames, native calls, or the optimizer-sensitive observations above.
Its documented exception restrictions also need independent assessment; it
is not an adopted backend.

A [test-only propagation prototype](../../../tests/fixtures/coroutine_propagation_probe.c)
manually models status returns through nested C calls using the emitted Meo
ownership, weak-reference and exception-record runtime. It does not execute
`setjmp` or `longjmp` on its prototype paths. Rethrow, a secondary exception
in `finally`, weak expiration and managed return output were compared with
four existing generated Meo fixtures on Windows and Linux, including their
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

The [alternate-stack variant](../../../tests/fixtures/coroutine_propagation_stacks.h)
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

These are hand-written modeled actions, not arbitrary Meo `finally` code or
an approved rule for handling a secondary exception or continued failure.
Persistent out-of-memory conditions cannot guarantee successful allocation;
native calls and other failure modes are not covered. The variant does not
change `meo_cleanup_and_exit`, generated allocation paths or the language's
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

The [generated-code adapter fixture](../../../tests/fixtures/coroutine_generated_cleanup.meo)
explicitly checks a test helper's status and returns through nested generated
`try`/`finally` paths. Its helper constructs and drops a separate modeled
exception record and payload; failures are injected individually at both
allocations before the primary exception and while it is saved during
`finally`. Another case rejects every allocation attempted by that helper.
This is not a global persistent-OOM simulation: other runtime allocations
remain enabled. The harness checks the generated primary record and payload
identity, exactly-once finalizer and catch events, and its tracked allocations.
It also exercises an actual secondary Meo exception and an allocated managed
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

The [two-task generated fixture](../../../tests/fixtures/coroutine_generated_tasks.meo)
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

An additional [fixture-specific source transformation](../../../tests/harness/coroutine_auto_fixture.py)
inserts explicit status checks into a small
[Meo test program](../../../tests/fixtures/coroutine_auto_tasks.meo) before it is
compiled normally. It recognizes only the exact marked calls and cleanup
return in that fixture; it is not a general compiler lowering. The test
propagates a modeled failure across nested calls and generated `finally`
blocks with a peer suspended in a catch. Its allocation ledger and event
checks cover owned objects, weak references, an allocated managed return,
and two `NativeResource` handles released once each. It injects record and
payload failures in the body, in cleanup after a catch, and in cleanup while
a primary exception is pending. It also exercises a
secondary Meo exception while a primary is pending and an explicitly caught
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

The [blocked-release probe](../../../tests/harness/run_coroutine_blocked_release_probe.py)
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
`meo_cleanup_and_exit` with two owned native resources. While the first release
is blocked, it observes the disarmed resource and the still-owned second
resource; after unblocking, an exit handler verifies both release attempts,
static cleanup and zero live runtime objects or weak controls before the
expected fatal exit. It passed the same Windows, WSL and macOS optimization
and negative-control lanes, as well as WSL and macOS ASan/UBSan and
ThreadSanitizer. This calls the fatal helper directly; it does not inject a
generated fatal failure or exercise a library fatal boundary.

A third case runs a [generated Meo fixture](../../../tests/fixtures/coroutine_blocked_release_generated.meo)
whose out-of-bounds `NativeView` access triggers the actual runtime fatal path.
While its generated cleanup is blocked in native release, the observer checks
the first resource is disarmed and the second remains owned; after release,
the fatal-exit handler checks both release attempts and zero live runtime
objects or weak controls. Another generated path injects a single `calloc`
failure in the runtime's actual object allocation after both native resources
are acquired, and checks that the injection occurred before release blocked.
The harness inserts a fixture-only type-observation hook into temporary
emitted C; the allocator shim verifies `meo_allocate_object`, the
`BlockedProbeObject` type and allocation size before failing. A wrong-target
negative control is detected for both application and library cases.
Windows, WSL and macOS passed both paths at `-O0` and `-O2`, including both
missing-record controls; WSL and macOS also passed ASan/UBSan and
ThreadSanitizer.
This is a targeted allocation failure, not sustained global OOM, suspended
tasks or generated `finally` execution.

A fourth case compiles the emitted code with `MEO_LIBRARY_RUNTIME` into a
[test executable](../../../tests/fixtures/coroutine_blocked_library_probe.c)
and invokes its generated C export. While native release is blocked, the
affected context returns `MEO_BUSY` and a separate context can run an
unrelated export. Once release returns, the fatal export reports `MEO_FATAL`
without changing its output; the affected context rejects reuse, the other
context remains usable, both release attempts complete, and both contexts
can be destroyed. Both the generated bounds failure and the injected object
allocation failure were exercised. Windows, WSL and macOS passed at `-O0`
and `-O2`, including both missing-record controls; WSL and macOS also passed
ASan/UBSan and ThreadSanitizer.
This tests the generated wrapper and runtime boundary in one executable,
not shared-library packaging, suspended tasks or general concurrent access.

A separate [retirement probe](../../../tests/fixtures/coroutine_retirement_probe.c)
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
`setjmp`/`longjmp` machinery; their status checks are either written in Meo
or inserted by the fixture-specific transformation, not by the compiler.
These experiments do not establish full
runtime-helper coverage, migration safety, cancellation, native callback
behavior, production out-of-memory semantics or stack-overflow recovery. No
production exception redesign or migration restriction is approved here.
A [candidate coordinated-fatal design](../../language/functions-and-closures.md#candidate-coordinated-fatal-cleanup--unapproved)
records the remaining production decisions.

#### Step 2 coroutine-state groundwork

The [coroutine-state probe](../../../tests/harness/run_coroutine_state_probe.py)
enables experimental runtime bookkeeping and runs two generated Meo stacks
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
emitted by a fresh Windows compiler, not a macOS-built Meo compiler. State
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
[task](../../../tests/fixtures/tasks.meo), [lifetime](../../../tests/fixtures/task_lifetime.meo),
[failure](../../../tests/fixtures/task_failure.meo) and
[cleanup budget](../../../tests/fixtures/task_cleanup_budget.meo) programs.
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
[capture unwind](../../../tests/fixtures/task_capture_unwind.meo) including
11 injected failures (130 total across five sweeps), the
[two-stack budget](../../../tests/fixtures/task_stack_budget.meo) and
[recursive capacity](../../../tests/fixtures/task_stack_capacity.meo) tests.
The latter two require fatal exit, the expected diagnostic and finalizers,
and a clean allocation ledger. The budget case reuses a completed stack's
capacity while retaining its result. All seven programs passed optimized
ASan/UBSan on Linux and Apple Silicon with the same caveats above.

#### Step 4 pinned isolate workers

Windows x64, WSL Linux x86-64 and Apple Silicon passed seven isolate
fixtures with allocation accounting, including 12 injected failures in
[isolate_fault](../../../tests/fixtures/isolate_fault.meo). The
[overlap probe](../../../tests/fixtures/isolate_overlap.meo) requires two
workers to reach a barrier and checks thread-local markers after yielding.
The [nested case](../../../tests/fixtures/isolates.meo) uses only one worker.
Other cases cover owner cancellation, isolate and heap limits, and
[shutdown](../../../tests/fixtures/isolate_shutdown.meo) while a descendant
is blocked in native code.

Optimized Linux and Apple Silicon ASan/UBSan runs used the synchronized
allocation probe and Windows-emitted C, with the step 3 sanitizer caveats.
Linux also passed Clang ThreadSanitizer with explicit fiber-switch hooks
and a Linux-built compiler. The Linux two-worker cancellation case passed
500 repeated runs. These checks do not establish migration safety, freedom
from all races or support for arbitrary native calls.

#### Step 4.5 stack accounting

The [growth probe](../../../tests/fixtures/task_stack_growth.meo) measured
64, 128, 144 and 64 KiB on Windows x64, WSL Linux x86-64 and Apple Silicon:
root alone, child admitted, child after deeper recursion and suspension,
and root after child retirement. This measures accounting, not physical
pages. Tests also exercised a 512 KiB maximum with a 1 MiB reservation
cap, initial and growth denial, and [process budget reuse](../../../tests/fixtures/isolate_stack_charge.meo)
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

The [retained callback fixture](../../../tests/fixtures/retained_callback.meo)
passed on Windows and WSL Linux. Optimized Windows, Linux TSan, Linux
ASan/UBSan and Apple Silicon ASan/UBSan each passed 100 runs, 26 injected
allocation failures and a clean run at allocation 27. The sanitizer runs
used Windows-emitted C. macOS ASan leak detection was disabled.

The native provider checks early copied messages, FIFO saturation, failed
registration, synchronous acknowledgment and dispatch to a parked child
isolate. Separate foreign threads hold adapter frames open across task
cancellation and shutdown. Both calls must report closed before the provider
acknowledges and the runtime frees their registrations. This does not test
arbitrary third-party providers or synchronous invocation of Meo from C.

#### Step 6.5.1 public retained callbacks

On Windows x64, the [public fixture](../../../tests/fixtures/callback_int64.meo)
and [C provider](../../../tests/fixtures/callback_int64_provider.c) passed runtime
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

On each host, the [cleanup fixture](../../../tests/fixtures/suspension_cleanup.meo)
also passed 100 runs at `-O2` and 100 at `-O1` with ASan/UBSan, runtime
validation and one worker. The temporary runner allowed the Linux ASan
warning about incomplete support for `makecontext` and `swapcontext`.
ASan leak detection was enabled on Linux and disabled on macOS.
Both hosts used the allocation probe.

#### Step 7.1.1 callable target analysis

Windows x64, WSL Linux x86-64 and Apple Silicon macOS each passed all
384 rejection checks, including 13 new callable flow cases. All three
passed the 15 runtime cases above and the new
[callable flow fixture](../../../tests/fixtures/suspension_flow.meo), including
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
`MEO_FATAL`, leaves the output untouched and rejects reuse of its context.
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
finalizers, and [isolate termination](../../../tests/fixtures/isolate_cleanup_budget.meo).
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
and supplemental runs. The [allocation probe](../../../tests/fixtures/allocation_probe.c)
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
the original frame. The [waiter test](../../../tests/fixtures/trace_waiters.meo)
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

The [finalizer jump fixture](../../../tests/fixtures/finally_jumps.meo) checks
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

The [owner and field fixture](../../../tests/fixtures/native_owner_returns_tests.py)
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

The [ownership flow fixture](../../../tests/fixtures/native_resource_flow_tests.py)
passed 39 diagnostic and 19 accepted cases on Windows, Linux WSL and macOS.
The native runtime fixtures use uncertain paths to exercise checks that
remain necessary after compilation. Owner-return sanitizer tests, 413
compiler rejection cases and 79 selected runtime cases passed on Linux WSL
and macOS. The macOS regression run enabled the Linux Clang test path in
a temporary harness copy. The Windows guard-page string fixture ran on Windows.

For 7.4.2.3 the expanded flow fixture passed 45 diagnostic and 20 accepted
cases on Linux WSL and macOS. The [owner fixture](../../../tests/fixtures/native_owner_returns_tests.py)
checked 1,000 replacements with exactly one release and zero allocation
attempts per open destination, plus closed destinations, nested scopes,
stale views and fatal cleanup. Both platforms ran ASan and UBSan with
native handle and heap accounting. LeakSanitizer was enabled on Linux only.
The separate owner-return and field sweep covered 83 allocation failures.

[L36](../../history/urgent-refactor-limitations.md#l36-verification) extended the flow fixture
to 62 diagnostics and 32 accepted cases on Windows, Linux WSL and macOS.
Resource wrapper checks now include a weak observer across close and
75 injected allocation failures. All three platforms passed the native
alias library probes and the owner-return and field sweep (450 failures).

[L36.1–L36.12](../../history/urgent-refactor-limitations.md#l361-through-l3612-verification)
expanded coverage to 81 diagnostic and 42 accepted cases on all three
hosts. The wrapper sweep now covers 98 failures including weak expiration
and expired closure invocation. The Linux and macOS runs also exercised
cancellation outside sanitizer mode.

#### Step 7.4.3 resource parameters

The [owner fixture](../../../tests/fixtures/native_owner_returns_tests.py)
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

The [runtime probe](../../../tests/fixtures/native_view_runtime_probe.c) checks
weak identity across moves, invalidation of replaced and destroyed targets,
and reopening at the same address. It checks that no weak controls or
runtime allocations remain at exit.

#### Ownership compliance audit

For 7.4.3.11, WSL Linux x86-64 and Apple Silicon macOS passed 418 compiler
rejection checks and 99 selected runtime cases. The five new rejections
cover strong closure reassignment from an empty handle, an inner closure,
a named function, a fresh literal and a generic callable alias. Before the
fix, the WSL compiler accepted all five. The [scope fixture](../../../tests/fixtures/closure_owner_scope.meo)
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

The [wrapper fixture](../../../tests/fixtures/native_resource_wrapper.meo)
runs with the declarations and native provider in
[native_owner_returns_tests.py](../../../tests/fixtures/native_owner_returns_tests.py).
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
[transfer matrix](../../../tests/fixtures/native_transfer_matrix.meo)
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

The [composition fixture](../../../tests/fixtures/native_composition.meo)
uses [a native test provider](../../../tests/fixtures/native_owner_returns_tests.py)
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
[native release tests](../../../tests/fixtures/native_release_status_tests.py)
with 16 injected allocation failures and seven declaration rejections.
The tests disable allocation across replacement and scope exit, count
releases, and verify the raw explicit status, repeated close and automatic
diagnostics. A failing release preserved the original exception, cancellation,
fatal outcome and poisoned library result.

The [runtime probe](../../../tests/fixtures/native_release_probe.c) forces a TCP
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

With `MEO_COUNT_ATTEMPTS` enabled, passing `count` to the allocation probe
reports the successful path's allocation count. Composition, wrapper,
owner-return and status-release tests inject a failure at each measured
position, including positions after a recoverable allocation failure.
These sweeps cover the measured paths. They cannot exhaust all possible
programs, schedules or allocations inside arbitrary native libraries.

The [scratch library](../../../examples/96_scratch_library/README.md) is built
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
Meo compiler for generated fixtures. The blocked-release and coroutine-state
probes' `--program` inputs must be C freshly generated from their respective
Meo fixtures and headers:

```powershell
python -B tests\harness\run_coroutine_platform_probe.py --cc dist\llvm\bin\clang.exe
python -B tests\harness\run_coroutine_platform_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe --propagation
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe --generated-tasks
python -B tests\harness\run_coroutine_interleaved_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe --auto-tasks
python -B tests\harness\run_coroutine_propagation_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe
python -B tests\harness\run_coroutine_generated_cleanup_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe
python -B tests\harness\run_coroutine_blocked_release_probe.py --cc dist\llvm\bin\clang.exe --program C:\path\to\fresh-generated.c
python -B tests\harness\run_coroutine_state_probe.py --cc dist\llvm\bin\clang.exe --compiler dist\meoc.exe
```

```sh
python3 -B tests/harness/run_coroutine_platform_probe.py --cc /usr/bin/clang --sanitizers
python3 -B tests/harness/run_coroutine_platform_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --propagation --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --generated-tasks --sanitizers
python3 -B tests/harness/run_coroutine_interleaved_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --auto-tasks --sanitizers
python3 -B tests/harness/run_coroutine_propagation_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --sanitizers
python3 -B tests/harness/run_coroutine_generated_cleanup_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --sanitizers
python3 -B tests/harness/run_coroutine_blocked_release_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --sanitizers --thread-sanitizer
python3 -B tests/harness/run_coroutine_state_probe.py --cc /usr/bin/clang --compiler /path/to/meoc --sanitizers
```

The sanitizer option enables LSan on Linux and disables it on macOS.
