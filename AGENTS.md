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

Phase 7.7 — User-defined iteration and collection extensibility
Follow docs/design/iteration.md and the checklist in docs/roadmap.md.
7.7 is complete. See Phase 7.8 below.
Preserve single ownership, weak expiration, independent loop state, scope cleanup and the public C ABI.

7.7.1 — Iteration design and ownership specification
Step	Task	Status
7.7.1.1	Audit existing iteration implementations	Complete
7.7.1.2	Define iterable and iterator contracts	Complete
7.7.1.3	Define iterator construction and ownership	Complete
7.7.1.4	Define element type and binding compatibility	Complete
7.7.1.5	Define single-element and key/value iteration	Complete
7.7.1.6	Define exhaustion and nullable element semantics	Complete
7.7.1.7	Define mutation and expiration behavior	Complete
7.7.1.8	Define suspension, exception and cancellation behavior	Complete
7.7.1.9	Define core and standard library boundaries	Complete
7.7.1.10	Create docs/design/iteration.md and compatibility tables	Complete

7.7.2 — Unified semantic iteration resolution
Step	Task	Status
7.7.2.1	Introduce a shared iteration descriptor	Complete
7.7.2.2	Reuse existing collection type information	Complete
7.7.2.3	Centralize iterable source validation	Complete
7.7.2.4	Centralize element type compatibility	Complete
7.7.2.5	Centralize iteration binding validation	Complete
7.7.2.6	Resolve single and paired iteration consistently	Complete
7.7.2.7	Integrate generic specialization and inference	Complete
7.7.2.8	Remove duplicated semantic decisions from C generation	Complete
7.7.2.9	Verify existing iteration compatibility	Complete

7.7.3 — Built-in iteration consolidation
Step	Task	Status
7.7.3.1	Consolidate value-list iteration	Complete
7.7.3.2	Consolidate weak and embedded-list iteration	Complete
7.7.3.3	Consolidate nested collection iteration	Complete
7.7.3.4	Consolidate map key and key/value iteration	Complete
7.7.3.5	Consolidate set iteration	Complete
7.7.3.6	Integrate enum iteration	Complete
7.7.3.7	Centralize element copying and cleanup	Complete
7.7.3.8	Preserve optimized built-in execution	Complete
7.7.3.9	Verify allocation and behavioral compatibility	Complete

7.7.4 — User-defined iterator protocol
Step	Task	Status
7.7.4.1	Implement iterable contract recognition	Complete
7.7.4.2	Implement iterator state construction	Complete
7.7.4.3	Implement advancement and exhaustion	Complete
7.7.4.4	Support value elements	Complete
7.7.4.5	Support nullable and managed elements	Complete
7.7.4.6	Support weak object elements	Complete
7.7.4.7	Support nested independent iterators	Complete
7.7.4.8	Support iterator implementations through methods and interfaces	Complete
7.7.4.9	Validate malformed iterator implementations	Complete
7.7.4.10	Build a complete user-defined range example	Complete

7.7.5 — Generic iteration and collection compatibility
Step	Task	Status
7.7.5.1	Support generic iterable contracts	Complete
7.7.5.2	Infer element types from iterable sources	Complete
7.7.5.3	Support generic functions accepting iterable arguments	Complete
7.7.5.4	Support generic user-defined collection classes	Complete
7.7.5.5	Support inherited iterable implementations	Complete
7.7.5.6	Resolve interface dispatch and ambiguous implementations	Complete
7.7.5.7	Integrate built-in collections with iterable constraints	Complete
7.7.5.8	Verify generic compatibility and ownership restrictions	Complete

7.7.6 — Iterator lifetime and mutation safety
Step	Task	Status
7.7.6.1	Establish loop-local iterator ownership	Complete
7.7.6.2	Prevent iterator state and borrowed resource escape	Complete
7.7.6.3	Handle collection destruction and replacement	Complete
7.7.6.4	Preserve weak element expiration	Complete
7.7.6.5	Enforce structural mutation rules	Complete
7.7.6.6	Support user-defined mutation detection	Complete
7.7.6.7	Verify nested and simultaneous iteration	Complete
7.7.6.8	Guarantee cleanup after partial iterator construction	Complete
7.7.6.9	Verify allocation failure and exactly-once destruction	Complete

7.7.7 — Control flow, suspension and exception integration
Step	Task	Status
7.7.7.1	Model iterator initialization in shared control flow	Complete
7.7.7.2	Model advancement and exhaustion	Complete
7.7.7.3	Integrate element smart casts	Complete
7.7.7.4	Handle break, continue and return cleanup	Complete
7.7.7.5	Handle exceptions during iterator operations	Complete
7.7.7.6	Integrate try, catch and finally	Complete
7.7.7.7	Analyze implicit iterator calls for suspension	Complete
7.7.7.8	Preserve atomic block restrictions	Complete
7.7.7.9	Verify cancellation and fatal unwinding	Complete

7.7.8 — User-defined collection access
Step	Task	Status
7.7.8.1	Define indexed read and write contracts	Complete
7.7.8.2	Support user-defined indexed reads	Complete
7.7.8.3	Support user-defined indexed assignments	Complete
7.7.8.4	Validate index and element types	Complete
7.7.8.5	Preserve weak receiver checks	Complete
7.7.8.6	Guarantee single evaluation of receivers and indices	Complete
7.7.8.7	Preserve ownership and replacement guarantees	Complete
7.7.8.8	Integrate generic indexed access	Complete
7.7.8.9	Verify built-in collection compatibility	Complete

7.7.9 — User-defined collection examples
Step	Task	Status
7.7.9.1	Implement a numeric range	Complete
7.7.9.2	Implement a generic stack	Complete
7.7.9.3	Implement a generic queue	Complete
7.7.9.4	Implement a collection of weak objects	Complete
7.7.9.5	Implement a collection wrapping embedded storage	Complete
7.7.9.6	Implement a generic collection algorithm	Complete
7.7.9.7	Verify all examples use ordinary Vo4 language features	Complete

7.7.10 — Compiler consolidation and final verification
Step	Task	Status
7.7.10.0	Final consolidation audit	Complete
7.7.10.1	Remove duplicated iteration and collection resolution logic	Complete
7.7.10.2	Verify the complete iteration compatibility matrix	Complete
7.7.10.3	Verify positive and negative generic inference cases	Complete
7.7.10.4	Verify ownership and lifetime rejection diagnostics	Complete
7.7.10.5	Stress nested iteration, mutation and expiration	Complete
7.7.10.6	Run allocation-failure injection	Complete
7.7.10.7	Verify exceptions, cancellation and fatal unwinding	Complete
7.7.10.8	Verify C interoperability and backward compatibility	Complete
7.7.10.9	Run sanitizer and leak verification on macOS and Linux WSL	Complete
7.7.10.10	Complete specification and documentation review	Complete

Phase 7.8 — General asynchronous runtime interface
Follow docs/design/async-runtime.md and docs/roadmap.md.
7.8 is complete. Next is 7.9, core language specification review.
Preserve single ownership, scope cleanup, isolate affinity and the existing C ABI.
Cancellation revokes delivery. Require proof of final native access before freeing storage.
Reuse existing scheduling and cleanup paths. Verify on Linux WSL and macOS.

7.8.1 — Design and implementation audit
Step	Task	Status
7.8.1.0	Audit existing asynchronous runtime implementations	Complete
7.8.1.1	Define core and standard library responsibilities	Complete
7.8.1.2	Define asynchronous operation ownership	Complete
7.8.1.3	Define operation states and allowed transitions	Complete
7.8.1.4	Define backend capabilities and completion guarantees	Complete
7.8.1.5	Define cancellation and termination semantics	Complete
7.8.1.6	Define buffer and resource lifetime rules	Complete
7.8.1.7	Define error handling and failure priority	Complete
7.8.1.8	Establish compatibility and verification matrices	Complete
7.8.1.9	Publish the design and synchronize the roadmap and AGENTS.md	Complete

7.8.2 — Unified asynchronous operation lifecycle
Step	Task	Status
7.8.2.0	Audit duplicated operation lifecycle logic	Complete
7.8.2.1	Separate backend-specific storage from common operation state	Complete
7.8.2.2	Centralize operation creation and registration	Complete
7.8.2.3	Centralize submission and submission failure	Complete
7.8.2.4	Centralize completion publication	Complete
7.8.2.5	Centralize result collection and commit	Complete
7.8.2.6	Centralize operation destruction	Complete
7.8.2.7	Preserve stale and duplicate notification protection	Complete
7.8.2.8	Guarantee exactly-once cleanup	Complete
7.8.2.9	Verify lifecycle transitions and allocation failures	Complete

7.8.3 — General backend interface
Step	Task	Status
7.8.3.1	Define the backend registration contract	Complete
7.8.3.2	Define submission and rejection behavior	Complete
7.8.3.3	Support immediate and deferred completion	Complete
7.8.3.4	Support readiness-based operations	Complete
7.8.3.5	Support completion-based operations	Complete
7.8.3.6	Support bounded blocking workers	Complete
7.8.3.7	Define backend cancellation requests	Complete
7.8.3.8	Define final access acknowledgement	Complete
7.8.3.9	Define backend shutdown and draining	Complete
7.8.3.10	Verify independent mock backends	Complete

7.8.4 — Scheduler, suspension and deadlines
Step	Task	Status
7.8.4.1	Consolidate asynchronous wait registration	Complete
7.8.4.2	Centralize parking and resumption	Complete
7.8.4.3	Prevent lost wakeups	Complete
7.8.4.4	Standardize monotonic deadlines	Complete
7.8.4.5	Define timeout versus completion priority	Complete
7.8.4.6	Handle simultaneous cancellation and completion	Complete
7.8.4.7	Preserve isolate and worker affinity	Complete
7.8.4.8	Integrate suspension analysis and atomic restrictions	Complete
7.8.4.9	Verify scheduler fairness and nested waits	Complete

7.8.5 — Cancellation, acknowledgement and shutdown
Step	Task	Status
7.8.5.1	Separate cancellation requests from terminal completion	Complete
7.8.5.2	Revoke result delivery immediately	Complete
7.8.5.3	Support cancellation before backend execution	Complete
7.8.5.4	Support cancellation during backend execution	Complete
7.8.5.5	Handle late completion safely	Complete
7.8.5.6	Integrate logical closure and physical release	Complete
7.8.5.7	Handle task and isolate termination	Complete
7.8.5.8	Implement coordinated backend shutdown	Complete
7.8.5.9	Report outstanding and unresponsive operations	Complete
7.8.5.10	Verify exactly-once release across all supported exits	Complete

7.8.6 — Buffer and resource lifetime safety
Step	Task	Status
7.8.6.1	Centralize outgoing data snapshots	Complete
7.8.6.2	Centralize incoming native storage	Complete
7.8.6.3	Validate buffer bounds and capacity	Complete
7.8.6.4	Revalidate destination identity after suspension	Complete
7.8.6.5	Handle resized, replaced and expired destinations	Complete
7.8.6.6	Prevent asynchronous managed pointer retention	Complete
7.8.6.7	Prevent resource transfer during outstanding operations	Complete
7.8.6.8	Guarantee safe partial-result handling	Complete
7.8.6.9	Verify interrupted copies and cleanup	Complete

7.8.7 — Operation limits and failure semantics
Step	Task	Status
7.8.7.1	Define configurable pending-operation limits	Complete
7.8.7.2	Define configurable native buffer limits	Complete
7.8.7.3	Define backend concurrency limits	Complete
7.8.7.4	Centralize allocation accounting	Complete
7.8.7.5	Implement overload and backpressure behavior	Complete
7.8.7.6	Standardize asynchronous error categories	Complete
7.8.7.7	Preserve native error information	Complete
7.8.7.8	Preserve exception and cleanup failure priority	Complete
7.8.7.9	Guarantee allocation-free mandatory cleanup	Complete
7.8.7.10	Verify exhaustion, recovery and persistent allocation failure	Complete

7.8.8 — Existing backend consolidation
Step	Task	Status
7.8.8.1	Migrate simulated asynchronous operations	Complete
7.8.8.2	Migrate asynchronous filesystem operations	Complete
7.8.8.3	Migrate TCP readiness operations	Complete
7.8.8.4	Migrate retained callback waits	Complete
7.8.8.5	Consolidate native resource operation tracking	Complete
7.8.8.6	Remove duplicated cancellation and cleanup paths	Complete
7.8.8.7	Remove remaining backend-specific fields from common operation state	Complete
7.8.8.8	Verify existing public API compatibility	Complete
7.8.8.9	Verify existing C interoperability	Complete

7.8.9 — General Vo4 library interface
Step	Task	Status
7.8.9.1	Define the minimal library-facing asynchronous interface	Complete
7.8.9.2	Support typed operation inputs and results	Complete
7.8.9.3	Support resource-bound operations	Complete
7.8.9.4	Support deadlines and cancellation	Complete
7.8.9.5	Enforce ownership and non-escape restrictions	Complete
7.8.9.6	Integrate compiler suspension analysis	Complete
7.8.9.7	Enforce atomic and cleanup restrictions	Complete
7.8.9.8	Support ordinary Vo4 package wrappers	Complete
7.8.9.9	Implement an independent example asynchronous library	Complete
7.8.9.10	Verify that a new backend requires no compiler changes	Complete

7.8.10 — Final consolidation and verification
Step	Task	Status
7.8.10.0	Final consolidation audit	Complete
7.8.10.1	Remove duplicated asynchronous runtime logic	Complete
7.8.10.2	Verify the complete operation compatibility matrix	Complete
7.8.10.3	Verify ownership and escape rejection diagnostics	Complete
7.8.10.4	Stress concurrent operations and completion races	Complete
7.8.10.5	Stress cancellation, timeout and shutdown races	Complete
7.8.10.6	Run exhaustive allocation-failure injection	Complete
7.8.10.7	Verify native handle and operation accounting	Complete
7.8.10.8	Verify C interoperability and backward compatibility	Complete
7.8.10.9	Run sanitizers and leak detection on macOS and Linux WSL	Complete
7.8.10.10	Complete specification and documentation review	Complete

Phase 7.9 — Core language specification review
Follow docs/design/v1-specification.md and docs/roadmap.md.
The V1 core review and Windows verification are complete. Step 7.9.10.9
still requires Linux WSL and macOS sanitizer and leak checks.
See docs/design/v1-specification.md for coverage and limitations.
Preserve permanent managed ownership, scope cleanup and the C ABI.
Keep extraction in Phase 8. Verify implementation changes on Linux WSL and macOS.

7.9.1 — Specification consolidation
Step	Task	Status
7.9.1.1	Inventory specification documents	Complete
7.9.1.2	Establish authority and precedence	Complete
7.9.1.3	Identify conflicting and superseded rules	Complete
7.9.1.4	Separate implemented, proposed and deferred behavior	Complete
7.9.1.5	Reconcile historical syntax with implemented syntax	Complete
7.9.1.6	Establish the V1 feature compliance matrix	Complete
7.9.1.7	Map rules to compiler, runtime and test evidence	Complete

7.9.2 — Ownership and memory-safety compliance
Step	Task	Status
7.9.2.1	Verify single-owner invariants	Complete
7.9.2.2	Verify strong local and static root restrictions	Complete
7.9.2.3	Verify embedded ownership trees	Complete
7.9.2.4	Verify weak expiration and revalidation	Complete
7.9.2.5	Verify closure and callable ownership	Complete
7.9.2.6	Verify collection and generic ownership	Complete
7.9.2.7	Verify native resource ownership exceptions	Complete
7.9.2.8	Verify asynchronous lifetime and non-escape	Complete
7.9.2.9	Verify destruction across all supported exits	Complete
7.9.2.10	Correct confirmed ownership violations and add regressions	Complete

7.9.3 — Type-system consistency
Step	Task	Status
7.9.3.1	Reconcile types with the capability tables	Complete
7.9.3.2	Verify assignment, conversion and equality	Complete
7.9.3.3	Verify nullable and weak reference semantics	Complete
7.9.3.4	Verify generic specialization and constraints	Complete
7.9.3.5	Verify callable and interface compatibility	Complete
7.9.3.6	Identify duplicate and inconsistent type classifications	Complete
7.9.3.7	Verify consistent diagnostics	Complete

7.9.4 — Syntax and expression consistency
Step	Task	Status
7.9.4.1	Verify identifier prefixes and visibility	Complete
7.9.4.2	Verify operator precedence and associativity	Complete
7.9.4.3	Verify evaluation order and single evaluation	Complete
7.9.4.4	Verify assignment and initialization	Complete
7.9.4.5	Verify nullable access, assertions and smart casts	Complete
7.9.4.5.1	Implement null-coalescing throw expressions (?? throw)	Complete
7.9.4.6	Verify function and method invocation	Complete
7.9.4.6.1	Use = for named arguments and remove colon-based labels	Complete
7.9.4.7	Verify indexing, iteration and switch expressions	Complete
7.9.4.8	Verify rejection of unsupported syntax	Complete

7.9.5 — Classes, functions and module semantics
Step	Task	Status
7.9.5.1	Verify construction and partial construction	Complete
7.9.5.2	Verify inheritance and interface contracts	Complete
7.9.5.3	Verify private, protected and public access	Complete
7.9.5.4	Verify static initialization and destruction	Complete
7.9.5.5	Verify closures and callable references	Complete
7.9.5.6	Verify module visibility and imports	Complete
7.9.5.7	Verify package identity and dependency restrictions	Complete

7.9.6 — Control flow, exceptions and cleanup
Step	Task	Status
7.9.6.1	Verify branches, loops and nested switches	Complete
7.9.6.2	Verify return, break and continue	Complete
7.9.6.3	Verify exception propagation and rethrow	Complete
7.9.6.4	Verify finally execution guarantees	Complete
7.9.6.5	Verify failure priority	Complete
7.9.6.6	Verify emergency exception storage	Complete
7.9.6.7	Verify cancellation and fatal unwinding	Complete
7.9.6.8	Verify allocation-free mandatory cleanup	Complete

7.9.7 — Concurrency and suspension semantics
Step	Task	Status
7.9.7.1	Verify suspension analysis	Complete
7.9.7.2	Verify atomic execution	Complete
7.9.7.3	Verify task ownership and cancellation	Complete
7.9.7.4	Verify isolate independence	Complete
7.9.7.5	Verify channel and message compatibility	Complete
7.9.7.6	Verify deadlines and timeouts	Complete
7.9.7.7	Verify asynchronous operation lifetime	Complete
7.9.7.8	Verify scheduler shutdown guarantees	Complete
7.9.7.9	Document native blocking limitations	Complete

7.9.8 — Unsafe operations and C interoperability
Step	Task	Status
7.9.8.1	Define unsafe responsibilities	Complete
7.9.8.2	Verify native pointer and resource restrictions	Complete
7.9.8.3	Verify callback lifetime	Complete
7.9.8.4	Verify imported and exported signatures	Complete
7.9.8.5	Verify ownership contracts across C boundaries	Complete
7.9.8.6	Verify native failure and cleanup	Complete
7.9.8.7	Establish the existing C ABI compatibility baseline	Complete

7.9.9 — Core language and standard library boundary
Step	Task	Status
7.9.9.1	Identify permanent language semantics	Complete
7.9.9.2	Identify required runtime primitives	Complete
7.9.9.3	Classify console, process, filesystem, TCP and text APIs	Complete
7.9.9.4	Evaluate strings, collections, channels and runtime-backed types individually	Complete
7.9.9.5	Map compiler dependencies and preserve source and ABI compatibility	Complete
7.9.9.6	Record Phase 8 extraction boundaries and unresolved decisions	Complete

7.9.10 — Final core verification
Step	Task	Status
7.9.10.1	Audit compiler consolidation	Complete
7.9.10.2	Verify the complete language compliance matrix	Complete
7.9.10.3	Verify cross-feature interactions	Complete
7.9.10.4	Verify ownership and escape diagnostics	Complete
7.9.10.5	Run allocation-failure injection	Complete
7.9.10.6	Stress destruction, cancellation and shutdown	Complete
7.9.10.7	Verify native handle accounting	Complete
7.9.10.8	Verify C interoperability and backward compatibility	Complete
7.9.10.9	Run sanitizers and leak detection on Linux WSL and macOS	Pending (Windows checks passed)
7.9.10.10	Finalize the V1 core specification	Complete
