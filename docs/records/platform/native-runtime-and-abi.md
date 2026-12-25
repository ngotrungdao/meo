# Native runtime, cleanup and ABI evidence

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

### Reentrant weak invalidation cleanup

Focused runtime-validation and allocation-probe runs for the
[cleanup guard](../../architecture/runtime.md#reentrant-cleanup-during-weak-invalidation) passed
on Windows x64 (without sanitizers), WSL Linux x64 (ASan/UBSan/LSan), and
Apple Silicon macOS arm64 (ASan/UBSan). The table counts injected allocation
failures exercised by each run.

| Fixture | Windows x64 | WSL x64 | macOS arm64 |
| --- | ---: | ---: | ---: |
| [`struct_collection_weak_expiry`](../../../tests/fixtures/struct_collection_weak_expiry.meo) | 33 | 33 | 33 |
| [`struct_collection_nested`](../../../tests/fixtures/struct_collection_nested.meo) | 59 | 59 | 59 |
| [`nested_collection_expiry`](../../../tests/fixtures/nested_collection_expiry.meo) | 25 | 25 | 25 |
| [`nested_collection_fault`](../../../tests/fixtures/nested_collection_fault.meo) | 11 | 11 | 11 |
| [`weak_key_maps`](../../../tests/fixtures/weak_key_maps.meo) | 58 | 59 | 59 |

All five fixtures also produced their expected results through the native
macOS CLI, including the expected fatal result for `nested_collection_fault`.
Apple Clang coverage confirmed execution of the deferral branch. No macOS
LSan or full platform suites were run for this fix.

### Generated C-export shared-library sanitizer lane

`python3 -B tests/harness/run_c_export_sanitizers.py --cc /usr/bin/clang
--sanitizers` is an optional focused Linux/macOS lane. It builds the compiler
API probe separately, generates C and builds the actual runtime as a shared
image with ASan/UBSan, checks instrumentation symbols, and compiles separate C
and C++ clients with the same sanitizers. Child-only use-after-free and signed
overflow controls execute inside that image. Linux also enables LSan and
requires a child leak control. The lane covers scalar/bool/string/NativeBuffer
outputs and release, exceptions, fatal poison/destroy, frozen ABI v2 clients,
and allocation-failure sweeps using a test-only allocation ledger in the
shared image. Each of the three independent sweeps now requires recorded
allocator NULL injection before accepting its final success, with error/fatal,
unchanged-output and zero-live-allocation checks for the failures. Focused
reruns on Windows, WSL and macOS also rejected disabled-injection child controls
for every sweep in both shared-image and standalone modes. The allocation sweep
starts after context creation; it is not exhaustive.
Each disabled-injection control must return its sweep's exit code and exact
`MEO allocation ledger: missing injection in <sweep> sweep` diagnostic line,
emitted only at the actual ledger rejection after cleanup. All six controls
must also be free of ASan/UBSan/LSan diagnostics despite their nonzero exits.
Deliberate sanitizer-fault controls remain separate and require a nonzero exit
and their expected sanitizer report. Successful no-argument allocation probes
emit no ledger-mismatch diagnostic; expected native allocation-failure
diagnostics may still appear on stderr. Process-free result-validator regressions
reject missing/wrong or cross-stream diagnostic lines and reports from each
sanitizer on either stream:
`python3 -B -m unittest discover -s tests/harness -p test_c_export_sanitizers.py -v`.
The compiler itself and package-driver bundle build are not
sanitized by this lane.

The expanded lane additionally runs the `c_array_out` fixture at `-O2`,
including C and C++ linked and dynamically loaded clients against the actual
generated shared image, and a separate allocation-failure sweep including the
generated translation unit. WSL x86-64 passed with ASan/UBSan and Linux LSan
enabled for both image and clients; Windows x64 passed without sanitizers.
These checks include wrong-type releases for both nonempty and empty arrays.
They do not cover managed or nested dynamic collection outputs.
The updated output lane additionally checks wrong-context empty arrays in C
and C++, stale copies across context destruction, same-sized distinct scalar
and struct types, token exhaustion and partial-output cleanup, and token
uniqueness on separate context threads. It passed on Windows x64 without
sanitizers and WSL x86-64 with ASan/UBSan/LSan; this update has not been run
on macOS. These output checks do not resolve the independent input-array
review.

Separately, `tests/fixtures/library_stage_tests.py` builds the generated
struct fixture as an optimized shared image with a separate consumer. A WSL
Linux x86-64 run used ASan/UBSan with LSan enabled; an isolated Apple Silicon
run exercised the optimized image without sanitizers. The staging probe also
injects combined struct/buffer allocation failures and invalid nested output
scalars. These focused probes do not cover all struct ownership cases.

Focused runs passed on WSL x86-64 with ASan/UBSan/LSan and on an isolated
Apple Silicon macOS snapshot with ASan/UBSan. Apple ASan uses
`detect_leaks=0`; the ledger is not a substitute for general leak detection.
Windows x64 passed the same lane without `--sanitizers` using the bundled
Clang/MinGW; its bundled Clang ASan link probe failed because
`libclang_rt.asan_dynamic.dll.a` and
`libclang_rt.asan_dynamic_runtime_thunk.a` were absent. This lane explicitly
rejects Windows sanitizer mode; no Windows sanitizer result is claimed.
The diagnostic-validation fix and its process-free regressions were rerun on
Windows (Python 3.15.2, non-sanitized), WSL (Python 3.14.4, ASan/UBSan/LSan),
and an isolated snapshot on the authorized Apple Silicon Mac (Python 3.9.6,
ASan/UBSan, LSan disabled). No Python 3.8 runtime result is claimed.
These checks do not certify the experimental ABI or imply stability, general
leak freedom, callback or concurrency support.

### Status-returning native release slice

The `c_int` / `c_release_if_nonzero` contract is implemented for erased,
typed mutable, and typed const owners. Focused
`tests/fixtures/native_release_status_tests.py` runs passed on Windows x64,
WSL Linux x86-64 (ASan/UBSan application probe), and an isolated Apple Silicon
macOS copy. They cover raw status boundaries, repeated/closed close, view and
transfer interactions, owned-output reuse, multiple automatic failures,
exception/fatal and library cleanup, target-header mismatch, and 13 injected
allocation failures. The library bundle and compiler were not sanitizer
instrumented. Explicit zero is returned without a diagnostic; automatic cleanup
prints one stderr line for each nonzero status and continues. Other release
policies and result types remain planned; these checks are not ABI
certification or a full-suite pass. See the
[binding contract](../../language/syntax.md#status-returning-releases).

### Bounded native view milestone

Fresh Windows x64, WSL Linux x86-64 and independent, user-authorized SSH
Apple Silicon macOS compiler builds passed
`tests/fixtures/native_view_tests.py --compiler <fresh-compiler>
--cc <host-clang>` (with `--asan` on Linux and macOS). The fixture covers
buffer/resource access, const reads and rejected writes, range/overflow/empty
views, resize/close/transfer/reacquire invalidation, retained conditional
transfers, unchanged resize, exceptions, fatal cleanup, allocation-failure
sweeps, unsupported escapes and independent exported-library contexts.
Internal C probes additionally exercise failed resize without invalidation,
weak backing destruction, same-address reacquisition and epoch exhaustion.
The final focused run swept 24 injected allocation failures, checked 19
language-level fatal cases and 14 compile-time rejections, and exercised seven
internal fatal identity/constness/overflow cases.
The current fixture also probes debug validation of duplicate strong-owner
registrations for one Meo object (local/local, local/static and static/static).
This is not a check for distinct resource objects holding the same native
handle. The historical Windows run covered those duplicate-registration probes;
the earlier Linux and macOS results above predate them. The fixture now also
contains local resource move checks; those historical results predate them.
The Windows harness now includes the `native_view` fixture; this focused
evidence does not represent a full harness run.
ASan/UBSan instrument generated application/allocation/identity probes, not the
compiler or the separately built library bundle. Linux runs with leak
detection enabled; Apple's ASan runs with `detect_leaks=0` (no macOS LSan
claim). Allocation probes independently track all fixture/provider
allocations and reject leaks/double frees. These are focused checks, not a
full-suite pass, ABI certification or proof of native memory validity.
Other status-release forms remain unimplemented. See the
[status-release contract](../../language/syntax.md#status-returning-releases) and
[bounded view contract](../../language/syntax.md#bounded-native-views).

The local-to-local resource move additions were separately checked with fresh
Windows x64, WSL Linux x86-64, and isolated Apple Silicon macOS compilers.
The view fixture exercised 32 injected allocation failures, 20 fatal cases,
17 rejections and internal library moves; the status-release fixture exercised
16 injected allocation failures. Linux and macOS application probes used
ASan/UBSan; those historical results predate resource returns and owning fields.

The typed internal return and owning-field pilot was checked with fresh Windows
x64, WSL Linux x86-64, and isolated Apple Silicon macOS compilers using
`tests/fixtures/native_owner_returns_tests.py` and `native_view_tests.py`.
The Windows regression harness and the Linux and macOS native-header harnesses
include the owner-returns fixture; the full harnesses were not run to completion.
The Windows owner-returns fixture and syntax checks passed, but a separate
Windows transfer-test invocation was interrupted, so no result is claimed for
that invocation.
The owner-returns fixture covered 71 allocation failures, six compile-time
rejections and five fatal cases; the view fixture also exercises internal moves
and fatal cleanup through primitive/status library exports. Linux and macOS
generated application probes used ASan/UBSan; the compiler and separately
built library bundles were not sanitizer-instrumented, and macOS leak detection
was disabled. These focused results do not certify the C ABI, establish full
platform support, or extend resource handles to host-language exports.

Final focused checks with fresh compiler builds passed on Windows x64, WSL
Linux x86-64, and native Apple Silicon macOS: both
`tests/fixtures/native_pointer_tests.py` (9 injected allocation failures) and
`tests/fixtures/native_borrowed_string_tests.py` (19) passed, including their
pointer/const rejection checks. The pointer fixture ran an archive and DLL on
Windows, an archive and shared object on Linux (using a process-local
`LD_LIBRARY_PATH` for the shared object), and a dylib on macOS without `DYLD_*`
environment variables. The borrowed fixture's direct macOS provider was a
dylib; its allocation probe used an archive. Each fixture was invoked with
`python3 tests/fixtures/<fixture> --compiler <fresh-compiler> --cc <host-cc>`
(`python` and the bundled Clang on Windows; GCC on Linux; Apple Clang on
macOS). Builds used `scripts/build.py --llvm-root <bundle> --output-dir <scratch>`
on Windows and `scripts/build.py --clang /usr/bin/clang --output <scratch>/meoc`
on Linux and macOS. These are focused checks, not full-suite runs, ABI
certification, or proof of leak freedom.

Fresh compiler builds on Windows x64, WSL Linux x86-64, and native Apple
Silicon macOS passed `native_borrowed_string_tests.py` (19 injected allocation
failures), `native_resource_tests.py` (18 failures), and
`external_declaration_tests.py`, as well as their platform native-header
suites. Windows also passed the guarded owned `native_string_tests.py`;
that fixture uses Windows APIs and was not portable to the other two hosts.
The borrowed fixture checks exact const header signatures, null, bounded UTF-8
copies, independent results, unsafe rejection and cleanup. These focused
checks do not establish full platform-suite or C ABI support; see the
[borrowed string contract](../../language/syntax.md#borrowed-native-strings).

### Conditional native ownership transfer pilot

The current implementation supports several binding-declared transfer
policies, including multiple transferred `NativeResource` parameters in one
call. Fresh Windows-focused runs passed
`tests/fixtures/native_transfer_tests.py`,
`tests/fixtures/native_transfer_outputs_tests.py`,
`tests/fixtures/native_resource_tests.py`,
`tests/fixtures/native_owned_out_tests.py`, and
`tests/fixtures/external_declaration_tests.py`. The added multi-transfer cases
exercise bool, integer, pointer/nullness and void-result policies, retained
and consumed owners, ordinary/borrowed and owned-output arguments, factory
results, argument-evaluation exceptions, validation and allocation-failure
cleanup, duplicate owners, and distinct owners with aliased handles.

On Ubuntu WSL2 Linux x86-64, a fresh Clang/LLD 21.1.8 compiler build
passed both `native_transfer_tests.py --asan` and
`native_transfer_outputs_tests.py --asan` with GCC 15.2.0. The transfer
fixture also invokes the combined fixture. The combined fixture's ASan
probe covers its real-allocation library cases, including multi-transfer
and owned outputs; the transfer fixture's separate ASan probes cover
selected single-transfer immediate-free cases, not its whole matrix.
The ordinary fixture runs include allocation-failure sweeps and the
multi-transfer cases listed above.

A later review found the combined fixture expected a fatal result for the
library wrapper's pre-body allocation failure. It now checks that this
specific failure returns `MEO_FAILED`, leaves the result unchanged and the
context usable, while later fatal failures still poison the context. Two
providers now populate their ineligible output slots before freeing the
referenced object, avoiding a read of an indeterminate pointer after free.
Both updated fixtures passed on Windows using the existing `dist` compiler
and on WSL with Clang; the WSL combined run included its selected ASan cases.
The combined library probe builds its generator from the current source.

The user reported a fresh Apple Silicon macOS compiler build and a passing
`native_transfer_tests.py` run, including its combined transfer-and-owned-output
fixture, using:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /tmp/meo-multitransfer
python3 tests/fixtures/native_transfer_tests.py --compiler /tmp/meo-multitransfer --cc /usr/bin/clang
```

The compiler build emitted warnings. This reported macOS result was not
independently verified here; it does not establish a full suite or ASan pass.

The later `c_take_if_eq(N)` / `c_take_if_ne(N)` changes passed fresh compiler
builds and `native_transfer_tests.py` on Windows, WSL Linux with `--asan`, and
Apple Silicon macOS over SSH. Windows also passed
`native_transfer_outputs_tests.py`, `native_resource_tests.py`, and
`external_declaration_tests.py`. The transfer fixture also
executes the combined owned-output fixture. Literal-predicate tests cover
matching and nonmatching results, signed/unsigned boundaries, target-type
rejections, multi-owner cleanup and allocation failures. WSL ASan covers only
the fixture's selected probes, including real-allocation owned-output cases,
not the complete matrix. These are focused results, not full suites or ABI
certification.

The predecessor allowed one explicitly `transfer`-marked `NativeResource`
parameter per call alongside other parameters, including owned outputs. Its
policies included `c_take_if_true`, `c_take_if_false`, `c_take_always`,
`c_take_if_zero`, `c_take_if_nonzero`, `c_take_if_null`, and
`c_take_if_nonnull`; it was not limited to a sole pointer parameter or to
`c_take_if_true`.
Implementation-team reports said the earlier focused transfer, resource,
owned-output, and external-declaration checks passed on Windows x64, WSL Linux
x86-64, and Apple Silicon macOS. Linux and macOS native-header suite passes
were also reported separately for those earlier checks; they do not establish
that the later combined transfer-plus-owned-output fixture was included in
those header runs. Separately, that later combined fixture was user-reported
passing on Linux with `--asan` and on macOS. These historical reports do not
exercise the current multiple-transfer changes, and were not independently
verified here. No full platform-suite run or C ABI certification is claimed.
The focused checks are not proof of leak freedom.
See the
[transfer contract](../../language/syntax.md#conditional-native-ownership-transfer-pilot).

Earlier language primitive/runtime verification is separate from the native C
scalar ABI checks below and is focused evidence, not a platform-support claim.
On Windows, the full `python tests\harness\run.py` suite passed, including
allocation-failure cases.

On native Apple Silicon macOS, the compiler built successfully, and focused
primitive runtime tests and allocation-failure sweeps, the `char4` UTF-8 and
U+0000 probe, the rejection suite, adversarial UBSan checks, and earlier
focused CLI/package checks passed. The full macOS suite was not run.

On WSL Linux x86-64, a standard compiler build with Clang 21 and an isolated
extracted LLD 21 succeeded. Focused primitive runtime cases and
allocation-failure sweeps, the rejection suite, the `char4` UTF-8 and U+0000
probe, and Linux package tests passed. The standard Linux CLI harness did not
pass unmodified: one diagnostic expectation was stale, and that stale
expectation is present in HEAD. Changing only that expected string in memory,
without a repository edit, allowed the remaining CLI cases to pass; this is
not an unmodified harness pass. No full Linux suite was run.

Focused fixed-width scalar and C-struct tests, and the `char4` C ABI paths,
have been validated on Windows, WSL Linux x86-64, and native Apple Silicon
macOS. The corresponding native and package test subsets passed on all three
platforms; these are not full platform-suite passes. The generic
`tests/fixtures/library_package_tests.py` passed on Windows and Linux, and the
macOS native-header harness passed with 18 allocation-failure cases.
Persistent invalid-`char4` tests for exported-call cleanup and output
preservation were also run on all three platforms. Its macOS attempt failed
before consumer tests at line 138 because it expects `libexports.so`, while
the macOS artifact is a dylib; this is not a macOS generic-fixture pass. Full
platform suites were not run for this C ABI verification.

### C enum integer alias probe

Fresh compiler builds passed `native_integer_tests.py` and
`external_declaration_tests.py` on Windows x64, WSL Linux x86-64, and
Apple Silicon macOS. The macOS native-header harness also passed, including
the integer fixture. The probe used actual C enum headers and providers,
checked integer and function-type compatibility with C `_Generic`, compiled
the generated integer declarations with the header, and round-tripped both
values through manually linked and Meo-linked executables. Wrong signedness
in either result or parameter was rejected without replacing the output.
Both `int` and `unsigned int` cases ran on all three hosts. The unsigned
`UINT_MAX` enumerator requires C23 or a compiler extension in older C modes;
it is not a portable C99 enum example.

This tests only these target/compiler combinations and known values, not all
C enum representations, unknown-value conversions at the native boundary,
or full platform suites. The existing integer fixture also exercises fatal
cleanup and allocation failures; the enum-specific probe is not an
allocation-failure sweep. See [C enum syntax](../../language/syntax.md#c-enum-calls-through-integer-aliases).

### Exported bool ABI v2

The exported standalone-library `bool` ABI changed from `uint8_t` to C
`_Bool`, with generated-header type `meo_bool` (`bool` in C++) and ABI version
`0x00020000` (major 2). Fresh Windows x64 and WSL Linux x86-64 compiler builds
passed `tests/fixtures/library_package_tests.py`: its dynamic C consumer
round-tripped true and false, C11 `_Generic` checks asserted the exact `_Bool`
parameter and result-pointer function type, and C++ header checks verified
`meo_bool` and the C++ `bool` signature. It also checked ABI-version
compatibility and rejection, major-1/major-2 header conflict rejection,
context and existing export behavior, symbol isolation, failure preservation,
and provider cleanup paths. Windows required the harness's temporary
bundled-Clang target/sysroot/LLD configuration.

On Apple Silicon macOS, a fresh Apple Clang arm64 build passed
`run_macos_package_tests.py --compiler <fresh> --cc /usr/bin/clang --reference-cc /usr/bin/clang`.
Additional C11 and C++11 generated-header signature checks and linked/dynamic C
consumers passed for `_Bool` signatures, true/false values, ABI version
`0x00020000`, and rejection of the old major. At that time, C++ was
syntax-checked only. The separate generic fixture failure above does not
invalidate this platform-specific harness result, but it is not evidence that
the ELF-specific fixture is portable to macOS.

A subsequent fresh Windows x64, WSL Linux x86-64, and Apple Silicon macOS run
linked and executed the C++11 consumer against the generated shared library.
It checked the ABI version, integer and `bool` calls, string-buffer release,
exception reporting, and context destruction. Windows and Linux used
`library_package_tests.py`; macOS used `run_macos_package_tests.py`.
These checks do not establish full platform support or certify the C ABI.

The standalone library fixture also exercises unmanaged mixed-layout struct
values and copy-in `c_in` struct pointers using C and C++ clients, including
input/result aliasing, invalid nested `char4`, null input, exceptions and
private-helper name collisions. It passed on Windows x64 with bundled Clang
clients and WSL Linux x86-64 with GCC/G++ clients. Independent Tester also
ran a fresh native Apple Silicon build and `run_macos_package_tests.py`, plus
separate Clang C11 and Clang++ C++11 struct consumers in an isolated snapshot;
these passed without a struct-specific sanitizer run. This slice does not
cover owned nested collections.
The mutable `c_inout` slice has also been exercised by the standalone C and
C++ clients on Windows x64, WSL Linux x86-64, and an isolated Apple Silicon
snapshot; the allocation/fatal cleanup probe checks that its caller-owned
struct remains unchanged on failure. These are focused checks, not sanitizer
coverage or certification of the aggregate ABI.

The frozen `tests/fixtures/abi_v2` package, generated major-2 header, and
C/C++ client expectations additionally test old-header clients against fresh
libraries on Windows x64, WSL Linux x86-64, and Apple Silicon macOS (arm64).
The fixed header checks 64-bit pointer and `size_t` widths, status values,
struct layouts, and representative scalar, buffer, exception, cleanup, and
context-poisoning behavior. The version probe rejects a missing version
symbol and major 1 or 3, while accepting a higher minor in major 2. A
temporary package with the same version and symbols but intentionally changed
behavior verifies that both linked clients detect a mismatch. The clients
exercise a representative package contract, not every possible C signature.
Application developers may separately change their own export names,
signatures, and behavior; a matching library ABI version does not guarantee
application-level compatibility.

The package fixtures now add an end-to-end additive replacement check on
Windows x64, WSL Linux x86-64, and Apple Silicon macOS. Each fixture builds
the frozen-v2 package and a second build of that same package with one
additional, separately named export. It links the frozen C and C++ client
executables once against an isolated deployment of the first library, runs
both, exits those processes, replaces only the deployed library, verifies its
bytes and added export, and reruns the exact same executable files. SHA-256
checks ensure neither executable changed between runs. A separate test-only
helper object, linked into each executable once, observes the image containing
the imported ABI-version function from inside that process (`GetModuleHandleExW`
on Windows; `dladdr` on Linux/macOS). It reports the loaded image path and whether
the additive symbol resolves to that same image; the harness requires the canonical
isolated deployment path and the expected symbol absence/presence before/after
replacement. A Windows regression builds a DLL with a real forwarded additive
export and verifies that resolution into another DLL is not counted as same-image.
The POSIX probe uses `RTLD_NOLOAD`, not a load of the expected
library. The frozen client source and header are unchanged. The frozen client
checks cover scalar and string/buffer calls, void results, errors, fatal
status, cleanup, and destroy-only poisoned-context behavior. The major-version
rejection checks and deliberately behavior-incompatible negative control
remain in place.

The Windows fixture places the DLL beside the clients and replaces it only
after their processes exit; Linux uses a deployment-local
`LD_LIBRARY_PATH`; macOS links an explicit `@rpath` to the isolated deployment.
An intentional wrong-search control reruns both unchanged executables with a
child-only search path to the original build (`LD_LIBRARY_PATH`,
`DYLD_LIBRARY_PATH`, or Windows `PATH`). On Windows only, the deployed DLL is
temporarily moved aside because application-directory lookup precedes `PATH`;
it is restored in `finally`. The control requires successful client behavior
and in-process evidence of the original image with no additive symbol, then
requires the deployment-path assertion to reject it. Loader errors or ordinary
application failures cannot satisfy this control. Both clients must subsequently
pass again against the deployed replacement. No preload or global loader/tool
configuration changes are used.
Those additive-upgrade checks use two builds of the current compiler to
simulate a library release. By themselves they do not compare libraries
generated by different compiler revisions, advance a real minor version, or
certify the ABI. Application-specific signature, name, and behavior
compatibility still needs its own contract and validation; callbacks,
concurrency, and isolation are not part of this step.
This focused run passed with a fresh compiler and
`library_package_tests.py` on Windows and WSL Linux, and with a fresh compiler
and `run_macos_package_tests.py` on an isolated Apple Silicon source snapshot.

#### Historical compiler cross-generation probe

The separate, opt-in `tests/fixtures/abi_cross_generation_tests.py` compares
two caller-supplied compiler binaries for the frozen representative package.
**It does not verify either binary's source or revision.** The required
`--acknowledge-unverified-provenance` flag acknowledges that the revision and
compiler origins are caller-supplied, unverified metadata. Its local Git checks
inspect candidate sources, not how either executable was built. Different
compiler or library hashes do not prove provenance: even a current compiler
with an appended byte can pass. Ordinary suite runs do not invoke this lane or
perform its Git checks. The opt-in lane reads local Git metadata only; it does
not fetch or require network access. The ordinary README build/test commands do
not need Git or network access for these ABI checks.

Separately, the documented manual historical comparison used commit
`4218f7d4e18f711a4690970a803991694fd26f67` (`Fix: add C interopt`). That
revision's source contains the ABI major 2 marker, and its
`compiler/src/codegen/c/emit_c.c` differs from the current worktree source.
The later source adds native-C generation checks and release-thunk emission;
this makes the comparison a real code-generation change, but does not imply
that the historical compiler implemented every current inbound native-FFI
feature.
For each target in the recorded manual runs, both binaries were built separately: the historical compiler
from a local `git archive` of that exact commit, and the current compiler from
the current worktree. Independent Tester also performed a genuine documented
comparison and confirmed Windows, WSL and Mac behavior on the then-final code.
That manually established build provenance is separate from the generic
script's guarantees. The lane prints candidate source and compiler artifact
hashes and rejects equal compiler artifacts or candidate sources failing the
ABI-major/source-difference checks; none of those checks links a binary to source.
The historical and current emitter source SHA-256 values were
`bbec3e70119398aa31190969630f6d8ae4a893236451f0d5ff3475a9919bd261` and
`4428284b65580b37f031c20b357e0af505ccc06dfb4beb288a09236e19c42d32`.

On each platform, this lane builds the identical frozen package separately
with both compilers, checks the exact `0x00020000` runtime version, the
major-version rejection controls, and equality of the two libraries' export
sets. It compiles the frozen C11 and C++11 clients once against the supplied old-compiler
library in a private deployment, then runs those exact executable bytes again
after replacing only that library with the current compiler's output. Each
process reports the actual in-process library image containing the imported
version function; SHA-256 checks ensure the old clients remain byte-for-byte
unchanged. Both generated-library artifacts differed in the recorded manual
runs; this difference is not provenance evidence. To repeat those manual
steps, first build binaries on the
target OS from the specified archive and current worktree respectively. Make
`<scratch>/oldsrc`, `<scratch>/oldbin`, and `<scratch>/currentbin` under a
private temporary directory, then extract the historical sources:

```text
git archive --format=tar --output=<scratch>/old.tar 4218f7d4e18f711a4690970a803991694fd26f67
tar -xf <scratch>/old.tar -C <scratch>/oldsrc
```

On Linux or macOS build each compiler separately with that host's Clang:

```text
python3 <scratch>/oldsrc/scripts/build.py --clang <clang> --output <scratch>/oldbin/meoc
python3 scripts/build.py --clang <clang> --output <scratch>/currentbin/meoc
```

On Windows, point each build at the same installed LLVM/MinGW bundle and use
separate output directories:

```text
python <scratch>/oldsrc/scripts/build.py --llvm-root <llvm-mingw-bundle> --output-dir <scratch>/oldbin
python scripts/build.py --llvm-root <llvm-mingw-bundle> --output-dir <scratch>/currentbin
```

Then run:

```text
python3 tests/fixtures/abi_cross_generation_tests.py \
  --repo <local-repository> \
  --old-revision 4218f7d4e18f711a4690970a803991694fd26f67 \
  --old-compiler <historical-meoc> \
  --current-compiler <current-worktree-meoc> --cc <target-clang> \
  --acknowledge-unverified-provenance
```

On Windows use `python`, and provide `--sysroot <mingw-sysroot>`. The compiler
builds must each be made for the host being tested; an old header or foreign
target binary is not a substitute. Windows x64, WSL Linux x86-64, and the
authorized Apple Silicon macOS host passed the recorded manual comparison.
The originally recorded historical/current compiler artifact SHA-256 values
below identify those artifacts, not their source provenance:

| Target | Historical compiler | Current compiler |
| --- | --- | --- |
| Windows x64 | `83331ac50c71aa1e56ebe52fa18448b7615d35f61e6452fbaaa30f191996a3e7` | `21ff2968ef226c0c9b5a4dc3bfd9ca15d58fcf9097111b9fc7e7b62115f13090` |
| WSL Linux x86-64 | `e2ede8145f8638d11c0e8c9e0f4a2e339d954147133809c3209578af905488f9` | `ca47bc46648514f88a2c07da27d9d0ebaaab8fe2ab830ebe4dbbe4d0d0dd3f79` |
| Apple Silicon macOS | `9bcafb2ca06dc600e1d9d0696e4a41f1852193267491376247b4caac3a5ed3e5` | `54223c3ed4daf1f2747e45b47ef7849a2f0dcf9b46356153a7246f78bcbb4609` |

The opt-in regression `tests/fixtures/abi_cross_generation_provenance_tests.py`
takes `--compiler <current-meoc> --cc <target-clang>` (and Windows `--sysroot`),
copies the compiler to private scratch and appends a byte, then verifies that
the lane requires acknowledgement, rejects identical compiler artifacts, and
that a successful comparison reports
unverified origins rather than certifying the impostor's revision.
Windows copies the compiler's adjacent LLVM/MinGW bundle into that scratch
directory. This regression passed on Windows using the existing `dist/meoc.exe`,
on WSL with a fresh compiler, and in the final documentation review on the
authorized Apple Silicon Mac with a fresh compiler built in an isolated local
Git checkout. On each target, the lane rejected missing acknowledgement and
byte-identical compiler artifacts, then passed its appended-byte impostor only
with explicit acknowledgement; C and C++ frozen clients passed against both
generated libraries. This is not compiler-source provenance proof, a new
genuine historical-build comparison, or a full-suite result.

This is focused evidence for one compiler revision, one unchanged package/API,
and these target environments only. It does not certify
all signatures or future versions, and says nothing about an app changing its
own exports or behavior. The application author owns that compatibility
contract. Callbacks, concurrency, and isolation remain out of scope; poisoned
contexts remain destroy-only.

The loaded-image assurance fix was also checked with the focused
`tests/fixtures/abi_upgrade_tests.py` lane on Windows x64, WSL Linux x86-64, and
the authorized SSH Apple Silicon Mac using an isolated source snapshot and
own-scratch cleanup. All three passed both clients' original, replacement,
wrong-search rejection, and restored-deployment runs, plus the version and
behavior-incompatible controls. Windows used the existing `dist/meoc.exe`;
Linux and macOS built fresh compilers. The focused command is
`python3 -B tests/fixtures/abi_upgrade_tests.py --compiler <meoc> --cc <clang>`;
on Windows use `python` and add `--sysroot <mingw>`. Its private Windows Clang
copy/config does not modify the shared toolchain. This rerun was not a rerun of
the full package harnesses or an independent testing-stage review.

The Windows x64 and WSL Linux x86-64 focused package checks were independently
rerun after the successful-void and poisoned-context fixes. The implementation
rerun also passed on Apple Silicon macOS; Independent Tester separately
confirmed Windows and WSL and the real-forwarder check, but did not report an
independent Mac rerun. In this final review, an isolated source snapshot was
therefore rerun independently on an authorized Apple Silicon macOS host; it
passed the focused C and C++ original, additive
replacement, wrong-search rejection, and restored-deployment controls.
No sanitizer, full-suite, or 32-bit result is claimed. These checks do not
certify every signature, environment, or platform; the compiler ABI remains
experimental and does not promise universal ABI stability.

The 17 C integer aliases documented in the [syntax contract](../../language/syntax.md#initial-c-interoperability-milestone)
were freshly built with the platform's Clang toolchain and checked on Windows
x86-64 (bundled Clang), WSL Linux x86-64 (Clang/LLD 21.1.8), and native Apple
Silicon macOS (Apple Clang 21). On each platform,
`native_integer_tests.py` passed its integer-boundary, native-call,
allocation-failure, and mismatched-header checks; `external_declaration_tests.py`
passed all 57 declaration, visibility, and rejection cases. The native-header
harnesses also passed: Windows `native_header_tests.py` reported 13 rejection
cases; Linux `run_linux_native_header_tests.py` passed with 11 allocation
failures; macOS `run_macos_native_headers_tests.py` passed header checks,
provider validation, and the dylib suite. The changed Windows package fixture
and examples passed, including a DLL round-trip of `SIZE_MAX`. The Windows
header harness used a temporary Clang configuration selecting the bundled GNU
target, sysroot, and LLD; this is a harness setup detail, not a separate
compiler installation claim.

The focused checks verified exact C declarations and header types, target
limits, unsigned maxima, native calls, rejection before the call for invalid
arguments, and fatal cleanup on unsupported or unrepresentable results. On
the tested Windows target, C `long` is 32 bits; on tested Linux x86-64 and
Apple Silicon macOS it is 64 bits. Plain C `char` is signed on these tested
targets, but its signedness remains target-dependent and it is not Meo
`char4`. `c_size_t` round-trips the full `uint64` range including `SIZE_MAX`
on the tested 64-bit targets. The wider-result case simulates a value above
`UINT64_MAX` with `unsigned __int128`, exercising conversion and fatal cleanup;
the `c_int` result guard is also simulated with a wider result and verifies
fatal cleanup after the native call and exactly-once resource release. The
width-guard tests also simulate wider integer limits. Neither is evidence from
a real wider target or execution of the wider-target guard branch.
No 32-bit or greater-than-64-bit target was tested. These focused checks are
not full platform-suite passes or C ABI certification; other nullable C
boundaries, callbacks, broader exported struct pointers/arrays, general ownership
transfer beyond the typed `c_owned`/`c_owned_out` forms and the explicit
`NativeResource` transfer policies, automatic owned-string conversion, and
other incomplete interop work remain as described above.

Fresh current-worktree compiler builds passed `native_struct_value_tests.py`
on Windows x64, WSL Linux x86-64, and native Apple Silicon macOS. The fixture
exercises imported struct arguments and results, including mixed integer and
floating-point layouts, copy/evaluation order, header mismatches, invalid
returned `char4` fields, fatal cleanup and library context poisoning. The
platform native-header harness and the related `char4`, fixed-width and C
integer struct fixtures also passed on each platform. Linux used Clang for
the by-value fixture; macOS used Apple Clang and its header harness omitted
optional `--lld` checks. Windows used the bundled Clang/MinGW toolchain with
the harness's temporary probe configuration. These focused results are not
full-suite passes, ABI certification, or evidence for exported struct ABI.

### Nested by-value C structs

The nested struct fixture passed on Windows x86-64, and the native-header
harnesses including it passed on WSL2 Linux x86-64 and Apple Silicon macOS.
It exercises nested by-value arguments and results, aliased borrows, exact
nested type checks, and invalid nested `char4` in mutable borrows and returned
values. Its library cases check `MEO_FATAL`, unchanged output, and release of
the native owner; a simulated wider-than-64-bit result guard also checks
release after the call. The guard is forced in generated C, not tested on
real wider hardware. The fixture has no allocation-failure sweep.
These are focused results, not full platform or ABI certification: bare-metal
Linux, 32-bit, and real wider-than-64-bit targets were not tested in this
verification. See the [contract](../../language/syntax.md#scoped-pointers-to-c-structs).

Fresh compiler builds and focused native-header runs also exercised all 17
aliases as C struct fields on Windows x86-64, WSL Linux x86-64, and native
Apple Silicon macOS. The field fixture checked construction, reads, writes,
mutable borrows, target limits, unsigned maxima, header mismatch rejection,
nullable rejection, and allocation failures. The fixed-width struct and
`char4` field fixtures passed on all three; the latter checks aliased mutable
borrows, invalid post-call scalars, and cleanup. Header checks compare member
types, offsets, size, and alignment, subject to the omitted-member limits in
the [struct contract](../../language/syntax.md#scoped-pointers-to-c-structs).
The final focused run freshly built the compiler and passed
`native_integer_tests.py`, `external_declaration_tests.py`,
`native_struct_c_integer_tests.py`, `native_struct_char4_tests.py`, and
`native_struct_integer_tests.py` on all three platforms. The `c_int` result
width simulation passed on each platform, including the exact single-wrapper
check and cleanup after the native call. The native-header harnesses passed:
Windows reported 13 rejection cases, Linux reported 11 allocation-failure
cases, and macOS reported 18 allocation-failure cases. These focused runs do
not certify the C ABI, and wider targets remain unsupported; the syntax
contract documents the remaining wider-field-write limitations.

### Exported Meo struct values

The Windows x64 and WSL Linux x86-64 standalone-library package suites passed
generated C and C++ consumers for exported unmanaged Meo structs by value,
including nested structs and mixed `float`/integer/`double`/`bool` layouts.
Both checked header size, alignment and offsets, argument/result round trips,
nested `char4` validation, and unchanged output on invalid input. The
Windows suite used bundled Clang/MinGW for the library and consumers. WSL built
the library with Clang and compiled the C client with GCC and the C++ client
with G++, directly exercising mixed-compiler aggregate calls on that target.
The existing major-2 frozen C and C++ ABI clients also passed in both suites.
The [package suite](../../../tests/fixtures/library_package_tests.py) also
exercised the implemented non-null `c_in` and `c_inout` struct-pointer forms:
copy-in, successful copyback, exception-failure output preservation, null
rejection, aliased read-only/mutable inputs, and overlapping mutable-output
rejection. The [staging regression](../../../tests/fixtures/library_stage_tests.py)
additionally passed an optimized Windows Clang `-O2` shared-image run of its
caught, nested-catch, and uncaught `c_inout` cases. On WSL, the actual
`c_exports_structs.meo` generated shared image and its separate C and C++
consumers passed with `-O2 -fsanitize=address,undefined`; Linux leak detection
was enabled. This sanitizer run covered the image and consumers, not the
compiler.

These are focused results, not ABI certification. The expanded standalone
library fixture now covers `c_array` and `c_array_inout` for primitive values
and unmanaged structs (including nested structs), with separate C and C++
clients. Windows x64 and WSL Linux x86-64 package runs checked null versus
present-empty inputs, null/length and overflow rejection, primitive and struct
copyback, exceptions and changed-length failure, nested `char4` rejection,
unchanged outputs on errors, and overlapping mutable-output rejection. The
Windows staging lane also passed allocation-failure sweeps. WSL ran the actual
generated shared image at `-O2` with ASan/UBSan/LSan, including array and
struct-array staging. On Apple Silicon macOS, the user ran a fresh compiler
build and `run_macos_package_tests.py`, including allocation-failure staging
and an optimized shared-image check, then built a separate struct-export
library and ran the C and C++ struct-and-array consumers. All passed; this
macOS run did not enable sanitizers. These focused results do not cover dynamic
nested collection handles/results, string array elements at that time, or
ownership-bearing struct results. Arbitrary struct pointers outside the
annotated `c_in`/`c_inout` forms remain unsupported.

An additional Windows x64 check with a fresh compiler build exercised the new
`c_array_out` ownership path in a generated DLL. C11 and C++11 consumers
compiled against its typed header; separate dynamically loaded C and C++
clients ran array creation, nested struct data, empty and exceptional results,
overlap rejection, wrong-context/double/stale release, a fatal call followed
by release while the context was poisoned, `MEO_BUSY` destruction with live
arrays, and final context destruction/unload. An optimized generated-image
allocation-injection probe swept failures through multi-array staging and
verified unchanged outputs and zero outstanding allocations after cleanup.
Independent Tester also ran the `c_array_out` C and C++ clients on WSL
Linux x86-64, compiling them with GCC/G++ against a Clang-built library.
Those Windows and WSL output checks were not output-specific sanitizer runs.
The earlier user-reported macOS C/C++ array checks cover the then-existing
array-parameter ABI only.
The additive array-output symbols advance generated library headers/runtime
versions to ABI `0x00020001`; frozen ABI `0x00020000` clients require the same
major and remain compatible with a library reporting the newer minor.

The string-array increment has focused Windows x64 C/C++ generated-DLL checks
and WSL Linux x86-64 C/C++ generated-shared-image checks with
ASan/UBSan/LSan, including allocation-failure sweeps. These are not an
independent review or a certification of array inputs. String array exports
report ABI `0x00020002`; mutable string-array copyback remains unsupported.

For the narrow nested int32 row increment, Independent Tester reported passing
the Windows x64 standalone package suite, including frozen clients and
allocation sweeps; WSL Linux x86-64 package checks using GCC/Clang, nested
C/C++ consumers, and an allocation probe with ASan/UBSan/LSan; and macOS
arm64 package checks and nested C/C++ consumers and allocation probe with
ASan/UBSan (LSan disabled). These are focused results, not full platform
suites or proof of leak freedom. See the
[nested export contract](../../language/syntax.md#c-library-exports) and its
[fixtures](../../../tests/fixtures/c_export_nested.meo).

The earlier optimized regression for ordinary locals across caught exceptions
has been addressed for eligible unmanaged bindings by using durable generated
frame storage. The updated staging fixture verifies caught and nested-catch
local values in an actual `-O2` shared image; the WSL sanitizer run also covers
that image. This is focused evidence, not proof for every managed value or
exception-unwinding path.

Earlier focused details remain useful context: on WSL Linux with Clang/LLD
21.1.8, native library/provider checks passed with 22 allocation-failure
cases, and the baseline `native_struct_integer_tests.py` passed across the
three platforms. The specific counts and harness scopes differ between runs;
none establishes cross-platform ABI certification or proves leak freedom.

### Native pointer fields in C structs

Fresh compiler builds on Windows x64 (bundled Clang/MinGW), WSL Linux x86-64
(Clang/LLD with GCC probes), and native Apple Silicon macOS (Apple Clang)
passed `native_struct_pointer_tests.py`, `native_struct_tests.py`,
`native_struct_c_integer_tests.py`, `native_struct_char4_tests.py`, and
`native_struct_value_tests.py`. Each platform's native-header harness also
passed; the macOS run did not enable optional `--lld` checks.
The pointer fixture checks actual `void *` and `const void *` header member
types and mismatches, null and non-null reads and writes, repeated aliased
`c_in`/`c_inout` borrows, and rejection of unsafe pointer conversions and
ordinary class/struct pointer fields. It checks temporary-file cleanup, not
a pointer-field-specific allocation-failure sweep. Header harness allocation
probes cover their own paths. These are focused results, not full-suite
passes, a leak-freedom proof, or C ABI certification. Other targets were not
tested in this run.

### Borrowed `cstring` fields in C structs

Fresh Windows x64, WSL Linux x86-64, and native Apple Silicon macOS compiler
builds passed `tests/fixtures/native_struct_cstring_tests.py` and each
platform's native-header harness. The fixture accepts the exact C
`const char *` field and rejects `char *`, `const void *`, `void *`, and
`const unsigned char *`; it also rejects redundant `cstring?` and use as an
ordinary managed field. It checks default/null values, preservation of the
`NativeConstPtr` value, a bounded UTF-8 copy from provider storage with static
lifetime, and repeated aliased `c_in`/`c_inout` calls that update the field.
The fixture compiles its C provider directly into its test executable; it does
not test a cstring-field provider delivered as a package archive or dylib.

The bounded-copy runtime behavior was separately checked by
`native_borrowed_string_tests.py` on all three platforms, including null,
unterminated and invalid UTF-8 data, unsafe/type rejections, borrowed lifetime,
and 19 injected allocation failures. The field-specific fixture itself has no
allocation-failure sweep. Windows used bundled Clang/MinGW and
`native_header_tests.py` with the harness-managed Clang configuration;
WSL Ubuntu x86-64 used Clang/LLD 21.1.8 with GCC probes and
`run_linux_native_header_tests.py`; native Apple Silicon macOS 27.2.1 used
Apple Clang 21.0.0 and `run_macos_native_headers_tests.py` (without optional
`--lld` checks). The Windows compiler used bundled Clang 23.1.5/MinGW.
These focused checks are not full-suite passes, C ABI certification, or proof
of leak freedom.

External native declarations have mappings for non-null fixed-width integers,
`bool` as C `_Bool`, and `float32`/`float64` as C `float`/`double`;
and non-null `char4` as C `uint32_t`. Standalone-library exports support
fixed-width integers and `char4`, with exported `bool` using C `_Bool` under
ABI major 2. This export ABI change does not alter imported external `bool`
semantics. The checks above do not establish every mapping or target ABI. See
[external declaration behavior](../../language/syntax.md#initial-c-interoperability-milestone)
and the [C library export contract](../../language/syntax.md#c-library-exports).

Focused `char4` checks cover non-null external parameters/results as C
`uint32_t`, valid scalar round trips, mismatched header types, and nullable
declaration rejection. An invalid external result in an application triggers
fatal cleanup and the diagnostic `MEO invalid Unicode scalar from native
function`; when reached inside an exported-library call it returns
`MEO_FATAL`, performs cleanup, and poisons that context. Persistent exported
library tests also verify that invalid C arguments return
`MEO_INVALID_ARGUMENT` before Meo is entered, preserving result and error
outputs and allowing subsequent context use. These focused checks are not ABI
certification. Nullable `char4` boundaries remain unsupported.

Fresh focused runs of `native_struct_char4_tests.py`,
`native_struct_integer_tests.py`, and the platform native-header harness
passed on Windows x86-64, WSL Linux x86-64, and native Apple Silicon macOS.
The char4 fixture checks `uint32_t` fields, multiple and duplicate mutable
borrows, invalid scalars, fatal cleanup, allocation failures, and library
output preservation, poisoned contexts, and exact resource release counts.
The library test uses a COFF archive and DLL on Windows, an archive and `.so`
on Linux, and a provider dylib and `liblib.dylib` on macOS. The macOS header
harness was run without its optional `--lld` checks. These focused results
are not full-suite passes or ABI certification.

Scoped `extern "C" struct` fields now also accept Meo fixed-width signed and
unsigned integers mapped to the matching C `intN_t`/`uintN_t`, and `bool`
mapped to `_Bool`, alongside the existing `c_int`, `float32`, and `float64`
fields. The baseline fixed-width/bool field fixture passed on Windows, WSL
Linux x86-64 with Clang/LLD 21.1.8, and native Apple Silicon macOS. Linux
native-header coverage also passed including 11 allocation-failure cases;
separate Linux scratch probes confirmed negative constructor and assignment
checks and two allocation-failure cleanup cases.

The fixture was then expanded with persistent-constructor and
persistent-assignment owner checks, nullable-field rejection cases, and an
allocation sweep. This expanded fixture passed on fresh builds for Windows,
WSL Linux x86-64, and native Apple Silicon macOS. In each run, injected
allocation failures at attempts 1–4 were followed by success at attempt 5;
the sweep also exercised a failure after the native call. For that Linux
fixture, Clang used its default linker; the compiler itself was built with
Clang/LLD. The later exact-exit-status assertion was also verified on all
three platforms in the fresh runs above. These checks are not cross-platform
ABI certification or proof of leak freedom. See the
[scoped struct contract](../../language/syntax.md#scoped-pointers-to-c-structs)
for validation and native-code obligations.

### Borrowed scalar results

The supplied final-verification report states that fresh Windows x64 compiler
builds passed `external_declaration_tests.py` and
`native_scalar_pointer_tests.py`, and fresh WSL Linux x86-64 and Apple Silicon
macOS builds passed their full native-header harnesses. The fixtures cover
null versus zero, scalar and alias limits, const and mutable signatures,
header mismatches, argument order, copies from staged scalar arguments and
temporary strings, invalid `char4`, fatal cleanup, allocation-failure sweeps,
and library context poisoning. Wider-than-64-bit limits were simulated, not
tested on a real wider target. Full platform suites were not run. These are
focused results, not C ABI certification; exact invocation details for this
final verification were not supplied. The established harness commands and
prerequisites are in the [root README](../../../README.md).
See the [result contract](../../language/syntax.md#borrowed-scalar-results) for
native lifetime and ownership obligations.

### Typed arrays, opaque pointers, and owned outputs

The current worktree has focused native fixtures for typed arrays,
type-erased pointers, and owned `T **` outputs. The typed-array suite checks
signed/unsigned fixed-width values, `float32`, `float64`, `char4`, `bool`, and
the 17 C integer aliases; staging and mutable copyback use exact C types.
Optional array parameters cover `null`, present-empty lists/buffers,
present-empty identity, bounds, and native non-retention. Header-backed native
struct arrays cover nested layout validation and char4 validation.

The opaque-pointer fixture checks `c_ptr T` and `const c_ptr T` results,
pointer identity, mutable/const pointer-to-pointer slots (including outer
slot-const qualification), multi-level const, opaque incomplete C tags, exact
native-header types, and unsafe `copyToBuffer`/`copyFromBuffer` operations.
Copy tests cover exact half-open ranges, NULL only with zero count, invalid
negative/overflowing/out-of-range arguments, overlap-safe behavior, and an
exception from an argument expression before any copy. Invalid ranges and
NULL with nonzero count take fatal cleanup rather than a catchable exception.
The fixture does not verify the caller's actual pointee type, pointee
contents, readable/writable bounds, or native lifetime after type erasure;
those remain unsafe caller obligations.

The owned-output fixture checks pre-registration, NULL and present handles,
matching typed release functions, duplicate-owner guards, multiple distinct
outputs, and once-only releases. It checks that status is returned unchanged
and ownership is registered on success and error status, and that all distinct
owned outputs are registered before later native conversion/copyback failure.
It also exercises exception/fatal cleanup and context poisoning. The binding
contract requires every C return path to leave each output NULL or a unique
handle matching the registered release; Meo does not assume C releases an
output on error. These checks preserve the explicit restriction against
general ownership transfer and `detach`; API-specific `NativeResource`
transfer policies are documented and tested separately above.

Native-header harnesses and 32-bit/real-wider-than-64-bit coverage remain
platform- and target-specific limitations; no full suite or ABI certification
is claimed. These fixtures provide focused evidence only; exact invocations
are recorded per platform below where independently verified.

### Conditional owned outputs

The owned-output fixture exercises independently predicated outputs for bool,
integer zero/nonzero and exact literal equality/inequality, and pointer
nullness. It checks matching and nonmatching slots (including deliberately
invalid nonmatching values), const output typing, aliases, owned factory
results, transfer interaction, fatal validation, and allocation-failure
cleanup. Matching outputs are registered immediately upon native return,
before fallible post-call work;
nonmatching slots are not read or included in alias checks. Existing
unconditional `c_owned_out` behavior remains separately exercised.

Focused Windows and WSL Linux x86-64 compiler builds passed
`native_owned_out_tests.py` and `native_transfer_outputs_tests.py`; the WSL
`native_transfer_outputs_tests.py --asan` run also passed. Its ASan probe is
limited to selected real-allocation library cases, not the complete test
matrix or all ownership paths. A fresh Apple Silicon macOS 27.2.1 compiler build
passed both fixtures using Apple Clang. That validation ran from an isolated
temporary copy with:

```sh
python3 scripts/build.py --clang /usr/bin/clang --output /tmp/meo-cond-owned-ZCJ1cU/meoc
python3 tests/fixtures/native_owned_out_tests.py --compiler /tmp/meo-cond-owned-ZCJ1cU/meoc --cc /usr/bin/clang
python3 tests/fixtures/native_transfer_outputs_tests.py --compiler /tmp/meo-cond-owned-ZCJ1cU/meoc --cc /usr/bin/clang
```

The temporary copy and build output were removed after the checks. The macOS
compiler build emitted warnings; both fixtures passed. These are
focused checks, not full platform suites, macOS ASan coverage, C ABI
certification, or proof of leak freedom.

### Scalar pointer borrows

Fresh Windows x64, WSL Linux x86-64, and Apple Silicon macOS compiler builds
passed `native_scalar_pointer_tests.py`. The fixture covers fixed-width signed
and unsigned values, `float32`/`float64`, `char4`, staged C `_Bool`, and all 17
staged C integer aliases; repeated-address alias identity; exact C pointee and
const-qualified header signatures (including rejection of `uint8_t *` for
`_Bool *`); rejected nullable, mismatched and non-local arguments; and rejection
of incompatible native pointee types borrowing one local. Alias borrows use
matching `int64`/`uint64` locals, target input-range checks, checked output
conversion and once-per-call mutable copyback. Tests also cover argument
evaluation before staging, void/value/struct-result calls, native resource
factories, post-call invalid-`char4` rejection, allocation failures, fatal
cleanup/resource release, output preservation and poisoned library contexts.
This verifies the focused `c_in`/`c_inout` scalar subset, not the complete C ABI.

The follow-up widening of matching non-null locals to nullable scalar pointer
parameters was checked separately on Windows with the updated scalar pointer
fixture. It covers both parameter orders, mixed const/mutable borrows, shared
identity, staged aliases and bool, validation and cleanup. This follow-up has
not yet been verified on Linux or macOS.

On 2026-12-17, fresh builds passed all five focused fixtures on each host:
`native_scalar_pointer_tests.py`, `native_integer_tests.py`,
`external_declaration_tests.py` (57 cases plus module checks),
`native_struct_char4_tests.py`, and `native_struct_value_tests.py`.
Windows x64 used bundled Clang 23.1.5/MinGW; WSL Linux x86-64 used Clang/LLD
21.1.8 and GCC 15.2.0 for the explicit C fixtures; the authorized native Apple
Silicon Mac used Apple Clang 21.0.0 on macOS 27.2.1. No source or test files
were edited for these runs.

Build commands were `python scripts/build.py` on Windows and
`python3 scripts/build.py --clang /usr/bin/clang --output <unique-scratch>/meoc`
on Linux and macOS. For each of the four C fixtures, run
`python tests/fixtures/<name>_tests.py --compiler <fresh-compiler> --cc <cc>`
(use `python3` on Linux/macOS); the declaration fixture takes only
`--compiler <fresh-compiler>`, not `--cc`. Linux/macOS used
`MEO_CLANG=/usr/bin/clang`. Windows used the bundled Clang; its header/probe
run installed and restored the harness helper's temporary GNU-target,
MinGW-sysroot and LLD configuration.

All three platform native-header harnesses passed as well:
Windows `native_header_tests.py --compiler <fresh> --cc <clang> --clang <clang> --sysroot <mingw>`
(13 rejection cases);
Linux `run_linux_native_header_tests.py --compiler <fresh> --clang /usr/bin/clang --cc /usr/bin/gcc`
(11 allocation failures, including registered integer/struct/scalar dependencies);
and macOS `run_macos_native_headers_tests.py --compiler <fresh> --cc /usr/bin/clang --reference-cc /usr/bin/clang`
(native-header/provider/dylib checks and registered fixtures).
The macOS optional `--lld` checks and all full platform suites were not run.
No 32-bit or real wider-than-64-bit target was tested. Native code still must
honor constness and non-retention; staged copyback is not transactional, and
fatal conversion does not undo native side effects. See the
[exact implemented contract](../../language/syntax.md#scoped-pointers-to-scalar-values).

Earlier fixed-storage pointer verification (before staged bool/alias support)
is retained below as historical focused evidence:

On Windows, a fresh build with
`python .\scripts\build.py --llvm-root .\dist --output-dir .\dist` passed `native_struct_tests.py`,
`native_scalar_pointer_tests.py`, `native_struct_value_tests.py`,
`native_struct_char4_tests.py`, `native_struct_c_integer_tests.py`, and
`native_struct_integer_tests.py`. `native_header_tests.py` also passed with the
bundled Clang's temporary GNU-target configuration and reported 11 rejection
cases.

On WSL Linux x86-64, a fresh build using Clang 21.1.8 passed those same six
fixtures. `run_linux_native_header_tests.py` passed, including 11 allocation
failures, and reran its native integer/struct/scalar-pointer dependencies.

On Apple Silicon macOS, a fresh Apple Clang build passed
`native_struct_tests.py`, `native_struct_value_tests.py`,
`native_scalar_pointer_tests.py`, `native_struct_char4_tests.py`,
`native_struct_c_integer_tests.py`, and `native_struct_integer_tests.py`.
The native-struct application package now checks `process.argumentCount()`
on macOS as well as Windows and Linux. The library test loads the bundle,
calls its exported value function and destroys the context. The fixture uses dylib providers on macOS. The
`run_macos_native_headers_tests.py` harness also passed native-header,
provider, dylib, and registered scalar-pointer checks; it was run without
optional `--lld` checks. macOS static archive linking remains unsupported.

No full platform suite was run for this verification. Windows, Linux, and
macOS support remains experimental and these focused checks are not ABI
certification. Nullable scalar `c_in`/`c_inout` parameters are implemented
and tested on those three hosts. The supported typed-array elements include
fixed-width integers, floats, `char4`, bool, all 17 C aliases, and
header-backed native structs; only `uint8[]` also accepts `NativeBuffer`.
Bool and aliases use staged exact-C-type storage; compatible array borrows
preserve identity and empty lists supply non-NULL pointers. Explicit `c_ptr T`
results and pointer slots, including opaque incomplete tags, are also
implemented. These declared opaque pointer forms do not add arbitrary
dereferencing or pointer arithmetic. See the [typed array contract](../../language/syntax.md#typed-byte-array-pointers)
and [opaque pointer contract](../../language/syntax.md#native-opaque-pointer-types).

Fresh compiler builds on Windows x64, WSL Linux x86-64, and Apple Silicon
macOS passed `native_buffer_tests.py` and `native_struct_char4_tests.py`.
The latter includes mutable `char4[]` validation, aliasing, empty lists,
factory ownership, allocation failures, and library fatal-context checks.
These focused runs do not establish ABI certification or leak freedom.
