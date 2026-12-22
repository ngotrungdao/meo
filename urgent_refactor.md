# Urgent refactor — independent standard packages

**R1–R9 complete.** See [R9 verification](#r9-verification) for the
current results and remaining limits. Keep the historical evaluations
and [V1 baseline](docs/design/v1-library-baseline.md) for comparison.
Continue the main [roadmap](docs/roadmap.md) at 8.6.1.

## Repair queue after section 10

Preserve single ownership, strong local or static roots, embedded ownership
trees, deterministic cleanup and nonescaping borrows. Keep native resources
and memory charged until the last native access ends. A limitation marked
by design needs a documented guarantee, not a promise the OS cannot keep.

| ID | Limitation found during extraction | Priority | Work |
| --- | --- | --- | --- |
| 1 | R5 replaced TCP type tags with module-scoped readiness owners. | High | R5 |
| 2 | R4 moved construction of `NetworkError` and `NativeStringError` into their packages. | High | R4 |
| 3 | R4 retained bounded UTF-8 storage operations and shared validation after review. | Medium | R4 |
| 4 | Imports can emit unused package functions and native implementations. | High | R2 |
| 5 | R5 loads owner and operation names from the package manifest. | High | R5 |
| 6 | A module mixing inline and linked C functions could skip validation, fail to link or crash the Windows compiler. | Critical | R1 |
| 7 | R8.1 supports independent `native.units` alongside inline sources. R8.2 supports ordered target-specific embedded includes. | Medium | R8 |
| 8 | R8 unifies target selection. Binary formats remain target-specific. | Medium | R8 |
| 9 | C providers must respect bounds, pointer validity and ownership contracts. | By design | R8, R9 |
| 10 | Blocking native calls can indefinitely delay deadlines, cancellation and cleanup. | High | R3.1 |
| 11 | R3 resolved the empty input, multiple handle and staged failure data restrictions. | High | [R3](#r3-verification) |
| 12 | TCP borrows directly. Workers still need private storage for rollback and late completion. | Medium | R3.2, R9 |
| 13 | Default ceilings allow one isolate to fill capacity. R3.3 rotates worker turns among accepted jobs. | Medium | R3.3 |
| 14 | R7.1 interrupts pending console waits and preserves uncommitted input. Synchronous and noninterruptible device calls can still block. | High | R7 |
| 15 | Failed writes and flushes may leave partial output with unknown progress. | By design | R7 |
| 16 | R6.1 shares OS event registrations across child waits. Cleanup covers direct children only. | High | R6 |
| 17 | Blocked OS reads can delay shutdown. Direct writes can be partial. R3 preserves the worker startup code for filesystem reads. | Medium | R3.1, R9 |

- [x] R1 Fix mixed inline and linked C interoperability. See [verification](#r1-verification).
- [x] R2 Remove unreachable functions and unused native dependencies. See [verification](#r2-verification).
- [x] R3 Generalize asynchronous native operations and review shared capacity. See [verification](#r3-verification).
- [x] R3.1 Cancellable native operations. See [verification](#r31-verification).
  - [x] R3.1.1 Audit native cancellation capabilities on Windows, Linux WSL and macOS. See the [host audit](docs/design/native-cancellation-audit.md).
  - [x] R3.1.2 Define cancellation, completion races and final-access acknowledgement.
  - [x] R3.1.3 Implement and verify cancellable backends for supported operations.
  - [x] R3.1.4 Preserve a safe bounded blocking fallback without replaying submitted work.
- [x] R3.2 Reduce staging memory.
  - [x] R3.2.1 Define exclusive buffer leases and prevent conflicting access and escape.
  - [x] R3.2.2 Implement immutable input leases where ownership permits.
  - [x] R3.2.3 Implement writable leases where failure guarantees permit.
  - [x] R3.2.4 Bound staging and streaming memory while preserving rollback guarantees.
- [x] R3.3 Fair scheduling.
  - [x] R3.3.1 Define admission fairness and preserve immediate rejection for existing callers.
  - [x] R3.3.2 Implement per-isolate queues and round-robin admission for waitable work.
  - [x] R3.3.3 Prevent starvation and bound queued resource retention.
- [x] R3.4 Verify ownership, cancellation races, memory use, fairness and cleanup on all three platforms.
- [x] R4 Remove compiler-specific exception layouts and review UTF-8 lowering. See [verification](#r4-verification).
- [x] R5 Complete network package independence. See [verification](#r5-verification).
- [x] R6 Replace child polling with event-driven readiness and document termination scope. See [verification](#r6-verification).
- [x] R7 Add asynchronous console operations and preserve partial-output reporting. See [verification](#r7-verification).
- [x] R7.1 Interrupt blocked console waits and preserve pending input across cancellation. See [verification](#r71-verification).
- [x] R6.1 Share child readiness across tasks and isolates. See [verification](#r61-verification).
- [x] R8 Improve native package structure, target selection and C provider contracts. See [verification](#r8-verification).
- [x] R8.1 Compile and link independent C translation units. See [verification](#r81-and-r82-verification).
- [x] R8.2 Use manifest-driven embedded includes and shared source emission. See [verification](#r81-and-r82-verification).
- [x] R9 Recheck ownership, leaks, compatibility and the [performance baseline](docs/design/v1-library-baseline.md#r9-verification). See [verification](#r9-verification).

## Goal

Standard packages may depend on one another. Each package owns its Vo4
API and native implementation. A third party must be able to build an
equivalent package with documented interfaces and replace its C code
without rebuilding the compiler. Keep Clang as the default.

## Verified starting point

- [x] 8.2 established standard package discovery, canonical identity,
  revision checks, dependency resolution and isolation. See the
  [package tests](tests/fixtures/standard_package_tests.py).
- [x] 8.3.13 moved console I/O into the package. The
  [replacement test](tests/fixtures/console_input_tests.py) builds
  `myconsole` and swaps the C implementation. [8.3.10 was rerun](docs/design/console-process-audit.md#8310-verification-after-package-separation).
- [x] 8.4.3–8.4.5 moved filesystem types and five public wrappers into
  Vo4. The compiler still supplies native operations and bindings.

## Work order

### 1. Common native package architecture

- [x] 8.3.14.1 [Audit actual package dependencies, native calls and compiler bindings](docs/design/native-package-audit.md).
- [x] 8.3.14.2 [Define compiler, runtime and package boundaries](docs/design/native-packages.md).
- [x] 8.3.14.3 [Define the common manifest, sources and test layout](docs/design/native-packages.md#83143-common-package-layout).
- [x] 8.3.14.4 [Evaluate multiple native sources against the single-source baseline](docs/design/native-packages.md#83144-multiple-native-sources).
- [x] 8.3.14.5 [Evaluate platform selection](docs/design/native-packages.md#83145-platform-selection).
- [x] 8.3.14.6 [Define borrowed string and buffer lifetimes](docs/design/native-packages.md#83146-borrowed-string-and-buffer-lifetimes).
- [x] 8.3.14.7 [Native resource acquisition and release](docs/design/native-packages.md#83147-native-resource-acquisition-and-release).
- [x] 8.3.14.8 [Asynchronous completion and acknowledgement](docs/design/native-packages.md#83148-asynchronous-completion-and-acknowledgement).
- [x] 8.3.14.9 [Error translation and remaining gaps](docs/design/native-packages.md#83149-error-translation-and-remaining-gaps).

Section 1 is complete at the design level. The extraction gaps in 8.3.14.9
remain open until verified for each package.

### 2. Dependency resolution and package independence

- [x] 8.3.14.10 Verify [dependency resolution](docs/design/native-packages.md#831410-dependency-resolution)
  and transitive native inputs in standalone, application and library builds.
- [x] 8.3.14.11 Verify [package independence](docs/design/native-packages.md#831411-package-independence)
  through replacement, isolation and legacy imports.

### 3. C interoperability and independent `std.native`

- [x] Move `NativeStringError` to Vo4 and preserve implicit conversions.
- [x] Complete physical separation using the [C interoperability plan](docs/design/c-interop-plan.md).

- [x] 3.1 [Audit the C interoperability contract](docs/design/c-interop-audit.md)
- [x] 3.2 [Generalize scoped buffer parameters](docs/design/c-interop-plan.md#32-generalize-scoped-buffer-parameters)
- [x] 3.3 [Bridge counted bytes and managed strings](docs/design/c-interop-plan.md#33-bridge-counted-bytes-and-managed-strings)
- [x] 3.4 [Standardize native results and error translation](docs/design/c-interop-plan.md#34-standardize-native-results-and-error-translation)
- [x] 3.5 [Verify persistent state and resource ownership](docs/design/c-interop-plan.md#35-verify-persistent-state-and-resource-ownership)
- [x] 3.6 [Define asynchronous completion and final access](docs/design/c-interop-plan.md#36-define-asynchronous-completion-and-final-access)
- [x] 3.7 [Verify ABI compatibility and cleanup](docs/design/c-interop-plan.md#37-verify-abi-compatibility-and-cleanup)
- [x] 3.8 [Physically extract std.native](docs/design/c-interop-plan.md#38-physically-extract-stdnative)
- [x] 3.9 [Prove independent replacement](docs/design/c-interop-plan.md#39-prove-independent-replacement)

### 4–10. Extract in dependency order

- [x] 4. `std.text` — establish shared UTF-8 and encoding utilities
  needed by consumers. Keep string representation and lifetime in core.
  Complete remaining conversion and Unicode work under 8.6.
- [x] 5. `std.console` — 8.3.14.12 recheck the existing extraction against
  the shared architecture and verify its dependencies.
- [x] 6. `std.filesystem` — move platform paths, binary operations,
  creation, truncation and metadata into the package.
- [x] 8.4.6 Extract synchronous text reads, writes and staged saves.
- [x] Complete 8.4.7–12 for directories, removal,
  rename, async reads, compiler cleanup and verification.
- [x] 7. `std.process` — separate argument and exit APIs from startup.
- [x] 7. [Child ownership, pipes and asynchronous readiness](#section-7-child-streams)
  complete 8.5.11 and the process portion of 8.5.12.
- [x] After section 7, [revisit console limitations](docs/design/improvements.md#console-review-after-stdprocess-extraction) covering blocking calls, partial output and unused native code.
- [x] 8. `std.net` — reuse the asynchronous interface for listeners,
  connections, deadlines, backpressure, cancellation and deferred close.
- [x] 9. 8.7 — evaluate collection utilities individually. Preserve
  embedded identities, weak expiration and mutation safety. Record which
  operations must stay intrinsic and why.
- [x] 10. 8.8–9 — remove obsolete compiler bindings, signature tables,
  special lowering and embedded library implementations. Verify source
  compatibility, C/C++ ABI, cleanup, generated size and performance.

## Proposed dependency graph

The first four rows are verified. The remaining rows are candidates.
Add only demonstrated dependencies. All six revision 16 providers resolve
standard imports through the catalog without application lockfile entries.

| Consumer | Candidate dependencies |
| --- | --- |
| `std.native` | Core runtime |
| `std.text` | `std.native` |
| `std.console` | `std.native`, `std.text` |
| `std.filesystem` | `std.text`, `std.native` |
| `std.process` | `std.native`, `std.text` |
| `std.net` | Core runtime only (verified) |

Applications can write `import std.filesystem as fs;` without listing
implementation dependencies. Standard imports resolve installed providers.
Declare ordinary local dependencies by path.

- Allow applications, third-party packages and standard packages to
  consume standard packages. Reject cycles and dependencies from a
  standard package back into the application or outside the distribution.
- Resolve transitive dependencies once per canonical identity, including
  native inputs. Preserve private visibility and avoid implicit re-exports.
- Report failures through typed exceptions. Leave display decisions to
  callers so libraries need no console dependency just to report errors.

## Acceptance gate for each extracted package

Use this reusable checklist for each extraction. See the [R9 results](#r9-verification). Record
platforms, test commands, results and unresolved limitations before
marking a package complete.

- [x] Build a renamed ordinary dependency with its required dependencies.
  Run the same examples, then replace its native implementation and verify
  changed behavior with the same compiler executable.
- [x] Verify unused implementations are absent and shared dependencies
  appear once. Check both standard and legacy import spellings.
- [x] Confirm no compiler-specific operation tables, error layouts,
  privileged ownership rules or package-specific C lowering remain.
- [x] Maintain single ownership, strong local/static roots, deterministic
  scope cleanup and nonescaping borrows. Release native handles exactly once.
- [x] Inject allocation failures and check partial acquisition, exceptions,
  cancellation and shutdown. Retain pending storage until acknowledgement.
  Check outstanding allocations and handles, including failure paths.
- [x] Verify Windows, Linux WSL and macOS. Record sanitizer and leak-check
  coverage and any platform limits.

## Verification log

Append a dated entry for each completed step. Keep blocked items unchecked.

### 2026-12-22 UTC — 8.3.14.1

Reviewed all five revision 9 manifests and source trees, import resolution,
C emission and runtime registration. The [audit](docs/design/native-package-audit.md)
found one explicit package edge (`console → native`), implicit native
loads and no declared package dependencies. Proposed edges remain unverified.
Static review only. Next is 8.3.14.2.

### 2026-12-22 UTC — 8.3.14.2

Defined [native package boundaries](docs/design/native-packages.md) against
the revision 9 audit, ownership rules, filesystem failure guarantees and
7.8.9 package operations. The design preserves ordinary interop, single
ownership and acknowledgement before release. Managed outputs and readiness
remain implementation gaps. Documentation review only. Next is 8.3.14.3.

### 2026-12-22 UTC — 8.3.14.3

Defined the revision 9 package layout and repository-only test convention.
Checked all five manifests, entry modules, native source paths and fallback
generation. Ran `stage_stdlib` on a temporary copy with additional sample
files. The sibling helper and target archive shipped. Tests, lockfile,
nested Vo4 source and loose C source stayed out. No production packages
moved and no compiler or runtime tests ran. Next is 8.3.14.4.

### 2026-12-22 UTC — 8.3.14.4

[Compared native inputs](docs/design/native-packages.md#83144-multiple-native-sources)
with temporary `myconsole` clients on Windows, Linux WSL and macOS.
`vo4c build` and byte-level checks passed for the original, preassembled
and replaced headers. Sibling includes and the `sources` key failed on
all three. Clang C99 objects linked via a static archive on Windows and
WSL. macOS rejected that archive format and passed with a dynamic library.
Retain one self-contained source or use declared libraries for separate
units. No compiler changes or new manifest keys. No leak sweep in this
build comparison. Next is 8.3.14.5.

### 2026-12-22 UTC — 8.3.14.5

[Evaluated platform selection](docs/design/native-packages.md#83145-platform-selection).
Temporary `vo4c build` and standalone clients ran on Windows x64, Linux
WSL x64 and macOS ARM64 with both prebuilt adapters and source branches.
Missing and malformed inputs preserved prior executables. Ordinary
dependencies required literal paths. Cross-target checks covered path
selection and rejection only for Linux ARM64, Android and the iOS simulator.
Keep revision 9 selection rules. No compiler changes or leak sweeps.
Next is 8.3.14.6.

### 2026-12-22 UTC — 8.3.14.6

Defined [borrowed string and buffer lifetimes](docs/design/native-packages.md#83146-borrowed-string-and-buffer-lifetimes).
Reviewed argument lowering, terminated copies, bounded conversion, view
epochs, console calls and asynchronous staging against revision 9.
C providers remain responsible for actual readable bounds, aliasing and
non-retention. Static review only. Next is 8.3.14.7.

### 2026-12-22 UTC — 8.3.14.7

Checked factory registration, conditional outputs, ownership transfer,
replacement and release against native lowering and owner cleanup. Recorded
logical close, deferred release and failure priority.

### 2026-12-22 UTC — 8.3.14.8

Traced scoped staging, admission, early and late completion, withdrawal
and shutdown. Documented the distinction between delivery and final access.
Readiness and retained callbacks still need separate extraction evidence.

### 2026-12-22 UTC — 8.3.14.9

Checked wrapper errors, file close details and reserved worker statuses.
Recorded remaining ordinary-package gaps, including compound errors on
failed async operations. Section 1 complete by static review. No compiler
changes or runtime tests. Next is section 2, starting with 8.3.14.10.

### 2026-12-22 UTC — 8.3.14.10

Ran `python tests/fixtures/package_independence_tests.py --compiler <vo4c> --cc <clang>`
on Windows, Linux WSL and macOS. Standalone, locked application and C
library consumer passed with a temporary transitive native dependency.
Verified visibility, revision checks, cycles, missing inputs and preserved
outputs. The Windows `standard_package_tests.py` suite also passed with
2,919 package allocation failures and 158 revision mismatch failures.
Both sweeps reported 52 stable handles.

### 2026-12-22 UTC — 8.3.14.11

The same fixture passed renamed package replacement, restoration, unused
code omission and legacy exception identity on all three platforms.
Registered it in the three package test runners. No production dependency
changes or new sanitizer runs. Per-package lifetime checks remain required.
Next is item 3, `std.native`.

### 2026-12-22 UTC — Section 3, `std.native`

- [x] Moved `NativeStringError` from the installer to the package API.
  Generated the legacy fallback from the same file. An ordinary renamed
  copy catches its own errors and cannot intercept the canonical type.
- [x] Verified implicit and explicit conversions, generic discovery,
  transitive imports, invalid layouts and output preservation. Shared
  one error emitter. Intrinsics retain the checked conversion layout,
  ABI, buffer bounds, ownership and nonescaping pointer rules.
- [x] Ran `python tests/fixtures/<suite>_tests.py --compiler <vo4c> --cc <clang>`
  for `package_independence`, `native_string`, `native_borrowed_string`
  and `utf8_streaming` on Windows, Linux WSL and macOS. Guarded copies,
  balanced native release events, 186 borrowed and 22 streaming allocation
  failures per platform, bounded memory and decoder restrictions passed.
- [x] Windows `standard_package_tests` passed 2,924 compiler/package and
  158 revision failure injections at 52 stable handles. AddressSanitizer
  passed the generated streaming program on macOS and Linux WSL.
  Windows used allocation and handle accounting. No separate macOS
  leak sanitizer run.
- The exception has no native implementation to swap, retained handles
  or async operations. Full codec independence remains open. Keep the
  decoder runtime-backed pending section 4 (`std.text`) and 8.6.

### 2026-12-22 UTC — Section 3 reopened

The previous checks covered the exception declaration and existing runtime
behavior. They did not demonstrate independent decoder replacement.
Start with 3.1 and keep section 4 pending through 3.9.

### 2026-12-22 UTC — 3.1 C interoperability audit

The [contract matrix](docs/design/c-interop-audit.md) records eight
C emission probes and frozen C/C++ client syntax checks on Windows,
Linux WSL and macOS. Results agreed. No compiler or ABI changes.
Next is 3.2, scoped buffer forwarding. Keep export copying intact.
Runtime cleanup and binary compatibility verification remain in 3.7.

### 2026-12-22 UTC — 3.2 Scoped buffer parameters

Ordinary functions and concrete methods now use the same
[scoped access rules](docs/design/syntax.md#scoped-buffer-parameters)
as filesystem wrappers. The caller owns storage. Parameters cannot resize,
escape or suspend. Read-only access propagates through local views and
forwarding calls. The compiler reuses the resource suspension analysis.
C exports keep copy-in and copy-out. Direct unsafe calls on owned locals
retain their existing alias contracts. C code remains responsible for
bounds, constness, non-retention and avoiding reentrant invalidation.

- Windows, Linux WSL and macOS passed `scoped_buffer_tests.py` and
  `native_buffer_tests.py` in `tests/fixtures` with `--compiler` and `--cc`.
  The [new fixture](tests/fixtures/scoped_buffer_tests.py) exercises a
  locked package with its own C source, 17 standalone and two package
  rejections, and 58 allocation sites with single and repeated failure.
  The existing buffer suite measured 2,290 failure positions in six sweeps
  per platform. Allocation tracking reported no outstanding storage.
- On all three hosts `tests/harness/stdlib_distribution.py` passed.
  Compiled the frozen ABI v2 C and C++ clients against their original
  header, then linked and ran them against the rebuilt exports library.
  The original fixtures are unchanged.
- Windows passed `standard_package_tests.py` (2,924 package and 158
  revision failure positions, stable at 52 handles) and `filesystem_tests.py`.
  Linux WSL and macOS passed `run_linux_filesystem_tests.py` for POSIX
  hosts, including 206 measured save failure positions. The generated
  scoped program passed AddressSanitizer with runtime validation on both.
  Windows used runtime allocation accounting without AddressSanitizer.

Next is 3.3, checked conversion between counted bytes and managed strings.

### 2026-12-22 UTC — 3.3 Counted bytes and managed strings

[Counted UTF-8](docs/design/syntax.md#counted-utf-8-conversion) uses
`readUtf8(offset, length)` on local and scoped buffers. The runtime
validates before copying into independent managed storage. The existing
`writeUtf8` handles the reverse direction. Console input reads one complete
line without allocating a decoder. The streaming decoder shares prefix
validation and keeps retryable state. Physical extraction remains in 3.8.

On Windows, Linux WSL and macOS ran `python tests/fixtures/<suite>_tests.py
--compiler <vo4c> --cc <clang>` for `utf8_streaming`, `scoped_buffer`
and `console_input`. All passed. The [counted fixture](tests/fixtures/utf8_counted.vo4)
covered embedded NUL, malformed and split scalars, empty and overflowing
ranges, owned results and 104 allocation positions with single and
persistent failures. Scoped tests covered 58 positions twice and an
ordinary package converting C-written bytes. Streaming cleanup covered
22 failures. No allocation imbalance was reported. Frozen C and C++ v2
clients passed on each host. AddressSanitizer passed the counted fixture
on Linux WSL and macOS. Windows used runtime allocation accounting.

### 3.4–3.7 Native results, ownership, final access and ABI verification

The [contract and reproduction commands](docs/design/native-results.md)
cover the ordinary locked package, checked publication, partial construction,
replacement, handle accounting, deferred release and asynchronous drain.
Windows, Linux WSL and macOS passed the listed suites, including the
unchanged ABI v2 clients. The new wrapper passed 197 single and 197
persistent failures on each host. The four async cases passed 285 positions
in each mode per host. No unexpected allocation or handle imbalance was
reported. Linux WSL and macOS also passed the owner and release sanitizer
runs. Windows used runtime accounting.

### 3.8 Physical extraction of `std.native`

The [decoder](stdlib/native/src/native/native.vo4) and
[stream adapter](stdlib/native/native/stream.h) now use the ordinary
[manifest](stdlib/native/vo4.toml). Removed the compiler runtime tag,
constructor, method dispatch and decoder storage. The approved design uses
ordinary class ownership. An embedded field owns its instance and weak
observers expire with that owner. Only copied scalar state persists.
See the [remaining core responsibilities and source-only fallback](docs/design/native-packages.md#streaming-decoder-extraction-in-38).

Windows, Linux WSL and macOS passed `utf8_streaming_tests.py`,
`scoped_buffer_tests.py`, `package_independence_tests.py`,
`console_input_tests.py`, `abi_v2_tests.py`, `generic_matrix.py` and
`runtime_owner_operations.py`. The streaming suite exercised 109 counted,
29 streaming and 23 embedded lifetime allocation positions in both
single and persistent failure modes. The 10,000-cycle bounded-memory test
passed. Linux WSL and macOS repeated the suite with `--asan`. No tracked
leak or sanitizer failure was reported. The Windows semantic expression
probe also passed without C generation.

### 3.9 Independent replacement

- [x] Built `mynative` as an ordinary dependency. Changed one temporary C
  header at a time and restored both byte for byte. The compiler, Vo4
  sources, manifests and lockfiles retained their original hashes.
- [x] Verified [standalone, locked application and C library results](docs/design/c-interop-plan.md#39-prove-independent-replacement).
  Both standard spellings select one adapter. Implicit conversion alone
  emits none. The ordinary package uses a distinct C prefix and guard.
- [x] Confirmed ordinary decoder dispatch and ownership. The core still
  checks `NativeStringError` fields for intrinsic conversions. No private
  runtime layout is used by the replacement.
- [x] Verified copied bytes, retry after incomplete finish, scoped buffer
  access, embedded ownership and weak expiry. These adapters acquire no
  handles and submit no asynchronous work. See [3.7](docs/design/native-results.md#37-verification)
  for cancellation and shutdown coverage.
- [x] Injected single and persistent failures at 22 replacement allocation
  positions plus 109 counted, 29 streaming and 23 embedded positions.
  No unexpected live allocations were reported.
- [x] Windows, Linux WSL and macOS passed the following commands using
  each platform's local compiler and Clang. Windows used allocation
  accounting. Linux WSL and macOS added `--asan` to the streaming suite.
  The replacement probe itself used runtime accounting on all hosts.

```sh
python tests/fixtures/package_independence_tests.py --compiler <vo4c> --cc <clang>
python tests/fixtures/utf8_streaming_tests.py --compiler <vo4c> --cc <clang>
python tests/fixtures/abi_v2_tests.py --compiler <vo4c> --cc <clang>
```

### 4. Shared UTF-8 and encoding utilities

- [x] Shipped the [pure Vo4 package](stdlib/text/src/text/api.vo4).
  Its [whole-string and complete-range operations](docs/design/core-packages.md#shared-utf-8-conversions)
  are now used by console. Revision 10 pairs all six manifests with a
  compiler that can resolve the new dependency. The C ABI stays at v2.
- [x] Built an ordinary `mytext` dependency. A temporary Vo4 replacement
  changed only that copy's decoded value in a locked application and C
  library. Restoration returned both to baseline. No new C adapter exists
  for this package. The shared native adapter still passes its own swap test.
- [x] Verified both import spellings, transitive dependency identity and
  shared `NativeStringError` handling. Explicit text imports load the
  native provider. Implicit byte conversion alone omits the stream adapter.
- [x] Verified nonescaping borrows, rejection of writes through read-only
  buffers, invalid offsets, malformed UTF-8, embedded zeroes and preservation
  of the destination after short writes or failed decode. No handles,
  callbacks, workers or pending allocations are introduced.
- [x] Exercised all 69 measured positions twice for the new conversion
  fixture, with single and persistent allocation failures. Streaming
  coverage also checked bounded memory, embedded owners and weak expiry.
  No unexpected live allocations were reported.
- [x] All commands below passed on Windows, Linux WSL and macOS with
  revision 10. Windows used runtime allocation accounting. Linux WSL
  and macOS added `--asan` on the UTF-8 suite. The additional Windows
  `standard_package_tests.py` run checked 4,755 discovery allocation
  failures and 158 revision mismatch failures with stable handle counts.
  The manifest schema and cleanup probe passed for all six providers.

Run with the local compiler and Clang for each host.

```sh
python tests/harness/stdlib_distribution.py --compiler <vo4c>
python tests/fixtures/package_independence_tests.py --compiler <vo4c> --cc <clang>
python tests/fixtures/utf8_streaming_tests.py --compiler <vo4c> --cc <clang>
python tests/fixtures/scoped_buffer_tests.py --compiler <vo4c> --cc <clang>
python tests/fixtures/console_input_tests.py --compiler <vo4c> --cc <clang>
python tests/fixtures/abi_v2_tests.py --compiler <vo4c> --cc <clang>
```

### 5. Console dependency review

- [x] [8.3.14.12](docs/design/console-process-audit.md#831412-console-dependency-review)
  verified that console imports text and native. A console-only consumer
  used both shared text operations. Invalid dependency revisions preserved
  the output and lock. The ordinary copy passed native replacement,
  isolation and restoration without a compiler rebuild.
- [x] Verified shared provider identity, private access, legacy imports,
  unused module omission, standalone compilation and locked application
  and library builds. The C client and frozen ABI v2 clients passed.
- [x] Removed an output forwarding function and duplicate Windows lookahead
  storage. Checked invalid adapter counts, flags, statuses and growth requests
  before publishing results. The package retains no borrowed addresses.
  Host handles remain host-owned. There is no pending async work.
- [x] Checked Unicode, EOF, embedded NUL, growth boundaries, error recovery,
  callable compatibility, prompts and flushing. Each host passed 506
  console allocation positions with single and persistent failures.
  Windows also passed terminal checks, 5,075 compiler and package fault
  positions and 158 revision mismatch positions with stable handle counts.
  No unexpected live allocations or sanitizer failures were reported.
- [x] Windows, Linux WSL and macOS passed the section 4 commands above.
  Add `--cc <clang>` to the distribution check for the resolver-free host.
  On Linux WSL and macOS pass `--asan` to both the console and UTF-8
  suites. Windows used allocation accounting and also ran
  `python tests/fixtures/standard_package_tests.py --compiler <vo4c> --cc <clang>`.

Synchronous host calls can block. Failed writes may be partial. Importing
native brings its whole adapter into generated C even for error-only use.

### 6. Filesystem platform extraction

- [x] Move `readAt`, `writeAt`, `createFile`, `truncateFile` and `info` to
  [ordinary Vo4 and C](docs/design/filesystem-adapters.md#package-entry-points).
  The package owns UTF-8 path validation, Windows conversion, POSIX and
  Windows file operations, handle cleanup and error mapping.
- [x] Remove five compiler bindings, special parameter handling and
  metadata lowering. Bump all six manifests and the compiler to revision
  11 because the old provider requires private bodyless declarations.
- [x] Verify a renamed ordinary package and replace its native metadata
  implementation with the compiler unchanged. Keep both import spellings
  on the same standard provider.

- [x] Windows, Linux WSL and macOS passed `package_independence_tests.py`
  and `stdlib_distribution.py`. Both POSIX hosts passed
  `run_linux_filesystem_tests.py` with descriptor accounting. ASan and
  UBSan reported no errors on binary, metadata and callable probes.
- [x] Windows read, write, mutation and directory suites checked 2,039
  allocation positions in both single and persistent failure modes.
  `standard_package_tests.py` verified 5,075 compiler/package positions
  and 158 revision mismatch positions with a stable 52 handles.

### 8.4.6. Synchronous text files

- [x] Move both `readText` overloads, `writeText` and `saveText` to
  [ordinary package code](docs/design/filesystem-adapters.md#846-synchronous-text-files).
  `std.text` handles counted UTF-8 and `std.native` supplies the conversion
  exception. A local owner keeps the same file open across read-buffer growth.
- [x] Remove the four compiler declarations and synchronous text runtime.
  Revision 12 prevents older compilers from installing duplicate declarations.
  The public C ABI is unchanged.

- [x] Windows, Linux WSL and macOS passed the renamed package test,
  including a replacement C writer that changes only staged output.
  Both POSIX hosts passed the filesystem and distribution suites,
  including 416 save allocation positions, descriptor accounting and
  ASan/UBSan probes for callable and binary operations.
- [x] Windows read, write and save suites covered 2,332 allocation
  positions with single and persistent failures, including close errors
  and temporary-file checks. The compiler cleanup probe held steady at
  52 handles across 5,075 package faults and 158 revision mismatches.
- [x] All three hosts passed `async_file_pool` and tested `async_file`
  at 208 measured positions in both failure modes. The previous fixed
  sweep limit of 96 did not cover the full run.

### 8.4.7 through 8.4.12

- [x] 8.4.7 Create directories and stage names in an owned list. Swap
  contents only after successful enumeration and close.
- [x] 8.4.8 Remove files and directories and rename without replacement.
- [x] 8.4.9 Read asynchronously through bounded worker output. Decode
  counted UTF-8 on the isolate after native file cleanup.
- [x] 8.4.10 Preserve callable and suspension checks. Reject weak, aliased,
  mismatched and suspending list borrows.
- [x] 8.4.11 Remove filesystem runtime templates, error layout installation
  and call lowering. Revision 13 supports a renamed ordinary package.
- [x] 8.4.12 Windows, macOS and Linux WSL passed package independence,
  distribution, 712 rejection cases and async tests. The async reader
  covered 268 allocation positions with single and persistent failures.
  Windows passed all six filesystem suites and compiler cleanup checks
  with 52 handles across 5,075 allocation faults and 158 revision failures.
  POSIX probes checked descriptor balance. AddressSanitizer and UBSan
  passed on both POSIX hosts, including async reads. ASan warns about
  incomplete context-switch support on Linux.

[Adapter guarantees](docs/design/filesystem-adapters.md) include bounded
staging. Request metadata counts toward the byte budget. A blocked OS read
can delay shutdown. R3 subsequently added native startup error reporting.
Broader Unicode policy stays in 8.6.

### Section 7 process startup

- [x] Revision 14 moves argument access, conversion, exit validation and
  `StreamReady` into [std.process](stdlib/process/src/process/api.vo4).
  The [host contract](docs/design/console-process-audit.md#section-7-process-startup)
  keeps startup inputs and the final exit status in the runtime.
- [x] Remove the last bodyless primitive table, parser exception, special
  call lowering and callable wrappers. Keep `ProcessError` validation
  until child operations move out under 8.5.11–12.
- [x] Windows, macOS and Linux WSL passed the renamed package test,
  including exit replacement and restoration (1 → 7 → 1), scheduled
  arguments and 21 single plus 21 persistent allocation failures each.
  Windows and Linux also passed child cleanup and stream tests.

- [x] Windows passed 712 rejection cases and distribution checks.
  The linked-provider probe held at 52 handles across 4,812 allocation
  faults and 158 revision mismatch faults. AddressSanitizer and UBSan
  passed on macOS and Linux WSL with empty, Unicode and malformed inputs.

The [mixed native adapter limitation](docs/design/improvements.md#mixed-inline-and-linked-native-functions)
was open at this checkpoint. R1 below covers both providers together.

### Console follow-up

- [x] Return Windows terminal lines at CR and defer the optional LF.
  Two flags replace the saved UTF-16 unit and pending state.
- [x] Check short writes, stream errors even with a full count, impossible
  terminal progress and flush failures. Keep unknown delivery at offset -1.
- [x] Remove the temporary argument-count buffer. Persistent failure 44
  in the forwarded callable used to trigger a second exception in finally.
- [x] Trace unused decoder calls in example 78 through generated C and
  Windows LLVM IR. Keep the adapter while the emitted methods refer to it.
  See [follow-ups](docs/design/improvements.md#console-review-after-stdprocess-extraction)
  for 8.5 readiness and 8.8 reachability.

- [x] Windows, macOS and Linux WSL passed the console suite with 524
  single and 524 persistent allocation failures per host. Windows passed
  terminal and pseudo-console checks. The POSIX suites ran with ASan
  and UBSan and passed the separate argument checks.

### Section 7 child streams

- [x] Reuse the scheduler deadline queue. `yield(delayMs)` parks a task
  without retaining package pointers. R6 superseded the timed polling loop
  with event registration and preserved synchronous `wait`.
- [x] Move child launch, standard pipes, readiness and exit into
  [std.process](stdlib/process/src/process/api.vo4) and its
  [native source](stdlib/process/native/process.h). A single resource
  owns every partial acquisition and transfers only after launch.
- [x] Remove the compiler's child type, special constructor, receiver
  lowering, error layout validation and three platform implementation
  sections. Bump all installed providers and the compiler to revision 15.
- [x] Windows, Linux WSL and macOS passed the renamed package and
  self-launch test for concurrent scheduling, timeout, all three streams,
  exit and cancellation. Windows exercised 436 public stream allocation
  positions, handle accounting, pending operations and termination races.
  Linux checked descriptor cleanup and 29 live-child allocation positions.
  macOS and Linux WSL ran the asynchronous fixture under ASan and UBSan.
  Linux ASan warns that context switches have incomplete support.

[Remaining limits](docs/design/console-process-audit.md#child-ownership-and-readiness)
include native completion delays and direct-child-only cleanup.
Argument-only imports include the package adapter until 8.8.

### Section 8 network extraction

[Revision 16](docs/design/native-packages.md#network-readiness) completes
8.5.1–10 and the network work in 8.5.12–13. The installed adapter handles
socket operations. R3.2 subsequently removed TCP staging. R5 replaced
the fixed catalog with package declarations and moved platform reactors
to the package. The runtime retains watch guards and cancellation.

Windows and WSL passed `tcp`, `tcp_async`, `tcp_flow` and `async_mixed`
with runtime accounting and single and persistent allocation failures.
macOS ran the three generated TCP programs under ASan and UBSan, including
IPv6, cancellation, deadlines and 8 MiB backpressure. WSL also passed
these checks with leak detection enabled and the native release probe
under sanitizers. ASan warns of incomplete context-switch support.
Windows and WSL verified adapter replacement, restoration and rejection
of an incompatible error layout with an unchanged compiler binary.

### Section 9 collection review

[8.7.1–11 decisions and measurements](docs/design/collection-extraction.md)
cover all 23 method names, indexing, iteration and the proposed array and
endian API. Keep current methods and preserve source compatibility. Use
ordinary iteration for new utilities where ownership permits it.
Windows and WSL passed 16 runtime cases. Six generated programs passed
on macOS with sanitizers. The integer search comparison measured about
twice the elapsed time for the ordinary loop.

### Section 10 compiler consolidation and V1 baseline

[8.8 and 8.9 results, migration and reproduction](docs/design/v1-library-baseline.md)
cover the original Phase 7 compiler, revision 16, source and ABI checks,
allocation failures and measured costs. Both standard import spellings
work on resolver-free C hosts. Installed builds still validate providers.

- Bind standard error layouts once. Use the resolved method effect for
  asynchronous buffer calls and keep the guarded native callback backend.
- Omit unused Unicode case data and unused stream fallback macros.
- Windows and WSL passed frozen C/C++ clients, upgrade checks and the
  counted asynchronous audit. The Mac ran generated programs with sanitizers.

**Remaining acceptance limits.** The V1 baseline does not certify full
third-party equivalence. R4 and R5 supersede the original exception layout
and endpoint restrictions. Native code inside an included C header can
still contain unused definitions.
See [network readiness](docs/design/native-packages.md#network-readiness)
and [unused code](docs/design/improvements.md). The separate 8.6 checklist
keeps its own status.

### R1 verification

Reproduced the Windows standalone failure (exit `0xC0000005`) with both
a process adapter and a linked function. [Mixed provider manifests](docs/design/native-packages.md#r1-mixed-native-providers)
now identify linked declarations by module and name. Header validation
and library checks apply to those declarations. The Windows object check
receives an empty list when there are no called symbols. The compiler
stores one per-function flag. No new runtime allocation or ownership
transfer is involved.

- Windows, Linux WSL and macOS passed `package_independence_tests.py`
  mixed-provider checks for standalone sources, a locked dependency
  diamond, C library consumption, bad names and invalid headers.
  Failed builds preserved previous outputs and lockfiles.
- Windows `standard_package_tests.py` checked zero linked calls and
  retained 52 handles across 4,628 compiler/package failures and 171
  revision mismatch failures.
- WSL ran the compiler and package tests with ASan, UBSan and leak
  detection. The driver source and package probes also passed.
- Compatibility change for packages combining source and headers
  requires a nonempty `native.linked_symbols` list. Single-mode
  packages and public C signatures are unchanged.

### R2 verification

The compiler checks every Vo4 body before selecting generated functions.
Reachability starts at the program entry, C exports, iOS callbacks and
static initialization. It follows calls, function values, closures, tasks,
virtual targets and implicit resource releases. A host fragment with no
entry or exports keeps all functions. The compiler arena owns the graph
and body ranges. No new application roots or runtime allocations are needed.

Package headers and libraries follow live linked declarations and C layouts.
Explicit host inputs and declared dependencies of live archives remain
available. Imports and manifests still undergo validation. An inline
adapter is one unit, so a live process adapter can still include child
support. R8 tracks finer source granularity.

- Windows, macOS and Linux WSL passed runtime selection and package
  independence tests. A recursive unused function no longer pulls in
  console, process, decoder or Unicode case support. A live call still
  requires its header and library. The locked diamond and C consumer passed.
- Windows generated C for the list-and-print case fell from 293,553 to
  229,954 bytes. Minimal output stayed at 189,946 bytes.
- Windows passed 712 rejection cases, the example allocation sweeps and
  retained callback, TCP and mixed async fault injection. WSL passed the
  compiler and package checks with ASan, UBSan and leak detection enabled.
- Windows standard package tests kept 52 handles across 4,589 allocation
  failures and 171 revision failures. A mixed adapter worked without its
  unused archive. A missing live header preserved the last successful build.
- WSL passed `run_linux_core_tests.py --asan`, including C exports,
  compiler arena failure sweeps, static state, fatal recovery and parallel
  runtime contexts.

### R3 verification

[Scoped native workers](docs/design/async-runtime.md#package-operations-789)
accept empty inputs, multiple distinct read-only resource owners and
optional staged error data. Fixed-output workers can poll for cancellation
after binding handles or diagnostics. Stream workers can poll between
chunks. Filesystem reads use that check and preserve the native worker
startup code. Existing adapter signatures and public C exports still work.

The runtime reserves one job with space for the native leases, request
and optional diagnostics. Failed setup retires the attached prefix. Each
owner remains in its isolate. Only the owning isolate commits results or
runs release callbacks. [Per-isolate limits](docs/implementation/runtime.md#asynchronous-operation-limits)
cover requests, dynamic output and retained callbacks. R3.2 removes TCP staging.
Cancelled work remains charged until final access. A detached native
counter record can outlive the isolate until the last refund.

- Windows, macOS and Linux WSL passed eight async audits covering fixed
  workers, streams, forced worker startup failure, callbacks, TCP, mixed
  usage, backend limits and operation retirement. Each platform exercised
  952 single and 952 persistent allocation failure positions.
- Windows passed 714 rejection cases, including duplicate owners and an
  error buffer aliasing the request. Linux WSL passed ASan, UBSan and
  leak checks for the fixed worker, startup failure and backend limits.
  With eight slots and 128 KiB per isolate, sanitized callback, TCP and
  stream tests passed another 465 positions in each failure mode. ASan
  warns that its support for makecontext and swapcontext is incomplete.
- Limits 10, 12, 13 and 17 retain boundaries. Native cancellation is
  cooperative. An OS call can block between polls and writes may be
  partial. Staging still costs memory. The default ceilings preserve
  process-wide capacity behavior. R3.3 adds fairness after reservation. R9 rechecked
  shared usage and contention.

### R3.1 verification

- R3.1.2 defines [completion races and final acknowledgement](docs/design/async-runtime.md#native-cancellation-contract-r312).
  A revoked waiter cannot receive a late result. The worker retains native
  state through terminal completion, closes its file and returns before
  the runtime retires storage and charges.
- R3.1.3 adds [cancellable reads](docs/design/filesystem-adapters.md#native-read-cancellation-r3134)
  inside `std.filesystem` using Windows overlapped I/O, Linux io_uring and
  macOS POSIX AIO. TCP keeps the existing readiness path. No new language
  owner, syntax, compiler binding or exported C signature was introduced.
- R3.1.4 retains bounded blocking reads when unavailable or explicitly
  selected with `VO4_FS_BLOCKING_READS`. Never replay accepted reads.
  File opens, closes, OS acknowledgement and arbitrary foreign calls
  can still delay shutdown. Cancellation cannot reverse external effects.
- The [native regression](tests/fixtures/file_cancel_probe.c) ran both
  modes on Windows, WSL and macOS. Windows reaped an aborted pipe read.
  WSL consumed both completions and reused the ring. macOS reaped all
  64 racing reads, including 12 normal completions in the final run.
  Repeated reads, early withdrawal, limits, failed opens and handle reuse
  passed. The split between cancellation and success can vary.
- Each host passed `async_file`, `async_worker_error`, `async_mixed`,
  `async_file_pool` and `async_operation` at 646 single and 646 persistent
  fault positions. WSL also passed with ASan, UBSan and leak detection.
  ASan has limited support for coroutine context switches. Windows
  synchronous filesystem regressions passed 980 positions in each mode.

### R3.2 verification

- R3.2.1–3 use [exclusive leases](docs/design/async-runtime.md#exclusive-buffer-leases-r32)
  on the owner. Scope and capture rules keep the buffer local. A guarded
  weak identity survives waits. Each retry validates the isolate, resize
  epoch and full range before borrowing. Sends only read. A successful
  receive commits its prefix immediately after the pre-call checkpoint.
  No pointer escapes the call. No new language owner or public ABI change.
- With a one-byte I/O staging budget, `tcp_flow` transferred 8 MiB
  through 64 KiB reads and verified the final byte. `tcp_async` checked
  unchanged data on timeout, invalid ranges, EOF and closed sockets.
- R3.2.4 keeps worker storage charged through acknowledgement. Packing
  65 one-byte appends uses two chunks (97 charged output bytes with
  16-byte headers, previously 1,105). `async_library` verified rollback
  and successful retry under a 128-byte isolate ceiling. Large results
  still require staging and final storage together during delivery.
- Eight runtime cases passed single and persistent allocation failures
  on Windows (1,282 positions per mode), WSL (1,286) and macOS (1,328).
  TCP retries vary by run. The other five cases were `async_file`,
  `async_file_pool`, `async_mixed`, `async_backend` and `async_operation`.
  WSL enabled ASan, UBSan and leak detection. ASan has limited support
  for coroutine context switches. Windows passed 714 rejection checks.

### R3.3 verification

- R3.3.1 separates [worker admission](docs/design/async-runtime.md#fair-worker-admission-r33)
  from capacity reservation. Full limits still reject immediately. No
  pre-admission waiting list holds uncharged buffers or resources.
- R3.3.2 uses one FIFO per active isolate in each blocking pool. The
  scheduler rotates after each dispatch. Each operation carries two
  extra internal links. No new heap allocation, language owner or public
  ABI change is required.
- R3.3.3 puts new queues behind existing ones. With continued dispatch,
  each head gets a turn before any isolate ahead takes a second turn.
  Cancellation unlinks queued jobs without spending a turn. Running jobs
  hold their charges through acknowledgement. Permanently blocked workers
  can still prevent progress. Default limits reserve no peer capacity.
- The [backend probe](tests/fixtures/async_backend_probe.h) checks three
  synthetic isolate identities using the runtime queue functions under
  lock. It verifies arrivals during rotation, FIFO order, cancellation of
  head, middle and tail, repeated withdrawal and empty queue links.
  The file pool fixture separately exercises real worker contention,
  immediate rejection, cancellation, slot reuse and teardown.
- Windows, Linux WSL and macOS each passed 1,001 single and 1,001
  persistent allocation-failure positions across `async_backend`,
  `async_operation`, `async_worker_error`, `async_library`, `async_file`,
  `async_file_pool` and `async_mixed`. WSL passed ASan, UBSan and leak
  detection with the usual coroutine context-switch coverage limitation.

### R3.4 verification

Run [the runtime harness](tests/harness/run_runtime_cases.py) with
`--async-audit` and no case filter for the
[13-case matrix](docs/design/async-runtime.md#verification-matrix).
It measures each successful allocation trace and injects both single
and persistent failures at every observed position.

- **Ownership and cancellation.** The operation probe alternates waiting
  and cancellation across 32 native completions. It checks stale IDs,
  unchanged cancelled output, rejected local and field transfers, and
  exactly-once release. The backend probe also delays final acknowledgement
  past the shutdown warning and checks the outstanding operation count.
- **Memory and cleanup.** With a running job gated and a second job
  queued, the backend, process and isolate each account for two slots
  and two bytes. Queued timeout drops each to one. The running request
  remains charged in the cancellation callback before its last native
  write. Shutdown checks empty wait and operation registries, zero
  reservations and balanced tracked allocations. The TCP and streaming
  fixtures exercise the R3.2 staging limits. These are allocation and
  reservation checks. Process resident memory was outside this audit.
- **Fairness.** The locked scheduler probe reuses records over 256 rounds
  with three synthetic isolate identities. One FIFO stays backlogged
  while two peers empty and rejoin. All 768 dispatches must match the
  expected order. The final withdrawals must clear both pool links.
  This checks scheduling order under continued dispatch. A blocked native
  call can still delay progress and full capacity still rejects new jobs.

All 13 cases passed in each run. TCP retries vary with timing.

| Run | Single fault positions | Persistent fault positions |
| --- | ---: | ---: |
| Windows | 1,630 | 1,630 |
| Linux WSL with ASan, UBSan and LeakSanitizer | 1,633 | 1,633 |
| macOS | 1,662 | 1,662 |
| macOS with ASan and UBSan | 1,654 | 1,654 |

No allocation imbalance or sanitizer error was reported. All hosts used
the allocation probe. Only WSL enabled LeakSanitizer. ASan coverage of
coroutine stack switches is limited. Native file cancellation and the
blocking fallback passed on all three hosts.

### R4 verification

- [Revision 17](docs/design/native-packages.md#package-error-adapters-r4)
  binds a private two-parameter Vo4 error adapter in each provider.
  The compiler no longer names either exception or checks the layout
  of its payload. The packages retain their public constructors and
  fields. Install matching compiler and standard library revisions.
- The shared emitter keeps ordinary call dependencies and suspension
  analysis. The throw uses the original intrinsic location and omits
  the adapter frame. Ordinary managed exception cleanup applies.
  There is no new owner, pointer lifetime or exported C ABI.
- The UTF-8 review retained bounds checks, unsafe pointer access and
  independent managed copies in the runtime. Counted bytes and bounded
  C strings share validation with their respective error offsets.
- [Replacement tests](tests/fixtures/package_independence_tests.py)
  use a fixed compiler with renamed native fields and reordered network
  fields. They check the original source line for uncaught conversion
  errors, provider identity, missing adapters and bad signatures.
  The embedded fallback comes from the same package API sources.
- Windows, Linux WSL and macOS passed the provider changes, intrinsic
  source location check, owned strings, borrowed C strings (230 allocation
  failures), streaming and counted UTF-8, and TCP and worker cleanup tests.
  The UTF-8 suite covered 254 positions in both single and persistent
  failure modes per host. WSL and macOS also ran it with ASan and UBSan.
  LeakSanitizer was enabled on WSL. No leak or sanitizer error was reported.
- Windows passed 714 rejection checks and the distribution revision suite.
  The package probe reported stable handle counts through 4,754 allocation
  failures and 171 revision-mismatch failures.

### R5 verification

Standard library revision 18 moves socket operations and platform reactors
into `std.net`. The [readiness contract](docs/design/native-packages.md#network-readiness)
replaces fixed TCP type tags and the endpoint catalog. The runtime keeps
strong local ownership, deadline and cancellation handling, checks buffer
access on each attempt and defers physical release until watches retire.
Existing Vo4 calls and the public C ABI are unchanged.

Windows, Linux WSL and macOS passed the following checks.

- Loaded a renamed transport package alongside `std.net`, changed owner
  and method names, added a method and exercised both native implementations
  with the same compiler binary. Cross-package owner substitution failed as expected.
- Exercised TCP, asynchronous TCP, flow control and mixed operations in
  both single and persistent allocation-failure modes. Each mode covered
  472 positions on Windows, 477 on WSL and 517 on macOS.
- Passed native release checks including 151 allocation failures and seven
  rejections per host. WSL and macOS also passed 1,024 socket retirement
  cycles under AddressSanitizer. WSL ran the network cases with address,
  undefined behavior and leak checks. Windows handle counts stayed stable
  during package cleanup tests. No leaks were observed.
- Additional Windows coverage included 714 rejection checks and the
  generic matrix with 798 accepted and 1,653 rejected cases.

Installed packages can replace code within the supported operation shapes.
New shapes require compiler support. Source-only embedders without a resolver
must regenerate their bundled snapshot when changing the bundled provider.

### R6 verification

Revision 19 replaces timed child polling with [local readiness registrations](docs/design/native-packages.md#local-readiness-registrations).
The [process package](docs/design/console-process-audit.md#child-ownership-and-readiness)
selects Windows process and overlapped I/O events, Linux pidfds and
macOS kqueue exit notifications. Both POSIX hosts wait on nonblocking
pipes. The runtime supplies IDs, deadlines, cancellation and cleanup.
Only a strong local registration may call `waitReady` in an unsafe block.
The package joins the waiter before releasing the OS handles it observes.

- Windows, Linux WSL and macOS ran the [stream and exit scenario](tests/fixtures/process_async.vo4)
  including timeouts, synchronous and asynchronous exit, repeated status,
  weak expiry and cancellation. The [two-waiter test](tests/fixtures/process_wait_expiry.vo4)
  reported `closed` twice when the owner expired during pending waits.
- Windows and WSL verified a renamed process package. Windows verified
  adapter signature rejection, atomic and cleanup diagnostics, child
  handle accounting and 436 public stream allocation failures. WSL
  verified descriptor cleanup and 29 live-child allocation failures.
- The [async child probe](tests/fixtures/modules/async_child/main.vo4)
  covered 57 Windows and 54 WSL allocation positions in each of single
  and persistent modes. WSL used ASan, UBSan and leak detection. ASan
  warns of incomplete support for coroutine context switches.
- macOS compiled the generated programs with Apple Clang, ASan and UBSan.
  A separate `leaks --atExit` run on the stream scenario reported zero
  leaked bytes. The exit test covers the Darwin registration race where
  a process disappears before its status becomes visible.

Timeout and cancellation withdraw the wait. Destruction terminates and
reaps only the direct child. No descendant termination or rollback is
promised. R6.1 supersedes the original thread per parked wait. Linux
requires pidfd support for pending exit notifications. OS completion and
final reaping can still delay cleanup.

### R7 verification

The [console package](stdlib/console/src/console/api.vo4) now provides
`readLineAsync`, `writeAsync`, `writeErrorAsync` and `printAsync` using
the existing revision 19 stream and fixed worker interfaces. The
[host contract](docs/design/console-process-audit.md#asynchronous-console-operations-r7)
keeps one reader, scoped worker storage, UTF-8 offsets and deterministic
cleanup. A failed write or flush retains offset -1 and is never replayed
by the package. No new compiler binding or public C ABI was required.

- Windows and WSL passed the [console suite](tests/fixtures/console_input_tests.py)
  covering synchronous compatibility, asynchronous prompts, contention,
  cancellation before late input, EOF, invalid encoding, CRLF and Unicode
  across block boundaries, broken pipes, output errors, atomic and cleanup
  rejection. The synchronous sweeps exercised 524 allocation positions
  per fault mode.
- The [async allocation case](tests/fixtures/modules/async_console/main.vo4)
  passed 52 single and 52 persistent positions on Windows and WSL.
  WSL used ASan, UBSan and leak detection.
- Apple Clang ran generated prompt, contention, cancellation and broken
  pipe fixtures under ASan and UBSan. A separate macOS `leaks --atExit`
  run reported zero leaked bytes. The initial broken-pipe test reproduced
  process termination after stdio retried a failed flush. The final test
  caught `write:-1` and exited normally.

R7.1 supersedes the original cancellation behavior. Already delivered output cannot be rolled back.

### R7.1 verification

The original Windows fixture stayed alive with stdin open after cancellation.
A subsequent read failed with `busy` and the cancelled worker consumed
late input. [Revision 20](docs/design/console-process-audit.md#cancellation-and-input-recovery-r71)
uses one local native owner per wait, interrupts and joins its thread,
and keeps a single uncommitted input line until consumption or teardown.
No package-specific compiler binding or public C ABI change was needed.

- [Open stdin](tests/fixtures/console_cancel.vo4) no longer requires Enter
  to finish shutdown. The [blocked writer](tests/fixtures/console_cancel_write.vo4)
  exits without draining its output. Both reader APIs return the preserved
  prefix followed by new input. Windows, Linux WSL and macOS exercised
  these cases.
- WSL ran ASan, UBSan and leak checks. Apple Clang ran the generated
  cancellation, recovery, Unicode and broken pipe fixtures with ASan and
  UBSan. macOS `leaks --atExit` reported zero leaked bytes with a retained
  prefix and no subsequent reader.
- Console allocation sweeps passed 65 positions on Windows and 64 on WSL
  in each of single and persistent modes. Child and TCP readiness sweeps
  also passed on both hosts. The Windows pseudo-console closed during
  a pending terminal read without receiving input.
- Windows package cleanup passed 6,365 injected failures and 233 revision
  mismatch failures with stable handle counts. WSL verified distribution,
  rollback, unused imports and source-only compatibility.

Synchronous calls and noninterruptible kernel I/O remain outside the
shutdown guarantee. The package cannot undo output or recover bytes
discarded internally by the terminal driver. Dedicated threads and
retained input consume resources until withdrawal or delivery.

### R6.1 verification

Revision 21 adds [shared one-shot registrations](docs/design/native-packages.md#local-readiness-registrations).
The child adapter owns all registrations for a wait. Cancellation, expiry,
partial arming and timeout withdraw them before releasing their storage.
Direct-child termination and OS reaping delays remain unchanged. Console
jobs can perform blocking host calls and stay separate. TCP keeps its
package reactor.

The [80-wait regression](tests/fixtures/process_reactor_tests.py) observed
four parent threads on Windows and two each on macOS and Linux WSL.
These are observations, not fixed thread limits. The POSIX test exceeds
the inline poll capacity. Windows and WSL passed single and persistent
allocation failures for async_child (57/54 positions respectively),
async_console (65/64) and tcp_async (121/120). WSL used ASan, UBSan and
leak detection. On macOS, Clang built the generated C for the stress,
owner-expiry and asynchronous process cases. All passed ASan and UBSan,
and separate leaks runs reported zero leaked bytes for each.

### R8 verification

[Native inputs](docs/design/native-packages.md#native-inputs-after-r8)
share one target resolver and canonical path check. Existing literal
single-source providers remain compatible. The graph owns the assembled
buffer and releases it once. A failed load discards partial data and paths.
The C ABI, standard library revision 21 and Vo4 ownership rules are unchanged.

The [package tests](tests/fixtures/package_independence_tests.py) exercise
ordered fragments, target selection, locked replacement, invalid manifests,
duplicate and missing paths, package containment and retained executables.
Windows and Linux WSL ran the package independence suite. A separate
Linux ASan/UBSan probe with leak detection exercised the manifest parser
and source, header and library resolver. macOS ran that focused driver
probe under ASan/UBSan and a separate leaks run reported zero leaked bytes.
The Mac probe did not perform full package linking. R8.2 supersedes the single-include fallback. Platform binary formats, C pointer
validity and provider cleanup remain explicit provider responsibilities.

### R8.1 and R8.2 verification

[Independent C units and embedded providers](docs/design/native-packages.md#independent-c-units-and-embedded-providers)
keep the existing Vo4 ownership rules, public ABI and revision 21 providers.
The [package suite](tests/fixtures/package_independence_tests.py) exercises
two private helpers with the same name, sibling headers, paths with spaces,
target selection, library consumers, unused providers, build failure and
rollback. A standalone test adds a unit to a private copy of std.console.
The [snapshot test](tests/fixtures/embedded_native_tests.py) compiles the
manifest-generated includes against the actual C target.

Windows and Linux WSL passed package independence tests. Windows standard
package tests also passed with stable handle counts across 6,369 allocation
failures and 233 revision-mismatch failures. WSL repeated the independent
unit and standalone tests with the compiler itself built under ASan and
UBSan with leak detection enabled. macOS compiled the
changed driver files and ran focused manifest resolution, independent
unit linking and embedded includes. The full Mac package suite was not
run. Linux and macOS probes passed ASan and UBSan. Linux enabled leak
detection and macOS leaks reported zero leaked bytes for the resolver.
C-only output leaves final linking to the host.

### R9 verification

[Measurements, reproduction and limits](docs/design/v1-library-baseline.md#r9-verification)
cover Windows x64, Linux WSL x64 and macOS ARM64. All three used a native
compiler build and revision 21 standard packages. R9 changed verification
tools and documentation only.

- [x] Package replacement and shared provider identity passed on all three
  hosts. The [package suite](tests/fixtures/package_independence_tests.py)
  covers renamed native, text, console, filesystem, process and network
  providers, a locked diamond, separate units and restored outputs.
  The Mac run also closes the earlier R8 and R8.1 package coverage gap.
- [x] The compiler still owns the catalog, feature gates, implicit native
  conversion dependency and error adapter validation. Operation bodies
  and exception construction remain package code. The generated C checks
  exclude dormant functions and unused providers.
- [x] Frozen C/C++ clients, upgrades and the generic matrix passed on
  all three hosts. Windows and WSL also passed rejection and cleanup tests.
- [x] The ten ownership, control-flow and no-allocation cases passed on
  each host. A final print during cancellation can itself fail allocation.
  The interaction fixture now recognizes the same exact secondary exception
  as the async library fixture. Cleanup accounting remains enabled.
- [x] All 15 async cases passed with single and persistent fault injection.
  The backend probe rechecked 768 ordered dispatches, shared limits,
  cancellation and delayed acknowledgement. Eighty parked child waits
  used four parent threads on Windows and two on each POSIX host.
- [x] ASan and UBSan covered all 15 async cases on WSL and macOS.
  WSL enabled leak detection. Seven targeted Mac leaks runs each reported
  zero leaked bytes. Windows used runtime allocation and handle accounting.
- [x] Performance was remeasured against Phase 7 commit `2b9180b` on WSL.
  Printing programs still cost more to build and ship. Blocking host calls,
  partial output, direct-child-only termination, provider obligations and
  target library formats remain documented limits. No leak was detected in
  the exercised paths. The tests cannot guarantee arbitrary C provider code.
