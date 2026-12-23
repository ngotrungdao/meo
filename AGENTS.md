use linux wsl for testing
use mac os: daongo@192.168.1.27 for testing

Run tests sequentially on this workstation. Keep WSL workloads and timing runs separate from Windows tests. [Windows package tests](tests/fixtures/standard_package_tests.py) start their own [process tree guard](tests/fixtures/windows_test_guard.py). Do not wrap them twice. Check the guard with tests/fixtures/windows_test_guard_tests.py. If a limit trips, stop and inspect the log before retrying. See the [freeze investigation](docs/design/v1-library-baseline.md#windows-test-safeguards).

For Windows compilation and mixed build/test suites, set `VO4_WINDOWS_GUARD_LOG` to a fresh JSONL path for each measured invocation. Use [windows_test_guard.py](tests/fixtures/windows_test_guard.py) once. The standard package fixture consumes the same setting internally. Keep the [build monitor](tests/harness/windows_build_monitor.py) separate from the TCP runtime guard. Never reuse the temporary rerun wrapper. Run [offline monitor checks](tests/harness/check_windows_build_monitor.py) and the guard self-tests after changes. See [measurement rules and evidence](docs/design/l88-tcp-lifecycle.md#windows-compilation-and-runtime-measurement).

## L8.8 — TCP lifecycle and system resource hardening

**Closed by user decision on 23 December 2026.** The [Windows 10.10 rerun](docs/roadmap.md#windows-1010-rerun-and-l88-closure) passed without a freeze in 22 min 24 s using the retained revision 45 and 49 installations. All nine baseline programs finished with zero tracked live bytes. The full async audit passed, including TCP, async TCP and flow checks. VS Code was absent at the observation points. The original freeze remains unexplained.

**No further stress tests requested.** Do not automatically resume the staged runs or repeat 10.10. Retain the [execution gates](docs/roadmap.md#l88-execution-gates), [earlier stops and rollback evidence](docs/design/l88-tcp-lifecycle.md). The Windows run used the original installations and did not verify the working-tree lifecycle changes, live recovery attribution or the remaining three-host checks. Keep background observations separate from safety decisions.

| Milestone | Deliverable |
| --- | --- |
| [L8.8.1](docs/roadmap.md#l881-socket-release-accounting) | Distinguish owner release, close attempts and OS outcomes |
| [L8.8.2](docs/roadmap.md#l882-windows-socket-events) | Validate event masks, stale IDs and withdrawal |
| [L8.8.3](docs/roadmap.md#l883-reactor-shutdown-diagnostics) | Diagnose stalled drains for static and dynamic providers |
| [L8.8.4](docs/roadmap.md#l884-cancellation-and-final-access) | Prove disarm, final acknowledgement and single release |
| [L8.8.5](docs/roadmap.md#l885-system-resource-monitoring) | Establish host budgets and automatic stop controls |
| [L8.8.5A](docs/roadmap.md#l885a-adaptive-resource-safety) | Freeze the idle median, verify trend alarms and inspect recovery |
| [L8.8.5B](docs/roadmap.md#l885b-memory-attribution-and-recovery) | Separate system commit pressure from observed process growth |
| [L8.8.6](docs/roadmap.md#l886-bounded-tcp-workloads) | Stage opt-in loopback workloads after the hold is lifted |
| [L8.8.7](docs/roadmap.md#l887-three-host-verification) | Publish three-host evidence, gaps and rollback |

Follow [ownership](docs/design/ownership.md), [readiness](docs/design/native-packages.md#readiness-provider-contract) and [shutdown](docs/design/async-runtime.md#cancellation-and-shutdown-785). Keep TCP-specific behavior in std.net. Preserve the eleven native inputs, V1 callers, C ABI and event-driven waits. Never retry an ambiguous close or treat a timeout as final acknowledgement. Stop on missing evidence, resource growth, failed cleanup, duplicate release or any guard trip. Record the last safe step before continuing.

Use [check_tcp_lifecycle.py](tests/harness/check_tcp_lifecycle.py) with fake APIs only under the documented host limits. It passed sequentially on Windows, WSL and macOS. [check_tcp_safety.py](tests/harness/check_tcp_safety.py) validates synthetic counters. Keep [stage sources](tests/harness/tcp_stage_source.py) offline. The legacy check_tcp_split.py comparison requires stress opt-in and exceeds the current limits.

Use VO4_SHUTDOWN_TRACE only for diagnostic runs. The [fake provider withdrawal probe](tests/fixtures/readiness_withdraw_probe.c) passed with the Windows runtime allocator. Keep the matched L8.7 revision 49 pair available. Do not claim leak freedom or release the candidate until the live gates pass.

**L8.8.5 closed by user decision, including A.6 and B.7.** Mac recovery remains unverified. See the [three-host evidence](docs/design/l88-tcp-lifecycle.md#three-host-l885a-evidence). Windows and supervised WSL passed after reboot. [L8.8.5B evidence](docs/design/l88-tcp-lifecycle.md#l885b-memory-attribution-and-recovery) records two Mac stops. Inspect background connection counts and wired memory before further testing. Windows check_tcp_guard.py --passive creates no child. Partial process visibility cannot clear a guard stop. Preserve failed logs. No automatic retries or baseline resets.

Use the [offline guard](tests/harness/check_tcp_guard.py) for its fixed idle child only. Require 60 seconds of idle readings, a fixed median, 8192 MiB physical and Windows commit headroom, five quiet seconds and at most 250 ms between samples. Track paged and nonpaged pools separately. Keep the 64 MiB active and 16 MiB recovery limits relative to the session median. The historical 1318 MiB ceiling applies only to its original session. WSL requires concurrent Windows supervision.

Keep generated output exclusions in [.vscode/settings.json](.vscode/settings.json) aligned with scratch paths. See [editor indexing precautions](docs/design/l88-tcp-lifecycle.md#editor-indexing-precautions). The editor settings do not replace any L8.8.5 guard. The [pool investigation](docs/design/l88-tcp-lifecycle.md#windows-pool-investigation) confirmed the 1495 MiB reading. Preserve per-tag observations alongside future baselines.

## Phase 10 — Uniform native package architecture

**Phase 10 complete (61 of 61).** See [10.10 verification and rollback](docs/design/phase-10-verification.md) for the matched revision 45 and 49 comparisons on Windows, WSL and macOS.

For release checks use run_rejection_tests.py --reference with a separate scratch directory. Run the complete run_runtime_cases.py --async-audit, then phase10_baseline.py --text with a fresh save directory. Run --audit-saved separately on all hosts and --sanitize-saved on POSIX. Use --compare-saved with the reference compiler for paired Unicode and TCP checks. [L8.7 TCP compilation](docs/design/v1-library-baseline.md#l87-tcp-compilation) recovered the emission cost on all three hosts. Preserve the eleven native inputs and use tests/harness/profile_tcp.py with the matched revision 45 and pre-optimization revision 49 pairs.

The [10.5 compiler](docs/design/phase-10-readiness-implementation.md) supports the approved module-level `extern "C" readiness` block and legacy manifest declarations through one operation model. The [revision 47 TCP declarations](stdlib/net/src/net/ready.vo4) use source. Run [the TCP comparison](tests/harness/check_net_source.py) and [embedded and memory checks](docs/design/phase-10-tcp-source.md) on all three hosts. Choose exactly one readiness declaration form per provider module.

[10.7 TCP native inputs](docs/design/phase-10-tcp-native.md) passed on Windows, Linux WSL and macOS. Keep the [manifest order](stdlib/net/vo4.toml), one voNet provider and one release path. Run [check_tcp_split.py](tests/harness/check_tcp_split.py) against the matched 10.6 revision 47 pair. Check embedded helper selection and Windows linker requests against PE imports.

[10.9 readiness migration](docs/design/phase-10-readiness-migration.md) passed on Windows, WSL and macOS at revision 49. Run [check_ready_boundary.py](tests/harness/check_ready_boundary.py) with `--cc` for snapshot parity, six negative controls and a legacy embedding build. Keep the V1 manifest reader and one shared operation model. Regenerate with scripts/embed_basic.py and check resolver-free helper selection after changes.

**Memory safety is a hard gate.** Stop migration on any missed check, live allocation, handle, pending operation, subscription, unreturned charge or duplicate release. Follow the [verification commands](docs/design/phase-10-readiness-implementation.md#1056-reproduction-and-results) on Windows, WSL and macOS. Require source/manifest C parity, single and persistent fault sweeps, exact 32-round totals, a working negative control and platform leak checks.

[10.8 host package verification](docs/design/phase-10-host-packages.md) passed on Windows, WSL and macOS. Keep macOS child launch free of implicit shell retries. Run tests/harness/run_linux_process_tests.py on both POSIX hosts and package_independence_tests.py --process-only on all three hosts after launch changes.

Install the compiler and standard library together at revision 49. Keep the [nine Unicode inputs](docs/design/phase-10-unicode.md) in stdlib/text/native/unicode and preserve their order and selection. Run `check_unicode_inputs.py` and `run_unicode_conformance.py --verify-generated` for table changes. Use `profile_packages.py --compare --text --matched` for comparisons across revisions.

Follow the [native package contract](docs/design/native-packages.md#phase-10-native-package-contract). Run tests/fixtures/package_independence_tests.py --readiness-only and tests/harness/check_ready_factory.py with the same compiler and C driver for readiness changes.

Preserve the [revision 45 baseline](docs/design/phase-10-native-audit.md) at 940f92b. Use the [source inventory](docs/design/phase-10-inventory.md) and tests/harness/phase10_baseline.py with a fresh output directory for comparisons. Run --audit-saved separately on Windows, Linux WSL and macOS. Track the 61 steps in the [Phase 10 roadmap](docs/roadmap.md#phase-10--uniform-native-package-architecture).

| Steps | Milestone | Requires |
| --- | --- | --- |
| 10.1.1–10.1.6 | [Audit native package boundaries](docs/roadmap.md#101--audit-native-package-boundaries) | None (complete) |
| 10.2.1–10.2.6 | [Define the native package contract](docs/roadmap.md#102--define-the-native-package-contract) | 10.1 (complete) |
| 10.3.1–10.3.6 | [Consolidate Unicode implementation in std.text](docs/roadmap.md#103--consolidate-unicode-implementation-in-stdtext) | 10.2 (complete) |
| 10.4.1–10.4.6 | [Design source declarations for native readiness](docs/roadmap.md#104--design-source-declarations-for-native-readiness) | 10.2 (complete) |
| 10.5.1–10.5.6 | [Implement reusable readiness interoperability](docs/roadmap.md#105--implement-reusable-readiness-interoperability) | 10.4 decision (complete) |
| 10.6.1–10.6.6 | [Declare TCP owners and operations in Vo4](docs/roadmap.md#106--declare-tcp-owners-and-operations-in-vo4) | 10.5 (complete) |
| 10.7.1–10.7.6 | [Separate TCP native implementation](docs/roadmap.md#107--separate-tcp-native-implementation) | 10.6 (complete) |
| 10.8.1–10.8.6 | [Review remaining host packages](docs/roadmap.md#108--review-remaining-host-packages) | 10.2, 10.5 for migrations (complete) |
| 10.9.1–10.9.6 | [Retire superseded declaration paths](docs/roadmap.md#109--retire-superseded-declaration-paths) | 10.3, 10.7, 10.8 (complete) |
| 10.10.1–10.10.7 | [Verify compatibility and publish evidence](docs/roadmap.md#1010--verify-compatibility-and-publish-evidence) | 10.9 (complete) |

- Follow [native package boundaries](docs/design/native-packages.md), [ownership](docs/design/ownership.md), [async lifecycle](docs/design/async-runtime.md) and [V1 syntax](docs/design/syntax.md). Preserve public C ABI, V1 callers, legacy imports and ordinary package identity.
- Keep checked Unicode externs in `std.text` and selective loading intact. Preserve event-driven waits, deadlines, cancellation, direct ownership and final-access acknowledgement for network operations. Never substitute blocking extern calls for readiness.
- Respect [section 17](docs/roadmap.md#17-open-issues-and-approval-gates) before adopting new language mechanisms or syntax. Keep supported manifest callers working throughout migration.
- Apply the [Phase 10 verification rules](docs/roadmap.md#phase-10-verification-rules). Record three-host evidence, allocation and handle counts, leak checks, rollback and coverage gaps before marking implementation steps complete. Update both trackers and retain L1–L36 IDs.

## Phase 9 — Independent standard library APIs

Phase 9 is [complete](docs/roadmap.md#910--remove-superseded-paths-and-verify-v1-compatibility). Retain matched revision 39 through 45 builds for comparison. Follow [V1 expression and formatting rules](docs/design/syntax.md).

- [9.6A typed scalar formatting](docs/design/phase-9-text-migration.md#96a-typed-scalar-formatting) passed on Windows, Linux WSL and macOS. This milestone used matched revision 40. Bind all 12 scalars through the append table and private synchronous c_out declarations. Keep C names in std.text, validate only the new UTF-8 suffix and unwind scratch before returning. Run check_scalar_bindings.py with --reference against revision 39, phase96_scalar, the string matrix and compiler cleanup probes. See 9.6D for build costs.
- [9.6B package template assembly](docs/design/phase-9-text-migration.md#96b-package-template-assembly) passed on Windows, Linux WSL and macOS. This milestone used matched revision 41. Evaluate substitutions once in source order before opening a sink. Keep the five template roles in std.text and release scratch after each synchronous call. Run check_template_bindings.py against revision 40, phase96_templates, phase96_suspend and the compiler cleanup and WSL sanitizer probes. See 9.6D for build costs.
- [9.6C string list joining](docs/design/phase-9-text-migration.md#96c-string-list-joining) passed on Windows, Linux WSL and macOS. This milestone used matched revision 42. Evaluate the separator once for a present receiver, revalidate before opening a scoped view and track output before growth. Keep the native symbol in std.text. Run check_join_binding.py against revision 41, package_independence_tests.py --utilities-only, phase96_join and list_join. Reuse the fault and mutation evidence in 9.7.
- [9.6D construction measurements](docs/design/phase-9-builder.md) passed on Windows, Linux WSL and macOS with 538 runtime fault runs and 932 compiler failures per host plus WSL sanitizers. Retain the single-pass sink introduced in revision 42. Run profile_string_builder.py with matched revisions 39 through 42. Keep builder variants test-only.
- [9.6D interpolation follow-up](docs/design/phase-9-builder.md#interpolation-follow-up) passed on Windows, Linux WSL and macOS with revision 42 stdlib. Keep the original revision 42 compiler for profile_interpolation.py --previous and revision 39 for --baseline. Only advance the validated prefix after a successful complete immutable input append at that boundary. Keep scratch tracked before native entry. Run check_template_bindings.py, phase96_build, phase96_templates, phase96_suspend, phase96_scalar, phase96_join and compiler cleanup probes. Include WSL leak checks.
- [9.6E string boundary](docs/design/phase-9-text-boundary.md) passed on Windows, Linux WSL and macOS. This milestone used matched revision 43. Keep private native names in packages and the generated snapshot. Select live externs from declarations and retain tracked V1 sink cleanup. Run check_text_boundary.py and check_phase9_package_replacement.py with --compiler and --cc. Regenerate with scripts/embed_basic.py after binding or provider changes. Keep package discovery and snapshot generalization in 9.8 and review sizes and Windows runtime variation in 9.10.
- [9.6F grouped text sources](docs/design/phase-9-text-units.md) passed on Windows, Linux WSL and macOS. This milestone used matched revision 44. Keep public wrappers beside their externs and private role labels beside their typed declarations. Update default-bindings.toml and regenerate with scripts/embed_basic.py. Preserve lazy loading, per-build cleanup and selective emission. Run check_default_bindings.py, check_text_boundary.py, profile_text_units.py and the string, template, scalar, join and compiler fault tests.
- [9.7 collection decisions](docs/design/collection-extraction.md#97-collection-decisions) passed 28 cases on Windows, Linux WSL and macOS plus eight WSL sanitizer cases on revision 44. Keep join in std.text and restrict its synchronous view to non-null strings. Preserve absent receivers, typed equality, stable identities and staged commit. Rerun collection_cost.py, collection_queries, check_join_binding.py against revision 42 and the linked guard and cursor suites before changing query bindings. The four ordinary helpers added one allocation attempt per call.
- [9.8 standard provider discovery](docs/design/phase-9-catalog.md) passed on Windows, Linux WSL and macOS. Install compiler and stdlib revision 45 together. Keep public entries in stdlib/providers.toml and textcase private. Regenerate with scripts/embed_basic.py after distribution changes. Preserve build-scoped identities, lazy reads, deterministic native order, scoped resolver rejection and lockfile isolation. Run check_provider_catalog.py, stdlib_distribution.py, platform package tests, package_independence_tests.py, runtime_selection.py and profile_catalog.py with matched revisions 30, 44 and 45. Repeat graph fault sweeps and WSL sanitizer checks.

- [9.9 host and readiness boundaries](docs/design/phase-9-host-services.md) passed on Windows, Linux WSL and macOS with revision 45. Keep public flags stable. Borrow typed `open` and `openWait` arguments only during each step. Preserve deadlines and disarm before final release. Run `check_ready_factory.py`, the seven async audits, filesystem rollback, process and console suites, Windows link and backend allocation probes and separate WSL sanitizer checks.

- [9.10 compatibility and distribution](docs/design/phase-9-verification.md) passed on Windows, Linux WSL and macOS with revision 45. Keep default methods bound to resolved provider identities. Preserve shipped signatures and use ordinary checked scalar and string calls for additions. Run check_provider_catalog.py, check_text_boundary.py, check_phase9_fallback.py and the V1 matrix. Compare matched installations with verify_phase9.py. Retain full cleanup sweeps and check emergency status 125. Track text build costs under L8.

Apply the [verification requirements](docs/roadmap.md#verification-for-every-milestone-from-96a-through-96f) to each milestone. Keep one owner, prevent borrow escape and unwind scratch and partial output on failure. Record Windows, Linux WSL and macOS fault sweeps and separate WSL sanitizer and leak results before marking work complete.

[9.6 typed native conversions](docs/design/native-packages.md#96-typed-native-conversions) passed on Windows, Linux WSL and macOS. This milestone used matched revision 39. Regenerate embedded metadata after editing stdlib/native/conversions.toml. Resolve the receiver before requesting the native adapter. Preserve explicit and transitive provider identity, resource revalidation and late acknowledgement. Run native_conversion_resolution.py, the native flow, owner, alias and UTF-8 suites, and the native_conversion_policy and retained_callback allocation sweeps.

[9.5J final verification](docs/design/phase-9-text-migration.md#95j-final-verification) completes Phase 9.5 on Windows, Linux WSL and macOS with matched compiler and stdlib revision 38. Keep the four phase95 runtime cases, run_phase95_sanitizers.py on WSL and the retained revision 30 pair for comparison. Recheck package emission on both WSL filesystems in 9.8 and the count loop in 9.10. Keep sanitizer runs separate from timing.

[9.5I declaration-only method bindings](docs/design/phase-9-text-migration.md#revision-38-declaration-only-method-bindings) is complete on Windows, Linux WSL and macOS. Install compiler and stdlib revision 38 together. Keep native symbols out of default method metadata. Resolve all 57 package methods to Vo4 functions and keep only byteLength intrinsic. Run check_default_bindings.py, check_phase9_contains_declaration.py, check_phase9_fallback.py, compare_phase9_resolution.py --matched-stdlib against revision 37, the direct method fixtures and the compiler cleanup probes.

[9.5H Unicode methods](docs/design/phase-9-text-migration.md#revision-37-unicode-methods) used matched revision 37 on Windows, Linux WSL and macOS. Keep byteLength intrinsic. Select private inline sources by reachable externs and manifest declarations. Use the managed sink for Unicode output and scratch. Run direct_unicode_tests.py with --sanitize on WSL, run_unicode_conformance.py with Unicode 17 data, check_phase95_private_dependency.py, the method matrix, runtime selection and allocation probes.

[9.5G string parsing](docs/design/phase-9-text-migration.md#revision-36-string-parsing) used matched revision 36 on Windows, Linux WSL and macOS. Keep shared declaration stems in `[source.string]`, preserve package-owned range and nullable checks and report strict failures at the method token. Regenerate the embedded snapshot with scripts/embed_basic.py. Run tests/fixtures/direct_parser_tests.py with --reference pointing to revision 35 and --sanitize on WSL, the method matrix, char4 probe, compiler cleanup probe and runtime selection.

[9.5F string transformations](docs/design/phase-9-text-migration.md#revision-35-string-transformations) used matched revision 35. Use ordinary Vo4 externs for all 11 transformations. Keep the synthetic receiver in the compiler arena until suspension analysis completes. Preserve independent output ownership and weak list revalidation. Run tests/fixtures/direct_transform_tests.py on all three hosts with --sanitize on WSL, plus the method matrix, trim controls, list_join and runtime selection.

[9.5E scalar methods](docs/design/phase-9-text-migration.md#revision-34-scalar-and-search-methods) used matched compiler and stdlib revision 34. Keep the ten direct methods out of the native index. Preserve automatic block selection and positional string borrowing with int64 inputs. Run tests/fixtures/direct_scalar_tests.py, string_method_tests.py --owned-trim, direct_count_tests.py, string_sink_tests.py and tests/harness/runtime_selection.py on all three hosts. Run check_default_bindings.py after index changes.

[Phase 9.5A–C](docs/design/phase-9-text-migration.md#revision-33-direct-count-binding) uses matched compiler and stdlib revision 33. Keep count as an ordinary Vo4 wrapper with an explicit extern and no native redirect. Run tests/harness/check_default_bindings.py, tests/fixtures/direct_count_tests.py, string_method_tests.py --owned-trim, run_phase9_compiler_probe.py --run-generated and measure_direct_count.py against revision 32. The [9.5C performance follow-up](docs/design/phase-9-text-migration.md#forwarding-performance-follow-up) keeps trace and cleanup boundaries for scalar forwarding functions. Compare against the original revision 33 with --before and retain the native failure probe and coroutine lifecycle tests. Do not extend scalar borrowing to owned results without a separate lifetime proof.

[Phase 9.5D managed results](docs/design/phase-9-text-migration.md#managed-output-verification) passed on Windows, Linux WSL and macOS. Use the [synchronous sink contract](docs/design/native-packages.md#managed-string-results) for future string producers. Keep output tracked before argument evaluation, scratch inside the call boundary and UTF-8 validation before publication. Run tests/fixtures/string_sink_tests.py with --compiler and --cc on all three hosts and --sanitize on WSL. Keep the public header and generated C compatible.

Historical [Phase 9.5 typed declaration baseline](docs/design/phase-9-text-migration.md) used compiler and standard library revision 32 on Windows, Linux WSL and macOS. All 57 non-intrinsic string methods have typed std.text bindings; byteLength remains the sole core method row. Package formatters handle Boolean, Char4, integer and floating-point output for toString and interpolation. Keep string storage, typed evaluation, checked narrowing, error locations and ownership in core. A missing installed binding is an error; resolver-free builds use the generated snapshot. Preserve the revision-30 and revision-31 pairs for comparisons. All three hosts passed 58 methods, 73 exact V1 diagnostics, matched 9.1 runtime allocation counts, 402625 Unicode checks, private dependency and source-only controls, and 2336 compiler allocation failures for the string contract. WSL AddressSanitizer and LeakSanitizer passed representative final programs. Generalize the text-specific package bridge in 9.8 and remove redundant paths in 9.10.

[9.4.1–9.4.3 owned trim results](docs/design/string-owned-results.md) passed on Windows, Linux WSL and macOS with compiler and standard library revision 31. `trim` and `trimSpace` share `vo_text_trim_into`; generated C tracks an empty result before the helper borrows the receiver and transfers the owned value once. Keep revision-30 compiler and stdlib pairs for exact diagnostic and output comparisons. The owned-result fixture, 58-method matrix, 73 rejections, six paired diagnostics, runtime selection and 3476 compiler allocation-failure sites passed on each host; WSL AddressSanitizer and LeakSanitizer passed the installed-provider and emitted-C paths.

[9.4.4–9.4.7 final trim extraction](docs/design/string-owned-results.md#944-947-verification) is complete on Windows, Linux WSL and macOS. The two compiler rows and obsolete native helper are gone. Chaining, throwing receiver and argument, catch/finally and atomic calls passed. V1 and package builds each used 5 runtime allocations; single and persistent failure sweeps left no live allocations. Replacing and restoring the package helper changed both aliases with one compiler binary, while generated C kept one live implementation. The 58-method matrix, 73 diagnostics, six exact paired rejections, runtime selection and 3487 compiler allocation-failure sites passed after row removal on all three hosts. WSL AddressSanitizer and LeakSanitizer passed the final compiler and generated trim programs.

[Phase 9.3 package declarations](docs/design/phase-9-package-bindings.md#935-through-938-verification) are complete on Windows, Linux WSL and macOS. The generated V1 `contains` signature supports dead calls without stdlib and resolver-free hosts. Installed methods use the package index and typed Vo4 declaration; the native helper name is package-owned data. A disposable `containsPilot` ordinary Vo4 method and qualified function changed true → false → true with one compiler binary. Preserve the pilot's literal-bool-body restriction for additional ordinary methods until general effect analysis is implemented. All three hosts passed 58 methods, 73 diagnostics, six byte-identical C comparisons, runtime selection, 354 general and 218 resolver-free contains compiler allocation failures; Linux LeakSanitizer passed installed-provider replacement and counted runtime cases.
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
- [L8.6 text compilation](docs/design/v1-library-baseline.md#l86-text-compilation) verified on Windows, Linux WSL and macOS with revision 45. Keep the allocation arena and ordered function index scoped to one compilation. Borrow validated source files only within the owning graph. Compare against 9.10 using `profile_packages.py --text --compare` and require identical C. Run the collision and allocation probes, generic and diagnostic suites and separate leak checks. The older 7e8137e text cost gap remains.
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
