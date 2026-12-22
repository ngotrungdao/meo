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
R4	Remove compiler-specific exception layouts.
R5	Complete std.net independence.
R6	Replace child-process polling with event-driven readiness.
R7	Introduce asynchronous console operations.
R8	Improve native package structure and platform selection.
R9	Reverify performance, ownership and memory safety.

Phase 8 progress
8.1 through 8.4.12 are complete. Basic process extraction is complete. Console follow-up complete. Section 7 child extraction is complete. Section 8 network extraction is complete with a fixed endpoint ABI. Section 9 [collection review](docs/design/collection-extraction.md) is complete. Section 10 (8.8–8.9) has a [V1 baseline](docs/design/v1-library-baseline.md). R1 mixed providers verified. Continue with R2 under [urgent_refactor.md](urgent_refactor.md). Read it at the start of each Phase 8 task, work in checklist order, and tick verified items with evidence until complete.
Keep docs/design/filesystem-adapters.md as the runtime contract during extraction.
Use docs/design/filesystem-audit.md for filesystem failure guarantees. Follow docs/design/core-packages.md
for standard package names and layout. Keep ordinary std and console modules
distinct from standard providers. See docs/design/type-classification.md
for the audit and docs/design/core-library-boundary.md for extraction decisions.
Use 2b9180b as the pre-extraction compiler baseline for 8.9.1. Preserve single
ownership, deterministic cleanup, source compatibility and the public C ABI.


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
