# Phase 9.10 verification and migration

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

## Distribution and rollback

Use the 9.10 compiler with standard library revision 45. The installed
layout, public C ABI and V1 call syntax are unchanged. Keep the compiler,
`stdlib` tree, provider catalog, binding index and platform toolchain
together. Stage the full directory alongside the previous installation,
run the checks below, then switch the installation path. To roll back,
restore the previous directory as a unit and rebuild dependent artifacts.
Remove uses of newly installed methods before switching to an older
compiler. Revision 45 alone does not imply support for new methods.

An embedding host without a resolver uses the generated snapshot. Build
the emitted C with the matching `stdlib` include directory. A local
installation change does not update an existing snapshot. Regenerate
with [embed_basic.py](../../../scripts/embed_basic.py) when shipping a new
snapshot and check freshness with
[check_text_boundary.py](../../../tests/harness/check_text_boundary.py).

## 9.10.1 and 9.10.2 — Retained guarantees

The handwritten source and generator audit rejects literal provider
paths for text, text helper symbols, the old pilot guard and method tables.
The generated snapshot carries the frozen declarations and signatures.
Shared method words in enum, native storage and collection code have
file-specific allowances. The resolver now validates qualified bindings
against the catalog role and takes the native owner from the resolved
source unit. It no longer resolves a second hard-coded package name.
One role marker keeps explicit and implicit imports on the same inline
selection path and preserves conversion error locations.

| Retained operation | V1 guarantee | Regression coverage |
| --- | --- | --- |
| [String storage](../../language/string-primitives.md), literals, byteLength, equality, hashing and indexing | Counted UTF-8, exact comparison, valid ranges and deterministic release | verify_phase9.py, string_method_contract, unicode_temporary_cleanup |
| [Interpolation](phase-9-text-migration.md), scalar conversion and list view | Evaluate once in order, track partially built results, preserve weak receiver checks | phase96_templates, phase96_suspend, phase96_scalar, phase96_join |
| [Collection operations](../audits/collection-extraction.md#97-collection-decisions) | Embedded identity, mutation guards, weak expiration and snapshot lifetime | collection_capabilities, dual_weak_maps, iterator_guard_* and cursor_pair* |
| [Host services](phase-9-host-services.md) and public feature masks | Direct construction, deadlines, final acknowledgement and stable C constants, including reserved bit 16 | check_ready_factory.py, stdlib_distribution.py and the async audit |
| [Native resources](../../language/native-packages.md), checked views and sinks | No borrow escape, ownership transfer only on success and deterministic rollback | ownership_interactions, generic_ownership_cancel and run_c_export_sanitizers.py |
| [Generic constraints](../../language/type-capabilities.md), control flow and exceptions | Interface arguments can satisfy object bounds in weak positions. Embedded storage needs a concrete layout. Fatal cleanup retains priority. | generic_matrix.py, run_rejection_tests.py, fatal_priority and generic_fatal_cleanup |

## 9.10.3 and 9.10.4 — Adding library behavior

The executable [author test](../../../tests/harness/check_provider_catalog.py)
uses one copied compiler. For a new default method, add an entry to
`[default.string]` in `stdlib/default-bindings.toml`. Use a matching source
stem or specify one under `[source.string]`. Declare a public ordinary
function with a string receiver first and up to three additional positional
arguments. New signatures accept plain scalar and string values and return
a scalar or string. The 58 existing signatures stay frozen. The old
literal-Boolean pilot restriction is gone. Use a private checked extern
and declare its native input under `[native.select]` when needed.

The query counts three UTF-8 bytes for two characters. The transformation
appends a marker through the result sink and preserves its input. The
public sample package imports a private dependency. The test changes each
implementation separately, observes the new output and restores identical
generated C. These examples stay in a disposable installation.

[Distribution checks](../../../tests/harness/stdlib_distribution.py) and the
catalog test cover explicit imports, including unused invalid ones.
The text boundary test checks lazy omission, renamed helpers and snapshot
parity. The paired measurements also require identical current C with
and without an installed library for empty and storage-only callers.

## 9.10.5 through 9.10.7 — Compatibility and cleanup

Tested Windows x64, Linux x64 under WSL and macOS ARM64. Compare the
[retained 7e8137e pair](phase-9-baseline.md) with each matching
revision 45 installation. Keep both compiler directories intact.

| Check | Result on each host |
| --- | --- |
| `generic_matrix.py` | Both builds accepted 803 and rejected 1,648. The historical matrix incorrectly rejected Face under object at five sites. Both compilers accept those substitutions, as specified for interface arguments. Struct storage remains separately checked. |
| `run_rejection_tests.py` | Both matched 711 source, 60 module and one multi-file diagnostic checks. The harness checks expected text and output absence, not byte identity of entire diagnostic streams. |
| `verify_phase9.py --examples-only` | Both emitted C for 89 standalone entries, including the companion source for example 18. The generic catalog built and ran with identical output. |
| `example_tests.py` and `run_stock_library_tests.py` | Current example outputs, allocation sweeps, native consumers and package builds passed. Examples 62 and 67 now use portable path separators. The macOS harness builds a dylib in the temporary copy because the driver rejects static archive inputs. |
| `string_method_tests.py --owned-trim` | 58 individual methods and 73 diagnostics. The separate package replacement and fallback suites checked privacy, dead calls, live provider failure and output preservation. |
| `run_phase9_compiler_probe.py --run-generated` | 3,760 injected failures, diagnostic recovery and execution of the generated resolver-free program. |
| `check_provider_catalog.py` | The new owned transformation passed both single and persistent failures at both allocation positions with runtime validation. |
| `run_runtime_cases.py --async-audit` | All 19 registered cases including cancellation, TCP, file pool, provider lifetime, callbacks, child processes and console. |
| `abi_v2_tests.py`, `abi_upgrade_tests.py`, `run_c_export_sanitizers.py` | Frozen C and C++ clients, layouts, versions, calling conventions, status and output ownership, poison cleanup, release and allocation accounting. Upgrade and wrong-library controls passed. |

Additional runtime cases on each host were `fatal_priority`, `fatal_cancel`,
`generic_fatal_cleanup`, `ownership_interactions`, `generic_ownership_effects`,
`generic_ownership_cancel`, `dual_weak_maps`, `collection_capabilities`,
`phase95_queries`, `phase96_templates`, `phase96_scalar` and `phase96_join`.

WSL and macOS ran the shared export suite with ASan and UBSan. WSL also
ran LeakSanitizer, including its intentional leak control. WSL used the
ASan compiler with the nine generated text programs in
`run_phase95_sanitizers.py` and the readiness probe (100 single and 100
persistent failures). Generated programs used ASan and UBSan. Coroutine
switches have limited ASan coverage. macOS used `leaks --atExit` for
`phase96_templates` and reported zero bytes leaked. Windows used
allocation accounting and runtime validation. These checks cover the
exercised paths. Mobile targets and Windows sanitizers were outside this
run.

Windows also passed `standard_package_tests.py`, which checks that
process handle counts stay constant through compatible and mismatched
revision sweeps. WSL passed the 82 compiler cleanup groups in
`run_linux_core_tests.py`. Its subsequent lifecycle probe expected
SIGABRT from the previous emergency path. The corrected check requires
exit 125 and the recursive cleanup diagnostic per
[L34](../../history/urgent-refactor-limitations.md#l34-verification). The separate
`--contexts-only` rerun passed the API preflight, static state, fatal
recovery, lifecycle and parallel checks with and without validation.

## 9.10.8 — Paired measurements

Run [verify_phase9.py](../../../tests/harness/verify_phase9.py) with
`--reference`, `--compiler` and `--cc` on each host. Each cell shows
the retained result followed by the current result. These are medians
of three uninstrumented runs per build with alternating order. Each
run executes the result. The text case prints the count after repeating
a string. Times include process startup. Compile/link uses the host
Clang C99 driver without optimization. Peak memory is compiler working
set on Windows and maximum RSS on POSIX. Linux copies both installations
to a native temporary directory and uses GNU time to avoid counting the
Python parent's memory. Paths in generated diagnostics affect C bytes.

| Host and case | C bytes | Executable bytes | Emit ms | Compile/link ms | Peak KiB |
| --- | ---: | ---: | ---: | ---: | ---: |
| Windows empty | 169746 / 167117 | 32256 / 32256 | 30.21 / 30.40 | 793.03 / 752.67 | 9352 / 9364 |
| Windows storage | 170502 / 167873 | 33792 / 34304 | 30.26 / 29.91 | 738.28 / 722.35 | 9436 / 9444 |
| Windows text | 220013 / 224464 | 54784 / 60928 | 43.28 / 52.01 | 727.12 / 742.45 | 9916 / 10724 |
| WSL empty | 169630 / 167001 | 23080 / 23080 | 2.63 / 2.64 | 222.33 / 225.59 | 3512 / 3536 |
| WSL storage | 170386 / 167757 | 23432 / 23432 | 2.58 / 2.49 | 224.82 / 223.63 | 3416 / 3444 |
| WSL text | 218777 / 223028 | 47160 / 51960 | 6.79 / 11.98 | 252.23 / 255.46 | 4160 / 4804 |
| macOS empty | 169838 / 167209 | 52344 / 52344 | 3.47 / 4.88 | 48.88 / 54.86 | 2592 / 2624 |
| macOS storage | 170594 / 167965 | 52648 / 52648 | 3.32 / 5.00 | 48.18 / 55.35 | 2656 / 2656 |
| macOS text | 219657 / 224076 | 72424 / 73096 | 6.08 / 12.39 | 56.82 / 62.28 | 3808 / 4688 |

Empty and storage programs each shed 2,629 generated bytes. The text
case grew on all hosts and took longer to emit. These small samples
measure build costs only. Track the cost under L8 before drawing
conclusions about other workloads or runtime throughput. See the
[L8.6 follow-up](../audits/v1-library-baseline.md#l86-text-compilation) for the
subsequent compiler changes and paired revision 45 results.
