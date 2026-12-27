# Phase 16.6 — Synchronous callback review

> **Historical record.** See [V1](../../language/io-and-native.md#synchronous-callback-feasibility)
> for the entry rules, the [author guide](../../guides/native-review.md#choose-where-a-callback-gets-its-answer)
> for alternatives and the [previous decision](../phase-15/replies.md)
> for the original notification and row visitor cases.

## Provider and deadline

The [provider](../../../tests/fixtures/sync166/provider.c) installs an
application-defined integer function on a private in-memory SQLite 3.55.0
connection. The pinned header declares `sqlite3_create_function_v2` on line
5893, `sqlite3_step` on line 5403 and `sqlite3_result_error_code` on line
6690. The query is a single aggregate over a recursive computation.

```sql
WITH RECURSIVE chain(n,x) AS (
  VALUES(0,?1)
  UNION ALL SELECT n+1,transform(x) FROM chain WHERE n<3
)
SELECT sum(x) FROM chain
```

At seed 2 the sample application returns twice the argument plus one.
SQLite needs 5, 11 and 23 in sequence to produce the first and only row,
41. Every answer is due before the current scalar function returns.
The next input depends on that answer. The author of a reusable package
cannot fix this expression in C and still accept an arbitrary caller's
policy. A snapshot cannot supply the answers for arbitrary policies and
inputs. Queued admission supplies no answer. A cursor sees only the sum
after all three calls. Moving the calculation out of SQL would require
rewriting the caller's SQL and giving up the provider's scalar function
interface. Never block the database thread waiting for a queued handler.

The [row visitor](../../../tests/harness/native_reply_tests.py) remains
a good pull candidate. The [file-only curl writer](../../../tests/harness/native_curl_tests.py)
can decide how many bytes to accept from available capacity alone.
Ordinary notifications remain queued and copied. Neither needs synchronous
managed entry.

## Containment experiment

The [verification harness](../../../tests/harness/native_sync_tests.py) builds
a normal Meo function and a [C test driver](../../../tests/fixtures/sync166/probe.c)
in a single translation unit. SQLite is built separately. A provider gets
an integer ticket and a function of type
`int (*)(uint64_t, int64_t, int64_t *)`. Zero writes a scalar result. One
stops without writing. SQLite translates the stop to `SQLITE_ABORT` (4)
and must return that code from step. A zero scalar is a valid answer.

| Risk | Check and cleanup |
| --- | --- |
| Lifetime | An invocation owns one stack frame. Match a fresh non-wrapping ticket in thread-local storage before looking at the runtime. The original runtime, running coroutine, exception frames and owner boundary must still match. No address of this frame is passed to C. |
| Reentry | Test a real second thread, recursive entry, an old ticket during the next call, a late ticket, cleanup depth, changed runtime, task and owner identities, and a missing output slot. Invalid attempts leave the output sentinel unchanged. |
| Scheduling | Function prologues poll. Use the existing atomic guard around managed execution, including helper calls. Checkpoint cancellation remains active. Force the poll threshold and verify an indirect wait fails before queue mutation. Check that depth restores on every exit. |
| Unwind | A local exception frame above the C provider receives the exception or control outcome. A second invocation after failure cannot overwrite it. No long jump crosses SQLite or provider cleanup. Expire the ticket before forwarding the saved outcome. |
| Provider | Only the private database retains a pointer to the provider's stack policy. Finalize the statement and close the connection inside the same call. Require one registration destructor, one finalization and one close per acquisition. There is no ownership transfer to apply. |

The provider is responsible for keeping the output pointer valid,
honoring stop, arranging synchronous completion and releasing its state
before returning. A thread-local check cannot prove these facts about
arbitrary C. A provider with asynchronous callbacks, a retained context
or no defined stop result needs a different interface.

## Approved decision at 16.6.6

The approved form has two Meo arguments. The type marker is confined
to this external parameter position.

```text
extern "C" int64 query(int64 v_seed, c_reply_int64 v_policy);

int64 policy(int64 v_input) {
    return v_input * 2 + 1;
}

unsafe { query(2, policy); }
```

The approved C entry has the exact prototype
`int64_t query(int64_t, int (*)(uint64_t, int64_t, int64_t *), uint64_t)`.
The first input must finish evaluation before opening a reply scope.
The second Meo argument supplies a named, noncapturing top-level
`int64(int64)` function. No managed address, function value, resource,
transfer or borrowed region is passed as context. Ticket issuance and
expiry belong to the runtime. Only the native package translates a stop
into its own provider's documented error.

## Implementation and review

The [semantic pass](../../../compiler/src/sema/sema_specialization.c)
resolves a named handler in the caller's scope, follows resolved direct
helper targets and rejects cycles. The [effect pass](../../../compiler/src/effects/sema_effects.c)
also rejects entry from `finally` through a helper or callable. The
[lowering](../../../compiler/src/lowering/emit_c_statement_bindings.c)
stages the seed before opening a ticket. The [runtime guard](../../../runtime/concurrency/task_runtime/02_meo_reply_runtime.inc)
is shared by the real program and the fault-injection probe. A normal
task-free program requires no scheduler.

The [handwritten CLI project](../../../tests/fixtures/sync166/direct.meo)
passed before generation was enabled. Its seed throws before C entry,
then the first query computes 41. A second query throws on input 13.
The catch checks that the statement, registration and connection have
all been released. A final decreasing policy produces 2 and includes
a zero answer. Both the direct program and a fresh CLI consumer of
the [generated binding](../../guides/native-review.md#generate-a-synchronous-integer-reply)
check three opens, eight transforms and one stop and print 42.
All three generated imports bind directly, with no generated C wrappers,
manual binding decisions or exclusions. The SQLite adapter remains provider
code. Earlier compilers lacked this parameter marker and could not express
the direct callback. The author tool now emits the handwritten declaration
only when the signature and call-scoped promises match.

Thirty rejected Meo programs cover arity, type, unsafe access, captures,
indirection, indirect suspension, recursion, shared state, task launch,
native calls and cleanup entry. Check, build and LSP agree on the
offending source line. Failed builds preserve the executable. Changed
C signatures, stale headers and invalid review promises cannot replace
the published package. Existing callable and queued event rules remain.

## Verification

See the [machine-readable results](synchronous-replies.json) for the
pinned amalgamation digest, targets, counts and outcomes. Runs were
serial. The file-only libcurl result belongs to the 16.6.1 baseline.
The 16.6.8 checks use the installed quick tier, the reusable analysis
probe and both SQLite commands. The libcurl control was not rerun.

```text
python -B tests/harness/native_analysis_probe.py --save <scratch>/analysis
python -B tests/harness/native_reply_tests.py --compiler <meo> --sqlite <archive> --report reply.json
python -B tests/harness/native_sync_tests.py --compiler <meo> --sqlite <archive> --report sync.json
```

Windows built the independent provider and SQLite as package units.
On Linux and macOS, the fixture uses the bundled Clang and `ar` to
archive both C sources before linking through the normal package plan.
This lets the pinned amalgamation set libc feature macros before the
first system header. The instrumented probes build SQLite directly.
The handwritten CLI ran in release and debug modes. The separate
generated package consumer ran in release mode.

| Host | Task-free peak bytes | Task probe peak bytes | Cursor peak bytes | Final tracked bytes per run | Instrumentation |
| --- | ---: | ---: | ---: | ---: | --- |
| Windows x64 | 257 | 752 | 1,117 | 0 | Allocation ledger and provider counters |
| WSL Linux x64 | 257 | 1,760 | 2,125 | 0 | Ledger, counters, ASan, UBSan and leak detection |
| Experimental macOS arm64 | 257 | 984 | 1,349 | 0 | Ledger, counters, ASan and UBSan without leak detection |

The analysis probe takes `--llvm-root <install>` on Windows. All three
commands use `--sanitize` on POSIX. The Linux ASan run
warned that `makecontext` and `swapcontext` have incomplete support.
The ledger and native counters are independent checks. The comparison
programs exercise different paths and have different allocations.

- The [compiler probe](../../../tests/fixtures/native_analysis_probe.c)
  reused an analysis context across success, a recursive cycle, three
  injected failures and recovery. It checked that each destroyed result
  restored the previous live allocation count. Destroying the context
  released all remaining tracked storage.
- The normal probe ran five statements and released all five databases
  and scalar registrations. Twelve callback invocations included a throw
  on the second transformation and cancellation on entry in a child
  task. The provider observed two stops, suppressed both retry attempts
  and accepted a new call afterward. The task queue was empty at shutdown.
- Overflow, failed exception storage and an indirect wait each ran in a
  fresh process. Each reported the expected first error after three balanced
  provider lifetimes, one stop and one suppressed retry. A separate indirect
  await targeted a ready Meo task. It stopped in the first SQLite
  invocation before incrementing the target reference count or linking
  either end of its waiter list. The experiment forces a scheduling poll
  with another task ready. The handler remains
  on the calling stack. Cancellation is injected through the private
  coroutine flag and observed by a normal runtime checkpoint.
- Each observed Meo runtime allocation was denied once and persistently in
  separate runs. The task-free program covered 14 positions, the task
  probe covered 18 and the existing row control covered 74.
  The harness checked SQLite shutdown and zero live SQLite bytes separately.
  These injections do not replace SQLite's
  allocator or measure libcurl internals.
- A real `meo create cli` project executed a non-suspending callable
  and rejected direct, helper and indirect suspension through the
  existing buffer borrow rules. Check, build and LSP agreed. The old
  executable survived each failed build. The earlier curl control used a local
  file, tested release and debug execution and retained both callable
  rejection diagnostics. The quick suite retained queued delivery.

No live TCP, stress or 10.10 rerun was part of the verification.
