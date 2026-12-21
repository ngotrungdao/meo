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

Phase 8 progress
8.1 through 8.3.10 are complete. Next is 8.4.1. Follow docs/design/core-packages.md
for standard package names and layout. Keep ordinary std and console modules
distinct from standard providers. See docs/design/type-classification.md
for the audit and docs/design/core-library-boundary.md for extraction decisions.
Use 2b9180b as the pre-extraction compiler baseline for 8.9.1. Preserve single
ownership, deterministic cleanup, source compatibility and the public C ABI.

8.1 — Separate runtime-backed types from collection classifications
Step	Task	Status
8.1.1	Audit collection and runtime-backed type classifications and document the design	Complete
8.1.2	Define the common type classification and capability model	Complete
8.1.3	Separate runtime-backed type identities from collection tags	Complete
8.1.4	Unify runtime-backed type recognition in the parser	Complete
8.1.5	Unify type compatibility and generic argument validation	Complete
8.1.6	Separate collection operations from runtime-backed receiver resolution	Complete
8.1.7	Unify indexing, iteration and method capability checks	Complete
8.1.8	Integrate ownership, borrowing, transfer and escape restrictions	Complete
8.1.9	Integrate suspension, atomic and cleanup restrictions	Complete
8.1.10	Simplify constructor, method and destruction C generation	Complete
8.1.11	Remove obsolete runtime LIST_* tags and numeric range checks	Complete
8.1.12	Verify compatibility, diagnostics, allocation failures and cleanup	Complete

8.2 — Establish standard library package infrastructure
Step	Task	Status
8.2.1	Define standard library package structure and naming	Complete
8.2.2	Establish a standard library distribution directory	Complete
8.2.3	Integrate standard library discovery into package resolution	Complete
8.2.4	Support standard library imports in standalone source compilation	Complete
8.2.5	Preserve module identity, visibility and access restrictions	Complete
8.2.6	Establish platform-specific native adapter support	Complete
8.2.7	Define standard library and compiler version compatibility	Complete
8.2.8	Map existing builtin.* imports to compatible declarations	Complete
8.2.9	Support standard library dependencies in application and library builds	Complete
8.2.10	Verify package isolation, dependency resolution and compiler cleanup	Complete

8.3 — Extract console and basic process functions
Step	Task	Status
8.3.1	Audit console and basic process behavior	Complete
8.3.2	Define minimal console and process runtime primitives	Complete
8.3.3	Implement console declarations and exceptions in Vo4	Complete
8.3.4	Extract console input and output operations	Complete
8.3.5	Extract process argument and exit-code operations	Complete
8.3.6	Preserve Unicode, EOF, error and flushing behavior	Complete
8.3.7	Preserve function references and callable compatibility	Complete
8.3.7.1	Share Linux and macOS process argument access	Complete
8.3.8	Move print() to std.console, migrate callers to explicit imports and remove the compiler special case	Complete
8.3.9	Remove redundant compiler declarations and lowering	Complete
8.3.10	Verify compatibility, allocation failures and cleanup	Complete

8.4 — Extract filesystem functionality
Step	Task	Status
8.4.1	Audit filesystem APIs and failure guarantees	Open
8.4.2	Define minimal filesystem native adapters	Open
8.4.3	Extract FileError, FileInfo and PathKind	Open
8.4.4	Extract binary read and write operations	Open
8.4.5	Extract file creation, truncation and metadata	Open
8.4.6	Extract text reading, writing and saving	Open
8.4.7	Extract directory creation and listing	Open
8.4.8	Extract removal and rename operations	Open
8.4.9	Extract asynchronous file reading	Open
8.4.10	Preserve callable, suspension and cleanup semantics	Open
8.4.11	Remove filesystem-specific compiler logic	Open
8.4.12	Verify handle accounting, allocation failures and compatibility	Open

8.5 — Extract TCP and asynchronous I/O APIs
Step	Task	Status
8.5.1	Audit TCP, child process and asynchronous runtime dependencies	Open
8.5.2	Identify missing capabilities in the package-facing async interface	Open
8.5.3	Define minimal asynchronous readiness and completion adapters	Open
8.5.4	Extract NetworkError and network declarations	Open
8.5.5	Implement TCP listener ownership using existing resource mechanisms	Open
8.5.6	Implement TCP stream ownership using existing resource mechanisms	Open
8.5.7	Extract asynchronous connect and accept	Open
8.5.8	Extract asynchronous read and write	Open
8.5.9	Preserve deadlines, cancellation and backpressure	Open
8.5.10	Preserve logical close and deferred physical release	Open
8.5.11	Extract child process and stream management	Open
8.5.12	Remove redundant TCP and process compiler special cases	Open
8.5.13	Stress concurrent shutdown, cancellation and resource accounting	Open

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
8.7.1	Audit List, Map, Set and fixed-array operations	Open
8.7.2	Classify ownership-sensitive and ordinary collection operations	Open
8.7.3	Define essential collection runtime primitives	Open
8.7.4	Evaluate List utility extraction	Open
8.7.5	Evaluate Map utility extraction	Open
8.7.6	Evaluate Set operations and algebra extraction	Open
8.7.7	Evaluate binary data and endian utility extraction	Open
8.7.8	Reuse user-defined iteration and indexing where appropriate	Open
8.7.9	Verify embedded identities, weak expiration and mutation safety	Open
8.7.10	Measure compiler complexity and runtime performance	Open
8.7.11	Finalize which collection operations remain intrinsic	Open

8.8 — Remove redundant compiler special cases
Step	Task	Status
8.8.1	Audit remaining compiler-specific library knowledge	Open
8.8.2	Remove obsolete built-in module declarations	Open
8.8.3	Remove obsolete parser type recognition	Open
8.8.4	Remove redundant semantic type checks	Open
8.8.5	Consolidate callable and method resolution	Open
8.8.6	Consolidate ownership and suspension checks	Open
8.8.7	Remove obsolete operation-specific C generation	Open
8.8.8	Consolidate runtime dependency selection	Open
8.8.9	Remove unused runtime fragments and internal helpers	Open
8.8.10	Audit compiler complexity, generated C size and build performance	Open
8.8.11	Verify behavior and compatibility after consolidation	Open

8.9 — V1 compatibility and verification baseline
Step	Task	Status
8.9.1	Establish the pre-extraction compatibility baseline	Open
8.9.2	Verify existing source programs and examples	Open
8.9.3	Verify built-in and standard library import compatibility	Open
8.9.4	Verify ownership, weak references and escape diagnostics	Open
8.9.5	Verify generic compatibility and specialization	Open
8.9.6	Verify exceptions, cancellation and fatal cleanup	Open
8.9.7	Run allocation-failure injection across extracted APIs	Open
8.9.8	Verify native handle and asynchronous resource accounting	Open
8.9.9	Verify C and C++ ABI compatibility	Open
8.9.10	Run sanitizer and leak detection suites	Open
8.9.11	Compare compiler performance, executable size and generated C size	Open
8.9.12	Finalize standard library specifications and migration documentation	Open
