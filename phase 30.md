# Phase 30 — Language consistency and correctness

> **Status:** complete · **Authority:** implementation and verification record · **Owner:** language and compiler

Follow the [V1 rule hierarchy](docs/language/specification.md#which-rule-governs).
Keep one permanent owner for each managed root. Functions cannot receive
strong ownership. Weak references expire and embedded children stay with
their parent. Native transfers require explicit `unsafe`. The `v_`, `s_`, `w_` and `e_` prefixes remain unchanged.

## Findings after the record migration

The [redesign](struct_class_redesign.md#removing-ordinary-structs-option-a)
retired ordinary structs. This resolves the earlier custom constructor
bypass and inferred receiver mutation for those types. Keep behavior and
validation in classes. Use [records](docs/language/syntax.md#boundary-records)
for channel snapshots, C exports and ordered text replies. Imported C
struct layouts retain their own rules.

Windows CLI checks with the current installation rejected a record in a
class field and preserved the previous executable. A class copy retained
the source's final ID of 42. This agrees with the copy rules and matters
for classes that require unique identities.

**30.1 decision.** Replace the output parameter with an immutable
`ReceiveResult<T>` local. Both receive operations take zero arguments.
The compiler checks the status of the same result before allowing access
to its payload. Explicit assignment applies ordinary `final` and nullable
flow rules. No caller binding changes merely because a message arrived.

```meo
module review;
import std.console { print };
record Msg { string v_name; }
void main() {
    Channel<Msg> s_q = new Channel<Msg>(1, 1024);
    Sender<Msg> v_tx = s_q.sender();
    Receiver<Msg> v_rx = s_q.receiver();
    v_tx.trySend(Msg("second"));
    final ReceiveResult<Msg> v_result = v_rx.tryReceive();
    if (v_result.status == ChannelStatus.Received) {
        final Msg v_message = v_result.value;
        print(v_message.v_name);
    }
}
```

## Phase 30.2 findings

A direct `yield()` in `atomic` or `finally` must fail during compilation.
The Windows baseline accepted these indirect paths in `atomic`. Each
program failed at the runtime guard with another task scheduled. The
[regression project](tests/harness/phase30_2.py) contains the declarations
and checks the same calls with and without a peer.

| Operation | Missing check | Required behavior |
| --- | --- | --- |
| `v_mode.waitHere()` | Enum method bodies were skipped during call analysis | Follow user methods and their callback arguments |
| `Implicit s_box = new Implicit()` | Only an explicit `super()` contributed a call | Follow the zero-argument base constructor, including synthesized chains |
| `s_box.install()` followed by a copy of `s_box.v_job` | A method could replace a field previously assigned a safe function | Discard the field proof when a method can expose the receiver |

A separate regression involved a bound virtual method. If a fresh
strong local has exactly the class it declares, the compiler can check
that specific implementation. A base-typed local holding a derived object
must still account for a suspending override.

The runtime guards remain in place. The compiler still permits
`trySend()` and `tryReceive()` in both regions.

## Implementation work under existing rules

Reproduce the earlier Windows findings below on the migrated compiler
before changing it. Record the expected rule, actual result and smallest
project for each discrepancy.

- [x] **30.1 Checked receive results.** Verified the [channel contract](docs/language/concurrency.md#using-channels)
  through [CLI, rollback and allocation tests](tests/harness/phase30.py).
  Windows x64 and WSL Linux x64 passed debug and release, 14 rejection
  and rollback cases, the final-value suite and the quick tier. Runtime
  checks covered all 99 observed allocation sites with one-time and
  persistent failure. Peak tracked storage was 2,153 bytes and final
  storage was zero. Compiler cleanup passed 150 allocation failures.
  Linux ASan warned about limited context-switch support. Experimental
  macOS, live networking, stress and 10.10 were outside this verification.
- [x] **30.2 Atomic blocks and cleanup.** Compare direct suspension with
  enum methods, implicit and explicit base constructors, interface dispatch,
  generic calls and callbacks replaced by methods. Earlier indirect calls
  passed compilation and failed at runtime. Require consistent diagnostics
  with and without another runnable task. Keep nonblocking channel calls legal.
  Windows x64 and WSL Linux x64 passed 45 rejection cases, debug and
  release execution, and failed-build rollback. Runtime checks covered
  30 allocation sites with zero live bytes at exit. Compiler cleanup passed
  151 allocation failures on Windows and 150 on Linux.
- [x] **30.3 Native calls and destruction.** Check `atomic_safe` on
  release through explicit close, embedded removal, replacement and scope
  exit. Earlier removal ran an unmarked release while explicit close was
  rejected. A pure `isOpen()` check should incur no release. Verify lexical
  `unsafe` boundaries inside closures, tasks and isolates. Preserve managed
  ownership, bounds, read-only access and final checks inside `unsafe`.
  Windows x64 and WSL Linux x64 passed 29 rejection cases, debug and
  release execution, bounds checks and rollback. Nine native acquisitions
  matched nine releases. Runtime probes covered 30 allocation sites and
  compiler probes covered 157, with zero tracked allocations left live.
- [x] **30.4 Parameters and borrowing.** Reconcile the
  [parameter table](docs/language/type-capabilities.md#parameters-and-results)
  with scoped lists, buffers, callback views and C export copies. Test
  aliasing, capture, indirect suspension and failure. An enum call previously
  yielded during a scoped list borrow. Inventory package migrations before
  changing signatures. Preserve staged filesystem output and rollback.

  Windows x64 and WSL Linux x64 passed 24 rejection cases, debug and
  release, directory rollback and the frozen C and C++ export clients.
  Runtime checks covered 52 allocation sites and compiler checks covered
  148, with zero live tracked allocations. The scoped buffer suite also
  passed 18 rejections and 75 allocation sites on both hosts. Copied and
  borrowed callback frames passed release and stopped-dispatch checks.

  **Migration inventory before 30.11.** A source scan counted parameter
  slots in Meo function and method definitions, including private helpers.
  No signature changes are part of 30.4.

  | Source | Mutable value list | Mutable buffer | Read-only buffer |
  |---|---:|---:|---:|
  | Standard library | 1 | 50 | 58 |
  | External packages | 0 | 31 | 0 |
  | Applications | 0 | 3 | 0 |

  [listDirectory](stdlib/filesystem/src/filesystem/api.meo) is the only
  list declaration. Its [paths caller](stdlib/paths/src/paths/api.meo)
  passes a local. Replacing the borrow with a weak parameter would lose
  the checked storage swap that commits staged names after a successful
  close. Direct appends could expose partial results. The order package
  swaps two locals and needs no signature change.

  Buffer declarations occur in address, builder, bytes, encoding,
  filesystem, hash, http, io, json, native, process, random, regex, text,
  time and zip. External packages are nuklear, nuklear_sdl, sdl and
  typography. Applications are note_service and sdl_window. Any migration
  needs to retain shared reads, exclusive writes and synchronous forwarding.
  Reply views and C export adapters have distinct lifetimes, as documented
  in the [parameter table](docs/language/type-capabilities.md#parameters-and-results).

- [x] **30.5 Closures and exceptions.** Reject capture of a caught exception
  in Meo before C generation. Allow copying eligible fields first. Compare
  strong closure names with explicit weak observations after owner expiry.

  **Approved capture rule.** Previously a nested body could name a strong
  callable directly and silently receive an expiring handle. Require an
  explicit `w_` or `v_` handle before capture. Calling the strong name in
  its declaring scope remains valid. A copied handle cannot prolong the
  environment's life. Reject caught exception bindings at the reference
  in the Meo source, including through nested closures. Copy eligible
  fields inside the handler before creating the closure or task.
  Windows x64 and WSL Linux x64 passed 12 source-located rejections,
  debug and release execution, failed-build rollback and 19 existing
  runtime cases. The new probes covered 87 runtime allocation sites and
  152 compiler allocation failures with zero live tracked allocations.
- [x] **30.6 Tasks, isolates and channels.** Check the
  [type matrix](docs/language/type-capabilities.md#capture-suspension-and-communication)
  against the new record restrictions. Exercise nested collections, aliases,
  generic substitutions, direct endpoints, repeated awaits and isolate-local
  static roots. Verify sender mutation leaves a queued snapshot independent.
  Reject hidden references and illegal captures or results recursively.

  **Approved native capture rule.** Check C records recursively for native
  pointers before capture by a closure or task. Pointer-free C records
  remain eligible within one isolate. No C record may cross an isolate
  boundary or travel through a channel.
  Windows x64 and WSL Linux x64 passed 36 project rejections, debug
  and release execution, rollback, native record checks and 17 runtime
  cases. The snapshot probe covered 165 runtime allocation sites and
  compiler cleanup covered 148 failure points with zero live tracked
  allocations. Linux ASan warned about partial support for context switching.
- [x] **30.7 Cancellation and resources.** A TLS session tracks a local
  operation through a weak reference. Cancellation expires it even when
  the cleanup budget skips `finally`. The session stays disconnected until
  reconnect. Close, reconnect or destruction retires any remaining handle.
  [Session tests](tests/harness/phase30_7.py) on Windows x64 and WSL
  Linux x64 held a worker across reconnect, rejected overlapping calls
  and verified exactly one release per owner after last use. Debug,
  release and tracked runs passed with budgets 10,000 and zero. WSL
  loopback TLS balanced two connections and four operations per tracked
  run with zero live bytes. ASan warned about partial context switching
  support. Windows networking and macOS were not run.

## Implemented design decisions

- [x] **30.8 Classes and records.** The contextual
  [`noncopyable class` modifier](docs/language/class-copy-and-field-prefixes.md#identity-and-copying)
  blocks structural copies through subclasses, generic specializations and
  embedded objects. Private and final values still copy in eligible classes.
  Weak observations keep the original target. Dynamic type mismatches still
  raise `InvalidCastException`, including for a polymorphic embedded child.
  Keep conversions in top-level functions. The [package examples and copy
  measurements](docs/guides/class-migration.md#measure-the-cost-of-each-snapshot)
  show why small messages matter. Windows x64 and WSL Linux x64 passed
  [13 project rejections, rollback and allocation checks](tests/harness/phase30_8.py).
  The three sweeps covered 86, 6 and 26 runtime allocation sites. Compiler
  cleanup covered 154 failures. Tracked final bytes were zero. Linux ASan
  warned about partial support for context switching.
- [x] **30.9 Calls and callbacks.** [Optional invocation](docs/language/functions-and-closures.md#callable-ownership)
  skips arguments on expiry and checks the saved target again after
  evaluation. Ordinary callable calls retain eager evaluation. Captured
  bindings are read-only. Reject weak and callable returns proven to
  depend on a local owner. Keep caller-provided references and uncertain
  lifetimes legal. Report invalid named arguments at the label. Preserve
  written argument order, ordinary overload priority and explicit generic
  selection. Windows x64 and WSL Linux x64 passed the [CLI project](tests/harness/phase30_9.py)
  in debug and release, 20 rejections with rollback, 20 runtime cases
  and 773 existing rejection checks. The probes covered 134 runtime
  allocation sites and 161 compiler failures with zero live tracked bytes.
- [x] **30.10 Primitives and collections.** Check signed and unsigned
  64-bit conversions for all enums and flags. Out-of-range output raises
  `ConversionError`, invalid input raises `EnumConversionError` and
  `try` variants return null. Rename conflicting members and methods.
  Replace weak null assignments with `removeAt(index)` or `remove(key)`.
  Reject expired replacements and retain automatic cleanup on target death.
  Windows x64 and WSL Linux x64 passed the [project tests](tests/harness/phase30_10.py)
  in debug and release, 11 rejections with rollback, 26 runtime cases and
  773 existing rejection checks. The focused probes covered 77 runtime
  allocation sites and 158 compiler failures with zero live tracked bytes.
- [x] **30.11 Visible ownership.** Reject direct strong arguments to
  Meo functions, methods, constructors, callables, collection methods and
  class copy. Create an explicit weak observation before calling. A copy
  requires its existing same-class fallback. Native resource owners
  cannot be passed to Meo or given local weak aliases. Unsafe C adapters
  and export copies retain their separate contracts.
  Replace scoped list parameters with ordinary weak lists. Exchange
  value list contents without exchanging storage pointers. Directory
  output commits only after enumeration and close, with a live destination.
  Use `NativeBuffer w_data = s_data;` for scoped buffer access. Preserve
  read-only access and detect conflicting aliases through forwarding.
  Migrate revision 70 packages, applications, author tools and examples.
  Windows x64 and WSL Linux x64 passed the [project and cleanup checks](tests/harness/phase30_4.py)
  with 40 rejections, debug and release execution, rollback, 80 runtime
  allocation sites and 155 compiler failures with zero live tracked bytes.
  Both hosts passed 19 runtime cases, 773 rejection checks, the quick tier,
  final values, class copy, scoped buffers and 15 installed-package projects.
  Windows also emitted C for 72 examples without running them.

## Verification

- [x] **30.12 Regression and cleanup.** The [offline suite](tests/harness/phase30_12.py)
  passed all 15 groups on Windows x64 and WSL Linux x64. The ten Phase 30
  projects exercise 223 rejected programs. Each case checks the same first
  source diagnostic across `meo check`, `meo build` and `meo build --debug`
  and preserves both published executables. The receive and atomic tests
  now execute their debug images. Unsafe native resource views report the
  constructor line, including when the initializer spans multiple lines.
  Both TLS cancellation budgets finished with two opens, two releases,
  no pending workers and zero live tracked bytes using the offline provider.
  The field worker probe covered 32 single and persistent failure sites
  and a successful retry. Compiler and runtime probes checked cleanup on
  success, rejection, exception and injected allocation failure.
  Linux AddressSanitizer warned of partial support for `makecontext` and
  `swapcontext`. Allocation tracking independently reported zero live bytes.
  Quick, record, final-value, 773 rejection and 15 installed-package checks
  passed on both hosts. Experimental macOS, live TCP, Windows 24A, stress
  and 10.10 were outside this run.
