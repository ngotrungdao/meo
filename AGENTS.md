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


3. Proposed Phase 7.5 breakdown
7.5.2 — Unified generic constraints (7.5.2.1–7.5.2.9 complete, verified on macOS and Linux WSL)
Step	Task
7.5.2.1	Centralize built-in constraint validation
7.5.2.2	Implement consistent constraint implication
7.5.2.3	Normalize redundant and combined constraints
7.5.2.4	Detect contradictory constraints
7.5.2.5	Unify named class and interface constraints
7.5.2.6	Complete dependent constraint resolution
7.5.2.7	Implement the message constraint
7.5.2.8	Unify nullable constraint handling
7.5.2.9	Verify constraint compatibility and diagnostics
7.5.3 — Generic class and struct consistency (7.5.3.1–7.5.3.9 complete, verified on macOS and Linux WSL)
Step	Task
7.5.3.1	Support value-constrained generic classes
7.5.3.2	Support mixed value and object type parameters
7.5.3.3	Support applicable numeric, integer and hashable constraints
7.5.3.4	Accept constraints that imply unmanaged storage
7.5.3.5	Support managed generic structs under ordinary struct rules
7.5.3.6	Support nested generic fields and nullable values
7.5.3.7	Validate generic constructors, methods and static members
7.5.3.8	Preserve embedded ownership and weak-reference semantics
7.5.3.9	Verify copying, replacement and destruction
7.5.4 — Unified generic type inference (7.5.4.1–7.5.4.11 complete, verified on macOS and Linux WSL)
Step	Task
7.5.4.1	Move generic inference into semantic analysis (implemented, tested without the C backend)
7.5.4.2	Implement recursive type-pattern matching
7.5.4.3	Unify positional and named argument inference
7.5.4.4	Complete generic struct and class argument inference
7.5.4.5	Complete nested generic inference
7.5.4.6	Complete nullable and null-literal inference
7.5.4.7	Standardize numeric literal inference
7.5.4.8	Implement recursive expected-result inference
7.5.4.9	Complete nested call and argument-context inference
7.5.4.10	Detect ambiguous and conflicting inference
7.5.4.11	Verify explicit and inferred specialization equivalence
7.5.5 — Generic callable and method consistency (7.5.5.1–7.5.5.8 complete, verified on macOS and Linux WSL)
Step	Task
7.5.5.1	Unify function and method specialization
7.5.5.2	Validate enclosing and method type parameters
7.5.5.3	Complete generic callable alias inference
7.5.5.4	Complete bound generic method inference
7.5.5.5	Improve expected-signature and lambda inference
7.5.5.6	Standardize overload selection and ambiguity diagnostics
7.5.5.7	Preserve closure ownership and weak receiver lifetime. Separate semantic capture checks from C closure generation.
7.5.5.8	Verify callable specialization and cleanup
7.5.6 — Generic interfaces and inheritance (7.5.6.1–7.5.6.9 complete, verified on macOS and Linux WSL)
Step	Task
7.5.6.1	Unify generic interface constraint support
7.5.6.2	Implement inference through specialized interfaces
7.5.6.3	Implement inference through generic base classes
7.5.6.4	Detect ambiguous inherited specializations
7.5.6.5	Complete generic interface signature compatibility
7.5.6.6	Complete inherited and dependent constraint validation
7.5.6.7	Evaluate interface-typed generic arguments
7.5.6.8	Evaluate generic virtual, abstract and override methods
7.5.6.9	Verify invariant dispatch, casts and runtime type identity
For every remaining 7.5 milestone, trace the existing type rules before adding a new path.
Reuse shared matching, substitution, inference and constraint checks. Remove superseded implementations.
Apply the same ownership rules to specialized and ordinary types. Preserve single ownership, scope cleanup and the C ABI.
Resolve language decisions in semantic analysis. C lowering emits resolved operations and cleanup.
Report compiler lines added and removed separately from tests and docs, and explain any remaining special cases.

7.5.7 — Generic collections and message compatibility (7.5.7.1–7.5.7.8 complete, verified on macOS and Linux WSL)
Step	Task
7.5.7.1	Unify generic List, Map and Set element validation
7.5.7.2	Complete nested collection type substitution
7.5.7.3	Complete generic collection argument inference
7.5.7.4	Enforce weak and embedded collection ownership
7.5.7.5	Unify hashable constraints with collection key eligibility
7.5.7.6	Integrate generic channel and endpoint message validation
7.5.7.7	Preserve cross-isolate ownership restrictions
7.5.7.8	Verify collection cleanup and message independence
Keep user-defined iteration and collection extensibility in 7.7.
7.5.8 — Generic ownership, resources and suspension safety (7.5.8.1–7.5.8.10 complete, verified on macOS and Linux WSL)
Step	Task
7.5.8.1	Audit all ownership categories after specialization. Identify ownership checks still performed during C lowering and move language rules into semantic analysis.
7.5.8.2	Prevent implicit strong ownership copying or escape
7.5.8.3	Validate generic weak parameters and returns
7.5.8.4	Validate generic embedded fields and destruction ordering
7.5.8.5	Support known resource contracts in eligible generic functions
7.5.8.6	Preserve resource transfer and release-contract restrictions
7.5.8.7	Integrate specialization with suspension analysis
7.5.8.8	Verify atomic blocks, cleanup and cancellation restrictions
7.5.8.9	Verify exception and allocation-failure cleanup
7.5.8.10	Verify C interop compatibility
7.5.9 — Specialization lifecycle and compiler robustness (7.5.9.1–7.5.9.8 complete, verified on macOS and Linux WSL)
Step	Task
7.5.9.1	Unify specialization registration and lookup
7.5.9.2	Prevent duplicate equivalent specializations
7.5.9.3	Support valid recursive specialization consistently
7.5.9.4	Detect unbounded specialization growth
7.5.9.5	Standardize compiler specialization limits
7.5.9.6	Discover and validate generic specializations and interface implementations before C lowering (implemented, verified on macOS and Linux WSL)
7.5.9.7	Improve specialization-chain diagnostics
7.5.9.8	Verify compiler allocation cleanup and failure recovery
7.5.10 — Final generic type-system consolidation and verification (complete on macOS and Linux WSL, 7.6 next)
Step	Task
7.5.10.0	Final consolidation audit complete. See docs/design/type-capabilities.md for shared rules, retained differences and regression tests.
7.5.10.1	Generic compatibility matrix complete. Run tests/harness/generic_matrix.py --compiler <vo4c> on macOS and Linux WSL.
7.5.10.2	Positive and negative inference complete. Check specialization identity, runtime pairs and rejection recovery on macOS and Linux WSL.
7.5.10.3	Verify constraint and ownership rejection diagnostics (complete)
7.5.10.4	Verify cross-module and package specialization (complete)
7.5.10.5	Stress nested and recursive generic types (complete)
7.5.10.6	Run allocation-failure injection (complete)
7.5.10.7	Verify exceptions, cancellation and fatal unwinding (complete)
7.5.10.8	Build a representative generic library example (complete)
7.5.10.9	Run sanitizer and leak verification on Linux WSL and macOS (complete)
7.5.10.10	Complete specification and backward-compatibility review (complete)

Phase 7.6 — Smart casts and control-flow analysis
Follow docs/design/control-flow.md and the checklist in docs/roadmap.md.
Preserve single ownership, weak expiration checks, scope cleanup and C interoperability.
Next implementation step is 7.6.2.1. Open items include partial features requiring integration.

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
7.6.2.1	Replace single-pointer smart-cast tracking with flow facts	Open
7.6.2.2	Distinguish declared type from effective type	Open
7.6.2.3	Support class and interface narrowing	Open
7.6.2.4	Preserve compatible simultaneous type facts	Open
7.6.2.5	Support generic specialization narrowing	Open
7.6.2.6	Invalidate facts on reassignment	Open
7.6.2.7	Enforce scope boundaries and binding identity	Open
7.6.2.8	Preserve weak-reference lifetime semantics	Open

7.6.3 — Boolean conditions and short-circuit analysis
Step	Task	Status
7.6.3.1	Track true and false condition outcomes	Open
7.6.3.2	Implement prefix Boolean `!` in the lexer, parser, type checker and C lowering, swap true and false flow facts, and test compatibility with `!=`	Open
7.6.3.3	Support short-circuit && narrowing	Open
7.6.3.4	Support short-circuit || narrowing	Open
7.6.3.5	Support nested and grouped Boolean conditions	Open
7.6.3.6	Handle conflicting and redundant type tests	Open
7.6.3.7	Preserve evaluation order and side effects	Open

7.6.4 — Nullable value promotion
Step	Task	Status
7.6.4.1	Define stable nullable local and parameter rules	Open
7.6.4.2	Support == null and != null refinement	Open
7.6.4.3	Promote nullable primitive values	Open
7.6.4.4	Promote nullable strings	Open
7.6.4.5	Promote nullable structs, enums and flags	Open
7.6.4.6	Promote specialized generic nullable values	Open
7.6.4.7	Integrate null-coalescing and conditional assignment	Open
7.6.4.8	Invalidate presence facts after mutation	Open
7.6.4.9	Verify managed-value cleanup and partial copies	Open

7.6.5 — Branch merging and guard clauses
Step	Task	Status
7.6.5.1	Merge facts across if and else	Open
7.6.5.2	Support early-return guard clauses	Open
7.6.5.3	Support terminating throw and rethrow paths	Open
7.6.5.4	Exclude non-continuing paths from merges	Open
7.6.5.5	Preserve compatible facts established independently	Open
7.6.5.6	Handle nested conditional reassignment	Open
7.6.5.7	Unify return-path and reachability decisions	Open

7.6.6 — Loop control-flow analysis
Step	Task	Status
7.6.6.1	Implement loop entry and exit states	Open
7.6.6.2	Implement loop-state convergence	Open
7.6.6.3	Support while condition narrowing	Open
7.6.6.4	Handle for-in binding lifetimes	Open
7.6.6.5	Track break paths independently	Open
7.6.6.6	Track continue paths independently	Open
7.6.6.7	Handle nested loops and switches	Open
7.6.6.8	Verify zero-iteration and repeated-iteration behavior	Open

7.6.7 — Switch and pattern flow analysis
Step	Task	Status
7.6.7.1	Integrate existing switch type patterns	Open
7.6.7.2	Track independent facts for each arm	Open
7.6.7.3	Narrow stable switch subjects where proven	Open
7.6.7.4	Integrate nullable and Boolean patterns	Open
7.6.7.5	Handle exhaustive and non-exhaustive switches	Open
7.6.7.6	Merge switch expression and statement paths	Open
7.6.7.7	Verify pattern-binding cleanup and expiry	Open

7.6.8 — Exception and cleanup control flow
Step	Task	Status
7.6.8.1	Track normal and exceptional paths separately	Open
7.6.8.2	Propagate valid facts into catch blocks	Open
7.6.8.3	Apply finally effects to every exit	Open
7.6.8.4	Handle nested try/catch/finally	Open
7.6.8.5	Preserve return, break and continue through cleanup	Open
7.6.8.6	Account for failed assignments and partial evaluation	Open
7.6.8.7	Verify cancellation and fatal unwinding compatibility	Open

7.6.9 — Suspension, closures and mutation safety
Step	Task	Status
7.6.9.1	Define which facts survive suspension	Open
7.6.9.2	Preserve unchanged local type facts across yield and await	Open
7.6.9.3	Preserve weak-reference expiration checks	Open
7.6.9.4	Enforce closure capture boundaries	Open
7.6.9.5	Invalidate facts affected by unknown mutations	Open
7.6.9.6	Preserve resource ownership and release contracts	Open
7.6.9.7	Verify atomic blocks and native-call boundaries	Open

7.6.10 — Compiler consolidation and final verification
Step	Task	Status
7.6.10.0	Final consolidation audit	Open
7.6.10.1	Remove duplicated smart-cast decisions from C generation	Open
7.6.10.2	Verify semantic analysis and generic inference consistency	Open
7.6.10.3	Verify positive and negative smart-cast cases	Open
7.6.10.4	Verify ownership and lifetime rejection diagnostics	Open
7.6.10.5	Stress deeply nested control flow and convergence	Open
7.6.10.6	Run allocation-failure injection	Open
7.6.10.7	Verify cleanup, exceptions, cancellation and fatal unwinding	Open
7.6.10.8	Verify C interoperability and backward compatibility	Open
7.6.10.9	Run sanitizer and leak verification on macOS and Linux WSL	Open
7.6.10.10	Complete specification and documentation review	Open
