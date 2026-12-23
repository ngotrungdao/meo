use linux wsl for testing
use mac os: daongo@192.168.1.27 for testing

## Phase 9 — Independent standard library APIs

Continue with **9.5.1** in the [Phase 9 checklist](docs/roadmap.md#95--move-text-and-formatting-apis-into-stdtext). [9.4.1–9.4.3 owned trim results](docs/design/string-owned-results.md) passed on Windows, Linux WSL and macOS with compiler and standard library revision 31. `trim` and `trimSpace` share `vo_text_trim_into`; generated C tracks an empty result before the helper borrows the receiver and transfers the owned value once. Keep revision-30 compiler and stdlib pairs for exact diagnostic and output comparisons. The owned-result fixture, 58-method matrix, 73 rejections, six paired diagnostics, runtime selection and 3476 compiler allocation-failure sites passed on each host; WSL AddressSanitizer and LeakSanitizer passed the installed-provider and emitted-C paths. [9.4.4–9.4.7 final trim extraction](docs/design/string-owned-results.md#944-947-verification) is complete on Windows, Linux WSL and macOS. The two compiler rows and obsolete native helper are gone. Chaining, throwing receiver and argument, catch/finally and atomic calls passed. V1 and package builds each used 5 runtime allocations; single and persistent failure sweeps left no live allocations. Replacing and restoring the package helper changed both aliases with one compiler binary, while generated C kept one live implementation. The 58-method matrix, 73 diagnostics, six exact paired rejections, runtime selection and 3487 compiler allocation-failure sites passed after row removal on all three hosts. WSL AddressSanitizer and LeakSanitizer passed the final compiler and generated trim programs. [Phase 9.3 package declarations](docs/design/phase-9-package-bindings.md#935-through-938-verification) are complete on Windows, Linux WSL and macOS. The generated V1 `contains` signature supports dead calls without stdlib and resolver-free hosts. Installed methods use the package index and typed Vo4 declaration; the native helper name is package-owned data. A disposable `containsPilot` ordinary Vo4 method and qualified function changed true → false → true with one compiler binary. Preserve the pilot's literal-bool-body restriction for additional ordinary methods until general effect analysis is implemented. All three hosts passed 58 methods, 73 diagnostics, six byte-identical C comparisons, runtime selection, 354 general and 218 resolver-free contains compiler allocation failures; Linux LeakSanitizer passed installed-provider replacement and counted runtime cases.
Use the [boundary audit](docs/design/remaining-stdlib-boundary.md) for the
source inventory, experiments and design tradeoffs.
Keep step status and verification evidence in the roadmap. Update this work
order as milestones finish.

[9.1.1 reference builds](docs/design/phase-9-baseline.md) are complete on
Windows, Linux WSL and macOS. All three pairs passed the console and text
smoke check with identical stdlib inputs. Preserve `tiny/phase9/9.1.1-7e8137e/`
on Windows and WSL and `~/vo4-baselines/9.1.1-7e8137e/` on the Mac.
Use separate directories for candidates and disposable package tests.
9.1.2 expanded `tests/fixtures/string_method_tests.py` to 58 string methods.
The isolated compilation, combined runtime validation and 65 diagnostic checks
passed on Windows, Linux WSL and macOS with the 9.1.1 reference compilers.
9.1.3 records each spelling's signature, return type and selected C helper in
the same matrix. Each isolated generated C file compiles with implicit helper
declarations treated as errors. The expected helper is defined and competing
helpers are absent for all 58 methods on all three reference compilers.
9.1.4 passed 73 rejection cases on Windows, Linux WSL and macOS. Compare
the resolved file path and line for V1 diagnostics. V1 omits columns.
Keep the last successful C output byte-identical after each failed emit.
If the WindowsApps alias fails, use `C:\Users\darte\AppData\Local\Python\bin\python.exe`.
9.1.5 adds a combined no-import program for a callable alias, same-named
user method, generic inference, callbacks, dead functions, static
initialization and throwing arguments. It passed on Windows, Linux WSL
and macOS using the retained compilers, with 58 methods and 73 diagnostics
on each host. Keep the dead normalization helper absent from generated C.
9.1.6 ran `tests/harness/audit_std_boundary.py --cc` on all three hosts.
The package-removal matrix and malformed API behavior matched across hosts.
An added package function resolved as a qualified call, not a string method.
The wrapper used 3 allocation attempts versus 1 for direct `byteLength()`
with the same import graph and input. See the [9.1.6 evidence](docs/roadmap.md#91--establish-the-phase-9-baseline).
9.1.7 passed runtime selection, selective package, Unicode and four executable
benchmarks on all three hosts. The emitted C is retained under
`tiny/phase9/9.1.7/`. See the [measurement table](docs/design/phase-9-baseline.md#917--runtime-selection-and-size-baseline)
for allocation attempts, C and executable bytes, emission and compile/link
time. Keep allocation probe builds outside the timing windows.
9.1.8 publishes the [comparison inputs, commands, results and host limits](docs/design/remaining-stdlib-boundary.md#phase-91-comparison-record).
The WSL and macOS emitted C copies matched host SHA-256 checksums. Preserve
the retained 9.1.1 compiler pairs and the 9.1.7 C fixtures for Phase 9
comparisons.
9.2.1–9.2.8 are complete. The [resolved string call record and consumer
trace](docs/design/string-call-resolution.md) retain V1 call validation,
borrows, exception flow and C helper selection. Windows, Linux WSL and macOS
passed 58 string methods, 73 diagnostics, six byte-identical C programs
against the 9.1.1 reference, runtime selection and four allocation counts.
The compiler probe recovered through 354 injected allocation failures and
repeated builds on each host with no live arena allocations. Keep the retained
reference and candidate pairs separate for 9.3.

| Tasks | Milestone | Requires |
| --- | --- | --- |
| 9.1.1–9.1.8 | [Establish the Phase 9 baseline](docs/roadmap.md#91--establish-the-phase-9-baseline) | Start here |
| 9.2.1–9.2.8 | [Unify method resolution](docs/roadmap.md#92--unify-method-resolution) | 9.1 |
| 9.3.1–9.3.8 | [Prove package declarations with string.contains](docs/roadmap.md#93--prove-package-declarations-with-stringcontains) | 9.2 |
| 9.4.1–9.4.7 | [Prove owned results with string.trim](docs/roadmap.md#94--prove-owned-results-with-stringtrim) | 9.3 |
| 9.5.1–9.5.10 | [Move text and formatting APIs into std.text](docs/roadmap.md#95--move-text-and-formatting-apis-into-stdtext) | 9.4 |
| 9.6.1–9.6.7 | [Resolve native conversions by type](docs/roadmap.md#96--resolve-native-conversions-by-type) | 9.4 |
| 9.7.1–9.7.7 | [Separate collection algorithms from storage](docs/roadmap.md#97--separate-collection-algorithms-from-storage) | 9.4 |
| 9.8.1–9.8.8 | [Make standard package discovery data driven](docs/roadmap.md#98--make-standard-package-discovery-data-driven) | 9.4 |
| 9.9.1–9.9.8 | [Narrow host and readiness dependencies](docs/roadmap.md#99--narrow-host-and-readiness-dependencies) | 9.1 |
| 9.10.1–9.10.10 | [Remove superseded paths and verify V1 compatibility](docs/roadmap.md#910--remove-superseded-paths-and-verify-v1-compatibility) | 9.5 through 9.9 |

- Use `7e8137e` with stdlib revision 30 for Phase 9 comparisons. Keep `2b9180b` for Phase 8.9.1.
- Preserve V1 calls without imports, package identity, legacy imports, single ownership, deterministic cleanup and the public C ABI. Keep weak receiver revalidation, suspension checks and final-access acknowledgement in core.
- Prove counted inputs with `contains` and tracked output with `trim` and `trimSpace` before bulk migration. Test package additions, replacement and restoration with an unchanged compiler.
- Check live and omitted native helpers. Retain shared cleanup. Update compiler and manifest revisions together for incompatible changes and regenerate the embedded snapshot.
- Verify milestones on Windows, Linux WSL and the configured macOS host. Record commands, results and gaps. Keep L1–L36 stable and link evidence for changed limitations.

## Earlier phases and verification history

Phase 7 — Core language completion
Step	Milestone
7.1	Suspension semantics and analysis
7.2	Atomic blocks
7.3	Cleanup, cancellation and failure semantics
7.4	Resource ownership and composition
7.5	Generic type-system consistency
7.6	Smart casts and control-flow analysis
7.7	User-defined iteration and collection extensibility
7.8	General asynchronous runtime interface
7.9	Core language specification review
Phase 8 — Compiler and standard library separation
Step	Milestone
8.1	Separate runtime-backed types from collection classifications
8.2	Establish standard library package infrastructure
8.3	Extract console and basic process functions
8.4	Extract filesystem functionality
8.5	Extract TCP and asynchronous I/O APIs
8.6	Extract text and conversion utilities
8.7	Evaluate collection API extraction
8.8	Remove redundant compiler special cases
8.9	V1 compatibility and verification baseline

R1	Fix mixed inline and linked C interoperability.
R2	Implement unused function and native dependency elimination.
R3	Generalize the asynchronous native interface.
R3.1	Cancellable native operations.
R3.2	Reduce staging memory.
R3.3	Fair scheduling.
R3.4	Verify ownership, cancellation races, memory use, fairness and cleanup on all three platforms.
R4	Remove compiler-specific exception layouts.
R5	Complete std.net independence.
R6	Replace child-process polling with event-driven readiness.
R7	Introduce asynchronous console operations.
R8	Improve native package structure and platform selection.
R9	Reverify performance, ownership and memory safety.

Phase 8 progress
8.1 through 8.4.12 are complete. Basic process extraction is complete. Console follow-up complete. Section 7 child extraction is complete. Section 8 network extraction is complete with package-defined readiness owners. Section 9 [collection review](docs/design/collection-extraction.md) is complete. Section 10 (8.8–8.9) has a [V1 baseline](docs/design/v1-library-baseline.md). R1 mixed providers, R2 dependency selection and [R3 scoped workers and capacity](urgent_refactor.md#r3-verification) verified. [R3.1 cancellable reads and blocking fallback](urgent_refactor.md#r31-verification) verified on all three hosts. [R3.2 scoped TCP leases and bounded stream staging](urgent_refactor.md#r32-verification) verified on all three hosts. [R3.3 fair worker admission](urgent_refactor.md#r33-verification) verified on all three hosts. [R3.4 verification](urgent_refactor.md#r34-verification) passed all 13 async cases on Windows, WSL and macOS. [R4 package-owned exceptions](urgent_refactor.md#r4-verification) verified with standard library revision 17. [R5 package readiness](urgent_refactor.md#r5-verification) verified with standard library revision 18. [R6 event-driven child waits](urgent_refactor.md#r6-verification) use revision 19 and retain direct-child-only termination. [R7.1 console cancellation](urgent_refactor.md#r71-verification) uses interruptible waits and preserves pending input with revision 20. [R6.1 shared child readiness](urgent_refactor.md#r61-verification) verified on all three hosts with revision 21. [R8 ordered native inputs and target selection](urgent_refactor.md#r8-verification) use the shared package resolver. [R8.1 independent C units and R8.2 manifest-driven fallback](urgent_refactor.md#r81-and-r82-verification) verified on all three hosts. [R9 final verification](urgent_refactor.md#r9-verification) completes the urgent repair queue. See the [updated V1 baseline](docs/design/v1-library-baseline.md#r9-verification) for coverage and remaining costs. [8.6.1 string and conversion audit](docs/design/string-conversion-audit.md) verified on Windows, Linux WSL and macOS. [8.6.2 string primitives](docs/design/string-primitives.md) verified on all three hosts. [8.6.3 runtime separation](docs/design/string-primitives.md#863-runtime-separation) verified on all three hosts. [8.6.4 text operations](docs/design/string-primitives.md#864-text-operations) moved to std.text, revision 22. [8.6.5 integer conversions](docs/design/string-primitives.md#865-integer-conversions) use std.text revision 23. [8.6.6 floating-point conversions](docs/design/string-primitives.md#866-floating-point-conversions) use std.text revision 24. [8.6.7 Unicode case operations](docs/design/string-primitives.md#867-unicode-case-operations) use the private textcase dependency of std.text in revision 25. [8.6.8 streaming UTF-8](docs/design/native-packages.md#868-streaming-utf-8) retains std.native.Utf8Decoder and bounds native scratch space to four bytes. [8.6.9 method compatibility](docs/design/string-primitives.md#869-method-compatibility) verified on all three hosts. [8.6.10 selective native inclusion](docs/design/string-primitives.md#8610-selective-native-inclusion) uses revision 26. Dependency checks and [8.6.11 Unicode and temporary cleanup](docs/design/string-primitives.md#8611-unicode-and-temporary-cleanup) passed on Windows, Linux WSL and macOS. Keep verified milestones and evidence current.

Track [limitations L1–L36](urgent_refactor.md#limitations-after-8610) separately from the completed R1–R9 repairs. Keep IDs stable and record verification evidence when a limitation changes. Preserve single ownership, deterministic cleanup and the public C ABI. Phase 8.6 is complete. [L1–L2 native selection](urgent_refactor.md#l1-and-l2-verification) is complete for package builds on Windows, Linux WSL and macOS. Follow the [native input and marker rules](docs/design/native-packages.md#l1-and-l2-native-selection). [L3 and L14](urgent_refactor.md#l3-and-l14-verification) are complete on all three hosts with compiler and standard library revision 27. Keep shared cleanup reachable and check both required and omitted helpers when editing native blocks.
[L4 native dependency discovery](urgent_refactor.md#l4-verification) is complete on Windows, Linux WSL and macOS in revision 28. Use [automatic blocks](docs/design/native-packages.md#l4-automatic-inline-dependencies) for ordinary static functions. Keep file rules and macro dependencies explicit.
[L5–L6](urgent_refactor.md#l5-and-l6-verification) use revision 29. Keep Boolean and Char4 parsers and string list joining in std.text. Preserve weak receiver revalidation before borrowing storage and track output before appending. Test both replacement and restoration. Verified on Windows, Linux WSL and macOS.
[L8 build measurements](urgent_refactor.md#l8-verification) are complete on Windows, Linux WSL and macOS. Compare against R9 on all three hosts and Phase 7 on Windows and WSL. Keep emission, compile/link time and executable size separate.
[L8.1 package and native selection profiling](docs/design/v1-library-baseline.md#l81-package-profiling) verified on Windows, Linux WSL and macOS. Use the disposable profiler and require byte-identical C. Preserve package identity and transitive helper selection when optimizing.
[L8.2 indexed native selection](docs/design/v1-library-baseline.md#l82-indexed-native-selection) verified on Windows, Linux WSL and macOS. Keep helper names local to each provider during compilation and release the index before compaction. Compare emitted C with the profiler’s `--reference` option.
[L8.3 package filesystem work](docs/design/v1-library-baseline.md#l83-package-filesystem-work) verified on Windows, Linux WSL and macOS. Keep the installed root and module paths scoped to one build graph. Check containment when reading sources and preserve lazy loading.
[L8.4 unused import evaluation](docs/design/v1-library-baseline.md#l84-unused-imports) complete on Windows, Linux WSL and macOS. Validate explicit imports even when unused. Keep conditional native selection and static initialization lazy.
[L8.5 paired performance and memory checks](docs/design/v1-library-baseline.md#l85-paired-verification) complete on Windows, Linux WSL and macOS. Use `tests/harness/profile_packages.py --compare` against the pre-L8.2 compiler with revision 29. Keep sanitizer runs separate from timings.
[L15 blocking worker review](urgent_refactor.md#l15-verification) verified on Windows, Linux WSL and macOS. Skip work revoked before the final entry check. Keep leases and charges until acknowledgement. Noninterruptible host calls can still delay shutdown indefinitely.
[L17 stream storage handoff](urgent_refactor.md#l17-verification) verified on Windows, Linux WSL and macOS. Keep worker output private until acknowledgement and destination validation. Transfer its heap charge and storage together. Preserve rollback and test with `async_stream`.
[L18 bounded worker relief](urgent_refactor.md#l18-verification) verified on Windows, Linux WSL and macOS. Each default library and stream pool may start one reserve after `VO4_IO_RELIEF_MS` (50 ms, zero disables). Preserve explicit worker limits, fair dispatch, charges and shutdown joins.
[L19 shared capacity](urgent_refactor.md#l19-verification) verified on Windows, Linux WSL and macOS. Default each isolate to 75% of shared request slots and bytes, rounded down with a one-unit minimum. Respect explicit ceilings and retain charges until acknowledgement. Test with `async_capacity`.
[L20 console worker reuse](urgent_refactor.md#l20-verification) verified on Windows, Linux WSL and macOS. Share up to three package workers, allow one active async call per stream, acknowledge cancellation before reuse and join all workers at shutdown.
[L21–L22 child ownership and cleanup](urgent_refactor.md#l21-and-l22-verification) verified on Windows, Linux WSL and macOS. Keep launches inside private jobs or groups. Preserve POSIX group identity until release and transfer only the unreaped PID after the 250 ms wait budget. Run process_tree_tests.py, process_reactor_tests.py and platform stream probes.
[L10–L13 Unicode 17](urgent_refactor.md#l10-through-l13-verification) verified on Windows, Linux WSL and macOS. Install revision 30 together. Preserve explicit normalization, locale and word casing, exact equality and scalar title behavior. Run tests/harness/run_unicode_conformance.py and the Unicode allocation fixtures.

[L34 emergency containment](urgent_refactor.md#l34-verification) verified on Windows, Linux WSL and macOS. Run tests/harness/run_coroutine_state_probe.py for protected cleanup and emergency exit 125.

[L23.1–L23.3 direct console output](urgent_refactor.md#l23-verification) tracks UTF-8 offsets through Windows UTF-16 and CRLF conversion. A split pair reports -1. Never replay an uncertain prefix. Verified with tests/fixtures/console_input_tests.py on Windows, Linux WSL and macOS.

[L22.1–L22.4 deferred child cleanup](urgent_refactor.md#l221-through-l224-verification) verified on Windows, Linux WSL and macOS. Reserve a shared POSIX reaper slot or Windows completion wait before launch. Keep pending native storage alive until acknowledgement. Run process_tree_tests.py, process_reactor_tests.py and the platform allocation and pipe probes.
[L33 provider isolation](urgent_refactor.md#l33-verification) verified on Windows, Linux WSL and macOS. Retain in-process charges until final acknowledgement. For uncooperative providers use an owned helper process and copied messages. Test with `async_provider` and `retained_callback`.
[L24 constructor callback analysis](urgent_refactor.md#l24-verification) verified on Windows, Linux WSL and macOS. Preserve per-owner targets for simple stores and reject unresolved calls in restricted contexts. Test with `suspension_constructor`, `suspension_fields`, `suspension_flow` and `suspension_cleanup`.
[L24.1–L24.3](urgent_refactor.md#l241-through-l243-verification) verified on Windows, Linux WSL and macOS. Merge simple constructor branches and preserve callback targets through proven read-only weak arguments. Keep resource exposure independent. Include `suspension_weak` and `reject_suspend_weak_*` in regression runs.
[L24.4 checked callable evaluation](docs/design/callable-contracts.md) complete. Syntax deferred. Preserve inference, conservative rejection of unknown ordinary callbacks, separate atomic checks and weak lifetimes.
[L24.5 ownership, suspension and cleanup](urgent_refactor.md#l245-verification) verified on Windows, Linux WSL and macOS. Keep counted fault sweeps for `suspension_lifetime` and reject suspension through captured weak-field callbacks in `reject_suspend_weak_capture`.
[L27 switch receiver liveness](urgent_refactor.md#l27-verification) verified on Windows, Linux WSL and macOS. Preserve the proof only across safe normal and break exits. Test with `switch_receiver` and `reject_receiver_switch_*`.
[L27 protected breaks](urgent_refactor.md#l27-protected-breaks) verified on Windows, Linux WSL and macOS. Track receiver liveness through handlers and each finalizer. Include `switch_protected` and `reject_receiver_protected_*` in regression runs.
[L30 snapshot iteration](urgent_refactor.md#l30-verification) verified on Windows, Linux WSL and macOS. Permit scalar and string source writes only after every active cursor has completed proven snapshot construction. Test with `iterator_snapshot_write`, `iterator_mutate_mixed` and `iterator_simultaneous`.
[L30 helper analysis](urgent_refactor.md#l30-helper-verification) verified on Windows, Linux WSL and macOS. Follow direct helpers and reference-free value copies. Keep guards for reads of live mutable data and unproved calls. Run `iterator_snapshot_helpers` and the `iterator_mutate_*` cases.
[L30.1–L30.5 snapshot dependencies](urgent_refactor.md#l301-through-l305-verification) verified on Windows, Linux WSL and macOS. Check recursive groups, weak presence, static stores and all possible dispatch targets before relaxing guards. Run `iterator_dependencies` and `iterator_guard_*`.
[L31 computed iteration exceptions](urgent_refactor.md#l31-verification) verified on Windows, Linux WSL and macOS. Plan handlers from entry facts. During outer-loop analysis follow declared fields and indexes without evaluating the source. Run `iteration_computed`, `reject_iteration_computed_*` and `reject_iteration_nested_*`.
[L31.1–L31.7 call results and cursor exceptions](urgent_refactor.md#l311-through-l317-verification) verified on Windows, Linux WSL and macOS (82 diagnostics and 25 runtime cases each). Separate one-time construction from repeated calls. Check all reachable helpers and keep allocation failures and open dispatch conservative. Run `iteration_computed`, `reject_iteration_effect_*`, `iterator_dependencies` and `iterator_guard_*`.
[L31.8–L31.16 cursor flow and dispatch](urgent_refactor.md#l318-through-l3116-verification) verified on Windows, Linux WSL and macOS (89 diagnostics and 29 runtime cases each). Use the shared argument binder and flow walker. Recheck cursor targets after discovery and preserve allocation failures. Run `iteration_computed`, `reject_iteration_flow_*` and the generic and mutation guard suites.
[L36 weak resource observers](urgent_refactor.md#l36-verification) verified on Windows, Linux WSL and macOS (62 diagnostics, 32 accepted flow cases and 55 ownership rejections). Preserve one state per owner and field. Keep callback and resource proofs separate. Run `native_resource_flow_tests.py`, `native_owner_returns_tests.py` and `native_resource_alias_library_tests.py`.
[L36.1–L36.12 alias analysis](urgent_refactor.md#l361-through-l3612-verification) verified on Windows, Linux WSL and macOS (81 diagnostics, 42 accepted flow cases and 55 ownership rejections). Check each owner and field after dispatch registration. Merge aliases through shared control flow, inspect actual captures and retain runtime checks for uncertainty. Run the L36 suites above, including cancellation outside sanitizer mode.
[L25–L26 generic virtual methods and interface bounds](urgent_refactor.md#l25-and-l26-verification) verified on Windows, Linux WSL and macOS. Share checked dispatch across class and interface specializations. Preserve weak identity for interface arguments and require concrete layouts for embedded storage. Run `generic_virtual`, `generic_interface_bounds` and `generic_weak_scope` with allocation checks.
[L28–L29 generic iteration](urgent_refactor.md#l28-and-l29-verification) verified on Windows, Linux WSL and macOS. Preserve weak source lifetimes, combined method bounds and map key compatibility. Run `iterator_methods` and `iterator_pairs` with allocation checks.
[L29.1–L29.8 paired cursors](urgent_refactor.md#l29-paired-cursors) verified on Windows, Linux WSL and macOS. Call `currentValue()` only for paired loops. Guard the position after advancement, check both lifetimes after each read and unwind partially initialized bindings. Run the `cursor_pair*` cases with allocation checks.
Keep docs/design/filesystem-adapters.md as the runtime contract during extraction.
Use docs/design/filesystem-audit.md for filesystem failure guarantees. Follow docs/design/core-packages.md
for standard package names and layout. Keep ordinary std and console modules
distinct from standard providers. See docs/design/type-classification.md
for the audit and docs/design/core-library-boundary.md for extraction decisions.
Use 2b9180b as the pre-extraction compiler baseline for 8.9.1. Preserve single
ownership, deterministic cleanup, source compatibility and the public C ABI.


R3 follow-up before R4

| Step | Work | Status |
| --- | --- | --- |
| R3.1 | Cancellable native operations | Complete |
| R3.1.1 | Audit native cancellation capabilities on Windows, Linux WSL and macOS | [Audited](docs/design/native-cancellation-audit.md) |
| R3.1.2 | Define cancellation, completion races and final-access acknowledgement | Complete |
| R3.1.3 | Implement and verify cancellable backends for supported operations | Complete |
| R3.1.4 | Preserve a safe bounded blocking fallback without replaying submitted work | Complete |
| R3.2 | Reduce staging memory | Complete |
| R3.2.1 | Define exclusive buffer leases and prevent conflicting access and escape | Complete |
| R3.2.2 | Implement immutable input leases where ownership permits | Complete |
| R3.2.3 | Implement writable leases where failure guarantees permit | Complete |
| R3.2.4 | Bound staging and streaming memory while preserving rollback guarantees | Complete |
| R3.3 | Fair scheduling | Complete |
| R3.3.1 | Define admission fairness and preserve immediate rejection for existing callers | Complete |
| R3.3.2 | Implement per-isolate queues and round-robin admission for waitable work | Complete |
| R3.3.3 | Prevent starvation and bound queued resource retention | Complete |
| R3.4 | Verify ownership, cancellation races, memory use, fairness and cleanup on all three platforms | Complete |

8.6 — Extract text and conversion utilities
Step	Task	Status
8.6.1	Audit string and conversion operations	Complete
8.6.2	Define essential string runtime primitives	Complete
8.6.3	Separate string representation from utility operations	Complete
8.6.4	Extract searching, slicing and transformation utilities	Complete
8.6.5	Extract integer parsing and formatting	Complete
8.6.6	Extract floating-point parsing and formatting	Complete
8.6.7	Extract Unicode case conversion and queries	Complete
8.6.8	Extract streaming UTF-8 decoding	Complete
8.6.9	Preserve existing method-call syntax and conversion semantics	Complete
8.6.10	Include optional runtime functionality only when required	Complete
8.6.11	Verify Unicode correctness, allocation failures and temporary cleanup	Complete

8.7 — Evaluate collection API extraction
Step	Task	Status
8.7.1	Audit List, Map, Set and fixed-array operations	Complete
8.7.2	Classify ownership-sensitive and ordinary collection operations	Complete
8.7.3	Define essential collection runtime primitives	Complete
8.7.4	Evaluate List utility extraction	Complete
8.7.5	Evaluate Map utility extraction	Complete
8.7.6	Evaluate Set operations and algebra extraction	Complete
8.7.7	Evaluate binary data and endian utility extraction	Complete
8.7.8	Reuse user-defined iteration and indexing where appropriate	Complete
8.7.9	Verify embedded identities, weak expiration and mutation safety	Complete
8.7.10	Measure compiler complexity and runtime performance	Complete
8.7.11	Finalize which collection operations remain intrinsic	Complete

8.8 — Remove redundant compiler special cases
Step	Task	Status
8.8.1	Audit remaining compiler-specific library knowledge	Complete
8.8.2	Remove obsolete built-in module declarations	Complete
8.8.3	Remove obsolete parser type recognition	Complete
8.8.4	Remove redundant semantic type checks	Complete
8.8.5	Consolidate callable and method resolution	Complete
8.8.6	Consolidate ownership and suspension checks	Complete
8.8.7	Remove obsolete operation-specific C generation	Complete
8.8.8	Consolidate runtime dependency selection	Complete
8.8.9	Remove unused runtime fragments and internal helpers	Complete
8.8.10	Audit compiler complexity, generated C size and build performance	Complete
8.8.11	Verify behavior and compatibility after consolidation	Complete

8.9 — V1 compatibility and verification baseline
Step	Task	Status
8.9.1	Establish the pre-extraction compatibility baseline	Complete
8.9.2	Verify existing source programs and examples	Complete
8.9.3	Verify built-in and standard library import compatibility	Complete
8.9.4	Verify ownership, weak references and escape diagnostics	Complete
8.9.5	Verify generic compatibility and specialization	Complete
8.9.6	Verify exceptions, cancellation and fatal cleanup	Complete
8.9.7	Run allocation-failure injection across extracted APIs	Complete
8.9.8	Verify native handle and asynchronous resource accounting	Complete
8.9.9	Verify C and C++ ABI compatibility	Complete
8.9.10	Run sanitizer and leak detection suites	Complete
8.9.11	Compare compiler performance, executable size and generated C size	Complete
8.9.12	Finalize standard library specifications and migration documentation	Complete
