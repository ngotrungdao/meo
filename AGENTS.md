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

Phase 7.5 — Generic type-system consistency
Use docs/roadmap.md for milestone status and docs/design/type-capabilities.md
for permitted operations and known gaps. Apply the concrete type's ownership,
cleanup, suspension and C boundary rules after substitution. Treat planned
and open capabilities as design work. A compiler acceptance alone is not
evidence of permission.

7.5.1 — Language type capability matrix and audit
Step	Task
7.5.1.1	Define type categories and distinguish types from ownership modes
7.5.1.2	Define storage and ownership eligibility
7.5.1.3	Define copy, assignment, transfer and cleanup rules
7.5.1.4	Define parameter and result rules
7.5.1.5	Define generic argument eligibility
7.5.1.6	Define constraint implications and declaration requirements
7.5.1.7	Define collection membership and identity rules
7.5.1.8	Define capture, suspension, channel and isolate eligibility
7.5.1.9	Audit compiler behavior against each table on WSL and macOS
7.5.1.10	Resolve discrepancies and add permanent regression cases. A1 through A8 implemented.

Keep Channel<T> owners local. Sender<T> and Receiver<T> copy and hash by
token identity without retaining the channel. Reject native pointer storage
in generic value arguments and C records in isolate captures and results.
Retain the native ABI. Resolve named weak parameters after substitution
for functions and methods alike. Infer nested arguments by declaration and module identity. Reject
ambiguous interface specializations. Generic weak resource parameters
require a fixed typed release contract. Check each specialization for
aliasing, escape, suspension and release compatibility. Use constraint implications for
declaration checks and channel snapshot rules for message arguments.
Keep isolate result eligibility separate.

When changing eligibility, compare explicit and inferred calls, ordinary
and generic declarations, and direct and nested use. Keep positive and
rejection cases together. Check emitted C and test lifetime-sensitive
changes with allocation failures and sanitizers on both hosts.

Phase 7.6 — Smart casts and control-flow analysis
Follow docs/design/control-flow.md and the checklist in docs/roadmap.md.
Preserve single ownership, weak expiration checks, scope cleanup and C interoperability.
7.6 is complete. Next is 7.7, user-defined iteration and collection extensibility.

7.6.1 — Unified control-flow analysis foundation
Step	Task	Status
7.6.1.1	Audit smart casts, resource flow, suspension and return analysis	Complete
7.6.1.2	Define control-flow and ownership invariants	Complete
7.6.1.3	Establish stable binding identities	Complete
7.6.1.4	Introduce shared flow-state infrastructure	Complete
7.6.1.5	Represent reachable and unreachable paths	Complete
7.6.1.6	Represent normal, return, throw, break and continue exits	Complete
7.6.1.7	Implement shared state merging and convergence	Complete
7.6.1.8	Separate reusable flow mechanics from resource-specific rules	Complete
7.6.1.9	Establish regression and memory-allocation baselines	Complete

7.6.2 — Unified smart-cast semantics
Step	Task	Status
7.6.2.1	Replace single-pointer smart-cast tracking with flow facts	Complete
7.6.2.2	Distinguish declared type from effective type	Complete
7.6.2.3	Support class and interface narrowing	Complete
7.6.2.4	Preserve compatible simultaneous type facts	Complete
7.6.2.5	Support generic specialization narrowing	Complete
7.6.2.6	Invalidate facts on reassignment	Complete
7.6.2.7	Enforce scope boundaries and binding identity	Complete
7.6.2.8	Preserve weak-reference lifetime semantics	Complete

7.6.3 — Boolean conditions and short-circuit analysis
Step	Task	Status
7.6.3.1	Track true and false condition outcomes	Complete
7.6.3.2	Implement prefix Boolean `!` in the lexer, parser, type checker and C lowering, swap true and false flow facts, and test compatibility with `!=`	Complete
7.6.3.3	Support short-circuit && narrowing	Complete
7.6.3.4	Support short-circuit || narrowing	Complete
7.6.3.5	Support nested and grouped Boolean conditions	Complete
7.6.3.6	Handle conflicting and redundant type tests	Complete
7.6.3.7	Preserve evaluation order and side effects	Complete

7.6.4 — Nullable value promotion
Step	Task	Status
7.6.4.1	Define stable nullable local and parameter rules	Complete
7.6.4.2	Support == null and != null refinement	Complete
7.6.4.3	Promote nullable primitive values	Complete
7.6.4.4	Promote nullable strings	Complete
7.6.4.5	Promote nullable structs, enums and flags	Complete
7.6.4.6	Promote specialized generic nullable values	Complete
7.6.4.7	Integrate null-coalescing and conditional assignment	Complete
7.6.4.8	Invalidate presence facts after mutation	Complete
7.6.4.9	Verify managed-value cleanup and partial copies	Complete

7.6.5 — Branch merging and guard clauses
Step	Task	Status
7.6.5.1	Merge facts across if and else	Complete
7.6.5.2	Support early-return guard clauses	Complete
7.6.5.3	Support terminating throw and rethrow paths	Complete
7.6.5.4	Exclude non-continuing paths from merges	Complete
7.6.5.5	Preserve compatible facts established independently	Complete
7.6.5.6	Handle nested conditional reassignment	Complete
7.6.5.7	Unify return-path and reachability decisions	Complete

7.6.6 — Loop control-flow analysis
Step	Task	Status
7.6.6.1	Implement loop entry and exit states	Complete
7.6.6.2	Implement loop-state convergence	Complete
7.6.6.3	Support while condition narrowing	Complete
7.6.6.4	Handle for-in binding lifetimes	Complete
7.6.6.5	Track break paths independently	Complete
7.6.6.6	Track continue paths independently	Complete
7.6.6.7	Handle nested loops and switches	Complete
7.6.6.8	Verify zero-iteration and repeated-iteration behavior	Complete

7.6.7 — Switch and pattern flow analysis
Step	Task	Status
7.6.7.1	Integrate existing switch type patterns	Complete
7.6.7.2	Track independent facts for each arm	Complete
7.6.7.3	Narrow stable switch subjects where proven	Complete
7.6.7.4	Integrate nullable and Boolean patterns	Complete
7.6.7.5	Handle exhaustive and non-exhaustive switches	Complete
7.6.7.6	Merge switch expression and statement paths	Complete
7.6.7.7	Verify pattern-binding cleanup and expiry	Complete
7.6.7.8	Resolve nested switch coverage in lexical scope	Complete

7.6.8 — Exception and cleanup control flow
Step	Task	Status
7.6.8.1	Track normal and exceptional paths separately	Complete
7.6.8.2	Propagate valid facts into catch blocks	Complete
7.6.8.3	Apply finally effects to every exit	Complete
7.6.8.4	Handle nested try/catch/finally	Complete
7.6.8.5	Preserve return, break and continue through cleanup	Complete
7.6.8.6	Account for failed assignments and partial evaluation	Complete
7.6.8.7	Verify cancellation and fatal unwinding compatibility	Complete
7.6.8.8	Exception-type-sensitive catch analysis	Complete
7.6.8.9	Track implicit failures and failed stores	Complete
7.6.8.10	Compute cancellation-aware finalizer entry facts	Complete
7.6.8.11	Verify ownership, cleanup and failure priority	Complete

7.6.9 — Suspension, closures and mutation safety
Step	Task	Status
7.6.9.1	Define which facts survive suspension	Complete
7.6.9.2	Preserve unchanged local type facts across yield and await	Complete
7.6.9.3	Preserve weak-reference expiration checks	Complete
7.6.9.4	Enforce closure capture boundaries	Complete
7.6.9.5	Invalidate facts affected by unknown mutations	Complete
7.6.9.6	Preserve resource ownership and release contracts	Complete
7.6.9.7	Verify atomic blocks and native-call boundaries	Complete

7.6.10 — Compiler consolidation and final verification
Step	Task	Status
7.6.10.0	Final consolidation audit	Complete
7.6.10.1	Remove duplicated smart-cast decisions from C generation	Complete
7.6.10.2	Verify semantic analysis and generic inference consistency	Complete
7.6.10.3	Verify positive and negative smart-cast cases	Complete
7.6.10.4	Verify ownership and lifetime rejection diagnostics	Complete
7.6.10.5	Stress deeply nested control flow and convergence	Complete
7.6.10.6	Run allocation-failure injection	Complete
7.6.10.7	Verify cleanup, exceptions, cancellation and fatal unwinding	Complete
7.6.10.8	Verify C interoperability and backward compatibility	Complete
7.6.10.9	Run sanitizer and leak verification on macOS and Linux WSL	Complete
7.6.10.10	Complete specification and documentation review	Complete
