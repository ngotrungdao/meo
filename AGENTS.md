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
These are proposals. I haven't added them to the roadmap.

Phase 7.4 — Resource ownership and composition
7.4.1 — Unified resource ownership semantics
Step	Task
7.4.1.1	Audit existing acquisition, borrowing, transfer, replacement and destruction paths
7.4.1.2	Define ownership invariants and resource lifecycle states
7.4.1.3	Centralize resource type and release-contract validation
7.4.1.4	Centralize runtime ownership transitions
7.4.1.5	Standardize acquisition and replacement failure guarantees
7.4.1.6	Verify existing behavior and backward compatibility
7.4.2 — Compile-time ownership flow analysis
Step	Task
7.4.2.1	Introduce ownership state tracking for local resources
7.4.2.2	Detect definite use after close and transfer
7.4.2.3	Support explicit local-to-existing-local resource transfers and track reassignment, reopening and repeated close
7.4.2.4	Implement conditional branch merging
7.4.2.5	Implement loop and control-flow analysis
7.4.2.6	Track ownership through try, catch and finally
7.4.2.7	Recognize isOpen() state refinement
7.4.2.8	Track conditional native ownership transfers and owned outputs
7.4.2.9	Implement field-sensitive ownership analysis
7.4.2.10	Handle aliases and unknown mutations conservatively
7.4.2.11	Verify diagnostics and runtime fallback checks
7.4.3 — Weak resource parameters
Step	Task
7.4.3.1	Use w_ names and ?. access for resource parameters
7.4.3.2	Track weak liveness and native handle generations
7.4.3.3	Support read-only const NativeResource<release> parameters
7.4.3.4	Support mutable NativeResource<release> parameters
7.4.3.5	Enforce exact release-contract compatibility
7.4.3.6	Prevent parameter escape and unauthorized lifetime changes
7.4.3.7	Reject overlapping access unless all references are read-only
7.4.3.8	Reject direct and indirect suspension with weak resource parameters
7.4.3.9	Verify identity and invalidation on move, close, replacement, reopening and destruction
7.4.3.10	Verify cleanup on success, argument failure, allocation failure, exceptions and fatal exits
Ordinary Vo4 calls never consume resource arguments. Keep explicit native ownership transfers separate.
7.4.3.11 — Ownership design compliance audit before 7.4.4
Keep one destruction responsibility per managed object. Strong roots belong to a function scope or an approved class static. Embedded children belong to their parent.
Reject reassignment of strong roots, including generic and non-generic s_ closures. Callable copies do not own the captured environment.
Review the narrow NativeResource transfer and exported NativeBuffer adapter exceptions separately. Neither authorizes managed-object transfers.
Verify scope exit, weak expiry, generic ownership, exceptions, cancellation and deferred reclamation with allocation accounting and sanitizers on WSL and macOS.
See docs/design/ownership.md and the 7.4.3.11 audit in docs/roadmap.md.
7.4.4 — Resource-owning classes and methods
Step	Task
7.4.4.1	Validate resource-field access through this
7.4.4.2	Support resource acquisition in constructors
7.4.4.3	Support resource borrowing through instance methods
7.4.4.4	Support explicit close and replacement through methods
7.4.4.5	Support resource-returning methods
7.4.4.6	Apply weak resource parameter rules to methods
7.4.4.7	Support nested owning-field access
7.4.4.8	Implement safe weak-receiver validation
7.4.4.9	Verify partial construction and inheritance cleanup
7.4.4.10	Verify complete resource-wrapper implementation
7.4.5 — Complete explicit ownership transfers
Step	Task
7.4.5.1	Define a consistent transfer compatibility matrix
7.4.5.2	Moved to 7.4.2.3 (local-to-existing-local transfers)
7.4.5.3	Support field-to-existing-local transfers
7.4.5.4	Support function and method results as transfer sources
7.4.5.5	Support transfers between nested resource fields
7.4.5.6	Detect self-transfer and overlapping ownership
7.4.5.7	Preserve resource identity and existing views
7.4.5.8	Eliminate unnecessary transfer allocations where safe
7.4.5.9	Guarantee cleanup on interrupted transfers
7.4.5.10	Verify the complete transfer matrix
7.4.6 — Resource composition and destruction ordering
Step	Task
7.4.6.1	Define deterministic composite destruction ordering
7.4.6.2	Verify ownership-tree destruction against the specification
7.4.6.3	Define resource dependency lifetime rules
7.4.6.4	Support dependent resource composition
7.4.6.5	Prevent invalidation of live dependencies
7.4.6.6	Handle replacement of dependent resources
7.4.6.7	Handle partially constructed resource trees
7.4.6.8	Verify nested destruction and failure recovery
7.4.7 — Consistent release and failure semantics
Step	Task
7.4.7.1	Audit existing resource release implementations
7.4.7.2	Standardize logical closure and idempotency
7.4.7.3	Standardize explicit release failure reporting
7.4.7.4	Standardize automatic release failure reporting
7.4.7.5	Preserve exception, cancellation and fatal failure priority
7.4.7.6	Ensure mandatory cleanup remains allocation-free
7.4.7.7	Verify exactly-once release under all supported exits
7.4.8 — Asynchronous resource lifetime management
Step	Task
7.4.8.1	Define logical closure versus physical release
7.4.8.2	Introduce outstanding-operation tracking
7.4.8.3	Prevent new operations after logical closure
7.4.8.4	Implement deferred physical release
7.4.8.5	Handle cancellation during outstanding operations
7.4.8.6	Handle owner destruction during outstanding operations
7.4.8.7	Handle isolate termination and runtime shutdown
7.4.8.8	Enforce cross-isolate resource restrictions
7.4.8.9	Verify concurrent completion and release ordering
The general asynchronous operation interface remains part of 7.8.
7.4.9 — Final ownership verification
Step	Task
7.4.9.1	Establish native handle accounting and leak detection
7.4.9.2	Run exhaustive allocation-failure injection
7.4.9.3	Verify double-release and use-after-release protection
7.4.9.4	Verify ownership and borrowing rejection diagnostics
7.4.9.5	Verify exceptions, cancellation and fatal unwinding
7.4.9.6	Stress repeated acquisition, transfer and destruction
7.4.9.7	Stress asynchronous closure and deferred release
7.4.9.8	Build a complete resource-owning library example in Vo4
7.4.9.9	Run sanitizer and leak verification on Linux WSL and macOS
7.4.9.10	Final specification, documentation and compatibility review
