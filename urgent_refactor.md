# Urgent refactor — independent standard packages

**R1–R9 complete.** See [R9 verification](#r9-verification) for the
current results and remaining limits. Keep the historical evaluations
and [V1 baseline](docs/design/v1-library-baseline.md) for comparison.
The main [roadmap](docs/roadmap.md) records [8.6.10 selective native inclusion](docs/design/string-primitives.md#8610-selective-native-inclusion) and [8.6.11 Unicode and temporary cleanup](docs/design/string-primitives.md#8611-unicode-and-temporary-cleanup) verified on all three hosts.

## Limitations after 8.6.10

This register tracks 36 limitations separately from the completed R1–R9
repairs. The IDs are stable. Some entries describe intentional guarantees
or host constraints. Review those boundaries before proposing changes.
When an item changes, record the result and verification evidence under
its ID. The register does not identify 36 bugs or confirmed leaks.

### Compiler and standard library separation

| ID | Current limitation | Effect on users and package authors |
| --- | --- | --- |
| L1 | [Complete for opted-in inline sources](#l1-and-l2-verification). | Authors can exclude unused blocks from generated C. Unmarked code stays shared. |
| L2 | [Complete for all native input categories](#l1-and-l2-verification). | Selection covers inline sources, independent C units, headers and binary libraries. |
| L3 | [Complete for installed packages](#l3-and-l14-verification). | Console, filesystem, process, network and native packages select blocks by reachable operation. Shared implementation groups stay together. |
| L4 | [Automatic inline dependency discovery and validation](#l4-verification). | Static helper blocks follow reachable names. File rules and macro-generated dependencies still require author input. |
| L5 | [Reviewed string lowering](#l5-and-l6-verification). | [9.10](docs/design/phase-9-verification.md) permits installed scalar and string methods. Frozen V1 signatures, other ownership categories and resolver-free snapshots still require coordinated updates. |
| L6 | [Reviewed collection operations](#l5-and-l6-verification). | String list joining is replaceable. Ownership, identity and mutation checks remain intrinsic. |
| L7 | Compiler and standard library revisions must match. | Users must install a compatible pair when the revision changes. |
| L8 | [L8.6 text compilation](docs/design/v1-library-baseline.md#l86-text-compilation). | Faster emission than 9.10 with identical C. The older 7e8137e text cost and Phase 7 size gaps remain. [Phase 10.10](docs/design/phase-10-verification.md#investigation-and-remaining-costs) found higher TCP emission time after the native split, small unoptimized TCP image growth on POSIX and a small WSL empty-build startup difference. |
| L9 | Binary library formats depend on the target. | Native packages may need separate builds for each platform. |

See [native package selection](docs/design/native-packages.md#selective-inline-sources),
[collection extraction](docs/design/collection-extraction.md) and the
[V1 measurements](docs/design/v1-library-baseline.md).

### Strings and Unicode

| ID | Current limitation | Effect on users |
| --- | --- | --- |
| [L10](#l10-through-l13-verification) | Unicode 17.0.0 tables and generators. | Install revision 30 with its matching compiler. |
| [L11](#l10-through-l13-verification) | Explicit locale casing. | Turkish, Azerbaijani and Lithuanian tailoring, default mapping otherwise. |
| [L12](#l10-through-l13-verification) | Explicit NFC, NFD, NFKC and NFKD. | Exact equality and hashing remain unchanged. |
| [L13](#l10-through-l13-verification) | Word-aware title casing. | Default Unicode boundaries, with optional language tailoring. |
| L14 | [Complete for installed packages](#l3-and-l14-verification). | Integer and floating-point parsers and formatters are selected independently within their headers. |

See [string primitives and conversion semantics](docs/design/string-primitives.md).

### Asynchronous runtime and operating systems

| ID | Current limitation | Effect on users |
| --- | --- | --- |
| L15 | Workers recheck cancellation and shutdown after dequeue. | A noninterruptible call past the final check can still delay shutdown indefinitely. |
| L16 | Cancellation cannot reverse completed external effects. | Delivered output stays delivered and some host-consumed input cannot be recovered. |
| L17 | Stream delivery transfers the staged allocation to the owner. | Snapshots, allocator moves and later decoding can still increase peak memory. |
| L18 | Default library and stream pools can start one reserve worker each. | If every allowed worker blocks, queued work still needs one to return. |
| L19 | Default isolate ceilings leave a quarter of shared slots and bytes for peers. | Multiple isolates can still exhaust the process budget. One-unit limits cannot be split. |
| L20 | Async console calls reuse up to three package workers. | A blocked stream occupies a worker. Started workers remain until shutdown. |
| [L21](#l21-and-l22-verification) | Cleanup targets a private Windows job or POSIX process group, including after leader exit. | Descendants can escape a POSIX group or change privileges. |
| [L22](#l221-through-l224-verification) | Reserve deferred cleanup capacity before launch. The ordinary wait budget is 250 ms per child. | Delayed kernel operations can retain native storage until completion. |
| [L23.1–L23.3](#l23-verification) | Direct writes track source bytes through Windows UTF-16 and CRLF conversion. | A split pair or invalid host count reports -1. No rollback. |

See [R3 verification](#r3-verification), [child readiness](#r61-verification)
and [console cancellation](#r71-verification).

### Language and type system

| ID | Current limitation | Effect on users |
| --- | --- | --- |
| [L24](#l24-verification) | Simple constructor branches and direct read-only weak arguments preserve callback targets. | Unknown targets, aliases and complex constructors can still prevent proof in restricted contexts. |
| [L25](#l25-and-l26-verification) | Generic virtual and abstract class methods support checked overrides. | Static methods cannot dispatch virtually. Overrides must accept every permitted base tuple. |
| [L26](#l25-and-l26-verification) | Explicit and inferred object bounds accept weak interface views. | Embedded storage still needs a concrete class layout. |
| [L27](#l27-verification) | Safe switch exits preserve receiver liveness. | Protected breaks retain the proof through safe cleanup. Unknown effects still require a check. |
| [L28](#l28-and-l29-verification) | Generic methods support iterable sources and combined bounds. | Source parameters remain weak. Overrides preserve item positions. |
| [L29](#l29-paired-cursors) | Maps and custom cursors support `iterable<K, V>`. | The optional second accessor runs only for two bindings. External mutable data requires a snapshot for consistency. |
| [L30](#l30-verification) | Proven snapshots permit scalar and string source writes after construction. | Live or unproven cursors still block writes. Structural and weak writes remain guarded. |
| [L31](#l31-verification) | Handlers use resolved iteration plans for computed sources. | Nested loops follow declared call results and verified cursor steps. Unknown targets retain failure paths. |

See [design improvements](docs/design/improvements.md), [iteration](docs/design/iteration.md)
and [control flow](docs/design/control-flow.md).

### Memory safety and C interoperability

| ID | Current boundary | Guidance |
| --- | --- | --- |
| L32 | The compiler cannot fully verify native C ownership and lifetime promises. | Preserve the explicit unsafe boundary and document provider obligations. |
| L33 | In-process providers can withhold final acknowledgement indefinitely. | Keep storage, handles and capacity charged. L33 verifies opt-in isolation with an owned child process. |
| [L34](#l34-verification) | Missing coroutine boundaries or damaged cleanup links can make unwinding unsafe. | Stop on detected structural failures with a fixed diagnostic and status 125. |
| L35 | Atomic blocks provide no transactional rollback. | Preserve this guarantee and document that prior mutations survive failure. |
| [L36](#l361-through-l3612-verification) | Track weak aliases by owner, field and control path through verified helpers and closures. | Possible writes and unresolved escapes retain runtime checks. |

See [asynchronous lifetimes](docs/design/async-runtime.md) and
[concurrency semantics](docs/design/concurrency.md).

### Suggested follow-up order

The 8.6 verification results are tracked in the [roadmap](docs/roadmap.md).
The following priorities are proposals. Other entries remain available
for review when a concrete use case requires them.

1. [x] Extend selection to native blocks and other inputs (L1–L2).
2. [x] Split independent adapter components (L3, L14).
3. [x] Improve dependency discovery and rule validation (L4).
4. [x] Review remaining compiler-specific library operations (L5–L6).
5. [x] Measure build and executable costs against the existing baseline (L8).
   - [x] [L8.1 Profile package resolution and native dependency selection](#l81-verification).
   - [x] [L8.2 Index native helpers per compilation](#l82-verification).
   - [x] [L8.3 Reduce redundant package filesystem operations](#l83-verification).
   - [x] [L8.4 Evaluate deferred loading of unused imports](#l84-verification).
   - [x] [L8.5 Remeasure performance and verify memory safety](#l85-verification).
   - [x] [L8.6 Profile text compilation and reduce repeated compiler work](docs/design/v1-library-baseline.md#l86-text-compilation).
   - [x] [L8.7 Recover TCP emission time while retaining split native inputs](docs/design/v1-library-baseline.md#l87-tcp-compilation). The earlier image size and WSL startup observations remain separate.
   - [x] [L8.8 TCP lifecycle and system resource hardening](docs/roadmap.md#windows-1010-rerun-and-l88-closure) closed by user decision after the Windows 10.10 rerun passed without a freeze. The remaining staged and three-host checks were retired. The original freeze remains unexplained.
6. Review blocked providers and resource availability (L15, L17–L23, L33).
   - [x] [L15 Review blocking calls and skip revoked work before native entry](#l15-verification).
   - [x] [L17 Transfer stream storage at delivery](#l17-verification).
   - [x] [L18 Provide bounded worker relief for stalled queues](#l18-verification).
   - [x] [L19 Limit each isolate’s share of process slots and bytes](#l19-verification).
   - [x] [L20 Reuse asynchronous console workers](#l20-verification).
   - [x] [L21 Contain owned child processes](#l21-and-l22-verification).
   - [x] [L22 Bound the ordinary wait and retain reaping responsibility](#l21-and-l22-verification).
   - [x] [L22.1 Share one POSIX reaper across live children](#l221-through-l224-verification).
   - [x] [L22.2 Reserve cleanup capacity before launch](#l221-through-l224-verification).
   - [x] [L22.3 Defer Windows pipe completion safely](#l221-through-l224-verification).
   - [x] [L22.4 Verify exhaustion and delayed completion](#l221-through-l224-verification).
   - [x] [L23 Report confirmed console output progress](#l23-verification).
   - [x] [L23.1 Remove intermediate output buffering](#l23-verification).
   - [x] [L23.2 Track UTF-16 terminal progress](#l23-verification).
   - [x] [L23.3 Track explicit Windows newline conversion](#l23-verification).
   - [x] [L33 Verify provider isolation and late acknowledgement](#l33-verification).
7. Improve conservative analysis while preserving safety (L24, L27, L30–L31, L36).
   - [x] [L24 Track callbacks stored by simple constructors](#l24-verification).
   - [x] [L24.1 Merge constructor branches](#l241-through-l243-verification).
   - [x] [L24.2 Recognize read-only callback helpers](#l241-through-l243-verification).
   - [x] [L24.3 Propagate callback fields through direct weak arguments](#l241-through-l243-verification).
   - [x] [L24.4 Evaluate checked non-suspending callable contracts](#l244-evaluation).
   - [x] [L24.5 Verify ownership, suspension and cleanup](#l245-verification).
   - [x] [L27 Preserve receiver liveness across safe switch exits](#l27-verification).
   - [x] [L27 Follow breaks through protected regions](#l27-protected-breaks).
   - [x] [L30 Allow safe source writes during snapshot iteration](#l30-verification).
   - [x] [L30 Verify cursor helpers and indirect reads of copied data](#l30-helper-verification).
   - [x] [L30.1 Analyze recursive helpers](#l301-through-l305-verification).
   - [x] [L30.2 Distinguish weak presence from live reads](#l301-through-l305-verification).
   - [x] [L30.3 Verify static value dependencies](#l301-through-l305-verification).
   - [x] [L30.4 Verify virtual and interface targets](#l301-through-l305-verification).
   - [x] [L30.5 Verify ownership, mutation and cleanup](#l301-through-l305-verification).
   - [x] [L31 Verify computed iteration exceptions](#l31-verification).
   - [x] [L31.1 Resolve declared weak function and method results](#l311-through-l317-verification).
   - [x] [L31.2 Project unambiguous generic and callable results](#l311-through-l317-verification).
   - [x] [L31.3 Share the cursor helper analysis across distinct proofs](#l311-through-l317-verification).
   - [x] [L31.4 Separate cursor setup from repeated steps](#l311-through-l317-verification).
   - [x] [L31.5 Check recursion and dispatch targets](#l311-through-l317-verification).
   - [x] [L31.6 Apply step effects before and after expansion](#l311-through-l317-verification).
   - [x] [L31.7 Verify exception paths, ownership and cleanup](#l311-through-l317-verification).
   - [x] [L31.8 Audit duplicated inference, dispatch and cursor flow checks](#l318-through-l3116-verification).
   - [x] [L31.9 Share argument binding and weak result inference](#l318-through-l3116-verification).
   - [x] [L31.10 Support named arguments and contextual inputs](#l318-through-l3116-verification).
   - [x] [L31.11 Invalidate provisional proofs after specialization discovery](#l318-through-l3116-verification).
   - [x] [L31.12 Verify all interface and virtual targets](#l318-through-l3116-verification).
   - [x] [L31.13 Use the shared flow walker for cursor helpers](#l318-through-l3116-verification).
   - [x] [L31.14 Follow loops, switches, catches and finally](#l318-through-l3116-verification).
   - [x] [L31.15 Consolidate recursive helper checks and cache summaries](#l318-through-l3116-verification).
   - [x] [L31.16 Verify diagnostics, compatibility, ownership and cleanup](#l318-through-l3116-verification).
   - [x] [L36 Preserve resource proofs for verified weak observers](#l36-verification).
   - [x] [L36.1 Audit alias, ownership and mutation checks](#l361-through-l3612-verification).
   - [x] [L36.2 Track weak slots against the original owner](#l361-through-l3612-verification).
   - [x] [L36.3 Handle reassignment, null and expiration](#l361-through-l3612-verification).
   - [x] [L36.4 Merge possible targets through control flow and cleanup](#l361-through-l3612-verification).
   - [x] [L36.5 Summarize parameter mutation and escape by field](#l361-through-l3612-verification).
   - [x] [L36.6 Follow forwarding and recursive groups](#l361-through-l3612-verification).
   - [x] [L36.7 Inspect actual closure captures](#l361-through-l3612-verification).
   - [x] [L36.8 Distinguish read-only and potentially mutating closures](#l361-through-l3612-verification).
   - [x] [L36.9 Preserve facts for independent fields](#l361-through-l3612-verification).
   - [x] [L36.10 Check interface, virtual and stable indirect calls](#l361-through-l3612-verification).
   - [x] [L36.11 Remove the old observer scan and reuse flow and dispatch](#l361-through-l3612-verification).
   - [x] [L36.12 Verify ownership, compatibility and cleanup](#l361-through-l3612-verification).
   - [x] [L25 Check and dispatch generic virtual methods](#l25-and-l26-verification).
   - [x] [L26 Accept interface arguments in object bounds](#l25-and-l26-verification).
   - [x] [L28 Extend iterable bounds to methods and intersections](#l28-and-l29-verification).
   - [x] [L29 Infer and validate both map bindings](#l28-and-l29-verification).
   - [x] [L29.1 Define optional currentValue()](#l29-paired-cursors).
   - [x] [L29.2 Validate signature and ownership](#l29-paired-cursors).
   - [x] [L29.3 Share map and cursor binding checks](#l29-paired-cursors).
   - [x] [L29.4 Infer both generic item types](#l29-paired-cursors).
   - [x] [L29.5 Guard selection and check for expiration](#l29-paired-cursors).
   - [x] [L29.6 Unwind partially initialized bindings](#l29-paired-cursors).
   - [x] [L29.7 Check exceptions, suspension and cancellation](#l29-paired-cursors).
   - [x] [L29.8 Verify allocation failures and cleanup](#l29-paired-cursors).
   - [x] [L10–L13 Unicode operations](#l10-through-l13-verification).
   - [x] [L34 Contain detected unsafe unwinds](#l34-verification).

### L1 and L2 verification

The [selection rules](docs/design/native-packages.md#l1-and-l2-native-selection)
use package ownership and reachable external names. Optional inline blocks
are filtered in place without adding runtime allocations. Ordinary and
installed packages share the loader. The [standard adapter migration](#l3-and-l14-verification) follows L1 and L2. C-to-C dependencies are retained when the
compiler cannot see which native symbols they use. The source-only fallback
emits includes without inspecting their contents.

- [x] Windows, Linux WSL and macOS built an application and a C-consumable
  library with unused native inputs absent. [Package tests](tests/fixtures/package_independence_tests.py)
  checked missing selected inputs, malformed blocks, shared triggers,
  target substitution and preservation of a previous executable.
- [x] Windows [package cleanup](tests/fixtures/standard_package_tests.py)
  passed 7,139 allocation failures and 244 revision-mismatch failures
  with stable handle counts.
- [x] WSL ran the compiler under AddressSanitizer and UndefinedBehaviorSanitizer
  with leak detection. macOS `leaks` reported zero leaked bytes for a
  successful build and a malformed block. These results cover tested paths.

### L3 and L14 verification

Revision 27 adds [block selection for standard adapters](docs/design/native-packages.md#l3-standard-adapter-selection)
and [independent numeric parsing and formatting](docs/design/string-primitives.md#l14-numeric-conversion-selection).
Compiler and standard library must be installed together. The compiler
tracks reachable callback names without introducing package-specific TCP
symbols. Shared resource cleanup stays with each active implementation.

- [x] Windows, WSL and macOS passed generated C selection, distribution,
  package independence and frozen C/C++ client checks. The Windows list
  fixture emitted 203,666 bytes of C compared with 217,308 before migration.
  The executable stayed at 44,544 bytes.
- [x] All three hosts passed the 13 selected runtime cases covering text,
  console, TCP, child streams and asynchronous files. The read-only worker
  check caught shared filesystem error constants inside the directory block.
  Moving them outside that block restored independent compilation.
- [x] Windows passed 7,133 compiler and package allocation failures and
  250 revision-mismatch failures with stable handle counts. After a transient
  file lock during test teardown, the isolated formatting rerun passed all
  161 single and 161 persistent failures and removed its temporary output.
- [x] WSL ran with ASan, UBSan and leak detection. macOS sanitizer runs
  passed and four targeted `leaks` checks reported zero leaked bytes.

Selection is based on reachable functions. A shared dispatcher can keep
several related operations live. The resolver-free embedded fallback
still includes entire selected headers. [L4](#l4-verification) replaces the block trigger lists.

### L4 verification

- [x] Windows, Linux WSL and macOS passed native selection, package
  independence, distribution and C/C++ ABI checks, 13 runtime cases,
  50 isolated string methods and 57 diagnostics.

Revision 28 replaces 49 hand-maintained block trigger lists in seven
standard adapter headers with [automatic selection](docs/design/native-packages.md#l4-automatic-inline-dependencies).
The compiler follows helper references across selected files and validates
explicit rules. File-level selection, generated names and independent C
units remain explicit. Comments and inactive C branches can retain extra
code. Ownership rules, runtime cleanup and the public C ABI are unchanged.

- [x] [Selection regressions](tests/harness/runtime_selection.py) cover
  backward and cross-file dependencies, function pointers, similarly named
  dead helpers, stale rules, duplicate triggers and malformed blocks.
- [x] The Windows package probe exercised 7,135 compiler and package
  allocation failures and 250 revision-mismatch failures with stable
  handle counts.
- [x] WSL ran compiler and generated-code checks under ASan and UBSan
  with leak detection. macOS `leaks` found zero leaked bytes on successful
  compilation and rejection of a malformed automatic block.

### L5 and L6 verification

Revision 29 moves Boolean and Char4 parsing and string list joining to
[std.text utilities](stdlib/text/native/utilities.h). Existing calls need
no imports. Install the matching standard library, including for programs
that previously used only these methods. The source-only fallback selects
the same header.

- L5 uses the numeric parser path for strict and nullable results. The
  compiler retains method signatures, scalar validation primitives,
  conversion exceptions and managed temporaries. No extension syntax
  or public C ABI change is involved.
- L6 keeps [ownership-sensitive collection operations](docs/design/collection-extraction.md)
  intrinsic. The join adapter borrows storage only after evaluating the
  separator and rechecking the receiver. It appends into the caller's
  tracked string. No list copy, new owner or retained pointer is needed.

- [x] Windows and Linux WSL passed [provider replacement and restoration](tests/fixtures/package_independence_tests.py),
  selection, distribution, C/C++ ABI, malformed UTF-8, 50 string methods,
  57 diagnostics and 11 runtime cases. The five list cases now measure
  allocations before injecting single and persistent failures. Join
  exercised 173 positions in each mode, including weak target replacement.
- [x] WSL ran the runtime cases under ASan and UBSan with leak detection.
  Windows passed 7,142 compiler and package allocation failures and 250
  revision mismatch failures with stable handle counts.
- [x] macOS arm64 passed selection, package replacement and restoration,
  distribution, frozen C/C++ clients, malformed UTF-8, 50 string methods
  and 57 diagnostics. All 11 runtime cases passed under ASan and UBSan,
  including 173 single and 173 persistent join failures. Four macOS
  `leaks` checks reported zero leaked bytes for the compiler and generated
  programs on the join and Char4 fixtures.

### L8 verification

- [x] [Three rounds of build measurements](docs/design/v1-library-baseline.md#l8-build-measurements)
  compared revision 29 with R9 on Windows, Linux WSL and macOS, plus
  Phase 7 on Windows and WSL. All 96 program runs produced the expected
  output. Generated C fell 9–14% versus R9. Printing still takes longer
  to emit. The performance cost remains open for profiling.
- [x] All four current programs passed Windows allocation accounting,
  WSL sanitizer checks and macOS leak checks. No runtime, ownership,
  source syntax or C ABI change was required.

### L8.1 verification

- [x] [Exclusive driver timings](docs/design/v1-library-baseline.md#l81-package-profiling)
  cover seven standalone cases on Windows, WSL and macOS. Literal printing
  made 47 native reference scans. These accounted for 68–86% of inline
  native assembly time. Windows spent more time resolving packages
  and loading modules. An unused console import selected no native input.
- [x] The [profiler](tests/harness/profile_packages.py) builds a disposable
  compiler, checks generated C against the normal compiler for every
  sample and verifies each executable. All three hosts passed the native
  selection suite. No production compiler or ABI changes.
- [x] WSL repeated the profiler and generated programs under ASan and UBSan
  with leak detection. macOS reported zero leaked bytes for the profiled
  compiler on join and scalar fixtures. Windows allocation accounting
  passed the three extra controls alongside the four earlier L8 cases.

### L8.2 verification

- [x] The [selector](compiler/src/driver/common/package_native.c) indexes
  helper names within each provider and visits each live block at most
  once. No shared cache or change to the public C ABI, ownership rules,
  source syntax or standard library revision.
- [x] [Block-selection measurements](docs/design/v1-library-baseline.md#l82-indexed-native-selection)
  fell 86–92% across four printing workloads. All seven profile cases
  matched L8.1 generated C on Windows, Linux WSL and macOS.
- [x] WSL ran selection under ASan and UBSan with leak detection.
  Three macOS compiler leak checks reported zero leaked bytes for join,
  scalar parsing and malformed input after index allocation.
- [x] Windows passed 7,143 injected allocation failures including helper
  indexing and 250 revision mismatch failures with 52 handles throughout.
  A separate WSL sanitizer probe traversed a 100-helper cycle and forced
  each of the 11 block and helper array allocation failures.

### L8.3 verification

- [x] [Literal print profile](docs/design/v1-library-baseline.md#l83-package-filesystem-work)
  reduced root lookups from three to one and module directory listings
  from seven to four. Shared loading keeps path validation, sorted source
  order and lazy reads. The graph owns the temporary paths. No change
  to revision 29, the public C ABI or language ownership rules.
- [x] Windows, Linux WSL and macOS passed package independence, native
  selection and byte comparison against L8.2. The new regression covers
  source list growth, an unused invalid file, an empty directory and file
  replacement between locked builds. Windows and WSL passed package builds
  and failure handling. Cleanup probes now check native unit restoration,
  and missing-header cases call the external they intend to exercise.
- [x] Windows held 52 handles across 7,132 compiler and package allocation
  failures and 252 revision mismatch failures. WSL passed sanitizer,
  package graph and library checks. Five macOS leak checks reported zero
  leaked bytes for two emissions, successful and rejected package builds,
  and the driver cleanup probe. The rejected build used a source symlink
  outside src and preserved the previous executable.

### L8.4 verification

- [x] [Unused import evaluation](docs/design/v1-library-baseline.md#l84-unused-imports)
  retained explicit import validation. Qualified, selective and combined
  unused console imports each loaded three modules and no conditional
  native source on Windows, Linux WSL and macOS. Unused imports still cost
  compiler time. No production code or ABI changed.
- [x] Import regressions and nine profiling cases passed on all three
  hosts. The WSL sanitizer run covered successful and failed imports with
  leak detection. Three macOS compiler checks reported zero leaked bytes
  for success, an import cycle and a rejected strong field. The Windows
  allocation probe reported zero attempts for all four empty-main controls.

### L8.5 verification

- [x] [Paired results and reproduction](docs/design/v1-library-baseline.md#l85-paired-verification)
  cover nine workloads on Windows, Linux WSL and macOS. All 270 measured
  pairs matched byte for byte and all 81 optimized program runs passed.
  The current compiler had lower median emission time in the four printing
  cases on each platform. Unused imports showed mixed results. No
  production compiler, language, ownership or public C ABI changes in L8.5.
- [x] Nine runtime cases passed 1,323 injected failures per host. Windows
  compiler and package probes held 52 handles across 7,132 failures and
  252 revision mismatch failures. Linux WSL passed ASan, UBSan and leak
  detection including selector and unused import diagnostics. macOS ran
  the runtime cases with ASan and UBSan and reported zero leaked bytes
  in 18 separate checks of the compiler and benchmark executables.
  These results cover the exercised paths.

### L15 verification

- [x] The shared blocking pool reuses the adapter activity check after
  dequeue. A revoked job bypasses native work and acknowledges through
  normal completion. No extra allocations, ownership changes or ABI changes.
- [x] The backend regression gates a worker after dequeue, times out its
  queued peer and then the worker itself, and rejects any native entry.
  The original running case still touches its snapshot after cancellation.
  Both check retained charges and empty operation and heap state at exit.
- [x] Windows, Linux WSL and macOS passed `run_runtime_cases.py --async-audit
  --test-case async_backend async_library async_file async_operation` with
  755 single and 755 persistent failure positions each. Linux WSL passed
  ASan, UBSan and leak detection. macOS passed ASan and UBSan, and
  `leaks --atExit` reported zero leaked bytes for both backend timings.
- A timeout cannot safely release storage still accessible to a provider.
  Cancellation after the final check remains cooperative and a host call
  that never returns can still prevent shutdown. See the
  [runtime contract](docs/design/async-runtime.md).

### L17 verification

- [x] [Stream delivery](compiler/runtime/async_stream_runtime.h) grows one
  charged allocation and transfers it after acknowledgement and destination
  validation. Failed growth or handoff preserves the original destination.
  The existing buffer resize path shares the same view invalidation and
  replacement helper. No public C ABI or language ownership change.
- [x] [Large stream regression](tests/fixtures/modules/async_stream/main.vo4)
  rejects an extra byte at the stream limit, rolls back a failed 1 MiB
  result and retries successfully under a 1.5 MiB process heap ceiling.
  With default limits and the extra-byte assertion omitted, the same
  macOS probe measured peak tracked live allocations of 2,105,943 bytes
  with L15 and 1,063,472 bytes with L17. Both produced identical output.
  These figures exclude allocator-internal copies and are not process RSS.
- [x] Windows, Linux WSL and macOS passed `async_stream`, `async_file`,
  `async_library` and `async_file_pool` under `--async-audit`. Each ran
  886 single and 886 persistent failure positions including reallocations.
  WSL passed ASan, UBSan and leak detection. macOS passed ASan and UBSan.
  Mac `leaks --atExit` reported zero leaked bytes for the large stream.
- Input snapshots and the old destination still protect rollback. A
  moving allocator or later string decoding can temporarily use more memory.

### L18 verification

- [x] [Bounded worker relief](docs/design/async-runtime.md#bounded-worker-relief-l18)
  reuses scheduler deadlines, the fair queue and normal worker shutdown.
  Each default library or stream pool can start one reserve after 50 ms
  with both ordinary workers busy and work still queued. No live request
  loses ownership, leases or charges. The public C ABI stays unchanged.
- [x] [The regression](tests/fixtures/async_relief.vo4) gates both workers
  until a third job runs, then checks reuse. A second run denies thread
  creation and verifies that returning workers drain the accepted queue.
  Separate WSL checks held both workers for 250 ms and confirmed that
  `VO4_IO_RELIEF_MS=0` and `VO4_IO_WORKERS=2` each kept the pool at two.
- [x] Windows, Linux WSL and macOS passed `async_relief`, `async_worker_error`,
  `async_library`, `async_file_pool`, `async_backend` and `async_operation`
  with 700 single and 700 persistent allocation failures per host. WSL
  passed ASan, UBSan and leak detection. macOS passed ASan and UBSan.
  Mac `leaks --atExit` reported zero leaked bytes in both reserve cases.
- A reserve consumes one additional thread until shutdown. Explicit file
  and stream pool sizes remain fixed. A fully blocked pool or failed
  reserve startup still depends on an existing worker returning.

### L19 verification

- [x] [Shared capacity](docs/design/async-runtime.md#shared-capacity-l19)
  now uses the existing per-isolate counters by default. Each ceiling is
  three quarters of its process limit rounded down, with a one-unit minimum.
  The standard limits leave 256 slots and 16 MiB for peers. Explicit
  ceilings still take precedence. Matching both process limits restores
  the previous behavior. Invalid request sizes fail before allocating a
  counter. No ownership or public C ABI changes.
- [x] [Two-isolate regression](tests/fixtures/async_capacity.vo4) verifies
  independent slot and byte rejection, retained charges after cancellation,
  peer admission and reuse after acknowledgement. The mixed-provider test
  uses two of three shared slots. One callback and one TCP watch fill the
  isolate share until cancellation frees the watch.
- [x] Windows, Linux WSL and macOS passed `async_capacity`, `async_operation`,
  `async_backend`, `async_mixed`, `retained_callback`, `async_stream` and
  `async_library` with 725 single and 725 persistent failure positions
  per platform. Native release tests passed 151 additional failures and
  seven rejections per platform. WSL passed ASan, UBSan and leak detection.
  macOS passed ASan and UBSan, checked nine share calculations through
  `SIZE_MAX` and reported zero leaked bytes for the capacity regression.
- The ceiling also applies to an isolate running alone. Multiple isolates
  together can exhaust a shared limit. This policy does not divide a
  one-unit resource or guarantee access to a saturated backend.

### L20 verification

- [x] [Console workers](docs/design/console-process-audit.md#cancellation-and-input-recovery-r71)
  share a lazy pool with one active job per stream. Reject conflicting
  writers before thread creation. Reuse POSIX wake pipes and target Windows
  cancellation only while the assignment matches. Preserve unread input,
  acknowledge withdrawal before releasing job state and join at shutdown.
  The package owns all changes to production code. No public ABI change.
- [x] The [startup and reuse probe](tests/fixtures/console_pool_probe.c)
  denied one start and counted one successful worker for 192 sequential
  calls across all three streams. Each platform passed 12 additional
  runs with blocked stdin and stdout, a competing writer, stderr delivery
  and cancellation. Workers stay allocated until shutdown. Stalled host
  operations can still delay withdrawal.
- [x] Windows, Linux WSL and macOS passed the console suite and
  `async_console`. The async allocation sweep covered 66 single and
  66 persistent failure positions on Windows, 65 of each on WSL and macOS.
  Windows passed pseudo-console Unicode and cancellation checks. WSL
  passed ASan, UBSan and leak detection. macOS passed ASan and UBSan.
  Mac `leaks --atExit` reported zero leaked bytes in the reuse probe.

### L33 verification

- [x] [Provider isolation](docs/design/async-runtime.md#provider-isolation-l33)
  uses an ordinary scoped `std.process.ChildProcess` and copied data.
  The [regression](tests/fixtures/modules/async_provider/main.vo4) starts a
  helper that refuses final acknowledgement, verifies its missed exit
  deadline and runs a healthy helper after scope cleanup. No language,
  C ABI or automatic process migration changes.
- [x] The callback drain reuses the scheduler deadline helper and reports
  pending registrations and charged queue bytes outside the lock. The
  delayed callback probe checks the detached budget, slot and queue before
  final acknowledgement. Normal teardown still requires empty accounting.
- [x] Windows, Linux WSL and macOS passed `retained_callback`, `callback_int64`,
  `async_provider`, `async_child`, `async_backend` and `async_mixed`.
  Single and persistent allocation sweeps each covered 417 positions on
  Windows, 407 on WSL and 406 on macOS. WSL passed ASan, UBSan and leak
  detection. macOS passed ASan and UBSan. Mac `leaks --atExit` reported
  zero leaked bytes for the supervisor and delayed acknowledgement probe.
  The deliberately stalled child relies on OS reclamation after forced exit.
- In-process drain still waits for final access. [L21–L22](#l21-and-l22-verification)
  extend child cleanup without guaranteeing a shutdown deadline or reversing
  external effects.

### L21 and L22 verification

The [process adapter](stdlib/process/native/process.h) owns a Windows
kill-on-close job or POSIX process group. Windows starts suspended and
assigns the job before resuming. POSIX retains the direct child's wait
record until release to prevent group ID reuse. After the ordinary 250 ms
wait a POSIX worker can take the PID alone. See the [cleanup contract](docs/design/console-process-audit.md#process-cleanup)
for host requirements, pre-launch reservations and OS limits.

- [Process trees](tests/fixtures/process_tree_tests.py) passed on Windows,
  Linux WSL and macOS with both a live and an already-exited leader.
  All passed the asynchronous stream, status and cancellation fixture and
  80 concurrent waits (four native threads on Windows, two on each POSIX host).
- Windows passed forced exit timeout, termination races, handle accounting,
  32 child, nine redirected startup and 436 streaming allocation failures.
  The stream probe distinguishes an unreached allocation from an injected
  fault when timing changes the number of readiness calls.
- Linux WSL and macOS passed [forced delayed reaping](tests/fixtures/process_reaper_probe.c)
  and sanitized tree tests. WSL also passed 29 Linux stream allocation
  failures and leak detection. Apple leaks reported zero leaked bytes on
  the asynchronous fixture with restricted memory visibility. Android's
  launch path was updated but was not exercised.

### L23 verification

- [Output contract](docs/design/console-process-audit.md#l23-write-progress).
  L23.1 shares direct writes between synchronous callers and workers.
  Reuse the private staging copy for synchronous errors and keep worker
  progress in the owned job. No extra heap allocation or public ABI change.
- L23.2 and L23.3 map Windows UTF-16 units and CRLF back to input bytes.
  A stop inside a pair reports -1. The [boundary probe](tests/fixtures/console_boundary_probe.c)
  stops after each unit. The [progress probe](tests/fixtures/console_progress_probe.c)
  checks initial flush failure and exact suffixes after short writes.
  The pseudo-console tests cover Unicode stdout and stderr with separate
  console handles and write-only CRT streams.
- [Console tests](tests/fixtures/console_input_tests.py) passed on Windows,
  macOS and Linux WSL, including pipe failures, worker withdrawal, error
  recovery, allocation failure sweeps and shutdown. Windows passed terminal
  tests. macOS and WSL passed ASan and UBSan, with leak detection on WSL.

### L22.1 through L22.4 verification

- L22.1–2 reserve a PID entry and ensure one shared POSIX worker before
  spawn. It checks queued PIDs independently and retires when idle.
  [Forced exhaustion](tests/fixtures/process_reaper_probe.c) verified no
  launch on worker failure, one worker for two delayed children, continued
  progress past a stalled PID and zero remaining reservations.
- L22.3 reserves a Windows thread pool wait before redirected launch.
  Cancellation covers all pending pipes. A late callback owns the native
  record until all completions are acknowledged. The [pipe probe](tests/fixtures/process_pipe_probe.c)
  checked wait creation failure, delayed completion, handle and allocation
  accounting and release of the wait itself.
- L22.4 passed tree cleanup for running and exited leaders, asynchronous
  stream cancellation and 80 concurrent waits on Windows (four native
  threads), Linux WSL and macOS (three each). Windows passed 32 child,
  nine redirected startup and 436 streaming allocation failures. Linux
  passed 30 stream allocation failures, ASan, UBSan and leak detection.
  macOS passed sanitized tree and reaper tests. Apple leaks reported zero
  leaked bytes for the asynchronous fixture with restricted visibility.
- [Cleanup limits](docs/design/console-process-audit.md#process-cleanup)
  remain per child. A stalled OS operation can retain native resources.
  The public C ABI, compiler and ownership rules are unchanged.

### L24 verification

The [constructor example](tests/fixtures/suspension_constructor.vo4) previously
failed in `atomic` with an unknown callable. Each fresh owner now uses the
existing call argument mapping to identify callbacks stored by a simple
constructor. The two instances reverse their safe and suspending targets.
The test calls only the safe field from each in `atomic` and `finally`.
The [proof rules](docs/design/concurrency.md#callable-targets-in-cleanup)
now include the L24.1–L24.3 extensions below.
Resource initialization, runtime ownership and the public C ABI are unchanged.

The existing `suspension_flow` test also exposed a C declaration ordering
error. Emit virtual dispatchers before the bound wrappers that invoke them.

Windows, Linux WSL and macOS each passed 41 suspension and atomic rejection
checks and four runtime cases. Allocation sweeps covered 20 failures for
`suspension_constructor`, 29 for `suspension_fields` and 97 for
`suspension_flow`. The latter now allows 128 attempts. The fourth case
checked `suspension_cleanup`. WSL ran the compiler and probes under ASan
and UBSan with leak detection. macOS ran sanitized probes and reported
zero leaked bytes for the compiler example with limited process visibility.

### L24.1 through L24.3 verification

The [weak parameter example](tests/fixtures/suspension_weak.vo4) exercises
two owners, both constructor branches, inspection before cleanup and a
nullable field with a fallback in an atomic block. Constructor stores use
the existing branch merge. Direct free functions with proven read-only
bodies receive field targets for each call. The compiler rejects a possible
yield in either branch, a suspending fallback, a changed target, writes,
forwarding and independent weak aliases. See the [supported proof rules](docs/design/concurrency.md#callable-targets-in-cleanup).
No runtime retention, resource contract or public ABI changes.

Windows, Linux WSL and macOS each passed 46 rejection cases and five runtime
cases with 178 injected allocation failures (32 weak, 20 constructor, 29
fields, 97 flow). Cleanup passed separately within the five. WSL compiler
and runtime sanitizer runs reported no errors or leaks. macOS sanitized
runtime probes passed and the compiler leak check reported zero leaked
bytes with limited process visibility.

### L24.4 evaluation

[Design review](docs/design/callable-contracts.md) complete. Defer syntax
until an API needs a stable guarantee across mutable or aliased storage.
Check every write if adopted. Preserve separate atomic restrictions, weak
expiration, single ownership and the public C ABI. The review used the
existing alias, mutation and fallback cases. No compiler changes or new
runtime test results.

### L24.5 verification

The [lifetime regression](tests/fixtures/suspension_lifetime.vo4) passes a
capturing closure through a constructor and a read-only weak helper during
exception unwinding. The saved handle stops invoking the closure after the
owner leaves scope. A bound method runs inside `atomic` and its expired
handle skips invocation in `finally`. The [negative case](tests/fixtures/reject_suspend_weak_capture.vo4)
follows a captured callback through a weak field and rejects `yield` in cleanup.

Windows, Linux WSL and macOS each passed 54 rejection checks (suspension,
atomic restrictions, owner capture and strong closure reassignment) and
nine runtime cases. Run the six `suspension_*` cases with `closure_visibility`,
`closure_owner_scope` and `pending_return_cancel`. The new case uses
`CountAllocations` because the ordinary sweep stopped at a recovered failure.
Each platform passed 52 single and 52 persistent fault positions there,
plus 294 injected failures across six other cases. Cancellation and
`suspension_cleanup` ran with one worker without fault injection.

Allocation accounting passed. WSL compiler and runtime ASan/UBSan checks
with leak detection and macOS sanitized probes reported no errors.
The macOS compiler leak check reported zero leaked bytes with limited
process visibility. No compiler, runtime, ownership or ABI changes.

### L27 verification

The [receiver regression](tests/fixtures/switch_receiver.vo4) previously
failed with a nullable result after a safe switch. Discovery and C lowering
now share the [exit rules](docs/design/control-flow.md). Conditional breaks
carry loss of receiver liveness independently of normal arm completion.
Returning and throwing arms do not weaken the join. Nested switches consume
their own breaks. No runtime storage, ownership or public ABI changes.

Windows, Linux WSL and macOS each passed 39 rejection cases, including
seven new `reject_receiver_switch_*` checks for calls, suspension, alias
replacement, nested and protected breaks, subject effects and prior loss.
Eight runtime cases passed per platform. Counted single and persistent
sweeps covered `switch_receiver` (74 positions), `switch_basic` (103),
`finally_jumps` (141) and `cleanup_nested_routes` (115). The ordinary
sweeps for `suspend_proofs`, `pattern_flow`, `switch_nested` and
`switch_visibility` added 191 failures for 1,057 injections per platform.
Allocation accounting passed. WSL compiler and runtime sanitizer checks
with leak detection and macOS sanitized probes reported no errors.
macOS reported zero compiler leaks with limited process visibility.

### L27 protected breaks

The [protected switch fixture](tests/fixtures/switch_protected.vo4) previously
failed because crossing any protected region made the receiver nullable.
Receiver liveness now follows the existing exception and cleanup paths.
Each pending break survives only normally completing finalizers. Catch
entries combine matching failures. Normal and break exits retain independent
proofs. No runtime owner, lifetime extension or ABI change is involved.

Windows, Linux WSL and macOS each passed 51 rejection checks and 10 runtime
cases. The L27 suite above plus `cleanup_entries` (43 failures) and
`switch_protected` (104 single and 104 persistent fault positions) covered
1,308 fault injections per platform. Seven new `reject_receiver_protected_*`
cases cover calls before a break, mutation, nested cleanup, handler entry
and effects, suspension and mixed exits. Allocation accounting, WSL compiler
and runtime sanitizers with leak detection and macOS sanitized probes passed.
The Mac compiler leak check reported zero leaked bytes with limited visibility.

### L30 verification

The [snapshot write test](tests/fixtures/iterator_snapshot_write.vo4)
previously stopped at the first weak alias write. It now verifies that
nested cursors retain their own counts and strings while later loops see
new values. The [proof rules](docs/design/iteration.md#active-sources-in-776)
apply after construction and require every active cursor to qualify.
The runtime reuses the existing registration state. A permitted value
write scans active guards without allocating or extending source lifetime.
[Mixed cursors](tests/fixtures/iterator_mutate_mixed.vo4) still reject writes,
and [overlapping tasks](tests/fixtures/iterator_simultaneous.vo4) exercise
snapshot writes after suspension.

Windows, Linux WSL and macOS passed 40 iterator rejection checks and 24
runtime cases covering mutation, cleanup, cancellation, expiration, weak
removal and generics. Counted sweeps covered 85 single and 85 persistent
fault positions for snapshot writes. The control case now measures all
312 positions in both modes instead of stopping at 192. Allocation accounting,
WSL compiler and runtime sanitizers with leak detection and macOS sanitized
probes passed. The Mac compiler leak check reported zero leaked bytes with
limited process visibility.

### L30 helper verification

The [helper case](tests/fixtures/iterator_snapshot_helpers.vo4) previously
stopped at the first alias write. A cursor can now use concrete methods on
`this`, direct free functions, local copies and nested struct fields. The
compiler checks each helper body once and uses the existing reference-free
struct check. The original loop prints both copies of the old label while
the next loop observes the new count and label. No runtime state, ownership,
source lifetime or ABI changes were needed.

The [extended analysis](#l301-through-l305-verification) now accepts stable
static reads and verified recursive calls. [Weak links in structs](tests/fixtures/iterator_mutate_link.vo4)
retain the guard. See the [proof rules](docs/design/iteration.md#active-sources-in-776).

Windows, Linux WSL and macOS each passed 40 rejection checks and 28 runtime
cases. The new positive case passed 78 single and 78 persistent allocation
fault positions. Allocation accounting and WSL compiler and runtime sanitizer
checks with leak detection passed. macOS sanitized probes passed and the
compiler leak check reported zero leaked bytes with limited visibility.

### L30.1 through L30.5 verification

The [dependency example](tests/fixtures/iterator_dependencies.vo4) combines
mutually recursive functions, a weak null test, a stable static limit, a
cursor override and a weak interface call. See the [selection rules](docs/design/iteration.md#active-sources-in-776).

- L30.1 checks the reachable bodies together and caches the result per
  concrete cursor. Revisiting an edge cannot certify a [cycle with a mutable dependency](tests/fixtures/iterator_guard_cycle.vo4).
- L30.2 allows weak presence checks without retaining the target. Reading
  mutable fields through a weak link still prevents snapshot recognition.
- L30.3 checks default and literal scalar or string statics against possible
  assignments across modules, including code without generic specializations.
  [Writes](tests/fixtures/iterator_guard_static.vo4) and [computed initializers](tests/fixtures/iterator_guard_initializer.vo4)
  keep the full guard.
- L30.4 resolves the exact cursor after specialization discovery. Calls
  through weak fields require all possible implementations to be independent
  of receiver state. An [unsafe override](tests/fixtures/iterator_guard_virtual.vo4)
  or [mixed interface](tests/fixtures/iterator_guard_dispatch.vo4) blocks relaxation.
- L30.5 exercises the existing weak expiration, cancellation, structural
  mutation, mixed traversal and cleanup cases alongside the new cases.
  Analysis records belong to the compilation. Runtime ownership, cleanup,
  registration size and the public C ABI are unchanged.

Windows, Linux WSL and macOS each passed 40 rejection checks and 34
runtime cases covering 1,964 fault injections. The combined example
passed 37 single and 37 persistent fault positions. Allocation accounting,
WSL compiler and runtime ASan/UBSan with leak detection and macOS sanitized
probes passed. The macOS compiler leak check reported zero leaked bytes
with limited process visibility.

### L31 verification

Resolve each protected body once before planning its handlers. Restore the
entry flow facts so a failure evaluating the source sees the state before
the first step. Keep real step and body failures on their own paths.
This uses existing compiler flow state and leaves ownership, cleanup and
the C ABI unchanged.

- [Computed sources](tests/fixtures/iteration_computed.vo4) exercise a generic
  call, a field and an indexed list. Output checks one evaluation per call.
- Reject stale non-null facts after [managed copies](tests/fixtures/reject_iteration_computed_copy.vo4),
  [body throws](tests/fixtures/reject_iteration_computed_body.vo4) and
  [custom cursor failures](tests/fixtures/reject_iteration_computed_cursor.vo4).
- Before an inner plan exists, follow declared fields and built-in indexes
  and check the same bound items for managed copies. The example covers
  a retry inside a while loop and an indexed source inside a for loop.
  Repeated paths through [copy failures](tests/fixtures/reject_iteration_nested_copy.vo4),
  [body throws](tests/fixtures/reject_iteration_nested_body.vo4) or
  [cursor failures](tests/fixtures/reject_iteration_nested_cursor.vo4)
  must still invalidate the outer smart cast.
- Windows, Linux WSL and macOS each passed 77 diagnostics and 19 runtime
  cases. The expanded computed source passed 92 single and 92 persistent
  allocation failures. Measured sweeps covered 134 positions in
  iteration_resolution and 60 in loop_guards. WSL sanitizers reported
  no errors or leaks. macOS leaks reported zero with limited visibility.

### L31.1 through L31.7 verification

- L31.1–L31.2 follow declared weak results through calls, including
  callable locals and generic signatures with a fixed or directly
  identifiable result. Ambiguous inference retains the general failure
  path. The expression is evaluated once at runtime.
- L31.3–L31.5 reuse the cursor helper walk with separate checks for
  snapshot independence and possible exceptions. A constructor can throw
  at entry. Repeated calls retain allocation failures even when both
  methods and all reachable helpers pass. Recursive groups are checked
  together. Exact cursor overrides are known, open dispatch is conservative.
- L31.6 uses that proof during outer-loop convergence and on the expanded
  cursor calls. No runtime, ownership or public C ABI changes.
- L31.7 covers [calls, constructor retry and cursor helpers](tests/fixtures/iteration_computed.vo4).
  Reject unsafe retries after a [constructor](tests/fixtures/reject_iteration_effect_constructor.vo4),
  [recursive helper](tests/fixtures/reject_iteration_effect_helper.vo4),
  [current method](tests/fixtures/reject_iteration_effect_current.vo4),
  [open dispatch](tests/fixtures/reject_iteration_effect_dispatch.vo4)
  or [allocation](tests/fixtures/reject_iteration_effect_oom.vo4) failure.
- Windows, Linux WSL and macOS passed 82 diagnostic checks and 25 runtime
  cases each, including 180 single and 180 persistent allocation failures
  for iteration_computed. Linux ASan, UBSan and leak detection reported no
  errors. The macOS compiler leak check reported zero with limited visibility.

### L31.8 through L31.16 verification

- L31.8 found positional pairing duplicated the argument binder, generated
  calls saved a provisional answer and the helper scanner only walked
  conditional branches. The three original examples failed before the fix.
- L31.9–L31.10 use [inference](compiler/src/sema/sema_inference.c) to
  bind labels and merge weak type arguments without speculative calls.
  Another argument can supply context. A [missing type](tests/fixtures/reject_iteration_flow_ambiguous.vo4)
  remains a diagnostic.
- L31.11–L31.12 retain the cursor class on generated calls and invalidate
  cached effects when discovery finishes. Final checks include all known
  concrete targets, including [late generic implementations](tests/fixtures/reject_iteration_flow_late.vo4)
  and [virtual overrides](tests/fixtures/reject_iteration_flow_virtual.vo4).
- L31.13–L31.15 reuse [flow analysis](compiler/src/sema/sema_paths.c)
  and one recursive helper worklist. Check [loops](tests/fixtures/reject_iteration_flow_loop.vo4),
  [switches](tests/fixtures/reject_iteration_flow_switch.vo4),
  [rethrows](tests/fixtures/reject_iteration_flow_catch.vo4) and
  [finally](tests/fixtures/reject_iteration_flow_finally.vo4).
  Keep snapshot guards independent. The compiler arena owns temporary
  paths and summaries. No new runtime allocations or public ABI changes.
- L31.16 passed 89 diagnostics and 29 runtime cases each on Windows,
  Linux WSL and macOS. The [combined example](tests/fixtures/iteration_computed.vo4)
  passed 211 single and 211 persistent allocation failures per platform.
  Four generic fixtures covered 586 more positions in each mode. Windows
  passed 126 additional diagnostics. WSL ASan, UBSan and leak detection
  reported no errors. macOS leaks reported zero for the compiler with
  restricted process visibility.

### L36 verification

Before L36, even an unused weak local suppressed the diagnostic for a
subsequent read of a definitely closed field. The [resource pass](compiler/src/codegen/c/emit_c_resource_flow.c)
now maps a stable observer back to the original owner and field. A saved
`isOpen()` uses the existing invalidation rules for that field. Direct
internal helper parameters can also pass the same observation check.
Callback exposure is tracked independently.

The proof allows null checks and intrinsic resource field queries. A
possible write, rebinding, forwarding, lambda or unknown use keeps the
whole owner conservative. The weak reference does not retain the owner.
No runtime, public C ABI or release contract changes.

- [Flow cases](tests/fixtures/native_resource_flow_tests.py) cover closed,
  transferred and open fields, different owners, saved results, helper
  calls, conditional writes and cleanup paths. Accepted native reads must
  retain generated borrow checks.
- [Owner probes](tests/fixtures/native_owner_returns_tests.py) exercise
  weak registration, field replacement, explicit close, cancellation and
  allocation failures. [Library probes](tests/fixtures/native_resource_alias_library_tests.py)
  verify exactly-once cleanup for aliased native outputs and factories.
- Windows, Linux WSL and macOS passed 62 diagnostic and 32 accepted flow
  cases, 55 ownership rejections and the library alias probes. Allocation
  sweeps per platform covered 66 iterator, 41 composition, 75 wrapper,
  42 parameter and 450 owner-return and field failures. Native handle and
  heap accounting passed. Linux and macOS owner probes passed ASan/UBSan,
  with leak detection on Linux. Separate ordinary runs covered cancellation.
  Windows also passed 54 callback diagnostics and nine runtime cases.

### L36.1 through L36.12 verification

- L36.1 found the observer scan discarded the entire owner on reassignment,
  forwarding or any lambda, even one with no relevant captures. It also ran
  before all call targets were available.
- L36.2–L36.4 use the [shared path walker](compiler/src/sema/sema_paths.c)
  to track whether a weak slot can point to a specific owner. A test of
  `isOpen()` refines an owner only when all paths agree at that site.
  Reassignment changes the slot. Exiting the owner scope expires its aliases
  on normal, exceptional and loop exits.
- L36.5–L36.9 check each exposed resource field independently. Follow
  forwarded arguments and actual closure captures. A recursive group must
  pass as a whole. Returning or storing the reference, a possible write to
  that field or an unresolved escape disables that field's proof. A saved
  test still belongs to its original field after the alias is rebound.
- L36.10–L36.11 run the [resource pass](compiler/src/codegen/c/emit_c_resource_flow.c)
  after lowering registers closure bodies and dispatch targets. Reuse
  [call metadata](compiler/src/codegen/c/emit_c_suspension.c), including
  named arguments and all registered overrides. Only stable local callable
  targets supply indirect proofs. The old syntax scan is removed. Temporary
  state belongs to the compiler arena. Runtime ownership, C ABI and generated
  handle checks are unchanged.
- L36.12 passed 81 expected diagnostics, 42 accepted flow cases, 55
  ownership rejections and the native library alias probes on Windows,
  Linux WSL and macOS. The 697 allocation-failure positions per platform
  cover iterator release (66), composition (41), wrappers and weak
  expiration (98), generic parameters (42) and owner returns (450).
  Heap and native handle accounting passed. Linux and macOS passed
  ASan/UBSan and separate cancellation runs. Linux leak detection found
  no leaks. The macOS compiler leak check reported zero with restricted
  visibility. Windows passed 54 additional suspension and closure
  diagnostics and nine related runtime cases.

### L25 and L26 verification

- L25 shares generic dispatch preparation with interface methods. Each
  requested specialization resolves concrete targets before C generation.
  The compiler checks signature, visibility and constraint compatibility.
  The ordinary dispatch graph also checks suspension through overrides.
- L26 accepts the static interface type for `object` and matching named
  bounds. A weak field expires with its owner. Embedded fields, list elements,
  map values and set keys still require a concrete layout. No new runtime
  owner, public C ABI or allocation mechanism was introduced.
- [Virtual methods](tests/fixtures/generic_virtual.vo4) exercise inherited,
  abstract, interface and generic class dispatch, broader constraints and
  managed results. [Interface bounds](tests/fixtures/generic_interface_bounds.vo4)
  covers explicit and inferred calls and weak expiration.
- Windows and Linux WSL passed 125 rejection cases and 19 runtime cases
  across targeted runs. macOS passed 12 rejection cases and eight runtime
  cases using the fixtures available there. All three passed the new dispatch
  and bounds tests with 62 and 30 allocation positions respectively, each
  with single and persistent faults. The weak-scope test checks for zero live
  allocations before the next owner without console allocations in between.
- Linux used ASan, UBSan and leak detection for the compiler and generated
  programs. macOS used sanitized generated programs. Apple leaks reported
  zero leaks for both compiler probes with restricted memory visibility.

### L28 and L29 verification

- [Generic traversal](docs/design/iteration.md#generic-iteration) shares a
  source shape across inferred and explicit calls. Methods can combine
  traversal with object and named constraints. Interface and virtual targets
  must agree on item positions. No new owner or C ABI was introduced.
- [Method tests](tests/fixtures/iterator_methods.vo4) cover static, struct,
  virtual and interface calls. [Map tests](tests/fixtures/iterator_pairs.vo4)
  cover value and weak pairs and early exit. Single-item map loops retain keys.
- Windows and Linux WSL passed 190 diagnostics and seven runtime cases each.
  macOS passed 77 diagnostics and four runtime cases from available fixtures.
  All three passed 58 method and 71 pair allocation positions in both single
  and persistent failure modes. Linux compiler and program sanitizer checks
  and macOS program sanitizer checks were clean. Apple leaks reported zero
  compiler leaks on both fixtures with restricted memory visibility.

### L29 paired cursors

- L29.1–4 use the [paired cursor contract](docs/design/iteration.md#paired-cursor-selection)
  and shared collection shape. [Generic pairs](tests/fixtures/cursor_pairs.vo4)
  verify explicit and inferred types, single accessor use, early return,
  continue and a throwing second accessor. [Weak values](tests/fixtures/cursor_pair_weak.vo4)
  preserve embedded identity without transferring ownership.
- L29.5–7 guard the selected cursor after advancement and reuse ordinary
  scoped bindings. Tests cover [cursor writes](tests/fixtures/cursor_pair_mutate.vo4),
  [source replacement](tests/fixtures/cursor_pair_resume.vo4) and
  [cancellation](tests/fixtures/cursor_pair_cancel.vo4). Paired loops keep
  mutation guards and conservative preliminary exception analysis. No public
  C ABI change. Keep unrelated mutable inputs in cursor snapshots when needed.
- L29.8 passed 195 diagnostics and 12 runtime cases on Windows and Linux WSL,
  and 82 diagnostics and seven runtime cases on macOS using available fixtures.
  Each platform passed 233 single and 233 persistent failure positions in
  the four new success cases plus six faults in the mutation rejection case.
  WSL compiler and program ASan, UBSan and leak checks passed. Sanitized
  Mac programs passed and Apple leaks reported zero leaks on two compiler
  probes with restricted memory visibility.

### L10 through L13 verification

- [Revision 30](docs/design/string-primitives.md#l10l13-explicit-unicode-operations)
  keeps Unicode policy in the private textcase package. Ordinary string
  operations require no imports or new ownership rules.
- [Conformance](tests/harness/run_unicode_conformance.py) checks all four
  normalization forms against the five input columns, embedded NUL, word
  boundaries and independent table selection. Windows, Linux WSL and macOS
  each passed 402,625 checks.
- The Unicode extensions, temporary cleanup and string method fixtures
  exercised 18, 30 and 20 single and persistent allocation failures per host.
  Linux WSL ran leak detection. WSL and macOS ran ASan and UBSan.
- All three hosts passed the full scalar case probe. Windows package tests
  rejected revision 29 and held 52 handles across 7,211 compiler allocation
  failures and 252 revision mismatch allocation failures.

### L34 verification

- The runtime records the actual coroutine boundary and checks readable
  exception and owner links before unwinding. Detected unsafe state triggers
  a fixed diagnostic and immediate process exit with status 125.
- [Coroutine probe](tests/harness/run_coroutine_state_probe.py) passed on
  Windows, Linux WSL and macOS at O0 and O2, including optimized runs without
  validation. Eight emergency controls check the diagnostic and status with
  allocation disabled and guard against destructor and exit-hook calls.
- Protected cancellation and fatal paths require zero tracked blocks after
  retirement, weak expiry and one release per handle. WSL and macOS also
  ran ASan/UBSan. Emergency termination leaves live storage to the OS.
  Invalid addresses, exhausted stacks and arbitrary native faults can
  prevent diagnosis. No recovery or external resource cleanup is promised.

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
| 15 | Partial output can survive failure. Direct writes report confirmed progress. | Bounded | [L23](#l23-verification) |
| 16 | R6.1 shares OS event registrations across child waits. L21–L22 extend cleanup to owned jobs and groups. | High | R6 |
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
  partial. Staging still costs memory. L19 later reduced the default
  per-isolate ceilings to protect shared capacity. R3.3 adds fairness after reservation. R9 rechecked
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
  and successful retry under a 128-byte isolate ceiling. L17 later replaced
  chunk packing and the second full output allocation at delivery.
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
[13-case matrix](docs/design/async-runtime.md).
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

Timeout and cancellation withdraw the wait. [L21–L22](#l21-and-l22-verification)
extend destruction to owned jobs and groups. R6.1 supersedes the original
thread per parked wait. Linux requires pidfd support for pending exit notifications.

### R7 verification

The [console package](stdlib/console/src/console/api.vo4) now provides
`readLineAsync`, `writeAsync`, `writeErrorAsync` and `printAsync` using
the existing revision 19 stream and fixed worker interfaces. The
[host contract](docs/design/console-process-audit.md#asynchronous-console-operations-r7)
keeps one reader, scoped worker storage, UTF-8 offsets and deterministic
cleanup. L23 reports confirmed source byte counts where available. The package never replays a failed message. No new compiler binding or public C ABI was required.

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
See [L21–L22](#l21-and-l22-verification) for process cleanup. Console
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
