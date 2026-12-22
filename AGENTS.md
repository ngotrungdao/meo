use linux wsl for testing
use mac os: daongo@192.168.1.27 for testing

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
8.1 through 8.4.12 are complete. Basic process extraction is complete. Console follow-up complete. Section 7 child extraction is complete. Section 8 network extraction is complete with package-defined readiness owners. Section 9 [collection review](docs/design/collection-extraction.md) is complete. Section 10 (8.8–8.9) has a [V1 baseline](docs/design/v1-library-baseline.md). R1 mixed providers, R2 dependency selection and [R3 scoped workers and capacity](urgent_refactor.md#r3-verification) verified. [R3.1 cancellable reads and blocking fallback](urgent_refactor.md#r31-verification) verified on all three hosts. [R3.2 scoped TCP leases and bounded stream staging](urgent_refactor.md#r32-verification) verified on all three hosts. [R3.3 fair worker admission](urgent_refactor.md#r33-verification) verified on all three hosts. [R3.4 verification](urgent_refactor.md#r34-verification) passed all 13 async cases on Windows, WSL and macOS. [R4 package-owned exceptions](urgent_refactor.md#r4-verification) verified with standard library revision 17. [R5 package readiness](urgent_refactor.md#r5-verification) verified with standard library revision 18. [R6 event-driven child waits](urgent_refactor.md#r6-verification) use revision 19 and retain direct-child-only termination. [R7.1 console cancellation](urgent_refactor.md#r71-verification) uses interruptible waits and preserves pending input with revision 20. [R6.1 shared child readiness](urgent_refactor.md#r61-verification) verified on all three hosts with revision 21. [R8 ordered native inputs and target selection](urgent_refactor.md#r8-verification) use the shared package resolver. [R8.1 independent C units and R8.2 manifest-driven fallback](urgent_refactor.md#r81-and-r82-verification) verified on all three hosts. [R9 final verification](urgent_refactor.md#r9-verification) completes the urgent repair queue. See the [updated V1 baseline](docs/design/v1-library-baseline.md#r9-verification) for coverage and remaining costs. Resume Phase 8 at 8.6.1. Keep verified milestones and evidence current.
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
8.6.1	Audit string and conversion operations	Open
8.6.2	Define essential string runtime primitives	Open
8.6.3	Separate string representation from utility operations	Open
8.6.4	Extract searching, slicing and transformation utilities	Open
8.6.5	Extract integer parsing and formatting	Open
8.6.6	Extract floating-point parsing and formatting	Open
8.6.7	Extract Unicode case conversion and queries	Open
8.6.8	Extract streaming UTF-8 decoding	Open
8.6.9	Preserve existing method-call syntax and conversion semantics	Open
8.6.10	Include optional runtime functionality only when required	Open
8.6.11	Verify Unicode correctness, allocation failures and temporary cleanup	Open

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
