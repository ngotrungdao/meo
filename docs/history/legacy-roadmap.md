# Roadmap and open issues

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../guides/installation.md); current language rules start at the [language specification](../language/specification.md). Paths or commands below are historical.

The following sections retain implemented, partial, and planned features from
the corrected specification. Status is a snapshot, not a release guarantee;
verify implementation details against current code and tests. Incomplete
designs and approval gates are retained for future work.

## 16. Implementation roadmap

Status labels describe the current compiler implementation, not the completeness of the design or a release guarantee. The examples and tests under `examples/` and `tests/` define the behavior currently exercised.

1. **Implemented:** Lexer, parser, AST, C generator and Clang/LLVM compile/run pipeline.
2. **Implemented:** The Meo primitive types, variables, functions, control flow, checked lowering and native executable output. The primitive conversion/parsing subset and `char4` behavior are summarized in [types and values](../language/types.md#5-values-and-type-system); cross-platform verification for the recently added widths and `char4` remains limited as noted in [platform support](../architecture/platform-support.md).
3. **Implemented:** Structs, strings, V1 enums and flags.
4. **Implemented:** Classes, single ownership, weak references and embedding.
5. **Partial:** Automatic scope cleanup and allocation-failure behavior have test coverage. The allocation probe tracks live blocks and requested bytes, rejects unknown/double frees, checks for zero tracked allocations at process exit, and self-tests leak detection. Custom exception values, typed/universal catches, rethrow, cleanup during unwinding, and `finally` are implemented; built-in runtime faults and out-of-memory remain uncatchable. This is not a formal memory-safety proof.
6. **Partial:** Collections, generics, interfaces, inheritance, and documented switch patterns are implemented. Generic functions and methods support `value`, `object`, `unmanaged`, `numeric`, `integer`, `hashable`, and named class/interface constraints within the documented type subset; constraints can be combined with `&`. Generic methods work on classes, structs, and interfaces, including generic types; class generic methods cannot be declared virtual, abstract, or override. Generic interfaces support invariant `value`, `hashable`, `object`, and named class/interface specializations, and classes can extend specialized generic classes, including abstract ones. Static `List`, `Map`, and `Set` roots support normal collection operations and shutdown cleanup, with allocation-failure tests. Direct inheritance from a type parameter and collection/extractor patterns remain unsupported.
7. **Partial:** Stackful tasks and isolate-local atomic blocks are implemented.
8. **Implemented for executables:** Pinned isolates and typed channels.
9. **Partial:** Experimental C interoperability supports source-file and package
   builds on Windows and Linux, local packages on macOS, and Linux-hosted
   Android targets. Standalone library packages can produce C headers and
   shared libraries on Windows, Linux, and Apple Silicon macOS. External
   declarations map non-null fixed-width integers to matching C
   `intN_t`/`uintN_t`, `bool` to `_Bool`, `float32`/`float64` to
   `float`/`double`, and non-null `char4` to `uint32_t`. Imported external
   parameters also support call-scoped `c_in`/`c_inout` pointers to fixed-width
   signed/unsigned integers, `float32`, `float64`, `char4`, `bool`, and all 17
   C integer aliases. Exact pointee types and constness are header-checked.
   Fixed-width integer, float, and `char4` borrows use actual local storage;
   bool and aliases use exact-C-type staging, target-range checks, and
   once-per-call mutable copyback. Repeated same-type borrows share an address;
   incompatible native types for one local are rejected. Alias borrows require
   matching `int64`/`uint64` locals. Imported `c_borrow` scalar results copy
   nullable C pointers immediately into nullable Meo scalars, including
   `int64?`/`uint64?` for the aliases; the pointer does not escape or transfer
   ownership. The copy precedes copyback and temporary cleanup; see the
   [contract](../language/syntax.md#borrowed-scalar-results). Nullable scalar
   `c_in`/`c_inout` arguments are implemented: `null` passes `NULL`, nullable
   locals use call-scoped staging, and copyback does not change presence.
   Typed array parameters borrow strong lists of fixed-width integers, floats,
   `char4`, bool, all 17 C aliases, or already-defined header-backed native
   structs; only `uint8[]` also accepts `NativeBuffer`. Bool and C aliases use
   staged exact-C-type storage with checked conversion and mutable copyback;
   typed scalar and native-struct arrays use matching typed storage. Lengths
   are separate. Optional `[]?` distinguishes `null` (NULL pointer) from
   present-empty storage (non-NULL pointer, zero count); compatible repeated
   borrows of one list preserve identity. Mutable char4 values and native
   struct char4 fields are validated after calls. See the
   [typed array contract](../language/syntax.md#typed-byte-array-pointers).
   Imported C calls also accept [read-only string arrays](../language/syntax.md#read-only-string-arrays):
   flat NUL-terminated vectors or recursive UTF-8 views. Windows and WSL Linux
   passed the focused calls and cleanup checks; optimized Linux ASan/UBSan
   with leak detection passed 27 injected allocation failures. The broader
   native-buffer suite still fails at the first int32 allocation injection
   on both hosts, also reproduced on the unmodified baseline.
   Separately, standalone C library exports support `c_array List<T>` and
   `c_array_inout List<T>` pointer-plus-`size_t` parameters for fixed-width
   numeric values, bool, char4, and unmanaged structs (including nested
   unmanaged structs). Inputs are copied into Meo-owned lists; mutable
   copyback is staged and requires an unchanged length. The caller retains
   ownership of its memory. Owned typed array outputs, immutable string
   array inputs/owned outputs, and borrowed inputs/owned outputs for
   `List<embed List<int32>>` are also supported. Borrowed inputs and owned
   outputs extend to maps, sets and mixed owned collections. Mutable string
   or nested arrays are not included. See the
   [C library export contract](../language/syntax.md#c-library-exports).
   Explicit `c_ptr T` and `const c_ptr T` results and pointer slots support
   typed but type-erased non-owning addresses, with separately qualified
   outer slot and inner pointee constness. Nullable slots distinguish a NULL
   outer pointer from a NULL inner pointer. Incomplete `extern "C" struct`
   tags are pointer-only. These features do not add dereferencing, provenance,
   ownership, or lifetime guarantees; arbitrary pointer arithmetic and
   dereference remain unsupported.
   `c_owned_out T` slots acquire NULL or unique typed native outputs on every
   return, independently of status, into matching initially closed
   `NativeResource` locals. General ownership transfer and detach remain
   prohibited. The [native pointer contract](../language/syntax.md#native-opaque-pointer-types)
   and [owned output contract](../language/syntax.md#owned-native-output-slots)
   define the details and caller obligations. Conditional owned-output forms
   independently predicate each output on the exact raw bool, integer
   (including equality/inequality to a literal), or pointer result. A matching
   slot is acquired immediately; on mismatch Meo does not read or acquire
   ownership from that slot, and C retains or releases anything it wrote.
   Existing unconditional `c_owned_out` behavior is unchanged.
   Explicit native ownership transfer supports API-specific boolean, integer
   (including equality/inequality to a literal), pointer-nullness, and
   unconditional policies, including multiple transfer parameters in one call.
   The binding author, not the compiler, defines when C takes ownership. See the
   [implemented contract](../language/syntax.md#conditional-native-ownership-transfer-pilot).
   The predecessor allowed one explicitly `transfer`-marked
   `NativeResource` parameter per call alongside other parameters, including
   owned outputs, with `c_take_if_true`, `c_take_if_false`, `c_take_always`,
   `c_take_if_zero`, `c_take_if_nonzero`, `c_take_if_null`, and
   `c_take_if_nonnull` policies. Earlier focused transfer, resource,
   owned-output, and
   external-declaration checks were reported passing on Windows x64, WSL Linux
   x86-64, and Apple Silicon macOS. Linux and macOS native-header suite passes
   were also reported separately for those checks; they do not show that the
   later combined transfer-plus-owned-output fixture was included. That
   combined fixture was separately user-reported passing on Linux with
   `--asan` and on macOS. These historical reports do not cover the current
   multiple-transfer policies and were not independently verified here.
   For the earlier multiple-transfer changes, fresh Windows-focused runs of
   `native_transfer_tests.py`, `native_transfer_outputs_tests.py`,
   `native_resource_tests.py`, `native_owned_out_tests.py`, and
   `external_declaration_tests.py` passed. On WSL2 Linux x86-64, both transfer
   fixtures passed with `--asan` using a fresh Clang/LLD compiler and GCC
   probes. ASan covers the combined fixture's real-allocation library cases,
   including multiple transfers, and selected single-transfer immediate-free
   cases in the transfer fixture, not the entire transfer matrix. The user
   reported that a fresh Apple Silicon macOS build and `native_transfer_tests.py`
   passed, including its combined transfer-and-owned-output fixture. This
   macOS result was not independently verified here. The later literal-predicate
   changes passed the focused transfer fixture on Windows, WSL Linux with
   `--asan`, and Apple Silicon macOS. Windows also passed the combined
   owned-output fixture, resource tests, and external-declaration tests.
   ASan coverage remains limited to the fixture's selected probes, not its
   entire test matrix.
   The conditional owned-output forms passed `native_owned_out_tests.py` and
   `native_transfer_outputs_tests.py` on Windows and WSL Linux; the WSL
   `--asan` run covers selected probes only. A fresh macOS compiler build and
   both focused fixtures also passed on Apple Silicon. See the platform
   [transfer evidence](../records/platform/native-runtime-and-abi.md#conditional-native-ownership-transfer-pilot)
   and [conditional-output evidence](../records/platform/native-runtime-and-abi.md#conditional-owned-outputs)
   for exact macOS commands and limitations.
   These are focused checks, not full platform-suite runs or proof of leak
   freedom. See
   [platform evidence](../records/platform/native-runtime-and-abi.md#conditional-native-ownership-transfer-pilot).
   Borrowed `cstring`/C `const char *` returns map to nullable `NativeConstPtr`;
   `copyUtf8Z` inside `unsafe` makes an explicitly bounded independent string
   copy. Const pointers cannot feed mutable C `void *` parameters.
   `c_owned` scalar and complete/incomplete native-struct pointers can be held
   in a `NativeResource` with an exact matching typed release; typed
   `c_in`/`c_inout` borrows are supported. Automatic string conversion remains
   unsupported.
   Mutable borrowed `char4` is checked after the call, with application fatal cleanup
   or library `MEO_FATAL` and context poisoning. Library exports support those
   fixed-width integers, `char4`, and `bool` as C `_Bool` (`meo_bool` in the
   generated header, C++ `bool`). ABI version `0x00020000` (major 2.0)
   intentionally breaks compatibility with major-1 exports that
   represented `bool` as `uint8_t`; generated headers reject mixed major
   versions and dynamic clients must check the library version. The current
   ABI minor is 1 after the additive owned typed-array API; string-array
   exports use minor 2. Imported
   external `bool` remains C `_Bool` as before. A C-provided `char4` result is
   scalar-validated after the native call: invalid results trigger fatal cleanup
   in generated applications, and return `MEO_FATAL` while poisoning the context
   if reached inside an exported-library call. C library export arguments reject
   invalid scalars with `MEO_INVALID_ARGUMENT` before entering Meo, preserving outputs
   and error state and leaving the context reusable. Scoped C struct fields
   support fixed-width integer types and `bool` with corresponding C members, in
   addition to the 17 C integer aliases, `float32`, `float64`, and non-null `char4` as
   `uint32_t`. Already-defined native C structs can also be embedded as
   by-value fields and passed or returned within imported struct values.
   `char4` fields, including nested fields, of mutable borrows and returned
   values are scalar-validated after the call;
   invalid values cause application fatal cleanup or library `MEO_FATAL` and
   context poisoning.

   Focused fixed-width scalar, scalar-pointer, and struct tests plus the
   `char4` paths have been validated on Windows, WSL Linux x86-64, and Apple
   Silicon macOS. Native and package test subsets passed on all three; the
   generic `library_package_tests.py` passed on Windows and Linux, and the
   macOS native-header harness passed including 18 allocation-failure cases.
   The macOS attempt of the generic fixture failed before consumer tests
   because it expects ELF `libexports.so`; macOS exported-bool coverage instead
   passed in `run_macos_package_tests.py` as detailed in
   [platform support](../records/platform/native-runtime-and-abi.md#exported-bool-abi-v2).
   On Darwin only, `native_struct_tests.py`
   omits the unsupported `process.argumentCount()` probe while retaining its
   native-struct application package build/run and library package bundle/provider
   checks. This is a test-only adaptation, not a change to production process
   support; see
   [platform support](../records/platform/native-runtime-and-abi.md#scalar-pointer-borrows).
   Persistent invalid-`char4` cleanup and
   output-preservation checks also ran on all three after those checks. Full
   platform suites were not run for this focused verification; this is not full
   certification of C interop. The 17 C integer aliases listed in the syntax
   contract are ABI-only pseudo-types accepted for external function
   parameters/results, scoped pointer parameters, and C struct fields, with
   checked target ranges; none is a C library export type. See
   [platform support](../architecture/platform-support.md) for scope and
   limitations. Nullable primitive by-value arguments/results, callbacks,
   arbitrary exported struct-pointer forms beyond the
   annotated `c_in`/`c_inout` slice, general
   collection handles and managed struct copyback
   remain unsupported. Pointer-plus-length array parameters are supported for
   the documented primitive and unmanaged-struct subset. `c_array_out` provides
   explicitly owned typed-array outputs for that subset; `List<string>` array
   inputs and owned outputs use ABI `0x00020002`; borrowed inputs and owned
   outputs for `List<embed List<int32>>` use `0x00020003`. Borrowed maps, sets
   and additional nested inputs use `0x00020004`, with deep copying and duplicate
   rejection. Corresponding owned outputs use `0x00020005`. Direct managed
   struct parameters and results use `0x00020006`. Enum and flag values,
   nullable primitive fields and managed struct elements use `0x00020007`.
   Nullable collection items use `0x00020008`; fixed-shape nested, map,
   set or nullable item copyback uses `0x00020009`.
   Direct collection returns and
   mutable string-array copyback remain unsupported. General ownership transfer beyond the typed
   `c_owned`/`c_owned_out` contracts and the narrow explicit transfer policies,
   automatic owned-string conversion, and broader ABI types remain unsupported
   or future work. Async file reads are covered by step 6.3 below.
10. **Partial:** A Windows build and test workflow exists. A standard library, package/build system and broader developer tooling remain future work.
11. **Partial:** Explicit numeric conversions and nullable/strict string parsing now cover the fixed-width signed and unsigned integers, `float32`, `float64`, `bool` parsing, and `char4`; checked or nullable enum and flags conversions, weak upcasts, `switch` type patterns, `is` type tests, nullable or checked weak object casts, and direct-`if` smart casts are also implemented. The full Windows harness passed, including allocation-failure cases. Focused primitive and related checks passed on native Apple Silicon macOS and WSL Linux x86-64, but neither platform's full suite was run; the standard Linux CLI harness had a stale expected diagnostic and only passed its remaining cases after an in-memory expectation adjustment. See [platform support](../architecture/platform-support.md) for the exact verification scope and limitations. Broader smart-cast flow remains planned; follow the design in §5 and §8 and continue testing invalid casts, expired references, and cleanup.

**C interoperability follow-up:** Continue validating the implemented scalar mappings, scalar pointer borrows and borrowed scalar results, typed arrays, explicit `c_ptr` results/slots, `c_owned` handles, `c_owned_out` slots, explicit native transfer policies, imported C struct by-value calls, and limited unmanaged struct exports by value and through annotated `c_in`/`c_inout` pointers; expand native interoperability on Windows, Linux, and Apple Silicon macOS. Exported pointer-and-length array parameters support fixed-width numeric, bool, char4, and unmanaged struct elements, with staged `c_array_inout` copyback. Owned typed array outputs via `c_array_out` are implemented for those values (including nested unmanaged structs), with explicit per-type release and context-lifetime tracking. Immutable `List<string>` inputs and owned outputs use UTF-8 descriptors, with ABI `0x00020002` for libraries exporting these forms. Borrowed input and owned output for `List<embed List<int32>>` use ABI `0x00020003`.

ABI `0x00020004` adds borrowed map, set and mixed nested inputs. ABI `0x00020005` adds matching owned outputs with one typed release per root. Windows and WSL Linux package tests passed, including C/C++ consumers and allocation failure sweeps for successful and duplicate inputs and multi-output rollback. Optimized Linux ASan/UBSan with leak detection passed for the focused consumers and sweeps. Direct collection returns, general collection handles, string or managed struct copyback and broader ownership forms remain unimplemented. See [C ABI expansion](#c-abi-expansion) below, the [C library export contract](../language/syntax.md#c-library-exports), and the exact [platform verification scope](../architecture/platform-support.md).

The checked `c_size_t`/C `size_t` mapping uses Meo `uint64` values and preserves `SIZE_MAX` on tested 64-bit targets; this remains focused evidence, not C interop certification. The 17 C integer aliases listed in the syntax contract are implemented for external function parameters, results, scoped pointer parameters, borrowed scalar results, arrays, and C struct fields with target-header checks and target-range guards. None is an export type. A [focused C enum probe](../records/platform/native-runtime-and-abi.md#c-enum-integer-alias-probe) passed through compatible `c_int` and `c_unsigned_int` signatures on these three hosts; align Meo numeric values manually and explicitly convert results, with no automatic mapping or member-name validation. There is no generic nullable scalar FFI: `c_borrow` handles the explicit pointer-result convention, while other conventions require an API-specific wrapper/conversion. Callbacks, broader struct exports, broader ownership transfer and other ABI questions remain open. Focused non-null `char4`/C `uint32_t` paths have also been checked on Windows, Linux, and macOS, but these tests do not certify the C ABI.

**Project generation (planned):** Build a reusable project-generation package in Meo, initially providing CLI, library, and Pico 2 project templates with Meo source. A proposed command is `meoc create pico2 <path>`; syntax and template details remain open. The host compiler is currently written in C and cannot directly import a Meo package today, so compiler/tool integration requires bootstrapping; its method remains an open design.

**Embedded support (planned):** Start with Pico 2 RP2350 Arm, then plan RP2350 RISC-V and ESP32-C3/C6 as distinct SDK/board packages. These are goals, not supported-target claims.

- Provide a separate Meo Pico SDK-wrapper package, using the SDK through a small native interface, with sensor and other device packages layered above it. Share portable APIs where practical without excluding Pico-specific PIO or arbitrary device capabilities. Core language and runtime work should enable safe resource ownership, low-level pin access, and peripheral communication without embedding board-specific features or imposing unnecessary restrictions.
- Begin with GPIO input/output, then ADC, PWM, UART, I2C, SPI, interrupts, PIO, and device drivers. Account for board capabilities, pin conflicts, and electrical safety.
- Aim to deliver a ready-to-use bundled cross compiler, Pico SDK, TinyUSB, build tools, and dependencies, with offline, relocatable project builds. Include the applicable third-party license texts and notices in each distributed standalone embedded bundle and comply with their terms. Select and validate component versions and host platforms separately; availability and compatibility are not yet guaranteed.
- Validate on a physical device: the existing [USB serial test](../records/platform/pico-rp2350.md#pico-2-rp2350-feasibility-experiments) has not completed a verified run. Plan serial/debugging and test workflows, including safe device identification and complete capture.
- Continue validating Meo-to-Pico-SDK calls on the Pico 2 W, including target ABI and necessary C bridges, independent of the future Pico package. A [narrow timer-and-delay self-check](../../tests/platform/pico2_usb_serial/README.md#pico-2-w-meo-to-sdk-interop-self-check) was cross-built and copied with authorization; the user reported its repeating success pattern. This does not establish peripheral support or general ABI compatibility.
- Validate long-running 32-bit behavior, leak and allocation-failure paths, static and heap cleanup, and target threading; do not assume an OS is present. The earlier [buffer round-trip and injected-failure firmware](../../tests/platform/pico2_usb_serial/README.md#pico-2-w-historical-buffer-and-allocation-failure-firmware) was copied to a user-identified Pico 2 W; the user reported its repeating success pattern. Current [source probes](../../tests/platform/pico2_usb_serial/README.md#current-source-isolated-buffer-allocation-and-cleanup-probes) add first-allocation failure, resize-failure cleanup, and a finite repeated-lifetime batch. All three images were copied with user authorization, and the user reported each success pattern. Instrumentation covers generated-code allocations for these scenarios, not all native allocations or process shutdown.

**Project refactoring (in progress):** Reorganize the growing compiler, runtime, tests, examples, and documentation incrementally, preserving language behavior, build workflows, and memory-safety and failure-path test coverage. Compiler sources, emitted runtime fragments, scripts, vendored dependencies, and test runners now have top-level homes. Compiler core units separate module loading and built-in registration from compilation orchestration, and the command-line driver separates source loading and backend handling. Package building separates graph discovery, source loading, lockfiles, native paths, and path helpers. Native library handling separates archive and PE inspection from staging and provider validation. The frontend separates names, types, expressions, statements, switches, declarations, module and import headers, external declarations, enum numeric parsing, generic specialization, argument validation, and constraint comparison. Semantic analysis separates types, lookup, expression hints, class validation, and struct validation. C code generation now separates expression lowering, call arguments and construction, strings, methods, operators, built-in operations, callables and closures, assignments, field access, function bodies, statement control flow, bindings, jumps and exception cleanup, static properties, dispatch, class, struct and map type emission, stored-list operations, embedded-map construction, other map/set and list operations, switch lowering and validation, runtime fragments, and shared formatting and value helpers. Lowering uses a per-emission context. Semantic analysis resolves expression types without calling the C backend. Weak-return and weak-reference lifetime fixtures have moved to `tests/runtime/weak_returns` and `tests/runtime/weak_lifetime`, and named runtime cases can be run with their allocation-failure sweeps. Further compiler decomposition and test fixture, example, and documentation reorganization remain planned.

**Weak-reference returns:** Functions, methods, and callable values can return weak object references, including generic object type parameters. The returned reference remains non-owning and expires when its target is destroyed or replaced. Null and expired targets, cleanup, and allocation failures have test coverage.

**Closure follow-up:** Nested closures are implemented with the same capture and ownership rules as other closures. Static callable storage retains only a weak handle and does not extend a closure's lifetime. A single closure callable polymorphically with different type arguments remains a separate future design decision.

Generic callable aliases use concrete specializations:

```meo
import std.console { print };

alias Transform<T : value> = T Function(T);

class Labels {
    static string apply(Transform<string> v_transform, string v_input) {
        return v_transform(v_input) ?? "unavailable";
    }
}

void main() {
    string v_prefix = "Order: ";
    Transform<string> s_label = (string v_name) {
        return `${v_prefix}${v_name}`;
    };
    print(Labels.apply(s_label, "tea"));
}
```

Each specialization has a concrete signature. The closure captures `v_prefix` by value; passing its callable handle to the static method does not transfer or extend the closure owner's lifetime.

**Cross-platform follow-up (in progress):** Broader Linux support, Apple Silicon macOS, and iOS remain subject to compiler, SDK, and runtime validation. Intel macOS is deferred to day-two development:

- **Portable C compiler distribution:** The product goal is to bundle LLVM with Meo so users do not need to install a C compiler separately. The designer approved replacing TCC; compatibility with existing TCC-produced native binaries is not required. Clang/LLVM is now the production C backend on Windows, Linux, and macOS; test C probes use the Clang/LLVM toolchain. Apple Silicon macOS is the current Apple target, with Intel deferred to day two. Apple SDK and Xcode integration remain separate requirements for building and signing Apple applications.
- **iOS feasibility:** The experimental macOS source driver now has an arm64 iOS Simulator target that links against the iPhone Simulator SDK, packages an unsigned app bundle with an iOS 15.0 deployment floor, bridges UIKit lifecycle events to optional top-level Meo hooks, and links user-provided Objective-C `.m` shims through validated C headers. The smoke test passed on a local Apple Silicon Mac and the committed macOS workflow. Direct Objective-C method syntax, general native callbacks, package builds, device targets, device signing, and production iOS support remain future work. See [platform support](../records/platform/macos-backend-and-linker.md#experimental-macos-clang-backend).
- **Compiler and tooling:** Build and test tooling now uses Python to prepare for cross-platform support. Continue validating Clang-based source and package builds, executable generation, module and path handling, and build/test workflows. Python entry points alone do not provide non-Windows compiler or runtime support.
- **Linux validation:** An experimental Clang/LLD driver supports source files, local application packages and lockfiles, local modules, process arguments, exit status, child streams, and executable generation on Linux x86-64 Ubuntu WSL2. Source and local package builds validate native headers and link indexed static archives and ELF shared objects using sealed snapshots. Static providers receive final origin verification; shared providers use standard loader search and interposition rather than a runtime identity guarantee. Clang/LLD native linking and failure cleanup have passed the Linux WSL regression suites. Unsupported ELF relocation formats remain unsupported. Git dependencies and targeted updates are not available; this does not establish full Linux platform support.
- **Filesystem.** Linux WSL and macOS share synchronous file and directory operations, staged saves and descriptor cleanup. Exclusive rename requires filesystem support for `renameat2` on Linux or `renamex_np` on macOS.
- **Process:** Linux supports argument access, exit status, and child streams on tested Ubuntu WSL2. Validate other Linux configurations and implement process support on additional platforms. Preserve bounded stdin, stdout, and stderr I/O, readiness, EOF, error reporting, and deterministic cleanup of child processes, pending I/O, buffers, and OS handles.
- **Native interoperability:** Experimental Apple Silicon macOS source, application package, and standalone library package builds validate headers and dylib providers. The linker binds deferred imports to inspected provider ordinals without staging dylib snapshots; it signs and verifies the resulting Mach-O. The vulnerable snapshot path has been removed; its old flag warns and uses deferred linking. This does not pin runtime dylib identity or protect all other build files against same-user modification. Intel macOS and additional library forms remain future work. Support and validate each platform's C ABI, native library discovery and inspection, linking, headers, and resource cleanup.
  - Continue validating deferred native binding and its failure paths across supported Apple linkers and OS versions.
  - Implement and validate runtime dylib identity and interposition protection; the opt-in `--require-pinned-native-libraries` currently refuses native-library builds instead of claiming a guarantee.
  - Extend macOS static-library support beyond in-memory `--emit-c` validation to linking, without weakening snapshot safety.
- <a id="c-abi-expansion"></a>**C ABI expansion:** Prioritize broader C interoperability without requiring a shim for common APIs:
  Structs, arrays, and other collection interfaces for C consumers of Meo libraries
  would provide a practical foundation, not complete C interoperability. Callbacks,
  unions, function pointers, and other advanced cases remain future work.
  1. **Scalars and enums:** External declarations map non-null fixed-width signed and unsigned integers to their corresponding C `intN_t`/`uintN_t` types, `bool` to C `_Bool`, `float32`/`float64` to `float`/`double`, and non-null `char4` to C `uint32_t` containing a Unicode scalar. Standalone-library exports support the fixed-width integers and `char4`, and exported `bool` uses C `_Bool` (`meo_bool` in the generated header, C++ `bool`). Export ABI version `0x00020000` (major 2) intentionally breaks compatibility with the earlier `uint8_t` bool representation; headers reject mixed major versions and dynamically loaded libraries must pass the runtime version check. Imported external `bool` remains C `_Bool`. The 17 C integer pseudo-types listed in the syntax contract are implemented for external function parameters, results, and C struct fields with C type checks and target-range guards; none is a library-export type. Focused scalar and alias paths have been checked on Windows x86-64, WSL Linux x86-64, and Apple Silicon macOS; these are not full-suite passes or C ABI certification. No 32-bit or real greater-than-64-bit target was tested; width-guard tests simulate limits beyond the mapped Meo `int64`/`uint64` ranges, with guard gaps noted in the syntax contract. Direct nullable primitive arguments/results are outside the C ABI scope; the explicit `c_borrow` result handles nullable pointers by immediate scalar copy. Other C optionality conventions require an API-specific wrapper/conversion. No universal generated option struct is planned. C enum representations and their conversions still require target-header and compiler validation.
  The intended runtime ABI contract preserves existing ABI behavior
  within a major, but does not freeze application-specific exports: library
  developers can change their own names, signatures, and behavior separately.
  Frozen C and C++ clients in `tests/fixtures/abi_v2` provide a representative
  major-2 baseline, not a guarantee for every signature or platform; ABI
  stability remains experimental. See the
  [focused baseline evidence](../records/platform/native-runtime-and-abi.md#exported-bool-abi-v2).
  2. **Pointers and strings:** Implemented forms include opaque `NativePtr`, byte buffers and bounded unsafe copies, scoped C struct borrows, scalar `c_in`/`c_inout` borrows, typed scalar/alias/native-struct array parameters, `c_array_out List<T>` owned outputs for supported primitive and struct elements, immutable `List<string>` array input and owned output, `List<embed List<int32>>` borrowed input and owned output, `c_ptr T` results and pointer-to-pointer slots, opaque incomplete C tags, `c_owned` typed scalar/struct handles, `c_owned_out T` outputs, and [borrowed scalar results](../language/syntax.md#borrowed-scalar-results). Owned array descriptors require exactly-once release with the matching function from the same library and live context. String arrays use ABI `0x00020002`, nested int32 rows use `0x00020003`, and maps, sets and additional nested collections use `0x00020004` for borrowed input and `0x00020005` for owned output; details and unsupported combinations are in the [export contract](../language/syntax.md#c-library-exports). Direct collection returns, mutable string-array copyback and general collection handles remain unsupported. See the [staging and copyback limits](../language/syntax.md#scoped-pointers-to-scalar-values), [typed array and pointer contracts](../language/syntax.md#typed-byte-array-pointers), [opaque pointer contract](../language/syntax.md#native-opaque-pointer-types), and [owned output contract](../language/syntax.md#owned-native-output-slots). Borrowed `const char *` returns and bounded `copyUtf8Z` copies are implemented; `cstring` fields in imported C structs are supported as borrowed `NativeConstPtr`, with exact header checking and no automatic copy or ownership. `cstring` parameters remain call-scoped copies. Arbitrary dereferencing, pointer arithmetic, and additional typed forms remain unsupported until their constness, nullability, bounds, and lifetime contracts are specified. General owned-string conversion remains future work.
     Bounded strong-local `NativeView` byte descriptors now support checked
     buffer ranges and unsafe resource extent/lifetime contracts, including
     const reads and fatal invalidation checks. See the
     [bounded view contract](../language/syntax.md#bounded-native-views).
     General Stage 3 ownership moves and broader status-returning releases
     remain incomplete. The `c_int` / `c_release_if_nonzero` release slice is
     implemented; see the [status-release contract](../language/syntax.md#status-returning-releases).
     The restricted `NativeResource` pilot supports local-to-local moves,
     typed internal returns, and owning instance fields; it is not general
     managed-object reparenting or host-language resource-handle exposure.
  3. **Callbacks:** Design C function-pointer adapters, synchronous and retained callback lifetimes, thread behavior, error boundaries, unregistration, and cleanup before implementation.
  4. **Structs and unions:** Imported functions now accept and return the limited header-backed C structs by value, including nested native C struct fields; focused tests cover Windows x64, WSL Linux x86-64, and Apple Silicon macOS, not ABI certification. Library exports separately support non-empty unmanaged Meo structs by value, copy-in `c_in`, or copy-in-out `c_inout` pointer with fixed-width numeric, bool, char4 and recursively supported struct fields.

     Direct managed struct exports support borrowed value or `c_in` inputs and owned results with nested values, strings and owned collection fields. ABI `0x00020006` preserves collection presence and uses a single typed release per result. Windows and WSL Linux C/C++ package tests passed. Optimized Linux ASan/UBSan with leak detection passed the focused consumers and 58 injected allocation failures.

     ABI `0x00020007` adds checked enums and flags, nullable primitive fields and managed structs in lists, maps and sets. Windows and WSL Linux package tests passed, including frozen clients. Optimized Linux ASan/UBSan with leak detection passed the focused C/C++ consumers and 81 injected allocation failures (57 school snapshots and 24 student lists). Managed copyback, recursive view cycles and reference identity remain outside this scope.

     ABI `0x00020008` adds nullable value leaves in borrowed and owned collections, including map keys and set elements. Windows and WSL Linux package suites passed. Optimized Linux ASan/UBSan with leak detection passed the focused C/C++ consumers and 74 injected failures (45 batch snapshots and 29 two-list calls). Duplicate nulls, ignored absent payloads and rollback are covered.

     ABI `0x00020009` adds fixed-shape `c_array_inout` for nested lists, maps, sets and nullable unmanaged values. Map keys and order are fixed; set members can change at constant size. Windows and WSL Linux C/C++ package suites passed, including overlap rejection, shape and order checks, exceptions and mixed-output rollback. Optimized Linux ASan/UBSan with leak detection passed the focused consumers and 45 injected allocation failures.

     Broader verification also passed on Apple Silicon macOS: optimized ASan/UBSan C/C++ consumers and allocation sweeps for borrowed and owned collections, managed structs, nullable values and fixed-shape copyback. These tests linked the generated C image into the consumers; macOS LSan and a full macOS package compatibility suite were not run. The same six focused fixtures passed optimized ASan/UBSan/LSan on WSL Linux using `tests/harness/run_c_collection_sanitizers.py`. Frozen ABI-v2 C/C++ clients also passed the shared-image sanitizer harness on macOS and Linux and its non-sanitized Windows lane. A fault-injection regression verifies that invalid staged fields in flat struct-array copyback fail without publishing any output.

     The full native-buffer suite passed on Windows, WSL Linux and Apple Silicon macOS after restoring the missing exception-storage allocation diagnostic. The first injected failure in the int32 fixture was the exception frame, before list construction. The independent review also found that rejected collection calls cleared the previous exception. Regression tests now cover preserving it across overlapping buffers and duplicate map keys, then clearing it on an accepted call.

     Apple Clang on the tested Mac rejected standalone LSan and its ASan runtime rejected `detect_leaks=1`. As a separate check, `tests/harness/run_c_collection_sanitizers.py --apple-leaks` ran `/usr/bin/leaks` at exit on all six allocation probes and their C and C++ consumers. All 18 reported zero leaks. A deliberate leak was detected in a separate control. The tool warned about restricted process visibility; this is not LSan coverage.

     C structs support inherently nullable, non-owning `NativePtr`/`void *`, `NativeConstPtr`/`const void *`, and borrowed `cstring`/`const char *` fields (the latter exposed as `NativeConstPtr`); the user is responsible for lifetimes, bounds, and release, with no automatic string copy or ownership. Ordinary struct and class fields still reject native pointer types. Expand the limited fields to other pointer types; nullable value fields remain unsupported. Non-null `char4` fields, including nested fields, use C `uint32_t` and are checked after mutable borrows and on returned struct values. Separately design unions, bitfields, and other layouts, and validate additional targets and backends. A [historical Linux x86-64 probe](../records/platform/linux-and-android.md#linux-x86-64-c-struct-abi-probe) found a TinyCC/GCC mismatch for mixed integer/floating-point structs passed by value.

  Preserve the existing unsafe boundary and validate target ABI and headers. Test range boundaries, aliasing, allocation and registration failures, and exactly-once cleanup; do not assume arbitrary native code honors its ownership contract. Additional syntax requires approval. See the [C ABI expansion plan](../language/io-and-native.md#c-abi-expansion-design-and-validation-plan).
- **Runtime validation:** Exercise generated C and core language behavior, console input/output, UTF-8 handling, static initialization, exceptions, and cleanup on each target. Portable-looking code is not yet a claim of tested platform support. Include partial transfers, backpressure, timeouts, OS errors, and allocation-failure tests where applicable.

**Reusable-library interoperability outlook (planned):** Enable libraries written
in Meo to be consumed by applications in other programming languages through
well-defined native interfaces. One example is a Meo CAD/calculation library
called from Flutter/Dart via FFI, including on iOS; this goal is not limited to
Flutter, Dart, CAD, or libraries with third-party dependencies.
This is a product goal, not current integration or platform-support evidence.
The experimental exported C ABI remains limited and unchanged by the
`NativeResource` ownership pilot; resource handles are not exported, and
Flutter, React Native, .NET, callbacks, and host runtime integration are not
implemented by this work.

Today, explicit top-level `export "C"` functions and standalone library
packages provide generated C headers and shared libraries on supported
platforms. The interface is experimental, not a stable ABI; see the
[current export contract](../language/syntax.md#c-library-exports) and
[platform status](../records/platform/macos-backend-and-linker.md#experimental-macos-clang-backend).
The iOS Simulator app path is not an iOS library package.

Work toward this outlook includes:

- Produce and validate Meo library artifacts for iOS devices and simulators,
  including a Meo-produced static library where appropriate, XCFramework
  packaging, Xcode integration and applicable signing requirements. Validate
  on real devices as well as simulators. A library may be entirely Meo and need
  no third-party static archive; producing a Meo static library is distinct
  from securely consuming third-party static archives. The latter requires its
  own provider validation and snapshot-safety work, as noted above.
- Validate Flutter/Dart FFI integration as one consumer example, from generated
  headers and packaging through calls, errors, cleanup and application
  deployment. Other language consumers should remain possible.
- Expand the C ABI for practical geometry data and long-lived objects, with
  explicit representation, ownership, borrowing, release and lifetime rules
  to prevent leaks and invalid access. Design error propagation and
  context/thread, reentrancy and concurrency semantics alongside existing
  experimental behavior; do not assume managed objects can be exposed
  directly. See the [C ABI expansion plan](../language/io-and-native.md#c-abi-expansion-design-and-validation-plan).
- Add cross-language FFI tests for data and object lifetimes, repeated calls,
  concurrency, errors, allocation failures and cleanup of partially created
  resources, including failure paths. Define and validate ABI compatibility
  before promising stability.

Continue to review the open object-identity collection details listed in §17. The current compiler supports weak and embedded object-identity keys and set elements, including embedded set algebra and automatic expiration of weak entries; see the [collection rules](../language/collections.md#6-strings-and-collections) and current tests.

Continue to validate each feature with focused tests before expanding the language. This snapshot should be revised as implementation and test coverage change.

### Concurrency implementation order and step 1 checklist

This is the working order. Steps 3 and 4 include public task and isolate
syntax. Later steps and callbacks are separate approval gates:

1. Platform feasibility probes: stack switching, migration, TLS, exceptions,
   guard pages and sanitizer behavior.
2. Coroutine-local runtime and cleanup: one isolate, multiple stacks,
   cancellation and fault-injection tests.
3. Tasks and scheduling: ownership, await, results, errors and cancellation.
4. Isolates and worker pool: independent state, synchronized handoff and
   shutdown.
5. Channels: bounded snapshots, rendezvous and cancellation/commit races.
6. [Async I/O and callbacks](#step-6-async-io-and-callbacks): extend the
   existing scheduler in separately approved milestones.

Step 1 checklist:

- [x] Run the latest same-thread exception probe on Windows, WSL Linux and
  macOS, including sanitizers where supported.
- [x] Review existing stack-switching results and portability limits.
- [x] Review suspended-owner and blocked-native-call probes, including their
  negative controls.
- [x] Confirm and document the suspended-task fatal-cleanup gap; its fix
  belongs to step 2.
- [x] Independently review the combined probe changes and results without
  treating passing tests as proof of production safety.
- [x] Record what passed, what remains untested and the blockers for an
  initial scheduler.

[Feasibility evidence and limits](../records/platform/coroutine-platform.md#coroutine-platform-feasibility)
record the platform results and the scope of the independent control audit.
The fatal-cleanup gap remains open; test-only root registration and
reclamation records are not a production scheduler or cleanup protocol.
Worker migration is a separate design decision: step 1 does not require
proving it safe. Completion of this checklist does not establish that an
initial scheduler is ready for production.

Step 2 is complete for the internal single-isolate, same-thread scope.
Two generated stacks exercise cooperative cancellation, coordinated fatal
unwind and allocation fault injection on Windows, WSL Linux and Apple Silicon.
The step 2 probe uses a test-only scheduler and switch backend.
L34 checks peer allocations before the unprotected control terminates with status 125.
See the [runtime scope](../architecture/runtime.md#experimental-coroutine-state-groundwork)
and [test results](../records/platform/coroutine-platform.md#step-2-coroutine-state-groundwork).

Step 3 is complete for [public tasks](../language/concurrency.md#using-tasks) in
single-isolate executables: FIFO scheduling, strong and embedded ownership,
weak references, captures, multiple waiters, retained results and errors,
and cooperative cancellation. The [scheduler](../architecture/runtime.md#single-isolate-task-scheduler)
uses the step 2 boundary, a configurable aggregate stack budget and
function-entry capacity checks. Independent review led to fixes for mutable
captures across unwinding and non-retryable collection results.
Parallel workers are covered by step 4. See [platform results](../records/platform/coroutine-platform.md#step-3-single-isolate-task-programs).

Step 4 implements [public isolates](../language/concurrency.md#using-isolates)
for executables on a [bounded, pinned worker pool](../architecture/runtime.md#pinned-isolate-workers).
It includes independent statics and schedulers, synchronized handoff,
cooperative tree shutdown, worker joins, heap accounting and aggregate
stack reservation limits. [Platform checks](../records/platform/coroutine-platform.md#step-4-pinned-isolate-workers)
cover nested progress, parallel execution and failure cleanup. Migration,
atomic blocks and callbacks remain separate.

### Step 4.5: Dynamic task stack accounting

Implemented the [soft-budget policy](../architecture/runtime.md#stack-reservations-and-growth)
on the existing desktop backends. Each task starts with a 64 KiB charge
that grows with sampled stack depth. The isolate and process each default
to a 64 MiB charged-stack budget. Both limits and the per-stack reservation
are configurable. [Platform checks](../records/platform/coroutine-platform.md#step-45-stack-accounting)
cover growth, denial, cleanup and reuse. Exact OS commitment tracking,
hard enforcement and mobile/embedded validation remain open.

Limit actual memory consumption without unnecessarily restricting the
number of concurrent tasks. Keep the current 256 MiB aggregate virtual
reservation cap as a temporary safeguard, not a permanent language limit.

- Reserve 1 MiB of virtual address space per task by default.
- Target 16–64 KiB of initial stack commitment, growing on demand.
- Make the maximum stack size per task configurable.
- Provide a configurable aggregate budget for committed stack memory,
  distinct from reserved virtual address space.
- Choose platform-specific defaults for desktop, mobile and embedded devices.

### Step 5: Typed channels

Implemented [channels](../language/concurrency.md#using-channels) with strong
local owners, directional endpoints, bounded buffering, zero-capacity
rendezvous, named statuses and nested collection snapshots. Receives target
mutable locals. [Desktop checks](../records/platform/coroutine-platform.md#step-5-typed-channels)
cover cancellation, owner loss, close, FIFO and failed copies. Async I/O
and callbacks remain planned.

### Step 6: Async I/O and callbacks

**6.1–6.4.1 complete for desktop file reads and TCP; 6.5 and 6.5.1 complete for retained notifications; 6.6 review complete, synchronous callbacks deferred.**
Approve each milestone separately. Reuse the
existing scheduler and pinned workers. Start with desktop executables;
mobile and embedded backends can follow later. See the
[I/O and native lifetime rules](../language/io-and-native.md#12-static-state-events-timers-and-io).

1. **6.1 — Operation lifetime and cancellation.** The internal
   [lifetime pilot](../architecture/runtime.md#async-operation-lifetime-pilot)
   separates native buffer access from task delivery. [Desktop checks](../records/platform/coroutine-platform.md#step-61-simulated-async-operations)
   cover early completion, cancellation before and after commit, stale
   notifications, allocation failure and shutdown with work in flight.
2. **6.2 — Scheduler wakeups and deadlines.** The [scheduler pilot](../architecture/runtime.md#scheduler-wakeups-and-deadlines)
   routes completions to the owning isolate and sleeps until the earliest
   monotonic deadline or a notification. [Desktop checks](../records/platform/coroutine-platform.md#step-62-scheduler-wakeups-and-deadlines)
   cover idle waits, peer progress, timeouts, cancellation and shutdown.
   Public timers and callbacks remain separate.
3. **6.3 — Bounded blocking I/O.** Desktop executables can call
   [readTextAsync](../language/syntax.md#asynchronous-text-reads) with an optional
   byte limit. Buffers grow on demand. A [separate file pool](../architecture/runtime.md#bounded-file-workers)
   bounds outstanding requests and native buffer bytes. Saturation raises
   `FileError` without waiting for capacity. [Desktop checks](../records/platform/coroutine-platform.md#step-63-bounded-file-reads)
   cover real reads, failed allocations, saturation, cancellation and shutdown.
4. **6.4 — Native asynchronous I/O.** The [internal TCP loopback pilot](../architecture/runtime.md#internal-tcp-loopback)
   uses Windows IOCP, Linux epoll and macOS kqueue. [Desktop checks](../records/platform/coroutine-platform.md#step-64-internal-tcp-loopback)
   cover snapshots, destination revalidation, partial transfers, EOF,
   backpressure, cancellation and shutdown.
   - **6.4.1 — Public TCP clients and servers.** [builtin.net](../language/syntax.md#built-in-tcp)
     supports numeric IPv4/IPv6, owned listeners and streams, optional
     deadlines, short reads, full writes and catchable `NetworkError`.
     [Desktop checks](../records/platform/coroutine-platform.md#step-641-public-tcp)
     cover real connections and cleanup. DNS remains future work.
5. **6.5 — Retained native callbacks.** The [internal pilot](../architecture/runtime.md#retained-callback-pilot)
   queues copied notifications for the owning isolate. Owner loss stops
   delivery without blocking the scheduler; the provider confirms that all
   native calls have returned before reclamation. [Desktop checks](../records/platform/coroutine-platform.md#step-65-retained-callback-pilot)
   cover registration failure, queue saturation, cancellation and shutdown.

   **6.5.1 — Public retained callbacks.** Desktop executables can construct
   a [NativeCallback](../language/syntax.md#retained-native-callbacks) in `unsafe`.
   Each `dispatchAsync()` delivers one copied `int64` to a named handler on
   the owning task. Explicit close and scope cleanup request unregistration.
   [Windows, WSL Linux and macOS checks](../records/platform/coroutine-platform.md#step-651-public-retained-callbacks)
   cover the public binding. General C function pointers remain open.

6. **6.6 — Synchronous callback feasibility.** The
   [review](../language/io-and-native.md#synchronous-callback-feasibility)
   found no guard against nested entry or indirect suspension and no
   boundary that contains exceptions, cancellation and fatal unwind inside
   the callback. Defer the adapter until a provider-specific probe verifies
   those guarantees. The queued 6.5.1 API remains available.

For each implementation milestone, record desktop results for normal
operation, allocation failures, cancellation races and shutdown. Check
that allocations and registrations return to baseline, with sanitizer
coverage where supported. Callback approval is not implied by I/O approval.

### Phase 7 — Core language completion

| Step | Milestone | Status |
|---|---|---|
| 7.1 | Suspension semantics and analysis | Implemented |
| 7.2 | Atomic blocks | Implemented |
| 7.3 | Cleanup, cancellation and failure semantics | Implemented |
| 7.4 | Resource ownership and composition | Implemented |
| 7.5 | Generic type-system consistency | Complete |
| 7.6 | Smart casts and control-flow analysis | Complete |
| 7.7 | User-defined iteration and collection extensibility | Complete |
| 7.8 | General asynchronous runtime interface | Complete |
| 7.9 | Core language specification review | In progress |

#### Implementation progress

**7.1 — Suspension semantics and analysis.** Implemented the
[transitive check for finally](../language/concurrency.md#suspension-in-cleanup).
The compiler follows ordinary calls, constructors, generic specializations,
dynamic dispatch and callable targets. A [runtime fixture](../../tests/fixtures/suspension_cleanup.meo)
checks scheduling through nested cleanup calls, nonblocking channel access
and exception propagation. [Linux and macOS checks](../records/platform/coroutine-platform.md#step-71-suspension-analysis)
passed the rejection suite and focused runtime cases. The check requires no new syntax. Explicit
callable effect annotations and synchronous native callbacks remain deferred.

**7.1.1 — Flow-sensitive callable targets.** The compiler now checks
[the targets reaching each call](../language/concurrency.md#callable-targets-in-cleanup)
through assignments, control flow, calls, returns and captures. Safe and
suspending functions can share an alias. Cleanup still rejects calls with
unknown targets. See the [desktop results](../records/platform/coroutine-platform.md#step-711-callable-target-analysis).

**7.1.2 — Callable fields on local objects.** The compiler tracks direct
field assignments on fresh, unaliased owners. It rejects calls through
unknown targets when an alias could mutate the object. See the
[field example](../../tests/fixtures/suspension_fields.meo).

**7.2 — [Atomic blocks](../language/concurrency.md#using-atomic-blocks).**
Implemented nested `atomic { ... }` blocks with isolate-local scheduling,
transitive call checks, cancellation checkpoints and cleanup on all exits.
Native calls require both `extern "C" atomic_safe` and an unsafe call site.
See the [desktop checks](../records/platform/coroutine-platform.md#steps-712-and-72).

**7.3 — Cleanup, cancellation and failure semantics.** Implemented for
runtime-controlled exits. The checks below cover ordinary and exceptional
exits, task cancellation, isolate termination, partial construction, native
release, allocation failure and fatal unwinding.

**7.3.1 — [Static initialization and cleanup](../language/io-and-native.md#12-static-state-events-timers-and-io).**
Lazy initialization uses the atomic call checks and scheduling guard.
Cancellation and exceptions leave a failed property in its own isolate.
Cleanup may use already initialized properties but cannot start a new
initializer. See the [desktop checks](../records/platform/coroutine-platform.md#step-731-static-initialization).

**7.3.2 — Catchable static initialization failures.** Recursive access
throws `CircularInitializationException`. If initialization fails, the
original exception propagates and later reads throw `InitializationException`
without retrying. See the [recovery rules](../language/io-and-native.md#12-static-state-events-timers-and-io)
and [desktop checks](../records/platform/coroutine-platform.md#step-732-static-initialization-exceptions).

**7.3.3 — Compile-time static initialization cycle detection.** The compiler
reports the dependency chain for unconditional cycles through static
properties, direct calls and constructors. Conditional cycles and recovery
paths retain the [runtime checks](../language/io-and-native.md#12-static-state-events-timers-and-io).
See the [desktop checks](../records/platform/coroutine-platform.md#step-733-static-initialization-cycles).

**7.3.4 — Pending return ownership during fatal cleanup.** Reproduced and
fixed a leak when a fatal failure interrupted a managed return inside
`finally`. The [compiler](../../compiler/src/lowering/emit_c_exceptions.c)
now registers the pending value on the owner stack during each finalizer
and disarms that guard on success. See the [desktop checks](../records/platform/coroutine-platform.md#step-734-pending-returns).

**7.3.5 — [Consistent fatal unwinding and failure priority](../language/functions-and-closures.md#fatal-unwinding).**
Checked fatal failures now traverse live Meo frames in plain executables
and C exports as well as scheduled tasks. Enclosing finalizers run, and
fatal failure takes priority over cancellation and ordinary exceptions.
See the [desktop checks](../records/platform/coroutine-platform.md#step-735-fatal-unwinding).

**7.3.6 — Cancellation and termination budgets.**
The [scheduler](../../runtime/concurrency/task_runtime.h) reads `MEO_CLEANUP_BUDGET`
at startup. Each cancelled task gets its own allowance, including during
isolate termination. Exhaustion stops user finalizers while mandatory
releases continue. See the [desktop checks](../records/platform/coroutine-platform.md#step-736-cleanup-budgets).

**7.3.7 — [Emergency allocation failure handling](../language/functions-and-closures.md#emergency-allocation-failures).**
The runtime preallocates four reusable records per context for catchable
`OutOfMemoryException` failures. Reserve exhaustion triggers fatal cleanup.
See the [desktop checks](../records/platform/coroutine-platform.md#step-737-emergency-allocation-failures).

**7.3.8 — [Exception diagnostics and stack traces](../language/functions-and-closures.md#exception-diagnostics-and-stack-traces).**
Ordinary throws capture bounded Meo source frames. Rethrow preserves the
original trace, and repeated awaits keep independent delivery histories.
Uncaught exceptions and unobserved task failures report the trace.
`MEO_STACK_TRACE_LIMIT` and `MEO_AWAIT_TRACE_LIMIT` configure the two
histories independently at startup. `MEO_EMERGENCY_AWAIT_LIMIT` configures
preallocated await history for emergency failures in each runtime.
See the [desktop checks](../records/platform/coroutine-platform.md#step-738-exception-traces).

**7.3.9 — Cleanup control-flow corrections and final verification.**
The [jump check](../../compiler/src/lowering/emit_c_statement_jumps.c) resolves
`break` and `continue` within the innermost finalizer. A jump cannot leave
that finalizer, even when its enclosing `try` follows an unconditional exit.
See the [desktop checks](../records/platform/coroutine-platform.md#step-739-cleanup-control-flow).

The [coordinated fatal cleanup proposal](../language/functions-and-closures.md#candidate-coordinated-fatal-cleanup--unapproved)
remains open for wider containment and reporting of blocked calls.

**7.4 — Resource ownership and composition.** Implemented.

**7.4.1 — [Unified resource ownership semantics](../language/syntax.md#native-resource-ownership).**
The compiler validates release contracts and derives owner metadata in
[one place](../../compiler/src/lowering/emit_c_statement_bindings.c).
The [runtime](../../runtime/collections/embedded_runtime.h) registers acquired
handles, invalidates views on consumption and commits staged replacements.
The [owner tests](../../tests/fixtures/native_owner_returns_tests.py) check
handle balances and preservation of live owners on failure.
See the [desktop checks](../records/platform/coroutine-platform.md#step-741-resource-ownership).

**7.4.2 — Compile-time ownership flow analysis.** Implemented.

The [ownership pass](../../compiler/src/ownership/sema_resource_flow.c)
tracks locals and unexposed fields through branches, loops and exception
handlers. It rejects definite ownership violations and preserves runtime
checks for uncertain paths. See the [flow rules](../language/syntax.md#compile-time-resource-flow)
and [desktop checks](../records/platform/coroutine-platform.md#step-742-resource-flow).

**7.4.2.3 — Local resource reassignment.** Implemented here from 7.4.5.2.
An explicit transfer between existing strong locals with identical release
contracts reuses both registered roots. Field sources and function results
for existing local destinations are covered by 7.4.5.3 and 7.4.5.4.

**7.4.3 — Weak resource parameters.** Implemented for internal, non-generic
top-level functions. The caller keeps ownership. See the
[parameter rules](../language/syntax.md#weak-resource-parameters) and
[desktop checks](../records/platform/coroutine-platform.md#step-743-resource-parameters).

| Step | Scope |
|---|---|
| 7.4.3.1 | Use existing `w_` names and `?.` access |
| 7.4.3.2 | Track weak identity and native handle generation |
| 7.4.3.3 | Support read-only `const NativeResource<release>` |
| 7.4.3.4 | Support mutable `NativeResource<release>` |
| 7.4.3.5 | Require the same typed release declaration |
| 7.4.3.6 | Prevent escape and changes to ownership or lifetime |
| 7.4.3.7 | Allow overlapping reads and reject conflicting access |
| 7.4.3.8 | Check direct and indirect suspension |
| 7.4.3.9 | Check moves, closure, replacement, reopening and destruction |
| 7.4.3.10 | Verify cleanup and allocation failures on both desktop test hosts |

**7.4.3.11 — Ownership design compliance audit.** Completed before 7.4.4.
See the [ownership rules](../language/ownership.md#ownership-compliance-audit)
and [verification results](../records/platform/coroutine-platform.md#ownership-compliance-audit).

| Review | Outcome |
|---|---|
| Strong closure reassignment | Fixed assignments from inner closures, empty handles, named functions, literals and generic aliases |
| Strong binding classification | Local objects and closure environments are permanent roots. Class static roots belong to their isolate |
| Assignment checks | Locals and static properties share the permanent-owner check |
| Native resource moves | Kept the explicit single-owner handle exception |
| Exported native buffers | Documented the call-local copy and C output release obligation |
| Generics | Checked specialized callables, weak fields, embedded children and static collections |
| Scope and deferred cleanup | Checked normal exits, jumps, exceptions, cancellation and shutdown |
| Regression coverage | Added five compile-time cases and a scope and expiration test |
| Documentation | Reconciled static roots, callable copies, native adapters and task lifetime |
| Desktop verification | Checked allocation failures and sanitizer runs on WSL and macOS |

**7.4.4 — Resource-owning classes and methods.** Implemented for concrete
class methods. See [resource-owning classes](../language/syntax.md#resource-owning-classes)
and the [wrapper fixture](../../tests/fixtures/native_resource_wrapper.meo).

- 7.4.4.1–2 validate access through `this` and constructor acquisition.
- 7.4.4.3–6 support borrowing, close, replacement, explicit returns and
  scoped weak resource parameters without adding strong parameters.
- 7.4.4.7–8 handle embedded receivers and recheck weak targets after
  argument evaluation and before replacement.
- 7.4.4.9–10 exercise partial construction, inherited cleanup, repeated
  moves, failure injection and native handle accounting.

**7.4.5 — Complete explicit ownership transfers.** Implemented for
`NativeResource`. See the [transfer matrix](../language/syntax.md#explicit-resource-transfers)
and [executable fixture](../../tests/fixtures/native_transfer_matrix.meo).

- 7.4.5.1–4 cover existing locals, owning fields and typed function and
  method results. Local-to-local replacement was completed in 7.4.2.3.
- 7.4.5.5–8 cover nested fields, overlap checks, view identity, direct
  relinking and reuse of closed wrappers.
- 7.4.5.9–10 cover interrupted transfers and compatibility verification.
  The native C interface and release contracts remain unchanged.

**7.4.6 — Resource composition and destruction ordering.** Implemented.
See [composite destruction order](../language/ownership.md#composite-destruction-order)
and [resource dependencies](../language/syntax.md#resource-dependencies).

- 7.4.6.1–2 specify iterative child-first cleanup and verify sibling order.
- 7.4.6.3–6 support `dependsOn` within a single owner, prevent invalidation
  through aliases and native transfers, and check replacement and reopening.
- 7.4.6.7–8 cover inherited and nested resources, partial construction,
  failed acquisition, interrupted replacement and cancellation.

**7.4.7 — Consistent release and failure semantics.** Implemented.
See [release and failure priority](../language/ownership.md#release-and-failure-priority)
and [release verification](../records/platform/coroutine-platform.md#step-747-release-and-failure-semantics).

- 7.4.7.1–3 cover the resource audit, idempotent closure and explicit
  reporting through the existing result types.
- 7.4.7.4–6 preserve primary failures and use allocation-free reporting
  for secondary native, socket, file and process cleanup errors.
- 7.4.7.7 checks release counts during replacement, return, exception,
  cancellation, fatal unwinding and library cleanup.

**7.4.8 — Asynchronous resource lifetime management.** Complete for the
current runtime backends. The general asynchronous interface remains in 7.8.

- 7.4.8.1–4 separate logical close from physical release. Track outstanding
  operations per handle generation and reject new work after close.
- 7.4.8.5–6 revoke delivery on cancellation or owner destruction. Keep only
  backend storage needed for completion and release each retired handle once.
- 7.4.8.7–8 drain releases on the owning isolate before teardown. Restrict
  operation delivery, cancellation and socket access to that isolate.
- 7.4.8.9 covers early and late completion, reopening, shutdown, allocation
  failure and concurrent cancellation on Linux WSL and macOS.

**7.4.8 limitation.** Shutdown waits for the backend to acknowledge completion.
If it never returns, shutdown can wait indefinitely. Releasing a handle while
the backend can still use it would risk use after release. Carry this constraint
into the 7.8 backend contract.

**7.4.9 — Final ownership verification.** Complete on Linux WSL and macOS.

- 7.4.9.1 checks native handle identity and release counts independently of
  heap allocation. Negative controls cover a leaked non-heap token, duplicate
  release and access after release.
- 7.4.9.2 injects allocation failures at each measured position in the
  composition, wrapper, return and release-status scenarios. A recoverable
  failure no longer ends a sweep early.
- 7.4.9.3–5 cover stale views, repeated close, invalid transfers, weak
  access and escape diagnostics, exceptions, cancellation and fatal cleanup.
- 7.4.9.6–7 exercise 10,000 owner replacements, 512 threaded native
  completion races and 1,024 socket pairs per stress run.
- 7.4.9.8 builds the [scratch library](../../examples/96_scratch_library/README.md).
  Its C consumer checks normal and exceptional cleanup in one reusable context.
- 7.4.9.9 runs sanitizer probes on Linux WSL and macOS. The library consumer
  uses LeakSanitizer on Linux and the system leaks tool on macOS.
- 7.4.9.10 reviews the [ownership rules](../language/ownership.md), native ABI
  compatibility and [verification scope](../records/platform/coroutine-platform.md#native-handle-accounting).
  Explicit transfer remains restricted to resource slots. The C caller
  receives no managed owner, and the public C interface is unchanged.

**7.5 — Generic type-system consistency (complete).** Every specialization
must obey the same storage, copying, ownership, lifetime and C boundary rules
as its handwritten concrete equivalent.

**7.5.1 — [Language type capability matrix](../language/type-capabilities.md).**
Guideline, source audit and compiler corrections complete.

| Step | Scope | Status |
|---|---|---|
| 7.5.1.1–4 | Type categories, storage, copying, transfer, parameters and results | Documented |
| 7.5.1.5–6 | Generic eligibility, constraint implications and declaration requirements | Documented and verified |
| 7.5.1.7–8 | Collections, capture, suspension and communication | Documented |
| 7.5.1.9 | Compare the compiler with the tables | Audited on WSL and macOS |
| 7.5.1.10 | Resolve discrepancies and retain paired regression tests | A1 through A8 implemented and verified |

The [audit and follow-up](../language/type-capabilities.md#compiler-audit)
cover 105 compile checks per host. After A2 the compiler accepted 53 and
rejected 52 on both Linux WSL and macOS. The two newly accepted cases
use a concrete weak class parameter and a specialized weak class parameter.

- A1 rejects static channel declarations before initialization.
- A2 resolves named weak class and interface parameters after substitution
  for both top-level functions and methods. The caller retains ownership.
- A3 preserves non-owning token equality, hashing and expiry for both
  explicit and inferred generic endpoint arguments.
- A4 allows equivalent constraints for structs and interfaces while
  retaining the existing class and struct storage requirements.
- A5 checks `message` arguments against recursive channel snapshot rules.
  Numeric types imply message eligibility. Isolate results remain separate.
- A6 checks nested native pointer fields in generic value arguments and
  excludes C records from isolate captures and results. Ordinary native
  calls and the C ABI are unchanged.

- A7 supports weak parameters with fixed typed resource contracts on
  internal generic functions and concrete class methods. Owners remain
  local or embedded. Each specialization must preserve the caller's
  ownership and cannot suspend with a live resource parameter.
- A8 infers nested arguments from specialized values, weak class and
  interface views, and matching expected result types. Ambiguous views
  require explicit type arguments.

**7.5.2 — Unified generic constraints (complete).**

- 7.5.2.1–7.5.2.4 share built-in validation and implication across
  declarations, concrete arguments and interface proofs. Redundant bounds
  are removed. Conflicting ownership families and unrelated class bounds
  are rejected even on unused declarations.
- 7.5.2.5–7.5.2.6 check class and interface bounds against the complete
  argument tuple. Later and enclosing parameters participate in dependent
  bounds. Open arguments on the same base chain are compared after substitution.
- 7.5.2.7–7.5.2.8 apply message and nullable payload rules without changing
  ownership, channel eligibility or the C ABI. See the
  [constraint rules](../language/type-capabilities.md#shared-compiler-rules).
- 7.5.2.9 verified runtime behavior, rejection diagnostics, allocation-failure
  cleanup and native interop on macOS and Linux WSL.

**7.5.3 — Generic class and struct consistency (complete).**

- 7.5.3.1–7.5.3.4 allow classes to mix value and object parameters.
  Numeric, integer, hashable and unmanaged bounds use the shared checks.
- 7.5.3.5–7.5.3.6 allow managed and nested nullable struct specializations.
  Struct parameters stay in the value family. Each concrete layout determines
  its copy and cleanup requirements.
- 7.5.3.7–7.5.3.9 cover constructors, methods, independent static storage,
  weak expiry, embedded ownership, replacement and destruction. The
  [class and struct tests](../language/type-capabilities.md#declaration-rules)
  include allocation failures, partial construction and C record compatibility
  on macOS and Linux WSL.

**7.5.4 — Unified generic type inference (complete).**

- 7.5.4.1–7.5.4.3 resolve recursive type patterns in semantic analysis.
  Named and positional arguments share parameter binding and preserve
  source evaluation order.
- 7.5.4.4–7.5.4.6 infer struct constructor tuples from arguments or
  destinations. Class constructors can reuse a matching declared tuple.
  Nested nullable results preserve payload types. A bare null supplies
  no type evidence.
- 7.5.4.7–7.5.4.9 propagate partial results and expected types through
  nested calls before choosing numeric literal defaults.
- 7.5.4.10–7.5.4.11 reject conflicting or ambiguous arguments. The
  [backend-independent probe](../../tests/fixtures/semantic_expression_probe.c)
  checks that inferred and explicit calls share a specialization.
  [Runtime tests](../../tests/fixtures/generic_contexts.meo) include weak
  arguments and static construction. Constructor temporaries are released
  before the staged owner transfers to static storage.

**7.5.5 — Generic callable and method consistency (complete).**

- 7.5.5.1–7.5.5.2 specialize function and method references with the
  same argument checks as calls. Method slots remain distinct from
  enclosing type parameters.
- 7.5.5.3–7.5.5.6 match generic aliases against typed lambdas, imported
  functions, static methods and weak bound methods. Ordinary overloads
  retain arity precedence. Explicit tuples select generic declarations.
  See [callable reference syntax](../language/syntax.md#generic-callable-references).
- 7.5.5.7–7.5.5.8 separate capture analysis from environment generation.
  [Callable tests](../../tests/fixtures/generic_callable_context.meo) cover
  interface dispatch and receiver expiry. The backend-independent probe
  checks capture selection and specialization before lowering. Runtime
  cleanup, allocation failures and native interop were verified on macOS
  and Linux WSL.

**7.5.6 — Generic interfaces and inheritance (complete).**

- 7.5.6.1–7.5.6.4 use shared invariant argument matching for interface
  signatures and competing inherited views. Inference follows specialized
  bases and retries ambiguous views as other arguments supply evidence.
- 7.5.6.5–7.5.6.6 check weak result compatibility, substituted signatures
  and dependent bounds on inherited implementations.
- 7.5.6.7–7.5.6.8 retain class-only object arguments and nonvirtual
  generic class methods. See the [design decisions](../language/type-capabilities.md).
- 7.5.6.9 covers [dispatch, casts and runtime identity](../../tests/fixtures/generic_inheritance_views.meo),
  compiler and runtime allocation failures, and native compatibility on
  macOS and Linux WSL.

**7.5.7 — Generic collections and message compatibility (complete).**

- 7.5.7.1–7.5.7.4 share the collection shape across inference,
  specialization discovery, struct copying and message validation.
  Nested keys and values preserve each weak or embedded qualifier.
- 7.5.7.5–7.5.7.7 reuse value-key eligibility for `hashable`, expose
  endpoint payloads to generic inference and use one message check for
  channels, endpoints and `message` bounds. Channel owners stay local.
- 7.5.7.8 verifies [snapshot independence](../../tests/fixtures/channel_generic_collections.meo),
  isolate restrictions, failure cleanup and C compatibility on Linux WSL
  and macOS. See [collection rules](../language/type-capabilities.md#collection-elements).

**7.5.8 — Generic ownership, resources and suspension safety (complete).**

- 7.5.8.1–7.5.8.4 share parameter resolution and binding, validate
  closure ownership and preserve weak lifetimes and embedded destruction.
  See the [ownership audit](../language/type-capabilities.md#ownership-after-specialization)
  and [scope and exception tests](../../tests/fixtures/generic_ownership_effects.meo).
- 7.5.8.5–7.5.8.7 resolve fixed release functions and access modes on
  concrete signatures. The suspension checker uses the restriction on
  each specialization. Resource owners remain ineligible as type arguments.
- 7.5.8.8–7.5.8.10 cover transitive suspension in atomic blocks and
  cleanup, [cancellation](../../tests/fixtures/generic_ownership_cancel.meo),
  exception priority, allocation failures and native handle accounting
  on macOS and Linux WSL.

**7.5.9 — Specialization lifecycle and compiler robustness (complete).**

- 7.5.9.1–7.5.9.3 use one specialization record for functions, methods,
  classes, interfaces, structs and callable aliases. The same ordered
  argument comparison also handles nested collection referents.
  [Recursion tests](../../tests/fixtures/generic_lifecycle.meo) cover explicit
  and inferred calls, mutual recursion and separate generic receivers.
- 7.5.9.4–7.5.9.7 queue dependent bounds, enforce the existing per-family
  budgets and report the requesting chain on overflow. Discovery finishes
  before C lowering. See the [lifecycle rules](../language/type-capabilities.md#specialization-lifecycle).
- 7.5.9.8 verifies [exact limits and same-process recovery](../../tests/fixtures/specialization_probe.c),
  allocation failure cleanup and native compatibility on macOS and Linux WSL.

### 7.5.10 — Final generic verification

| Step | Completed work on Linux WSL and macOS |
|---|---|
| 7.5.10.0 | Consolidated generic checks and documented the remaining differences. |
| 7.5.10.1 | Verified the [compatibility matrix](../language/type-capabilities.md#generic-compatibility-matrix). |
| 7.5.10.2 | Compared explicit and inferred specializations, including incomplete and conflicting arguments. |
| 7.5.10.3 | Checked constraint failures and required named owner diagnostics for collections, resources, task and I/O types. |
| 7.5.10.4 | Built [package tests](../../tests/fixtures/generic_package_tests.py) and rejected an invalid imported key type. |
| 7.5.10.5 | Tested nesting through depth 128, rejection at 129, recursive calls, unbounded growth and [cache recovery](../../tests/fixtures/specialization_probe.c). |
| 7.5.10.6 | Injected compiler allocation failures and tested single and persistent runtime failures. |
| 7.5.10.7 | Verified [exceptions](../../tests/fixtures/generic_ownership_effects.meo), [cancellation](../../tests/fixtures/generic_ownership_cancel.meo) and [fatal cleanup](../../tests/fixtures/generic_fatal_cleanup.meo). |
| 7.5.10.8 | Built the [catalog library and application](../../examples/97_generic_catalog/README.md) as separate packages. |
| 7.5.10.9 | Ran sanitizers, allocation accounting, targeted leak checks and native interop tests. |
| 7.5.10.10 | Reviewed the syntax and capability tables against the compiler and existing programs. |

Continue with [Phase 7.6](#phase-76--smart-casts-and-control-flow-analysis).

The final review covered all generic runtime fixtures and the full rejection
suite. Invalid owner arguments now identify the offending type. Existing
valid substitutions, ownership modes, release contracts and the public C
ABI are unchanged. The [syntax guide](../language/syntax.md#generic-callable-references)
also clarifies inference from a weak result destination.

Changes for 7.5.10.3–7.5.10.10 were compiler +27/−9, tests +59/−8,
examples +51/−0 and documentation +79/−21.

**Simplification throughout 7.5.7–7.5.10.** Trace each rule to its existing
implementation before extending it. Share type matching, substitution,
inference and constraint validation. Remove superseded paths in the same
change. Apply ordinary ownership rules to specialized types and preserve
the C ABI. Record compiler lines added and removed separately from tests
and documentation, alongside the duplicate paths removed.

**7.5.10.0 — Final consolidation audit (complete).**
The [audit](../language/type-capabilities.md#final-consolidation-audit) maps the
shared checks and records why receiver lookup, mutable storage, class
validation timing and scope-sensitive cleanup still differ. Consolidated
declaration matching, class ordering, call and callable selection, weak
compatibility and indexed assignment typing. Fixed lost weak referents
and ordinary overload selection. No public C or runtime changes.

Line changes against the pre-audit tree were compiler +157/−238, tests +46/−0,
documentation +41/−18.

**7.5.10.1 — Generic compatibility matrix (complete).**
The [matrix](../language/type-capabilities.md#generic-compatibility-matrix)
runs with the full regression suite. It covers explicit substitutions
and interface constraint implications on Linux WSL and macOS. Shared
layout checks replace duplicate tests for unmanaged and hashable records.
Line changes were compiler +35/−24, tests +170/−0 and documentation +42/−5.

**7.5.10.2 — Positive and negative inference (complete).**
[The semantic probe](../../tests/fixtures/semantic_expression_probe.c) checks
that explicit and inferred calls share a specialization before C emission.
[Runtime pairs](../../tests/fixtures/generic_inference_pairs.meo) and five
rejections cover partial tuples, named conflicts, references and weak nulls.
Calls and references share the final completeness check. Line changes
were compiler +20/−16, tests +70/−1 and documentation +26/−3.

**Generic specialization before C lowering.** Semantic analysis follows
concrete calls and interface implementations until no new instances appear.
It checks generic constraints and dispatch signatures before sealing the
specialization cache. C lowering consumes the resolved targets and retains
its ownership and cleanup checks. See the
[implementation guide](../language/type-capabilities.md#shared-compiler-rules).

**Ownership checks after specialization.** Semantic analysis resolves
declared contracts. C lowering supplies final bindings for field and
result transfers, records call effects and emits cleanup.

### Phase 7.6 — Smart casts and control-flow analysis

The [design and source audit](../language/control-flow.md) define promotion,
lifetime and cleanup rules. The 7.6.1 foundation is complete. Resource analysis now
uses shared reachability, exit routing and loop convergence.
7.6.2 adds [compatible weak-reference views](../language/control-flow.md#effective-weak-references)
for nested direct tests. 7.6.3 applies [Boolean condition outcomes](../language/control-flow.md#boolean-condition-outcomes)
to `!`, short-circuit operands and both arms of an `if`. 7.6.4 adds [nullable promotion](../language/control-flow.md#nullable-value-promotion)
and revalidation for `??=`. 7.6.5 shares [branch merging and guard clauses](../language/control-flow.md#branch-merging-and-guard-clauses)
between generic discovery and C lowering. 7.6.6 adds [loop control flow](../language/control-flow.md#loop-control-flow)
for both passes, including zero iterations, repeated tests, scoped iteration
bindings and separate break and continue paths. 7.6.7 adds [switch and pattern flow](../language/control-flow.md#switch-and-pattern-flow)
with isolated arm proofs, stable subject narrowing, coverage checks and
shared cleanup for statement and expression arms. 7.6.8 adds
[exception and cleanup control flow](../language/control-flow.md#exception-and-cleanup-control-flow)
for failed assignments, [typed catch entry](../../tests/fixtures/typed_handlers.meo),
nested handlers and [interruption-safe finalizers](../../tests/fixtures/cleanup_entries.meo).
7.6.9 covers [suspension, captures and mutation](../language/control-flow.md#suspension-captures-and-mutation).
Generic discovery accounts for effects inside skipped expressions. Tests
cover [receiver expiration](../../tests/fixtures/suspend_proofs.meo) and
[independent capture slots](../../tests/fixtures/capture_proofs.meo).
7.6.10 completes the [consolidation audit](../language/control-flow.md#final-consolidation-audit).
Semantic analysis and C generation share switch arm scopes, iteration
bindings and handler entry. Both macOS and Linux WSL passed the paired
switch regressions, nested guard and convergence tests, allocation failure
checks and ownership, cleanup and C compatibility regressions.

Next is **7.7 — User-defined iteration and collection extensibility**.

#### 7.6.1 — Unified control-flow analysis foundation

- [x] 7.6.1.1 Audit smart casts, resource flow, suspension and return analysis
- [x] 7.6.1.2 Define control-flow and ownership invariants
- [x] 7.6.1.3 Establish [stable binding identities](../language/control-flow.md#stable-binding-identities)
- [x] 7.6.1.4 Introduce [shared flow-state infrastructure](../language/control-flow.md#shared-flow-state)
- [x] 7.6.1.5 [Represent reachable and unreachable paths](../language/control-flow.md#shared-control-flow)
- [x] 7.6.1.6 Represent normal, return, throw, break and continue exits
- [x] 7.6.1.7 Implement shared state merging and convergence
- [x] 7.6.1.8 Separate reusable flow mechanics from resource-specific rules
- [x] 7.6.1.9 Establish regression and memory-allocation baselines

#### 7.6.2 — Unified smart-cast semantics

- [x] 7.6.2.1 Replace single-pointer smart-cast tracking with flow facts
- [x] 7.6.2.2 Distinguish declared type from effective type
- [x] 7.6.2.3 Support class and interface narrowing
- [x] 7.6.2.4 Preserve compatible simultaneous type facts
- [x] 7.6.2.5 Support generic specialization narrowing
- [x] 7.6.2.6 Invalidate facts on reassignment
- [x] 7.6.2.7 Enforce scope boundaries and binding identity
- [x] 7.6.2.8 Preserve weak-reference lifetime semantics

#### 7.6.3 — Boolean conditions and short-circuit analysis

- [x] 7.6.3.1 Track true and false condition outcomes
- [x] 7.6.3.2 Implement prefix Boolean `!` in the lexer, parser, type checker and C lowering, swap true and false flow facts, and test compatibility with `!=`
- [x] 7.6.3.3 Support short-circuit `&&` narrowing
- [x] 7.6.3.4 Support short-circuit `||` narrowing
- [x] 7.6.3.5 Support nested and grouped Boolean conditions
- [x] 7.6.3.6 Handle conflicting and redundant type tests
- [x] 7.6.3.7 Preserve evaluation order and side effects

#### 7.6.4 — Nullable value promotion

- [x] 7.6.4.1 Define stable nullable local and parameter rules
- [x] 7.6.4.2 Support == null and != null refinement
- [x] 7.6.4.3 Promote nullable primitive values
- [x] 7.6.4.4 Promote nullable strings
- [x] 7.6.4.5 Promote nullable structs, enums and flags
- [x] 7.6.4.6 Promote specialized generic nullable values
- [x] 7.6.4.7 Integrate null-coalescing and conditional assignment
- [x] 7.6.4.8 Invalidate presence facts after mutation
- [x] 7.6.4.9 Verify managed-value cleanup and partial copies

#### 7.6.5 — Branch merging and guard clauses

- [x] 7.6.5.1 Merge facts across if and else
- [x] 7.6.5.2 Support early-return guard clauses
- [x] 7.6.5.3 Support terminating throw and rethrow paths
- [x] 7.6.5.4 Exclude non-continuing paths from merges
- [x] 7.6.5.5 Preserve compatible facts established independently
- [x] 7.6.5.6 Handle nested conditional reassignment
- [x] 7.6.5.7 Unify return-path and reachability decisions

#### 7.6.6 — Loop control-flow analysis

- [x] 7.6.6.1 Implement loop entry and exit states
- [x] 7.6.6.2 Implement loop-state convergence
- [x] 7.6.6.3 Support while condition narrowing
- [x] 7.6.6.4 Handle for-in binding lifetimes
- [x] 7.6.6.5 Track break paths independently
- [x] 7.6.6.6 Track continue paths independently
- [x] 7.6.6.7 Handle nested loops and switches
- [x] 7.6.6.8 Verify zero-iteration and repeated-iteration behavior

#### 7.6.7 — Switch and pattern flow analysis

- [x] 7.6.7.1 Integrate existing switch type patterns
- [x] 7.6.7.2 Track independent facts for each arm
- [x] 7.6.7.3 Narrow stable switch subjects where proven
- [x] 7.6.7.4 Integrate nullable and Boolean patterns
- [x] 7.6.7.5 Handle exhaustive and non-exhaustive switches
- [x] 7.6.7.6 Merge switch expression and statement paths
- [x] 7.6.7.7 Verify pattern-binding cleanup and expiry
- [x] 7.6.7.8 Resolve [nested switch coverage](../../tests/fixtures/nested_coverage.meo) in lexical scope and isolate provisional generic inference

#### 7.6.8 — Exception and cleanup control flow

- [x] 7.6.8.1 Track normal and exceptional paths separately
- [x] 7.6.8.2 Propagate valid facts into catch blocks
- [x] 7.6.8.3 Apply finally effects to every exit
- [x] 7.6.8.4 Handle nested try/catch/finally
- [x] 7.6.8.5 Preserve return, break and continue through cleanup
- [x] 7.6.8.6 Account for failed assignments and partial evaluation
- [x] 7.6.8.7 Verify cancellation and fatal unwinding compatibility
- [x] 7.6.8.8 Exception-type-sensitive catch analysis
- [x] 7.6.8.9 Track implicit failures and failed stores
- [x] 7.6.8.10 Compute cancellation-aware finalizer entry facts
- [x] 7.6.8.11 Verify ownership, cleanup and failure priority

#### 7.6.9 — Suspension, closures and mutation safety

- [x] 7.6.9.1 Define which facts survive suspension
- [x] 7.6.9.2 Preserve unchanged local type facts across yield and await
- [x] 7.6.9.3 Preserve weak-reference expiration checks
- [x] 7.6.9.4 Enforce closure capture boundaries
- [x] 7.6.9.5 Invalidate facts affected by unknown mutations
- [x] 7.6.9.6 Preserve resource ownership and release contracts
- [x] 7.6.9.7 Verify atomic blocks and native-call boundaries

#### 7.6.10 — Compiler consolidation and final verification

- [x] 7.6.10.0 Final consolidation audit
- [x] 7.6.10.1 Remove duplicated smart-cast decisions from C generation
- [x] 7.6.10.2 Verify semantic analysis and generic inference consistency
- [x] 7.6.10.3 Verify positive and negative smart-cast cases
- [x] 7.6.10.4 Verify ownership and lifetime rejection diagnostics
- [x] 7.6.10.5 Stress deeply nested control flow and convergence
- [x] 7.6.10.6 Run allocation-failure injection
- [x] 7.6.10.7 Verify cleanup, exceptions, cancellation and fatal unwinding
- [x] 7.6.10.8 Verify C interoperability and backward compatibility
- [x] 7.6.10.9 Run sanitizer and leak verification on macOS and Linux WSL
- [x] 7.6.10.10 Complete specification and documentation review

### Phase 7.7 — User-defined iteration and collection extensibility

The [iteration design and audit](../language/iteration.md) complete 7.7.1.
Existing built-in traversal remains the
compatibility baseline. Classes and interfaces can opt into indexing independently of traversal.
7.7.2 adds [shared semantic iteration resolution](../language/iteration.md#built-in-resolution-in-772).
Built-in loops validate their source and binding types before C generation.
Generic object elements require weak bindings. The 86 existing iteration
cases produced identical C before and after this change on each host.

7.7.3 shares [built-in traversal and cleanup](../language/iteration.md#built-in-traversal-in-773).
Enums retain direct metadata access. Lists, maps and sets retain their
specialized storage access and weak lifetime checks. All 89 iteration
cases produced byte-identical C with the 7.7.2 and 7.7.3 compilers on
macOS and Linux WSL.

7.7.4 implements the [user-defined iterator protocol](../language/iteration.md#user-defined-iterator-protocol).
The [range example](../../examples/98_iterator_range/main.meo) uses a fresh
loop-owned cursor and a weak source. Semantic expansion reuses ordinary
construction, calls and cleanup. C interop is unchanged. All 89 existing
iteration fixtures produced byte-identical C compared with 7.7.3 on macOS
and Linux WSL. Seven new runtime cases cover the protocol, alongside
13 rejection cases.

7.7.5 adds [generic iteration](../language/iteration.md#generic-iteration).
A weak source constrained by `S : iterable<T>` supplies the single
loop item type for inference and explicit argument checks. Lists, sets,
map keys and declared cursors share the rule. Specialization preserves
the source shape and ownership. Coverage includes generic classes,
inherited and interface traversal, three runtime fixtures and ten
rejections. All 96 previous iteration fixtures generated identical C
on macOS and Linux WSL compared with 7.7.4.


7.7.6 adds [active source checks](../language/iteration.md#active-sources-in-776).
Each custom loop registers through its weak cleanup slot before constructing
the cursor. Aliases cannot bypass the source field and structural mutation
checks. Automatic weak removal invalidates affected custom selections.
The [overlapping task test](../../tests/fixtures/iterator_simultaneous.meo)
checks independent positions and release of the final guard.
The [native cursor probe](../../tests/fixtures/native_iterator_lifetime.meo)
checks release after partial construction, return, break and exhaustion.

7.7.7 integrates [iteration control flow and effects](../language/iteration.md#control-flow-and-effects).
The compiler checks the source once and revisits fallible item acquisition
on each step. Handler proofs include failures after a continue. Tests cover
restricted calls, smart casts, early exits, source replacement during
suspension, cancellation and fatal cleanup.

7.7.8 resolves [user-defined indexing](../language/iteration.md#user-defined-indexing)
through ordinary getter and setter calls. Tests cover generic interfaces,
weak expiration during argument evaluation, failed writes, managed copies
and [combined iteration and access](../../tests/fixtures/indexed_managed.meo).
Before 7.7.9, [static owner writes](../../tests/fixtures/static_owner_write.meo)
were corrected to resolve the owner once before evaluating the input.
Private static properties reject external writes and conflicting protected
visibility.

7.7.9 adds [collection examples](../language/iteration.md#collection-examples)
covering range traversal, a stack, a queue, weak bookmarks, an embedded
board and generic copying. The runtime suite exercises the example
sources directly.

7.7.10 consolidates [iteration and index resolution](../language/iteration.md#final-consolidation-audit).
On macOS and Linux WSL, 171 existing programs produced byte-identical C
before and after consolidation. The [identity regression](../../tests/fixtures/iteration_identity.meo)
pairs inferred and explicit calls with nested loops over distinct weak
key and value types. Extended checks exercised 4,096 expiration cycles
and 256 repetitions of each source replacement and invalidation case.
Both platforms passed the 172 selected runtime cases, 625 rejection
checks and nine native interoperability suites. Focused sanitizer and
leak checks covered normal execution, cleanup and injected allocation
failures. The public C interface and runtime storage layouts are unchanged.
See the [7.8 design](../language/async-runtime.md) for the next milestone.

#### 7.7.1 — Iteration design and ownership specification

- [x] 7.7.1.1 Audit existing iteration implementations
- [x] 7.7.1.2 Define iterable and iterator contracts
- [x] 7.7.1.3 Define iterator construction and ownership
- [x] 7.7.1.4 Define element type and binding compatibility
- [x] 7.7.1.5 Define single-element and key/value iteration
- [x] 7.7.1.6 Define exhaustion and nullable element semantics
- [x] 7.7.1.7 Define mutation and expiration behavior
- [x] 7.7.1.8 Define suspension, exception and cancellation behavior
- [x] 7.7.1.9 Define core and standard library boundaries
- [x] 7.7.1.10 Create docs/design/iteration.md and compatibility tables

#### 7.7.2 — Unified semantic iteration resolution

- [x] 7.7.2.1 Introduce a shared iteration descriptor
- [x] 7.7.2.2 Reuse existing collection type information
- [x] 7.7.2.3 Centralize iterable source validation
- [x] 7.7.2.4 Centralize element type compatibility
- [x] 7.7.2.5 Centralize iteration binding validation
- [x] 7.7.2.6 Resolve single and paired iteration consistently
- [x] 7.7.2.7 Integrate generic specialization and inference
- [x] 7.7.2.8 Remove duplicated semantic decisions from C generation
- [x] 7.7.2.9 Verify existing iteration compatibility

#### 7.7.3 — Built-in iteration consolidation

- [x] 7.7.3.1 Consolidate value-list iteration
- [x] 7.7.3.2 Consolidate weak and embedded-list iteration
- [x] 7.7.3.3 Consolidate nested collection iteration
- [x] 7.7.3.4 Consolidate map key and key/value iteration
- [x] 7.7.3.5 Consolidate set iteration
- [x] 7.7.3.6 Integrate enum iteration
- [x] 7.7.3.7 Centralize element copying and cleanup
- [x] 7.7.3.8 Preserve optimized built-in execution
- [x] 7.7.3.9 Verify allocation and behavioral compatibility

#### 7.7.4 — User-defined iterator protocol

- [x] 7.7.4.1 Implement iterable contract recognition
- [x] 7.7.4.2 Implement iterator state construction
- [x] 7.7.4.3 Implement advancement and exhaustion
- [x] 7.7.4.4 Support value elements
- [x] 7.7.4.5 Support nullable and managed elements
- [x] 7.7.4.6 Support weak object elements
- [x] 7.7.4.7 Support nested independent iterators
- [x] 7.7.4.8 Support iterator implementations through methods and interfaces
- [x] 7.7.4.9 Validate malformed iterator implementations
- [x] 7.7.4.10 Build a complete user-defined range example

#### 7.7.5 — Generic iteration and collection compatibility

- [x] 7.7.5.1 Support generic iterable contracts
- [x] 7.7.5.2 Infer element types from iterable sources
- [x] 7.7.5.3 Support generic functions accepting iterable arguments
- [x] 7.7.5.4 Support generic user-defined collection classes
- [x] 7.7.5.5 Support inherited iterable implementations
- [x] 7.7.5.6 Resolve interface dispatch and ambiguous implementations
- [x] 7.7.5.7 Integrate built-in collections with iterable constraints
- [x] 7.7.5.8 Verify generic compatibility and ownership restrictions

#### 7.7.6 — Iterator lifetime and mutation safety

- [x] 7.7.6.1 Establish loop-local iterator ownership
- [x] 7.7.6.2 Prevent iterator state and borrowed resource escape
- [x] 7.7.6.3 Handle collection destruction and replacement
- [x] 7.7.6.4 Preserve weak element expiration
- [x] 7.7.6.5 Enforce structural mutation rules
- [x] 7.7.6.6 Support user-defined mutation detection
- [x] 7.7.6.7 Verify nested and simultaneous iteration
- [x] 7.7.6.8 Guarantee cleanup after partial iterator construction
- [x] 7.7.6.9 Verify allocation failure and exactly-once destruction

#### 7.7.7 — Control flow, suspension and exception integration

- [x] 7.7.7.1 Model iterator initialization in shared control flow
- [x] 7.7.7.2 Model advancement and exhaustion
- [x] 7.7.7.3 Integrate element smart casts
- [x] 7.7.7.4 Handle break, continue and return cleanup
- [x] 7.7.7.5 Handle exceptions during iterator operations
- [x] 7.7.7.6 Integrate try, catch and finally
- [x] 7.7.7.7 Analyze implicit iterator calls for suspension
- [x] 7.7.7.8 Preserve atomic block restrictions
- [x] 7.7.7.9 Verify cancellation and fatal unwinding

#### 7.7.8 — User-defined collection access

- [x] 7.7.8.1 Define indexed read and write contracts
- [x] 7.7.8.2 Support user-defined indexed reads
- [x] 7.7.8.3 Support user-defined indexed assignments
- [x] 7.7.8.4 Validate index and element types
- [x] 7.7.8.5 Preserve weak receiver checks
- [x] 7.7.8.6 Guarantee single evaluation of receivers and indices
- [x] 7.7.8.7 Preserve ownership and replacement guarantees
- [x] 7.7.8.8 Integrate generic indexed access
- [x] 7.7.8.9 Verify built-in collection compatibility

#### 7.7.9 — User-defined collection examples

- [x] 7.7.9.1 Implement a numeric range
- [x] 7.7.9.2 Implement a generic stack
- [x] 7.7.9.3 Implement a generic queue
- [x] 7.7.9.4 Implement a collection of weak objects
- [x] 7.7.9.5 Implement a collection wrapping embedded storage
- [x] 7.7.9.6 Implement a generic collection algorithm
- [x] 7.7.9.7 Verify all examples use ordinary Meo language features

#### 7.7.10 — Compiler consolidation and final verification

- [x] 7.7.10.0 Final consolidation audit
- [x] 7.7.10.1 Remove duplicated iteration and collection resolution logic
- [x] 7.7.10.2 Verify the complete iteration compatibility matrix
- [x] 7.7.10.3 Verify positive and negative generic inference cases
- [x] 7.7.10.4 Verify ownership and lifetime rejection diagnostics
- [x] 7.7.10.5 Stress nested iteration, mutation and expiration
- [x] 7.7.10.6 Run allocation-failure injection
- [x] 7.7.10.7 Verify exceptions, cancellation and fatal unwinding
- [x] 7.7.10.8 Verify C interoperability and backward compatibility
- [x] 7.7.10.9 Run sanitizer and leak verification on macOS and Linux WSL
- [x] 7.7.10.10 Complete specification and documentation review

### Phase 7.8 — General asynchronous runtime interface

The [design and audit](../language/async-runtime.md) define the shared lifecycle,
backend obligations, ownership rules and verification matrices. Phase 7.8 is complete.
Next is **7.9**, core language specification review.
Keep current C interoperability and built-in APIs compatible. Package
extraction remains in Phase 8.

#### 7.8.1 — Design and implementation audit

- [x] 7.8.1.0 Audit existing asynchronous runtime implementations
- [x] 7.8.1.1 Define core and standard library responsibilities
- [x] 7.8.1.2 Define asynchronous operation ownership
- [x] 7.8.1.3 Define operation states and allowed transitions
- [x] 7.8.1.4 Define backend capabilities and completion guarantees
- [x] 7.8.1.5 Define cancellation and termination semantics
- [x] 7.8.1.6 Define buffer and resource lifetime rules
- [x] 7.8.1.7 Define error handling and failure priority
- [x] 7.8.1.8 Establish compatibility and verification matrices
- [x] 7.8.1.9 Publish the design and synchronize the roadmap and AGENTS.md

#### 7.8.2 — Unified asynchronous operation lifecycle

The [shared lifecycle](../language/async-runtime.md#unified-operation-lifecycle-782)
centralizes registration, completion, rejection, result claims and disposal.
File reads keep their chunks and byte charges in private storage. Only the
owner can claim a matching result. Native access must end before disposal.
The [operation probe](../../tests/fixtures/async_operation_probe.h) checks
disposal counts and stale notifications. Linux WSL and macOS passed nine
async cases, 35 scheduler and cleanup cases, native interoperability tests
and leak checks. Persistent allocation failures covered 78 operation,
67 file and 45 socket points per platform.

- [x] 7.8.2.0 Audit duplicated operation lifecycle logic
- [x] 7.8.2.1 Separate backend-specific storage from common operation state
- [x] 7.8.2.2 Centralize operation creation and registration
- [x] 7.8.2.3 Centralize submission and submission failure
- [x] 7.8.2.4 Centralize completion publication
- [x] 7.8.2.5 Centralize result collection and commit
- [x] 7.8.2.6 Centralize operation destruction
- [x] 7.8.2.7 Preserve stale and duplicate notification protection
- [x] 7.8.2.8 Guarantee exactly-once cleanup
- [x] 7.8.2.9 Verify lifecycle transitions and allocation failures

#### 7.8.3 — General backend interface

The [private interface](../language/async-runtime.md#private-backend-interface-783)
supports readiness, completion and bounded blocking adapters. File jobs
share the worker queue implementation. The [backend probe](../../tests/fixtures/async_backend_probe.h)
checks provider identity, rejection, inline completion, queue limits,
cancellation and delayed acknowledgement during shutdown. On macOS and
Linux WSL, all ten async cases passed runtime validation, sanitizer and
leak checks. The backend probe also passed 100 repeated runs per host.

- [x] 7.8.3.1 Define the backend registration contract
- [x] 7.8.3.2 Define submission and rejection behavior
- [x] 7.8.3.3 Support immediate and deferred completion
- [x] 7.8.3.4 Support readiness-based operations
- [x] 7.8.3.5 Support completion-based operations
- [x] 7.8.3.6 Support bounded blocking workers
- [x] 7.8.3.7 Define backend cancellation requests
- [x] 7.8.3.8 Define final access acknowledgement
- [x] 7.8.3.9 Define backend shutdown and draining
- [x] 7.8.3.10 Verify independent mock backends

#### 7.8.4 — Scheduler, suspension and deadlines

The [scheduler rules](../language/async-runtime.md#scheduler-and-deadlines-784)
cover publication before parking, timeout priority and cancellation before
delivery. The [operation probe](../../tests/fixtures/async_operation_probe.h)
exercises both sides of registration, nested waits and worker affinity.

- [x] 7.8.4.1 Consolidate asynchronous wait registration
- [x] 7.8.4.2 Centralize parking and resumption
- [x] 7.8.4.3 Prevent lost wakeups
- [x] 7.8.4.4 Standardize monotonic deadlines
- [x] 7.8.4.5 Define timeout versus completion priority
- [x] 7.8.4.6 Handle simultaneous cancellation and completion
- [x] 7.8.4.7 Preserve isolate and worker affinity
- [x] 7.8.4.8 Integrate suspension analysis and atomic restrictions
- [x] 7.8.4.9 Verify scheduler fairness and nested waits

#### 7.8.5 — Cancellation, acknowledgement and shutdown

The [shutdown rules](../language/async-runtime.md#cancellation-and-shutdown-785)
separate revocation from final access. The [backend probe](../../tests/fixtures/async_backend_probe.h)
covers task loss, queued and running timeouts, inline cancellation,
delayed acknowledgement past the shutdown warning and duplicate notices.
Verified on Linux WSL and macOS with allocation failures and leak checks.

- [x] 7.8.5.1 Separate cancellation requests from terminal completion
- [x] 7.8.5.2 Revoke result delivery immediately
- [x] 7.8.5.3 Support cancellation before backend execution
- [x] 7.8.5.4 Support cancellation during backend execution
- [x] 7.8.5.5 Handle late completion safely
- [x] 7.8.5.6 Integrate logical closure and physical release
- [x] 7.8.5.7 Handle task and isolate termination
- [x] 7.8.5.8 Implement coordinated backend shutdown
- [x] 7.8.5.9 Report outstanding and unresponsive operations
- [x] 7.8.5.10 Verify exactly-once release across all supported exits

#### 7.8.6 — Buffer and resource lifetime safety

The [buffer rules](../language/async-runtime.md#buffers-and-resource-transfers-786)
cover snapshotting, destination validation and resource moves. The
[socket probe](../../tests/fixtures/async_socket_probe.h) checks resize,
replacement, expiry and cancellation. The [operation probe](../../tests/fixtures/async_operation_probe.h)
checks short reads, invalid outputs and rejected moves with outstanding work.
Verified on Linux WSL and macOS with allocation failures and leak checks.

- [x] 7.8.6.1 Centralize outgoing data snapshots
- [x] 7.8.6.2 Centralize incoming native storage
- [x] 7.8.6.3 Validate buffer bounds and capacity
- [x] 7.8.6.4 Revalidate destination identity after suspension
- [x] 7.8.6.5 Handle resized, replaced and expired destinations
- [x] 7.8.6.6 Prevent asynchronous managed pointer retention
- [x] 7.8.6.7 Prevent resource transfer during outstanding operations
- [x] 7.8.6.8 Guarantee safe partial-result handling
- [x] 7.8.6.9 Verify interrupted copies and cleanup

#### 7.8.7 — Operation limits and failure semantics

The [shared limits](../architecture/runtime.md#asynchronous-operation-limits)
cover requests, native buffers and workers per blocking pool. The
[backend probe](../../tests/fixtures/async_backend_probe.h) checks overload,
recovery after acknowledgement, native codes and allocation-free cancellation.
Verified on Linux WSL and macOS with boundary tests, persistent allocation
failures, sanitizers and leak checks.

- [x] 7.8.7.1 Define configurable pending-operation limits
- [x] 7.8.7.2 Define configurable native buffer limits
- [x] 7.8.7.3 Define backend concurrency limits
- [x] 7.8.7.4 Centralize allocation accounting
- [x] 7.8.7.5 Implement overload and backpressure behavior
- [x] 7.8.7.6 Standardize asynchronous error categories
- [x] 7.8.7.7 Preserve native error information
- [x] 7.8.7.8 Preserve exception and cleanup failure priority
- [x] 7.8.7.9 Guarantee allocation-free mandatory cleanup
- [x] 7.8.7.10 Verify exhaustion, recovery and persistent allocation failure

#### 7.8.8 — Existing backend consolidation

The [built-in backends](../language/async-runtime.md#existing-backends-788)
share admission, provider identity checks, cancellation, disposal and
shutdown. The [mixed test](../../tests/fixtures/modules/async_mixed/main.meo)
verifies shared capacity and recovery across callbacks, TCP and files.
Verified on Linux WSL and macOS with native C compatibility, sanitizer,
leak and allocation-failure tests.

- [x] 7.8.8.1 Migrate simulated asynchronous operations
- [x] 7.8.8.2 Migrate asynchronous filesystem operations
- [x] 7.8.8.3 Migrate TCP readiness operations
- [x] 7.8.8.4 Migrate retained callback waits
- [x] 7.8.8.5 Consolidate native resource operation tracking
- [x] 7.8.8.6 Remove duplicated cancellation and cleanup paths
- [x] 7.8.8.7 Remove remaining backend-specific fields from common operation state
- [x] 7.8.8.8 Verify existing public API compatibility
- [x] 7.8.8.9 Verify existing C interoperability

#### 7.8.9 — General Meo library interface

The [package interface](../language/async-runtime.md#package-operations-789)
shares blocking workers and the existing operation lifecycle. The
[byteops module](../../tests/fixtures/modules/byteops/byteops.meo)
and [test application](../../tests/fixtures/modules/async_library/main.meo)
exercise independent native adapters, typed wrappers, resource lifetime,
partial results, rejected output, deadlines and cancellation. Verified
on Linux WSL and macOS with allocation failures, sanitizers, leak checks
and C interoperability tests.

- [x] 7.8.9.1 Define the minimal library-facing asynchronous interface
- [x] 7.8.9.2 Support typed operation inputs and results
- [x] 7.8.9.3 Support resource-bound operations
- [x] 7.8.9.4 Support deadlines and cancellation
- [x] 7.8.9.5 Enforce ownership and non-escape restrictions
- [x] 7.8.9.6 Integrate compiler suspension analysis
- [x] 7.8.9.7 Enforce atomic and cleanup restrictions
- [x] 7.8.9.8 Support ordinary Meo package wrappers
- [x] 7.8.9.9 Implement an independent example asynchronous library
- [x] 7.8.9.10 Verify that a new backend requires no compiler changes

#### 7.8.10 — Final consolidation and verification

The [final audit](../language/async-runtime.md#final-consolidation-and-verification-7810)
unified scoped blocking waits and verified all twelve asynchronous fixtures.
The counted sweep covered 749 allocation positions on Linux WSL and 766
on macOS, each with single and persistent failures. TCP retries vary by run.
The rejection, resource, C interoperability, low-limit, stress, sanitizer
and leak checks passed on both platforms.

- [x] 7.8.10.0 Final consolidation audit
- [x] 7.8.10.1 Remove duplicated asynchronous runtime logic
- [x] 7.8.10.2 Verify the complete operation compatibility matrix
- [x] 7.8.10.3 Verify ownership and escape rejection diagnostics
- [x] 7.8.10.4 Stress concurrent operations and completion races
- [x] 7.8.10.5 Stress cancellation, timeout and shutdown races
- [x] 7.8.10.6 Run exhaustive allocation-failure injection
- [x] 7.8.10.7 Verify native handle and operation accounting
- [x] 7.8.10.8 Verify C interoperability and backward compatibility
- [x] 7.8.10.9 Run sanitizers and leak detection on macOS and Linux WSL
- [x] 7.8.10.10 Complete specification and documentation review

### Phase 7.9 — Core language specification review

The [V1 specification guide and source audit](../language/specification.md)
record rule precedence, current evidence and remaining questions.
The V1 core review and Windows verification are complete. Step 7.9.10.9
still requires Linux WSL and macOS sanitizer and leak checks.
See [the verification record](../language/specification.md#windows-verification-at-7910) for coverage and limitations.
A checked review item records work performed. It does not certify every
implementation path. Keep library extraction in Phase 8.

#### 7.9.1 — Specification consolidation

- [x] 7.9.1.1 Inventory specification documents
- [x] 7.9.1.2 Establish authority and precedence
- [x] 7.9.1.3 Identify conflicting and superseded rules
- [x] 7.9.1.4 Separate implemented, proposed and deferred behavior
- [x] 7.9.1.5 Reconcile historical syntax with implemented syntax
- [x] 7.9.1.6 Establish the V1 feature compliance matrix
- [x] 7.9.1.7 Map rules to compiler, runtime and test evidence

#### 7.9.2 — Ownership and memory-safety compliance

The [ownership audit](../language/ownership.md#ownership-verification-792)
added root reachability checks and shared owner validation. Scope exit,
replacement, cancellation and delayed native release are covered by the
[combined regression](../../tests/fixtures/ownership_interactions.meo).

- [x] 7.9.2.1 Verify single-owner invariants
- [x] 7.9.2.2 Verify strong local and static root restrictions
- [x] 7.9.2.3 Verify embedded ownership trees
- [x] 7.9.2.4 Verify weak expiration and revalidation
- [x] 7.9.2.5 Verify closure and callable ownership
- [x] 7.9.2.6 Verify collection and generic ownership
- [x] 7.9.2.7 Verify native resource ownership exceptions
- [x] 7.9.2.8 Verify asynchronous lifetime and non-escape
- [x] 7.9.2.9 Verify destruction across all supported exits
- [x] 7.9.2.10 Correct confirmed ownership violations and add regressions

#### 7.9.3 — Type-system consistency

The [expression rules](../language/type-capabilities.md#expression-compatibility-793)
now share primitive conversion and callable availability checks. Linux
WSL and macOS passed the generic matrix (788 accepted, 1,663 rejected),
637 rejection cases, focused runtime, C compatibility and leak checks.

- [x] 7.9.3.1 Reconcile types with the capability tables
- [x] 7.9.3.2 Verify assignment, conversion and equality
- [x] 7.9.3.3 Verify nullable and weak reference semantics
- [x] 7.9.3.4 Verify generic specialization and constraints
- [x] 7.9.3.5 Verify callable and interface compatibility
- [x] 7.9.3.6 Identify duplicate and inconsistent type classifications
- [x] 7.9.3.7 Verify consistent diagnostics

#### 7.9.4 — Syntax and expression consistency

- [x] 7.9.4.1 Verify identifier prefixes and visibility
- [x] 7.9.4.2 Verify operator precedence and associativity
- [x] 7.9.4.3 Verify evaluation order and single evaluation
- [x] 7.9.4.4 Verify assignment and initialization
- [x] 7.9.4.5 Verify nullable access, assertions and smart casts
- [x] 7.9.4.5.1 Implement [null-coalescing throw expressions](../language/syntax.md#throwing-on-absence) (`?? throw`)
- [x] 7.9.4.6 Verify function and method invocation
- [x] 7.9.4.6.1 Use `=` for [named arguments](../language/syntax.md#function-overloads-and-named-parameters) and remove colon-based labels
- [x] 7.9.4.7 Verify indexing, iteration and switch expressions
- [x] 7.9.4.8 Verify rejection of unsupported syntax

#### 7.9.5 — Classes, functions and module semantics

- [x] 7.9.5.1 Verify construction and partial construction
- [x] 7.9.5.2 Verify inheritance and interface contracts
- [x] 7.9.5.3 Verify private, protected and public access
- [x] 7.9.5.4 Verify static initialization and destruction
- [x] 7.9.5.5 Verify closures and callable references
- [x] 7.9.5.6 Verify module visibility and imports
- [x] 7.9.5.7 Verify package identity and dependency restrictions

#### 7.9.6 — Control flow, exceptions and cleanup

- [x] 7.9.6.1 Verify branches, loops and nested switches
- [x] 7.9.6.2 Verify return, break and continue
- [x] 7.9.6.3 Verify exception propagation and rethrow
- [x] 7.9.6.4 Verify finally execution guarantees
- [x] 7.9.6.5 Verify failure priority
- [x] 7.9.6.6 Verify emergency exception storage
- [x] 7.9.6.7 Verify cancellation and fatal unwinding
- [x] 7.9.6.8 Verify allocation-free mandatory cleanup

#### 7.9.7 — Concurrency and suspension semantics

- [x] 7.9.7.1 Verify suspension analysis
- [x] 7.9.7.2 Verify atomic execution
- [x] 7.9.7.3 Verify task ownership and cancellation
- [x] 7.9.7.4 Verify isolate independence
- [x] 7.9.7.5 Verify channel and message compatibility
- [x] 7.9.7.6 Verify deadlines and timeouts
- [x] 7.9.7.7 Verify asynchronous operation lifetime
- [x] 7.9.7.8 Verify scheduler shutdown guarantees
- [x] 7.9.7.9 Document native blocking limitations

#### 7.9.8 — Unsafe operations and C interoperability

- [x] 7.9.8.1 Define unsafe responsibilities
- [x] 7.9.8.2 Verify native pointer and resource restrictions
- [x] 7.9.8.3 Verify callback lifetime
- [x] 7.9.8.4 Verify imported and exported signatures
- [x] 7.9.8.5 Verify ownership contracts across C boundaries
- [x] 7.9.8.6 Verify native failure and cleanup
- [x] 7.9.8.7 Establish the existing C ABI compatibility baseline

#### 7.9.9 — Core language and standard library boundary

The [boundary review](../language/core-library-boundary.md) maps current implementations,
ownership rules and compatibility checks to each Phase 8 milestone.

- [x] 7.9.9.1 Identify permanent language semantics
- [x] 7.9.9.2 Identify required runtime primitives
- [x] 7.9.9.3 Classify console, process, filesystem, TCP and text APIs
- [x] 7.9.9.4 Evaluate strings, collections, channels and runtime-backed types individually
- [x] 7.9.9.5 Map compiler dependencies and preserve source and ABI compatibility
- [x] 7.9.9.6 Record Phase 8 extraction boundaries and unresolved decisions

#### 7.9.10 — Final core verification

- [x] 7.9.10.1 Audit compiler consolidation
- [x] 7.9.10.2 Verify the complete language compliance matrix
- [x] 7.9.10.3 Verify cross-feature interactions
- [x] 7.9.10.4 Verify ownership and escape diagnostics
- [x] 7.9.10.5 Run allocation-failure injection
- [x] 7.9.10.6 Stress destruction, cancellation and shutdown
- [x] 7.9.10.7 Verify native handle accounting
- [x] 7.9.10.8 Verify C interoperability and backward compatibility
- [ ] 7.9.10.9 Run sanitizers and leak detection on Linux WSL and macOS
- [x] 7.9.10.10 Finalize the V1 core specification

### Phase 8 — Compiler and standard library separation

The [type classification audit and shared query](../records/audits/type-classification.md)
cover 8.1.1 through 8.1.12. Console package separation and dependency verification are complete through 8.3.14.12. The [urgent refactor checklist](../../urgent_refactor.md) records the completed repairs and the section 10 [V1 baseline](../records/audits/v1-library-baseline.md). The [library boundary](../language/core-library-boundary.md)
defines which guarantees stay in the language and runtime.

Use compiler revision `2b9180b` as the 8.9.1 pre-extraction baseline. Compare each
extraction with the same programs, failure cases and C clients. Remove
superseded code once parity is established. Use 8.8 for the final audit.
Phase 7's outstanding WSL and macOS checks remain tracked under 7.9.10.9.

| Step | Milestone |
|---|---|
| 8.1 | Separate runtime-backed types from collection classifications |
| 8.2 | Establish standard library package infrastructure |
| 8.3 | Extract console and basic process functions |
| 8.4 | Extract filesystem functionality |
| 8.5 | Extract TCP and asynchronous I/O APIs |
| 8.6 | Extract text and conversion utilities |
| 8.7 | Evaluate collection API extraction |
| 8.8 | Remove redundant compiler special cases |
| 8.9 | V1 compatibility and verification baseline |

#### 8.1 — Separate runtime-backed types from collection classifications

- [x] 8.1.1 Audit collection and runtime-backed type classifications and document the design
- [x] 8.1.2 Define the common type classification and capability model
- [x] 8.1.3 Separate runtime-backed type identities from collection tags
- [x] 8.1.4 Unify runtime-backed type recognition in the parser
- [x] 8.1.5 Unify type compatibility and generic argument validation
- [x] 8.1.6 Separate collection operations from runtime-backed receiver resolution
- [x] 8.1.7 Unify indexing, iteration and method capability checks
- [x] 8.1.8 Integrate ownership, borrowing, transfer and escape restrictions
- [x] 8.1.9 Integrate suspension, atomic and cleanup restrictions
- [x] 8.1.10 Simplify constructor, method and destruction C generation
- [x] 8.1.11 Remove obsolete runtime `LIST_*` tags and numeric range checks
- [x] 8.1.12 Verify compatibility, diagnostics, allocation failures and cleanup

#### 8.2 — Establish standard library package infrastructure

The [8.2.1 package contract](../language/core-packages.md#821-naming-contract)
uses one library package and one matching public entry module for each of
the five existing providers. The build ships the
[distribution directory](../language/core-packages.md#distribution-directory-in-822)
beside the compiler. [Package discovery](../language/core-packages.md#package-discovery-in-823)
supports `std.*` in package builds. Standalone sources still use `builtin.*`.

- [x] 8.2.1 Define standard library package structure and naming
- [x] 8.2.2 Establish a standard library distribution directory
- [x] 8.2.3 Integrate standard library discovery into package resolution
- [x] 8.2.4 Support standard library imports in standalone source compilation
  - Windows executable and C emission tests cover mixed local and standard
    imports, private provider dependencies and preservation of previous C
    output on discovery failure. See [standalone imports](../language/core-packages.md#standalone-imports).
- [x] 8.2.5 Preserve module identity, visibility and access restrictions
  - [Windows tests](../../tests/fixtures/standard_package_tests.py) cover both
    dependency import orders, shared exceptions, file-local aliases, private
    declarations, duplicate bindings, self-imports and provider cycles.
- [x] 8.2.6 Establish platform-specific native adapter support
  - [Standard adapters](../language/core-packages.md#native-adapters-in-826) use
    the existing native manifest table. Windows tests exercise target path
    selection, mixed explicit inputs, C emission, executables, library
    builds, allocation failures and preservation of prior outputs.
- [x] 8.2.7 Define standard library and compiler version compatibility
  - [Revision 1](../language/core-packages.md#compiler-compatibility-in-827) requires
    an exact match for each installed library in the resolved dependency graph.
    Release versions, lockfiles and the exported C ABI remain independent.
- [x] 8.2.8 Map existing `builtin.*` imports to compatible declarations
  - Both [import spellings](../language/core-packages.md#legacy-imports-in-828)
    resolve the same installed declarations and native inputs in CLI builds.
    The public compiler C API retains its existing built-in behavior.
- [x] 8.2.9 Support standard library dependencies in application and library builds
  - [Shared providers](../language/core-packages.md#application-and-library-dependencies-in-829)
    follow reachable imports across local libraries. Windows tests cover locked
    builds, native adapter sharing, an external C consumer and prior outputs.
- [x] 8.2.10 Verify package isolation, dependency resolution and compiler cleanup
  - [Windows verification](../language/core-packages.md#package-isolation-and-cleanup-verification-in-8210)
    covered isolated provider lookup, dependency cycles, compiler reuse after
    errors, allocation failures and stable handle counts. All 502 generated
    C comparisons and 707 rejection cases passed.

#### 8.3 — Extract console and basic process functions

- [x] 8.3.1 Audit console and basic process behavior ([contracts and extraction decisions](../records/audits/console-process-audit.md))
- [x] 8.3.2 Define minimal console and process runtime primitives ([private contracts](../records/audits/console-process-audit.md#832-private-runtime-primitives))
- [x] 8.3.3 Implement console declarations and exceptions in Meo ([provider contract](../language/core-packages.md#console-declarations-in-833))
- [x] 8.3.4 Extract console input and output operations ([Meo wrappers and private operations](../language/core-packages.md#console-operations-in-834-and-8313))
- [x] 8.3.5 Extract process argument and exit-code operations ([Meo process functions](../language/core-packages.md#process-arguments-and-exit-status-in-835))
- [x] 8.3.6 Preserve Unicode, EOF, error and flushing behavior ([Windows compatibility checks](../language/core-packages.md#console-compatibility-in-836))
- [x] 8.3.7 Preserve function references and callable compatibility ([signatures and ownership](../language/core-packages.md#function-references-in-837))
- [x] 8.3.7.1 Share [Linux and macOS process argument access](../language/core-packages.md#macos-process-arguments-in-8371) across ordinary and scheduled programs
- [x] 8.3.8 Move `print()` to `std.console`, migrate callers to explicit imports and remove the compiler special case
  - [Approved design](../language/core-packages.md#printing-after-838) supports
    `console.print(value)` or `import std.console { print };` with existing calls.
  - The [formatting fixture](../../tests/fixtures/console_print.meo) checks
    evaluation order, scalar and nullable values, and line endings. Each line
    flushes stdout. Output errors raise `ConsoleError`. Formatting temporaries
    participate in the allocation-failure sweep.
- [x] 8.3.9 Remove redundant compiler declarations and lowering
  - [Compiler integration](../language/core-packages.md#compiler-integration-in-839) shares provider sources and call cleanup with the standard compilation path.
- [x] 8.3.10 Verify compatibility, allocation failures and cleanup ([rechecked after package separation](../records/audits/console-process-audit.md#8310-verification-after-package-separation))
- [x] 8.3.11 Move [console platform I/O](../records/audits/console-process-audit.md#8311-native-implementation-and-ownership) into package-owned C and verify cleanup
- [x] 8.3.12 Resolve [standalone C and managed string interop](../records/audits/console-process-audit.md#8312-standalone-c-and-managed-strings) and remove compiler-specific console bindings
- [x] 8.3.13 [Independent console package](../records/audits/console-process-audit.md#8313-independent-console-package) using ordinary C interop and `meo.toml`.
  - [Windows verification](../records/audits/console-process-audit.md#windows-verification) includes single and persistent allocation failures, error traces, package isolation and child handle cleanup.

#### 8.3.14 — Independent native package architecture

- [x] 8.3.14.1 [Audit installed package dependencies, native calls and remaining compiler bindings](../records/audits/native-package-audit.md)
- [x] 8.3.14.2 [Define compiler, runtime and package boundaries](../language/native-packages.md)
- [x] 8.3.14.3 [Define the common manifest, source, native and test layout](../language/native-packages.md#83143-common-package-layout)
- [x] 8.3.14.4 [Evaluate multiple native sources against the single-source baseline](../language/native-packages.md#83144-multiple-native-sources).
- [x] 8.3.14.5 [Evaluate platform selection](../language/native-packages.md#83145-platform-selection)
- [x] 8.3.14.6 [Define borrowed string and buffer lifetimes](../language/native-packages.md#83146-borrowed-string-and-buffer-lifetimes).
- [x] 8.3.14.7 [Native resource acquisition and release](../language/native-packages.md#83147-native-resource-acquisition-and-release)
- [x] 8.3.14.8 [Asynchronous completion and acknowledgement](../language/native-packages.md#83148-asynchronous-completion-and-acknowledgement)
- [x] 8.3.14.9 [Error translation and remaining gaps](../language/native-packages.md#83149-error-translation-and-remaining-gaps)

Sections 1 and 2 cover the common design and dependency verification.

- [x] 8.3.14.10 Verify [dependency rules](../language/native-packages.md#831410-dependency-resolution) and transitive native inputs for standalone, application and library builds
- [x] 8.3.14.11 Establish reusable [replacement and isolation tests](../language/native-packages.md#831411-package-independence) with dependencies and legacy imports

- [x] Checklist item 3 — [C interoperability and independent `std.native`](../records/audits/c-interop-plan.md).
  The decoder and exception live in the package. Core conversions retain the checked exception layout.
  - [x] 3.1 [Audit the C interoperability contract](../records/audits/c-interop-audit.md) across Windows, Linux WSL and macOS
  - [x] 3.2 Generalize [scoped buffer parameters](../language/syntax.md#scoped-buffer-parameters) with shared reads, exclusive writes and unchanged ABI v2 exports
  - [x] 3.3 Bridge [counted bytes and managed strings](../language/syntax.md#counted-utf-8-conversion) with checked reads and independent storage
  - [x] 3.4 Standardize native results and error translation
  - [x] 3.5 Verify persistent state and resource ownership
  - [x] 3.6 Define asynchronous completion and final access
  - [x] 3.7 Verify [ABI compatibility and cleanup](../language/native-results.md#37-verification) on Windows, Linux WSL and macOS
  - [x] 3.8 Physically extract [`std.native`](../language/native-packages.md#streaming-decoder-extraction-in-38) with ordinary class ownership and a package C adapter
  - [x] 3.9 Prove [independent replacement](../records/audits/c-interop-plan.md#39-prove-independent-replacement) with a fixed compiler on Windows, Linux WSL and macOS
- [x] Checklist item 4 — [`std.text` shared UTF-8 utilities](../language/core-packages.md#shared-utf-8-conversions).
  Revision 10 adds whole-string encoding and complete-range decoding in Meo.
  Console uses both operations. `std.native` retains the decoder and conversion error.
  The remaining text work stays in 8.6.
- [x] 8.3.14.12 [Verify console dependencies, replacement and cleanup](../records/audits/console-process-audit.md#831412-console-dependency-review) on Windows, Linux WSL and macOS.
- [x] Checklist item 6 — Move [binary I/O, creation, truncation and metadata](../architecture/filesystem-adapters.md#package-entry-points) into `std.filesystem` with package-owned platform paths and ordinary C interop.
  Revision 11 removes five compiler bindings. Windows, Linux WSL and macOS
  passed [replacement and cleanup checks](urgent-refactor-limitations.md#6-filesystem-platform-extraction).

#### 8.4 — Extract filesystem functionality

- [x] 8.4.1 Audit [filesystem APIs and failure guarantees](../records/audits/filesystem-audit.md)
- [x] 8.4.2 Define [minimal filesystem native adapters](../architecture/filesystem-adapters.md)
- [x] 8.4.2.1 Support synchronous filesystem operations on macOS
- [x] 8.4.3 Extract [FileError, FileInfo and PathKind](../architecture/filesystem-adapters.md#843-public-types)
- [x] 8.4.4 Extract [binary read and write operations](../architecture/filesystem-adapters.md#844-binary-operations)
- [x] 8.4.5 Extract [file creation, truncation and metadata](../architecture/filesystem-adapters.md#845-creation-truncation-and-metadata)
- [x] 8.4.6 Extract [text reading, writing and saving](../architecture/filesystem-adapters.md#846-synchronous-text-files)
  into `std.filesystem`. Revision 12 removes both synchronous read overloads and
  both text writers from the compiler. [Verification](urgent-refactor-limitations.md#846-synchronous-text-files)
  covers Windows, Linux WSL and macOS.
- [x] 8.4.7 Extract directory creation and listing
- [x] 8.4.8 Extract removal and rename operations
- [x] 8.4.9 Extract asynchronous file reading
- [x] 8.4.10 Preserve callable, suspension and cleanup semantics
- [x] 8.4.11 Remove filesystem-specific compiler logic
- [x] 8.4.12 Verify handle accounting, allocation failures and compatibility

Revision 13 completes [filesystem extraction](../architecture/filesystem-adapters.md).
Scoped list replacement and bounded worker output support ordinary packages.
See [verification and limits](urgent-refactor-limitations.md#847-through-8412).

#### 8.5 — Extract TCP and asynchronous I/O APIs

After `std.process` extraction, [review blocking console calls, partial output and unused native code](../language/improvements.md#console-review-after-stdprocess-extraction).

- [x] Section 7 [basic process extraction](../records/audits/console-process-audit.md#section-7-process-startup)
  moves arguments, exit validation and `StreamReady` to revision 14.
  Revision 15 completes the process work below.
- [x] [Console follow-up](../records/audits/console-process-audit.md#console-follow-up-after-basic-process-extraction)
  removes terminal CR lookahead, checks output failures and avoids a
  temporary argument-count buffer during cleanup. Track host readiness
  in 8.5 and general unused code removal in 8.8.
- [x] 8.5.1 Audit TCP, child process and asynchronous runtime dependencies
- [x] 8.5.2 Identify missing capabilities in the package-facing async interface
- [x] 8.5.3 Define minimal asynchronous readiness and completion adapters
- [x] 8.5.4 Extract NetworkError and network declarations
- [x] 8.5.5 Implement TCP listener ownership using existing resource mechanisms
- [x] 8.5.6 Implement TCP stream ownership using existing resource mechanisms
- [x] 8.5.7 Extract asynchronous connect and accept
- [x] 8.5.8 Extract asynchronous read and write
- [x] 8.5.9 Preserve deadlines, cancellation and backpressure
- [x] 8.5.10 Preserve logical close and deferred physical release
- [x] 8.5.11 Extract [child process and stream management](../records/audits/console-process-audit.md#child-ownership-and-readiness)
  through one typed resource and call-scoped transfers. `waitAsync` uses
  OS event notifications and the shared scheduler deadline queue.
- [x] 8.5.12 Remove redundant TCP and process compiler special cases
  - [x] Remove the child runtime tag, constructor, receiver, error layout and platform emitters.
  - [x] Remove duplicate factory, receiver and error declarations. R5 superseded the fixed endpoint contract with [package readiness declarations](../language/native-packages.md#network-readiness).
- [x] 8.5.13 Stress concurrent shutdown, cancellation and resource accounting

#### 8.6 — Extract text and conversion utilities

- [x] 8.6.1 [Audit string and conversion operations](../records/audits/string-conversion-audit.md) — 50 methods inventoried. All three hosts passed 24 runtime cases and the UTF-8 suite.
- [x] 8.6.2 [Define essential string runtime primitives](../language/string-primitives.md) — shared copying, alias-safe growth and scalar encoding. Verified on Windows, Linux WSL and macOS.
- [x] 8.6.3 [Separate string representation from utility operations](../language/string-primitives.md#863-runtime-separation)
- [x] 8.6.4 [Extract searching, slicing and transformation utilities](../language/string-primitives.md#864-text-operations)
- [x] 8.6.5 [Extract integer parsing and formatting](../language/string-primitives.md#865-integer-conversions)
- [x] 8.6.6 [Extract floating-point parsing and formatting](../language/string-primitives.md#866-floating-point-conversions)
- [x] 8.6.7 [Extract Unicode case conversion and queries](../language/string-primitives.md#867-unicode-case-operations)
- [x] 8.6.8 [Extract streaming UTF-8 decoding](../language/native-packages.md#868-streaming-utf-8)
- [x] 8.6.9 [Preserve existing method-call syntax and conversion semantics](../language/string-primitives.md#869-method-compatibility)
- [x] 8.6.10 [Include optional runtime functionality only when required](../language/string-primitives.md#8610-selective-native-inclusion)
- [x] 8.6.11 [Verify Unicode correctness, allocation failures and temporary cleanup](../language/string-primitives.md#8611-unicode-and-temporary-cleanup)

#### 8.7 — Evaluate collection API extraction

The [collection review](../records/audits/collection-extraction.md) retains existing methods and uses ordinary Meo for new algorithms that only require public access.

- [x] 8.7.1 Audit List, Map, Set and fixed-array operations
- [x] 8.7.2 Classify ownership-sensitive and ordinary collection operations
- [x] 8.7.3 Define essential collection runtime primitives
- [x] 8.7.4 Evaluate List utility extraction
- [x] 8.7.5 Evaluate Map utility extraction
- [x] 8.7.6 Evaluate Set operations and algebra extraction
- [x] 8.7.7 Evaluate binary data and endian utility extraction
- [x] 8.7.8 Reuse user-defined iteration and indexing where appropriate
- [x] 8.7.9 Verify embedded identities, weak expiration and mutation safety
- [x] 8.7.10 Measure compiler complexity and runtime performance
- [x] 8.7.11 Finalize which collection operations remain intrinsic

#### 8.8 — Remove redundant compiler special cases

The [runtime selection audit](../records/audits/v1-library-baseline.md#compiler-boundary-after-88)
distinguishes obsolete bindings from the two live exception layouts and
the fixed readiness contract. Whole-package dead code elimination remains
a separate optimization.

- [x] 8.8.1 Audit remaining compiler-specific library knowledge
- [x] 8.8.2 Remove obsolete built-in module declarations
- [x] 8.8.3 Remove obsolete parser type recognition
- [x] 8.8.4 Remove redundant semantic type checks
- [x] 8.8.5 Consolidate callable and method resolution
- [x] 8.8.6 Consolidate ownership and suspension checks
- [x] 8.8.7 Remove obsolete operation-specific C generation
- [x] 8.8.8 Consolidate runtime dependency selection
- [x] 8.8.9 Remove unused runtime fragments and internal helpers
- [x] 8.8.10 Audit compiler complexity, generated C size and build performance
- [x] 8.8.11 Verify behavior and compatibility after consolidation

#### 8.9 — V1 compatibility and verification baseline

See the [migration guide, measurements and verification scope](../records/audits/v1-library-baseline.md).
The baseline records the larger printing binaries as well as the reduction
in generated C for programs without Unicode case operations.

- [x] 8.9.1 Establish the pre-extraction compatibility baseline
- [x] 8.9.2 Verify existing source programs and examples
- [x] 8.9.3 Verify built-in and standard library import compatibility
- [x] 8.9.4 Verify ownership, weak references and escape diagnostics
- [x] 8.9.5 Verify generic compatibility and specialization
- [x] 8.9.6 Verify exceptions, cancellation and fatal cleanup
- [x] 8.9.7 Run allocation-failure injection across extracted APIs
- [x] 8.9.8 Verify native handle and asynchronous resource accounting
- [x] 8.9.9 Verify C and C++ ABI compatibility
- [x] 8.9.10 Run sanitizer and leak detection suites
- [x] 8.9.11 Compare compiler performance, executable size and generated C size
- [x] 8.9.12 Finalize standard library specifications and migration documentation

#### Post-extraction repairs

The [repair queue](urgent-refactor-limitations.md#repair-queue-after-section-10)
tracks 17 limitations in R1–R9. R1 completed [mixed inline and linked
functions](design/native-packages.md#r1-mixed-native-providers).
[R2](urgent-refactor-limitations.md#r2-verification) now selects reachable functions
and native dependencies after checking all bodies.
[R3](urgent-refactor-limitations.md#r3-verification) added multi-resource scoped
workers, staged diagnostics, cooperative cancellation probes and optional
per-isolate limits. [R3.1](urgent-refactor-limitations.md#r31-verification) verified
native cancellation and fallback for asynchronous filesystem reads on
all three hosts. [R3.2](urgent-refactor-limitations.md#r32-verification) verified direct
owner-side TCP transfers and bounded worker staging on all three hosts.
[R3.3](urgent-refactor-limitations.md#r33-verification) verified round-robin worker
admission, immediate rejection and cancellation on all three hosts.
[R3.4](urgent-refactor-limitations.md#r34-verification) passed the complete async
audit on Windows, Linux WSL and macOS, including cancellation accounting
and repeated queue rotation.
[R4](urgent-refactor-limitations.md#r4-verification) moved exception construction
to private Meo adapters in `std.native` and `std.net`. Revision 17 shares
UTF-8 validation while retaining checked native memory operations.
[R5 network package independence](urgent-refactor-limitations.md#r5-verification) passed on Windows, Linux WSL and macOS with standard library revision 18.
[R6 child process readiness](urgent-refactor-limitations.md#r6-verification) uses local registrations with revision 19. Cleanup covers the direct child only.
[R7 asynchronous console operations](urgent-refactor-limitations.md#r7-verification) use existing worker interfaces and preserve partial-output diagnostics.
[R7.1 console cancellation and input recovery](urgent-refactor-limitations.md#r71-verification) replaces blocking pool jobs with scoped readiness registrations in revision 20.
[R6.1 shared child readiness](urgent-refactor-limitations.md#r61-verification) replaces per-wait threads with a shared POSIX loop and Windows thread-pool waits in revision 21. Verified on Windows, macOS and Linux WSL.
[R8 native package structure](urgent-refactor-limitations.md#r8-verification) supports ordered inline sources and target or OS selection for ordinary and standard packages. See the [provider contract](../language/native-packages.md#native-inputs-after-r8).
[R8.1 independent C translation units and R8.2 embedded provider resolution](urgent-refactor-limitations.md#r81-and-r82-verification) support separate C files, ordered includes and target selection. Hosts requesting only C output supply units at link time.
[R9 final verification](urgent-refactor-limitations.md#r9-verification) completed on Windows, Linux WSL and macOS. All three passed package independence, the generic matrix, C/C++ upgrades and 15 asynchronous fault sweeps. The [updated baseline](../records/audits/v1-library-baseline.md#r9-verification) records ownership, leak checks, contention and the remaining print-related build costs.
The urgent repair queue is complete. The [8.6.1 audit](../records/audits/string-conversion-audit.md) is complete. The [8.6.2 primitive contract](../language/string-primitives.md) is verified. 8.6.3 separated string storage, operations and conversions and unified primitive formatting. 8.6.4 moved 21 string methods to the installed `std.text` adapter in revision 22. Windows, Linux WSL and macOS passed string, allocation failure and ABI regressions.

8.6.5 moved integer parsing, formatting and interpolation support to `std.text`
revision 23. The compiler keeps target range checks and nullable and throwing
semantics. See the [verification record](../language/string-primitives.md#865-integer-conversions).

8.6.6 moved decimal floating-point parsing, formatting and interpolation
support to `std.text` revision 24. Windows, Linux WSL and macOS verified
rounding, locale independence for finite values, allocation failures and
cleanup.

8.6.7 moved the Unicode 16.0.0 tables, case mapping and folding into
the private `textcase` dependency of `std.text` in revision 25. Windows,
Linux WSL and macOS verified all scalar lookups, selective table inclusion,
allocation-free folding and conversion cleanup.

8.6.8 verified the existing package-owned streaming decoder and limited
split-scalar staging to four bytes. Windows, Linux WSL and macOS passed
the UTF-8, ownership, cleanup and ABI checks.

8.6.9 unified built-in string call validation and conversion failure handling.
Windows, Linux WSL and macOS verified all 50 methods, 57 targeted diagnostics,
failure cleanup and ABI compatibility. 8.6.10 adds optional `native.select` rules to
ordered inline sources in revision 26. Windows, Linux WSL and macOS verified
the dependency matrix, ordinary package selection, UTF-8 and C/C++ clients.
8.6.11 passed on all three hosts. The scalar probe covered every Unicode
scalar and the temporary cleanup fixture passed 30 single and 30 persistent
allocation failures. See the [verification evidence](../language/string-primitives.md#8611-unicode-and-temporary-cleanup).

The [L1–L36 register](urgent-refactor-limitations.md#limitations-after-8610) tracks
compiler and package separation (L1–L9), strings and Unicode (L10–L14),
asynchronous and host behavior (L15–L23), language restrictions (L24–L31)
and memory safety and C interoperability (L32–L36). Its
[proposed priorities](urgent-refactor-limitations.md#suggested-follow-up-order)
are separate from committed milestones and the completed R1–R9 repairs.

- [x] [L1–L2 native dependency selection](urgent-refactor-limitations.md#l1-and-l2-verification)
  added opt-in inline blocks and selection for C units, headers and libraries.
  Windows, WSL and macOS verified application builds, C consumers and cleanup.
  See [manifest and block examples](../language/native-packages.md#l1-and-l2-native-selection).
- [x] [L3 and L14](urgent-refactor-limitations.md#l3-and-l14-verification) migrated
  five standard adapters and separated numeric parsing from formatting
  in revision 27. Windows, Linux WSL and macOS passed selection, package
  and cleanup checks. [Shared implementation groups](../language/native-packages.md#l3-standard-adapter-selection)
  remain together.
- [x] [L4 native dependency discovery](urgent-refactor-limitations.md#l4-verification) in revision 28 follows static helpers across selected inline files and validates explicit rules. Verified on Windows, Linux WSL and macOS.
- [x] [L5–L6 library operation review](urgent-refactor-limitations.md#l5-and-l6-verification) moves Boolean and Char4 parsing and string list joining to std.text in revision 29. The compiler retains method signatures, receiver checks and ownership-sensitive operations. Verified on Windows, Linux WSL and macOS.
- [x] [L8 build measurements](urgent-refactor-limitations.md#l8-verification) are complete on Windows, Linux WSL and macOS. Compare against R9 on all three hosts and Phase 7 on Windows and WSL. Keep emission, compile/link time and executable size separate.
- [x] [L8.1 package and native selection profiling](../records/audits/v1-library-baseline.md#l81-package-profiling) verified on Windows, Linux WSL and macOS. Use the disposable profiler and require byte-identical C. Preserve package identity and transitive helper selection when optimizing.
- [x] [L8.2 indexed native selection](../records/audits/v1-library-baseline.md#l82-indexed-native-selection) verified on Windows, Linux WSL and macOS. Keep helper names local to each provider during compilation and release the index before compaction. Compare emitted C with the profiler’s `--reference` option.
- [x] [L8.3 package filesystem work](../records/audits/v1-library-baseline.md#l83-package-filesystem-work) verified on Windows, Linux WSL and macOS. Keep the installed root and module paths scoped to one build graph. Check containment when reading sources and preserve lazy loading.
- [x] [L8.4 unused import evaluation](../records/audits/v1-library-baseline.md#l84-unused-imports) complete on Windows, Linux WSL and macOS. Validate explicit imports even when unused. Keep conditional native selection and static initialization lazy.
- [x] [L8.5 paired performance and memory checks](../records/audits/v1-library-baseline.md#l85-paired-verification) complete on Windows, Linux WSL and macOS. Use `tests/harness/profile_packages.py --compare` against the pre-L8.2 compiler with revision 29. Keep sanitizer runs separate from timings.
- [x] [L8.6 text compilation](../records/audits/v1-library-baseline.md#l86-text-compilation) verified on Windows, Linux WSL and macOS with revision 45. Keep the allocation arena and ordered function index scoped to one compilation. Borrow validated source files only within the owning graph. Compare against 9.10 using `profile_packages.py --text --compare` and require identical C. Run the collision and allocation probes, generic and diagnostic suites and separate leak checks. The older 7e8137e text cost gap remains.
- [x] [L15 blocking worker review](urgent-refactor-limitations.md#l15-verification) verified on Windows, Linux WSL and macOS. Skip work revoked before the final entry check. Keep leases and charges until acknowledgement. Noninterruptible host calls can still delay shutdown indefinitely.
- [x] [L17 stream storage handoff](urgent-refactor-limitations.md#l17-verification) verified on Windows, Linux WSL and macOS. Keep worker output private until acknowledgement and destination validation. Transfer its heap charge and storage together. Preserve rollback and test with `async_stream`.
- [x] [L18 bounded worker relief](urgent-refactor-limitations.md#l18-verification) verified on Windows, Linux WSL and macOS. Each default library and stream pool may start one reserve after `MEO_IO_RELIEF_MS` (50 ms, zero disables). Preserve explicit worker limits, fair dispatch, charges and shutdown joins.
- [x] [L19 shared capacity](urgent-refactor-limitations.md#l19-verification) verified on Windows, Linux WSL and macOS. Default each isolate to 75% of shared request slots and bytes, rounded down with a one-unit minimum. Respect explicit ceilings and retain charges until acknowledgement. Test with `async_capacity`.
- [x] [L20 console worker reuse](urgent-refactor-limitations.md#l20-verification) verified on Windows, Linux WSL and macOS. Share up to three package workers, allow one active async call per stream, acknowledge cancellation before reuse and join all workers at shutdown.
- [x] [L21–L22 child ownership and cleanup](urgent-refactor-limitations.md#l21-and-l22-verification) verified on Windows, Linux WSL and macOS. Keep launches inside private jobs or groups. Preserve POSIX group identity until release and transfer only the unreaped PID after the 250 ms wait budget. Run process_tree_tests.py, process_reactor_tests.py and platform stream probes.
- [x] [L10–L13 Unicode 17](urgent-refactor-limitations.md#l10-through-l13-verification) verified on Windows, Linux WSL and macOS. Install revision 30 together. Preserve explicit normalization, locale and word casing, exact equality and scalar title behavior. Run tests/harness/run_unicode_conformance.py and the Unicode allocation fixtures.

- [x] [L34 emergency containment](urgent-refactor-limitations.md#l34-verification) verified on Windows, Linux WSL and macOS. Run tests/harness/run_coroutine_state_probe.py for protected cleanup and emergency exit 125.

- [x] [L23.1–L23.3 direct console output](urgent-refactor-limitations.md#l23-verification) tracks UTF-8 offsets through Windows UTF-16 and CRLF conversion. A split pair reports -1. Never replay an uncertain prefix. Verified with tests/fixtures/console_input_tests.py on Windows, Linux WSL and macOS.

- [x] [L22.1–L22.4 deferred child cleanup](urgent-refactor-limitations.md#l221-through-l224-verification) verified on Windows, Linux WSL and macOS. Reserve a shared POSIX reaper slot or Windows completion wait before launch. Keep pending native storage alive until acknowledgement. Run process_tree_tests.py, process_reactor_tests.py and the platform allocation and pipe probes.
- [x] [L33 provider isolation](urgent-refactor-limitations.md#l33-verification) verified on Windows, Linux WSL and macOS. Retain in-process charges until final acknowledgement. For uncooperative providers use an owned helper process and copied messages. Test with `async_provider` and `retained_callback`.
- [x] [L24 constructor callback analysis](urgent-refactor-limitations.md#l24-verification) verified on Windows, Linux WSL and macOS. Preserve per-owner targets for simple stores and reject unresolved calls in restricted contexts. Test with `suspension_constructor`, `suspension_fields`, `suspension_flow` and `suspension_cleanup`.
- [x] [L24.1–L24.3](urgent-refactor-limitations.md#l241-through-l243-verification) verified on Windows, Linux WSL and macOS. Merge simple constructor branches and preserve callback targets through proven read-only weak arguments. Keep resource exposure independent. Include `suspension_weak` and `reject_suspend_weak_*` in regression runs.
- [x] [L24.4 checked callable evaluation](../language/callable-contracts.md) complete. Syntax deferred. Preserve inference, conservative rejection of unknown ordinary callbacks, separate atomic checks and weak lifetimes.
- [x] [L24.5 ownership, suspension and cleanup](urgent-refactor-limitations.md#l245-verification) verified on Windows, Linux WSL and macOS. Keep counted fault sweeps for `suspension_lifetime` and reject suspension through captured weak-field callbacks in `reject_suspend_weak_capture`.
- [x] [L27 switch receiver liveness](urgent-refactor-limitations.md#l27-verification) verified on Windows, Linux WSL and macOS. Preserve the proof only across safe normal and break exits. Test with `switch_receiver` and `reject_receiver_switch_*`.
- [x] [L27 protected breaks](urgent-refactor-limitations.md#l27-protected-breaks) verified on Windows, Linux WSL and macOS. Track receiver liveness through handlers and each finalizer. Include `switch_protected` and `reject_receiver_protected_*` in regression runs.
- [x] [L30 snapshot iteration](urgent-refactor-limitations.md#l30-verification) verified on Windows, Linux WSL and macOS. Permit scalar and string source writes only after every active cursor has completed proven snapshot construction. Test with `iterator_snapshot_write`, `iterator_mutate_mixed` and `iterator_simultaneous`.
- [x] [L30 helper analysis](urgent-refactor-limitations.md#l30-helper-verification) verified on Windows, Linux WSL and macOS. Follow direct helpers and reference-free value copies. Keep guards for reads of live mutable data and unproved calls. Run `iterator_snapshot_helpers` and the `iterator_mutate_*` cases.
- [x] [L30.1–L30.5 snapshot dependencies](urgent-refactor-limitations.md#l301-through-l305-verification) verified on Windows, Linux WSL and macOS. Check recursive groups, weak presence, static stores and all possible dispatch targets before relaxing guards. Run `iterator_dependencies` and `iterator_guard_*`.
- [x] [L31 computed iteration exceptions](urgent-refactor-limitations.md#l31-verification) verified on Windows, Linux WSL and macOS. Plan handlers from entry facts. During outer-loop analysis follow declared fields and indexes without evaluating the source. Run `iteration_computed`, `reject_iteration_computed_*` and `reject_iteration_nested_*`.
- [x] [L31.1–L31.7 call results and cursor exceptions](urgent-refactor-limitations.md#l311-through-l317-verification) verified on Windows, Linux WSL and macOS (82 diagnostics and 25 runtime cases each). Separate one-time construction from repeated calls. Check all reachable helpers and keep allocation failures and open dispatch conservative. Run `iteration_computed`, `reject_iteration_effect_*`, `iterator_dependencies` and `iterator_guard_*`.
- [x] [L31.8–L31.16 cursor flow and dispatch](urgent-refactor-limitations.md#l318-through-l3116-verification) verified on Windows, Linux WSL and macOS (89 diagnostics and 29 runtime cases each). Use the shared argument binder and flow walker. Recheck cursor targets after discovery and preserve allocation failures. Run `iteration_computed`, `reject_iteration_flow_*` and the generic and mutation guard suites.
- [x] [L36 weak resource observers](urgent-refactor-limitations.md#l36-verification) verified on Windows, Linux WSL and macOS (62 diagnostics, 32 accepted flow cases and 55 ownership rejections). Preserve one state per owner and field. Keep callback and resource proofs separate. Run `native_resource_flow_tests.py`, `native_owner_returns_tests.py` and `native_resource_alias_library_tests.py`.
- [x] [L36.1–L36.12 alias analysis](urgent-refactor-limitations.md#l361-through-l3612-verification) verified on Windows, Linux WSL and macOS (81 diagnostics, 42 accepted flow cases and 55 ownership rejections). Check each owner and field after dispatch registration. Merge aliases through shared control flow, inspect actual captures and retain runtime checks for uncertainty. Run the L36 suites above, including cancellation outside sanitizer mode.
- [x] [L25–L26 generic virtual methods and interface bounds](urgent-refactor-limitations.md#l25-and-l26-verification) verified on Windows, Linux WSL and macOS. Share checked dispatch across class and interface specializations. Preserve weak identity for interface arguments and require concrete layouts for embedded storage. Run `generic_virtual`, `generic_interface_bounds` and `generic_weak_scope` with allocation checks.
- [x] [L28–L29 generic iteration](urgent-refactor-limitations.md#l28-and-l29-verification) verified on Windows, Linux WSL and macOS. Preserve weak source lifetimes, combined method bounds and map key compatibility. Run `iterator_methods` and `iterator_pairs` with allocation checks.
- [x] [L29.1–L29.8 paired cursors](urgent-refactor-limitations.md#l29-paired-cursors) verified on Windows, Linux WSL and macOS. Call `currentValue()` only for paired loops. Guard the position after advancement, check both lifetimes after each read and unwind partially initialized bindings. Run the `cursor_pair*` cases with allocation checks.

| Step | Work | Status |
| --- | --- | --- |
| R3.1 | Cancellable native operations | Complete |
| R3.1.1 | Audit native cancellation capabilities on Windows, Linux WSL and macOS | [Audited](../records/audits/native-cancellation-audit.md) |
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

Keep storage and handles charged until native access ends. A cancelled wait
can finish earlier. Preserve single ownership and the public C ABI.

#### Moving I/O built-ins into standard library packages

This historical plan predates the completed package migrations. Continue
with [Phase 9](#phase-9--independent-standard-library-apis) for the remaining dependencies.

Keep `builtin.net` as the working reference until ordinary Meo packages can
provide the same ownership, cancellation and cleanup guarantees. Prefer
writing the standard library in Meo, with native adapters for platform APIs.

1. Keep scheduling, deadlines, cancellation, resource ownership and safe
   buffer access in the runtime. Expose a general asynchronous I/O interface
   that standard library and third-party packages can both use.
2. Migrate console, process and filesystem APIs incrementally, then move
   TCP clients and servers into `std.net`. Build future protocols such as TLS,
   HTTP and WebSocket as packages without new compiler special cases.
3. Retire each built-in and its compiler-specific lowering only after
   providing a migration path and verifying behavior, allocation failures,
   cancellation and shutdown against the existing fixtures.

### Phase 9 — Independent standard library APIs

Move library declarations, algorithms and provider selection into packages
while preserving V1 source compatibility, single ownership, deterministic
cleanup and the public C ABI. The [revision 30 audit](../records/audits/remaining-stdlib-boundary.md)
records the starting behavior and proposed architecture. The checklists below
track implementation. Phase 9 is complete. See the [final verification and rollback procedure](../records/phase-9/phase-9-verification.md).

| Step | Milestone | Requires |
| --- | --- | --- |
| 9.1 | [Establish the Phase 9 baseline](#91--establish-the-phase-9-baseline) | Start here |
| 9.2 | [Unify method resolution](#92--unify-method-resolution) | 9.1 |
| 9.3 | [Prove package declarations with string.contains](#93--prove-package-declarations-with-stringcontains) | 9.2 |
| 9.4 | [Prove owned results with string.trim](#94--prove-owned-results-with-stringtrim) | 9.3 |
| 9.5 | [Move text and formatting APIs into std.text](#95--move-text-and-formatting-apis-into-stdtext) | 9.4 |
| 9.6 | [Resolve native conversions by type](#96--resolve-native-conversions-by-type) | 9.4 |
| 9.6A | [Generalize default methods and extract scalar formatting](#96a--generalize-default-methods-and-extract-scalar-formatting) | 9.5 and 9.6 |
| 9.6B | [Move interpolation behavior into std.text](#96b--move-interpolation-behavior-into-stdtext) | 9.6A |
| 9.6C | [Extract string list joining](#96c--extract-string-list-joining) | 9.6A |
| 9.6D | [Evaluate package-owned string construction](#96d--evaluate-package-owned-string-construction) | 9.6B and 9.6C |
| 9.6E | [Enforce the string library boundary](#96e--enforce-the-string-library-boundary) | 9.6D |
| 9.6F | [Consolidate std.text source files](#96f--consolidate-stdtext-source-files) | 9.6E |
| 9.7 | [Separate collection algorithms from storage](#97--separate-collection-algorithms-from-storage) | 9.6C |
| 9.8 | [Make standard package discovery data driven](#98--make-standard-package-discovery-data-driven) | 9.4 |
| 9.9 | [Narrow host and readiness dependencies](#99--narrow-host-and-readiness-dependencies) | 9.1 |
| 9.10 | [Remove superseded paths and verify V1 compatibility](#910--remove-superseded-paths-and-verify-v1-compatibility) | 9.5 through 9.9 |

Use the numbered order by default. Follow the dependencies above when
working in parallel. Coordinate changes to the declaration index, helper selection
and snapshot generator across these milestones. The 9.6E boundary checks cover
formatting and list joining after removal of the shared text bridge.

For each step, record the change, comparison build, commands, host results
and remaining gaps before checking it off. Preserve the Phase 8 and R1–R9
history and stable L1–L36 IDs. If a distribution change is incompatible,
update the compiler and all manifests together, regenerate the snapshot and
keep the previous matched pair for rollback.

#### 9.1 — Establish the Phase 9 baseline

Compare unchanged V1 programs against a reproducible reference installation.

- [x] 9.1.1 Build `7e8137e` with stdlib revision 30 on Windows, Linux WSL and macOS. [Retained pairs, toolchains, flags, input hashes and rollback instructions](../records/phase-9/phase-9-baseline.md). All three compiled and ran the smoke program with identical library inputs.
- [x] 9.1.2 Extend [string_method_tests.py](../../tests/fixtures/string_method_tests.py) with the two locale case conversions, two word title methods and four normalization methods from [unicode_extensions.meo](../../tests/fixtures/unicode_extensions.meo). The 58 isolated method compilations, combined runtime validation and 65 diagnostics passed on Windows, Linux WSL and macOS with the [9.1.1 compilers](../records/phase-9/phase-9-baseline.md).
- [x] 9.1.3 Check all 58 string spellings individually without imports. [The matrix records signatures and result types](../../tests/fixtures/string_method_tests.py), checks the selected helper definition in each generated C file, and compiles each file with implicit declarations rejected. Unselected operation and Unicode helpers are absent. All 58 passed on Windows, Linux WSL and macOS using the [9.1.1 compilers](../records/phase-9/phase-9-baseline.md). The combined runtime check and 65 diagnostics passed on each host as well.
- [x] 9.1.4 Capture rejected arity, named arguments, nullable access, generic misuse and wrong types under the [string rules](../language/syntax.md#string-values). Windows, Linux WSL and macOS passed 58 isolated calls, combined runtime validation and 73 rejections each. Every rejection returned 1, matched the expected message fragment, resolved source path and line, and preserved the previous C output byte for byte. V1 omits columns. A multiline call checks the bad argument on line 4 separately from the method on line 3.
  Run `python tests/fixtures/string_method_tests.py --compiler <reference> --cc <clang>` with the [9.1.1 pairs](../records/phase-9/phase-9-baseline.md). Use bundled `llvm/bin/clang.exe` on Windows and `python3` with `/usr/bin/clang` on WSL and macOS.
- [x] 9.1.5 Add a [combined no-import program](../../tests/fixtures/string_method_tests.py) for a generic callable alias, a user method named `parseInt64`, inferred generic string calls, a closure and callable invocation, an unused normalization function, static initialization, left-to-right argument evaluation and a throwing argument. It compiles and runs with runtime validation, and its generated C omits the dead normalization helper. The complete matrix passed 58 isolated methods and 73 diagnostics on Windows, Linux WSL and macOS using the retained 9.1.1 compilers.
- [x] 9.1.6 Run [audit_std_boundary.py](../../tests/harness/audit_std_boundary.py) with `--cc` using the [9.1.1 reference compilers](../records/phase-9/phase-9-baseline.md) on Windows, Linux WSL and macOS. All three hosts produced the same 13-case package-removal matrix: control 13/13, missing `text/native/operations.h` 12/13 (only `trim` fails), missing `textcase/native/unicode_case_data.h` 12/13 (only `uppercase` fails), missing `textcase` 7/13, missing `native` 11/13, missing `text` 7/13, and missing all installed packages 6/13. A malformed `std.text` API allowed implicit `trim` but rejected an unused explicit text import. A malformed `std.native` API allowed implicit `NativeBuffer` but rejected its explicit import. An added `t.probeLength("abc")` declaration emitted as a qualified function, while `"abc".probeLength()` was rejected as an unknown string method. With the same imported graph and repeated string input, direct `byteLength()` used 1 allocation attempt and `t.probeLength(v_s)` used 3 on each host. Run `python3 tests/harness/audit_std_boundary.py --compiler <reference> --cc <clang>`; use the direct Python installation and bundled `llvm/bin/clang.exe` on Windows. These are baseline observations for 9.2–9.4, including the extra wrapper allocations.
- [x] 9.1.7 Run [runtime_selection.py](../../tests/harness/runtime_selection.py) with `--save-c` on Windows, Linux WSL and macOS using the retained compilers. Its dependency, selective package and Unicode checks passed, and all four benchmark programs built and ran on every host. The [measurement table and retained C locations](../records/phase-9/phase-9-baseline.md#917--runtime-selection-and-size-baseline) record allocation attempts, C bytes, executable bytes, emission time and compile/link time separately. The allocation probe builds run after the timing windows.
- [x] 9.1.8 Publish the [Phase 9.1 comparison record](../records/audits/remaining-stdlib-boundary.md#phase-91-comparison-record) alongside the boundary audit. It identifies the retained inputs, exact host commands, 9.1.2–9.1.7 results, emitted C locations, timing method and host limitations. The WSL and macOS retained C files matched their local copies by SHA-256; Windows C files were retained locally. The completed 9.1.5, 9.1.6 and 9.1.7 runs provide three-host execution evidence.

#### 9.2 — Unify method resolution

Keep accepted source and generated behavior stable while consolidating the compiler paths.

- [x] 9.2.1 [Trace the five direct consumers](../language/string-call-resolution.md#consumer-trace) and receiver facts through hints, generic discovery, flow and C emission. Helper selection follows reachable C lowering.
- [x] 9.2.2 Define an AST-owned resolved string call with target identity, source, receiver, parameters, result, provider, helper, borrow and effect information. It adds no independent allocation.
- [x] 9.2.3 Populate the record from the V1 table only after name and call-shape validation. Contextual argument typing remains in discovery and checking. Each specialization carries its own AST record.
- [x] 9.2.4 Route hints and generic discovery through the resolved result and parameters. Preserve V1 positional, generic and nullable-access diagnostics.
- [x] 9.2.5 Use the resolved strict-parse effect for exception flow. Resource and suspension walkers still inspect evaluated arguments and ordinary calls; a string operation has no resource target or intrinsic suspension. Preserve conservative allocation-failure edges and type probes without argument evaluation.
- [x] 9.2.6 Use the resolved provider, helper, parameters, result and parse mode for C lowering and reachable helper selection. The [three-host comparison](../language/string-call-resolution.md#verification) confirms unchanged argument order, temporary cleanup and static initialization paths.
- [x] 9.2.7 Sweep 354 compiler allocation failures and repeated accepted and rejected builds in one process on Windows, Linux WSL and macOS. All runs ended with no live compiler arena allocations. Compare two packages with the same function name alongside the built-in string method.
- [x] 9.2.8 Compare six byte-identical C programs, including exception and package-name cases, and 73 exact diagnostics against the 9.1.1 reference on all three hosts. The 58-method matrix and runtime-selection checks passed on all hosts. Executable allocation attempts remained 0, 11, 12 and 14. See the [verification record](../language/string-call-resolution.md#verification).

#### 9.3 — Prove package declarations with string.contains

A package author can add a query and replace its implementation with the same compiler executable.

- [x] 9.3.1 Specify typed package declarations, default scope and explicit imports. Resolve real members and primitives first. Define ambiguity diagnostics, qualified calls and the behavior of existing V1 spellings. See the [binding contract](../records/phase-9/phase-9-package-bindings.md#lookup-and-scope).
- [x] 9.3.2 Document the minimum declaration format and compatibility rules. Resolve any new language mechanism or syntax through [section 17](#17-open-issues-and-approval-gates) before adoption. The [minimum package data](../records/phase-9/phase-9-package-bindings.md#minimum-package-data) uses metadata and existing Meo function declarations; it adds no Meo source syntax.
- [x] 9.3.3 Add a [minimal distribution index](../records/phase-9/phase-9-package-bindings.md#933-distribution-index) for default declarations. It records only `string.contains → std.text` at revision 30, without a duplicate signature or private `textcase` entry. `tests/harness/check_default_bindings.py` passed on Windows, Linux WSL and macOS. Compiler loading starts in 9.3.4.
- [x] 9.3.4 Load the `contains` signature from stdlib through the ordinary Meo parser and use its checked result and argument types. Reject conflicts, mismatched signatures and unchecked effect metadata. The [implementation and three-host evidence](../records/phase-9/phase-9-package-bindings.md#934-typed-declaration-loading) include 58 methods, 73 diagnostics, six byte-identical C comparisons, runtime selection, 354 compiler allocation failures and a Linux LeakSanitizer sweep. Existing C lowering remains for 9.3.5–9.3.6.
- [x] 9.3.5 Generate the V1 compatibility signature from the package declaration. Dead calls without stdlib emit no helper; live calls fail without changing prior output. Resolver-free hosts passed 218 injected compiler allocation failures on each host. [Evidence](../records/phase-9/phase-9-package-bindings.md#935-through-938-verification).
- [x] 9.3.6 Pass both counted UTF-8 inputs as synchronous borrows to the package algorithm. Embedded zero, multibyte, owned, temporary, evaluation-order and throwing-argument cases passed on Windows, Linux WSL and macOS. [Evidence](../records/phase-9/phase-9-package-bindings.md#935-through-938-verification).
- [x] 9.3.7 Bind an ordinary Meo function as a pilot control. A disposable `std.text` adds `containsPilot`; true, false and restored true implementations passed as both method and qualified calls with one unchanged compiler on all three hosts. The extra ordinary binding is restricted to a literal bool return pending general effect analysis. [Evidence](../records/phase-9/phase-9-package-bindings.md#935-through-938-verification).
- [x] 9.3.8 Check default and explicit lookup, same-named user function, missing native helper and unreachable calls. The handwritten string `contains` row and C helper name are gone; the helper name remains in package index data and its generated resolver-free snapshot. All three hosts passed 58 methods, 73 diagnostics, six byte-identical C comparisons, runtime selection and allocation probes. Linux LeakSanitizer passed. [Evidence](../records/phase-9/phase-9-package-bindings.md#935-through-938-verification).

#### 9.4 — Prove owned results with string.trim

A package transformation can return an independent managed value with the same failure behavior as V1.

- [x] 9.4.1 Define a [result sink with one owner](../records/audits/string-owned-results.md). Generated C tracks an empty `MeoString` before calling the package helper; `meo_text_append` invalidates views on growth, and normal return transfers the owned value once.
- [x] 9.4.2 Bind `trim` and `trimSpace` to the same `std.text` helper in revision 31. Both package declarations return `string`; the generated V1 fallback remains available without a resolver. The [paired comparison](../records/audits/string-owned-results.md#verification) preserved six rejection diagnostics, source locations and existing C output on all three hosts.
- [x] 9.4.3 Exercise empty, unchanged, multibyte and embedded-zero inputs, plus results outliving a temporary receiver and mutation of the original buffer. The [owned-result fixture and memory checks](../records/audits/string-owned-results.md#verification) passed on Windows, Linux WSL and macOS.
- [x] 9.4.4 [Flow fixture](../records/audits/string-owned-results.md#944-947-verification) covers chained calls, a throwing receiver and argument, catch/finally, atomic and finally calls on Windows, Linux WSL and macOS.
- [x] 9.4.5 [Runtime allocation probe](../records/audits/string-owned-results.md#944-947-verification) measured 5 attempts with both V1 and package compilers on each host. Single and persistent failures at all sites left no live allocations, including after a prior trim result.
- [x] 9.4.6 [Adapter replacement](../records/audits/string-owned-results.md#944-947-verification) changed and restored both aliases with one compiler binary on each host. Emitted C had one selected implementation and no obsolete trim helper.
- [x] 9.4.7 Removed the two compiler rows and obsolete helper. The [58-method matrix, 73 diagnostics, six exact paired rejections, runtime selection and 3487 compiler allocation-failure sites](../records/audits/string-owned-results.md#944-947-verification) passed on all three hosts; WSL sanitizer checks passed. The owned result keeps one tracked slot, copies borrowed text, and matches V1 runtime allocation count.

#### 9.5 — Move text and formatting APIs into std.text

Account for all 57 package-backed string spellings, including the three pilots. Keep `byteLength` intrinsic.

- [x] 9.5.1 Move the nine remaining queries into typed `std.text` bindings. [Query fixture](../records/phase-9/phase-9-text-migration.md#verification-against-91) passed Unicode indices, empty patterns, nonoverlapping counts and comparisons on all three hosts.
- [x] 9.5.2 Move the nine transformations. The string search and transformation suite retained 353 allocation-failure positions, including tracked cleanup and negative repetition behavior, on all three hosts.
- [x] 9.5.3 Move the 16 strict and nullable integer parsers. The package signatures reuse checked narrowing; `integer_widths` matched 9.1 at 277 single and persistent fault positions and 73 exact V1 diagnostics passed on all three hosts.
- [x] 9.5.4 Move the four floating-point parsers. `conversion_parse_noalloc` retained zero allocations, `conversion_matrix` matched 9.1 at 270 fault positions and `float_formatting` matched at 161 on all three hosts.
- [x] 9.5.5 Move the four Boolean and Char4 parsers. The string contract, method matrix and 327-position Char4 fault suite passed on all three hosts.
- [x] 9.5.6 Route scalar `toString` and interpolation through shared package formatters, including Boolean and Char4. Resolver-free formatting and qualified-call controls passed on all three hosts.
- [x] 9.5.7 Move the eight case, folding and title methods. The Unicode extensions and 402,625 conformance checks passed per host.
- [x] 9.5.8 Move four normalization methods with tracked scratch storage. Unicode temporary cleanup retained 30 single and persistent fault positions per host.
- [x] 9.5.9 Validate native helpers through `std.text` and direct private dependencies. The [private dependency control](../records/phase-9/phase-9-text-migration.md#verification-against-91) checked omission, missing helpers, missing installed bindings and restoration on all three hosts.
- [x] 9.5.10 Complete the [Phase 9.5 comparison record](../records/phase-9/phase-9-text-migration.md#verification-against-91): 58 methods, 73 exact diagnostics, string and console fault suites, 402,625 Unicode checks, runtime selection and Linux leak detection. The selected runtime allocation counts match 9.1 on Windows, Linux WSL and macOS.

#### 9.5A–C — Direct native binding for count

Revision 32 established typed declarations. Revisions 33–38 replaced the method redirects with direct package calls.
See the [revision 33 audit and measurements](../records/phase-9/phase-9-text-migration.md#revision-33-direct-count-binding).

- [x] 9.5A.1–4 Inventory 58 spellings, receiver self-calls, native redirects and signature families.
- [x] 9.5A.5–8 Record remaining conversion policy, compare with native design, benchmark revision 32 and guard the legacy self-call inventory.
- [x] 9.5B.1–5 Specify scalar `c_in string`, its public C view, parsing, type checks and signature generation.
- [x] 9.5B.6–9 Borrow stable locals, retain temporary operands in source order and unwind on a throwing argument.
- [x] 9.5B.10–12 Exercise empty, multibyte and embedded NUL strings, independent package use and allocation accounting.
- [x] 9.5C.1–4 Declare the C implementation in count.meo, use the shared view and delete its redirect.
- [x] 9.5C.5–9 Resolve ordinary Meo calls, select live externs, check both call forms, embedded fallback and dead code.
- [x] 9.5C.10–12 Compare performance and verify package replacement and symbol rename on Windows, Linux WSL and macOS.
- [x] 9.5C follow-up — [Profile and optimize scalar forwarding](../records/phase-9/phase-9-text-migration.md#forwarding-performance-follow-up). The 500,000-call workload improved by 34% on Windows, 57% on WSL and 83% on macOS with one allocation. It remains 26–55% slower than revision 32. Preserve trace capture, cancellation and cleanup.

#### 9.5D — Managed native string results

See the [native contract](../language/native-packages.md#managed-string-results),
[public C header](../../compiler/include/meo_string_sink.h) and
[verification record](../records/phase-9/phase-9-text-migration.md#managed-output-verification).

- [x] 9.5D.1 Parse and check synchronous `extern "C" c_out string` declarations and generate a leading sink argument.
- [x] 9.5D.2 Keep the output under one Meo owner through publication and return.
- [x] 9.5D.3 Check total reservation, append lengths and overflow. Preserve existing output when growing.
- [x] 9.5D.4 Expose callbacks with an opaque context and keep managed layouts private.
- [x] 9.5D.5 Register the empty result before evaluating native arguments.
- [x] 9.5D.6 Record failures until native return, unwind partial output and preserve prior assignments.
- [x] 9.5D.7 Track a separate temporary workspace with checked element size and count.
- [x] 9.5D.8 Validate complete UTF-8 before publication, including split scalars and embedded NUL.
- [x] 9.5D.9 Exercise a throwing later argument, failed growth and subsequent successful calls.
- [x] 9.5D.10 Build an independent package, a mixed native file and a separately compiled C provider.
- [x] 9.5D.11 Sweep 17 allocation sites in both failure modes on Windows, Linux WSL and macOS. Run the WSL sanitizer probe.

#### 9.5E — Searching and scalar operations

See the [revision 34 implementation and verification](../records/phase-9/phase-9-text-migration.md#revision-34-scalar-and-search-methods).

- [x] 9.5E.1 Bind `contains`, `startsWith` and `endsWith` through package externs.
- [x] 9.5E.2 Bind `containsRune` and `containsAny`. Preserve invalid rune handling and borrow the string alongside an int64 value.
- [x] 9.5E.3 Bind `indexOf` and `lastIndexOf`. Verify scalar offsets, missing matches and empty needles.
- [x] 9.5E.4 Bind `compare` and preserve exact ordering.
- [x] 9.5E.5 Bind `codePointCount` and recheck `count` with multibyte text.
- [x] 9.5E.6 Remove nine native redirects, regenerate the snapshot and select live operation blocks individually.
- [x] 9.5E.7 Verify method and qualified calls, replacement bodies, dependency selection, diagnostics and allocation cleanup on Windows, Linux WSL and macOS.

#### 9.5F — String-producing transformations

See the [revision 35 audit and verification](../records/phase-9/phase-9-text-migration.md#revision-35-string-transformations).

- [x] 9.5F.1 Move scalar slicing to a managed output extern and preserve bounds failures.
- [x] 9.5F.2 Move exact prefix and suffix removal.
- [x] 9.5F.3 Move whitespace trimming, its alias and three character-set trims.
- [x] 9.5F.4 Move limited and unlimited replacement, including empty matches.
- [x] 9.5F.5 Move repetition with checked reservation and bounded batching.
- [x] 9.5F.6 Audit string list joining and retain the weak receiver guard and storage borrow.
- [x] 9.5F.7 Remove 11 redirects and the special trim sink. Regenerate embedded declarations.
- [x] 9.5F.8 Verify ownership, replacement, partial construction, fault cleanup and receiver lifetime on Windows, Linux WSL and macOS.

#### 9.5G — String parsing

See the [revision 36 verification](../records/phase-9/phase-9-text-migration.md#revision-36-string-parsing).

- [x] 9.5G.1 Use the existing borrowed UTF-8 input and writable success byte with a scalar return.
- [x] 9.5G.2 Bind signed integer parsing through the package's signed 64-bit extern.
- [x] 9.5G.3 Cover unsigned widths including negative zero and the full uint64 range.
- [x] 9.5G.4 Bind float32 and float64 separately and test rounding and overflow.
- [x] 9.5G.5 Keep false distinct from failed Boolean parsing.
- [x] 9.5G.6 Preserve Char4 scalar validation, malformed UTF-8 rejection and U+0000.
- [x] 9.5G.7 Return nullable values in Meo using the success byte.
- [x] 9.5G.8 Apply checked narrowing in std.text.
- [x] 9.5G.9 Throw ConversionError in strict Meo wrappers.
- [x] 9.5G.10 Preserve method locations, catch analysis, diagnostics and failed-build output.
- [x] 9.5G.11 Remove 24 native redirects, parser flags and parser-specific C lowering.
- [x] 9.5G.12 Verify both spellings, replacement, helper selection, boundaries and allocation cleanup on Windows, Linux WSL and macOS.

#### 9.5H — Unicode methods

See the [revision 37 verification](../records/phase-9/phase-9-text-migration.md#revision-37-unicode-methods).

- [x] 9.5H.1 Route lower, upper and scalar title mapping through direct std.text output externs.
- [x] 9.5H.2 Bind equalFold as a Boolean extern with bounded cursors and zero allocations.
- [x] 9.5H.3 Preserve explicit Turkish, Azerbaijani and Lithuanian casing and fallback behavior.
- [x] 9.5H.4 Move both word title methods to direct calls with Unicode word boundaries.
- [x] 9.5H.5 Move NFC, NFD, NFKC and NFKD to managed output and checked scratch storage.
- [x] 9.5H.6 Select private native dependencies by reachable extern and manifest. Preserve table omission and failed-build output.
- [x] 9.5H.7 Remove 12 redirects, Unicode-specific compiler flags and workspace emission. Regenerate the embedded provider.
- [x] 9.5H.8 Verify Unicode 17 conformance, replacement, exact hashing, diagnostics and fault cleanup on Windows, Linux WSL and macOS.

#### 9.5I — Retire native method redirects

See the [revision 38 verification](../records/phase-9/phase-9-text-migration.md#revision-38-declaration-only-method-bindings).

- [x] 9.5I.1 Remove `[native.string]` and reject both empty and populated legacy tables.
- [x] 9.5I.2 Remove helper names and provider tags from the loader, cache and embedded declarations.
- [x] 9.5I.3 Resolve package methods directly to typed functions. Read argument types from the declaration during specialization.
- [x] 9.5I.4 Remove the operation table and native redirect branch in C generation. Keep `byteLength` intrinsic.
- [x] 9.5I.5 Verify missing providers, invalid metadata, output preservation, package replacement and dead helper omission.
- [x] 9.5I.6 Compare generated C and diagnostics with revision 37. Check compiler and runtime cleanup on Windows, Linux WSL and macOS.

#### 9.5J — Final compatibility, memory and performance verification

[Phase 9.5 verification record](../records/phase-9/phase-9-text-migration.md#95j-final-verification)
covers Windows, Linux WSL and macOS. Revision 38 remains the matched release.

- [x] 9.5J.1 Verify the retained revision 30 pairs and compare all 79 candidate stdlib files with the working sources.
- [x] 9.5J.2 Run all 58 spellings, interaction controls and 73 exact rejection and output-preservation comparisons.
- [x] 9.5J.3 Verify qualified calls, parser and formatting behavior, Unicode 17 conformance and byte-exact hashing. Register four runtime fixtures.
- [x] 9.5J.4 Compare 12 shared runtime cases with revision 30, including single and persistent faults, zero-allocation paths and expected failure.
- [x] 9.5J.5 Verify resolver-free generated programs, compiler allocation cleanup and six WSL sanitizer cases.
- [x] 9.5J.6 Save emitted C and compare native selection, allocations, C and executable sizes, emission and compile/link times on all three hosts.
- [x] 9.5J.7 Repeat the 500,000-call count measurement and isolate WSL installation location. Track [package emission](../records/phase-9/phase-9-text-migration.md#wsl-filesystem-control) in 9.8 and [count performance](../records/phase-9/phase-9-text-migration.md#count-throughput) in 9.10.

Phase 9.5 is complete. All 57 package methods resolve to Meo declarations.
The count benchmark still costs more than revision 30 on every host.
Preserve failure locations and cleanup when addressing that cost.

#### 9.6 — Resolve native conversions by type

Only a resolved native operation can request its conversion service.
[Revision 39 verification](../language/native-packages.md#96-typed-native-conversions)
covers Windows, Linux WSL and macOS, including allocation failures and delayed callback release.

- [x] 9.6.1 Add controls for unrelated methods named `readUtf8`, `writeUtf8` and `copyUtf8Z`, including unused and specialized generic bodies.
- [x] 9.6.2 Identify native conversions from resolved buffer, resource and pointer operations. Arrange for their error declarations to be available before flow analysis.
- [x] 9.6.3 Preserve explicit and transitive `std.native` precedence, implicit compatibility, legacy imports, `NativeStringError` identity and the original call location.
- [x] 9.6.4 Bind conversion policy through the package while keeping bounds, mutability, unsafe access, leases, independent materialization and weak resource revalidation in core.
- [x] 9.6.5 Check partial `writeUtf8` transfers separately from all-or-nothing `std.text.encodeUtf8`. Cover invalid offsets, malformed input, split scalars and decoder recovery.
- [x] 9.6.6 Remove `note_native_conversion` and the parser and generic token scans once the typed path covers all callers. Verify unrelated spellings introduce no provider.
- [x] 9.6.7 Run `native_resource_flow_tests.py`, `native_owner_returns_tests.py`, `native_resource_alias_library_tests.py` and UTF-8 fixtures with failure injection. Cover closed handles, cancellation and late acknowledgement.

#### Verification for every milestone from 9.6A through 9.6F

Before closing each milestone, compare the changed paths with the retained
revision 39 pair on Windows, Linux WSL and macOS. Run counted single and
persistent allocation failures for compiler and runtime paths where applicable.
Verify zero live allocations, outstanding borrows and double releases after
normal and exceptional exits. Run ASan, UBSan and leak detection on WSL
separately from timings. Record commands, counts, gaps and regressions.
Keep the public C ABI, V1 source behavior and resolver-free compilation intact.

#### 9.6A — Generalize default methods and extract scalar formatting

[Revision 40 verification](../records/phase-9/phase-9-text-migration.md#96a-typed-scalar-formatting)
records the receiver mapping, ownership rules, retained builds and results on
Windows, Linux WSL and macOS. All three comparison programs kept their
allocation counts. Recheck the larger binaries and scalar build costs in 9.6D.

- [x] 9.6A.1 Retain matched revision 39 builds and source hashes on all three hosts. Capture scalar `toString()`, interpolation, `print` and join outputs, diagnostics, selected helpers, allocation counts and timings. Include mixed and unused calls.
- [x] 9.6A.2 Trace each caller of `emit_c_append_value` and `emit_c_text_helper`. Map every scalar receiver to its V1 signature, widening rules, result ownership and package declaration. Distinguish console output from string construction.
- [x] 9.6A.3 Extend the [binding index](../../stdlib/default-bindings.toml) with receiver type and declaration identity. Validate duplicates, incompatible signatures, missing providers and private visibility for installed and resolver-free builds. Keep native symbols out of the index.
- [x] 9.6A.4 Share typed lookup, specialization, argument checking and reachability across string and scalar default methods. Preserve user methods, aliases, nullable diagnostics, call locations and intrinsic `byteLength`. Recheck all 58 string spellings and rejection fixtures.
- [x] 9.6A.5 Specify a scoped append operation using the existing managed output sink. Keep one tracked owner, prohibit escape and suspension during access, and release scratch on every exit. Test rejection of invalid declarations and borrows before migrating callers.
- [x] 9.6A.6 Declare package formatters for every signed and unsigned width. Migrate integer `toString()` and append calls. Check minimums, maximums, full-range `uint64` and receiver evaluation exactly once.
- [x] 9.6A.7 Migrate both float widths. Check V1 precision, ties, exponent boundaries, signed zero, subnormals, locale, rounding modes and host nonfinite behavior against [syntax.md](../language/syntax.md).
- [x] 9.6A.8 Migrate Boolean and Char4 formatting. Check lowercase output, U+0000 and multibyte scalars. Remove the five direct formatter symbol selections and verify unused formatters disappear from emitted C.

#### 9.6B — Move interpolation behavior into std.text

[Revision 41 verification](../records/phase-9/phase-9-text-migration.md#revision-41-verification)
covers package replacement, staged evaluation, cancellation and fault
injection on Windows, Linux WSL and macOS. Mixed templates retained 21
allocation attempts. Track the additional generated code in 9.6D.

- [x] 9.6B.1 Pin [backtick template semantics](../language/syntax.md#string-interpolation) with traces for nested expressions, side effects, nulls, nullable scalars, embedded zero bytes, throws and suspension. Record when substitutions run relative to allocation failures.
- [x] 9.6B.2 Define package operations for starting, appending literal, null and typed segments, and finishing a result. Use checked declarations and the 9.6A sink. Keep parsing, type checking, evaluation order and cleanup in core.
- [x] 9.6B.3 Lower substitutions once in source order. Preserve the current evaluation and assembly phases, including skipped work after a throw. Keep evaluated values live through their final use and close each borrow before suspension.
- [x] 9.6B.4 Route assembly through package operations. Publish one owned string only on success. Compare empty, literal-only, long and mixed templates and verify no extra temporary string per scalar. Check formatting parity with `toString()` and `print`.
- [x] 9.6B.5 Inject failures during expression evaluation, reserve, append and finish. Check cancellation, exception priority, partially built output and scratch cleanup. Compare generated dependencies for literal-only and mixed programs.

#### 9.6C — Extract string list joining

[Revision 42 verification](../records/phase-9/phase-9-text-migration.md#revision-42-verification)
records the checked string view, package replacement, lifetime checks and
paired results on Windows, Linux WSL and macOS. Both join fixtures preserved
output and allocation counts. Reuse these controls in 9.7.2 and 9.7.3.

- [x] 9.6C.1 Capture [existing join behavior](../records/phase-9/phase-9-text-migration.md#collection-adapter-audit) for strong, embedded and weak lists. Trace absent receivers, separator exceptions, clearing, replacement and expiry during argument evaluation.
- [x] 9.6C.2 Specify a scoped read-only view of string elements with checked extent and lifetime. Keep raw list layout private. Reject retained views, writes, suspension and reentrant mutation while storage is borrowed.
- [x] 9.6C.3 Implement the borrow after argument evaluation. Skip the separator on absence, evaluate it once otherwise, then revalidate a weak receiver before reading storage or count. Test both live and expired paths.
- [x] 9.6C.4 Bind `List<string>.join` to a package declaration using the checked view and managed output. Track output before the first append, release the view on every exit and remove direct `meo_text_join` selection.
- [x] 9.6C.5 Exercise empty and singleton lists, empty separators, embedded zeros, multibyte strings, repeated growth and overflow. Inject failures during growth and verify source integrity, independent output and exactly-once cleanup. Save `list_join` evidence for 9.7.

#### 9.6D — Evaluate package-owned string construction

[Construction measurements and decision](../records/phase-9/phase-9-builder.md) cover
Windows, Linux WSL and macOS. 9.6D retained the revision 42 single-pass sink.
The private builder added a publication copy and showed no consistent speedup.
See the [interpolation profile and fix](../records/phase-9/phase-9-builder.md#interpolation-follow-up) below.

- [x] 9.6D.1 Recheck the [revision 40 size and build costs](../records/phase-9/phase-9-text-migration.md#revision-40-verification), [revision 41 template costs](../records/phase-9/phase-9-text-migration.md#revision-41-verification) and [revision 42 join costs](../records/phase-9/phase-9-text-migration.md#revision-42-verification). Measure repeated concatenation, interpolation and joining against revision 39 and the migrated sink. Include tiny strings, large loops and multibyte input. Record time, allocations, copied bytes and peak live memory.
- [x] 9.6D.2 Prototype a private package builder with reserve, append, finish and discard. Specify single ownership, checked size arithmetic, invalidation after transfer and behavior after failed growth. Keep the public V1 API unchanged.
- [x] 9.6D.3 Compare equivalent workloads and identical output on each host. Test aliasing, repeated finish, exception unwinding and allocation failures. Reject stale borrows, duplicate releases and leaked capacity.
- [x] 9.6D.4 Record an adoption decision with measured costs and benefits. Retain the simpler sink if the prototype offers no demonstrated advantage. Remove unused prototype paths and document any public API proposal separately.

##### 9.6D interpolation follow-up

- [x] Isolate repeated UTF-8 scans from package call costs with [profile_interpolation.py](../../tests/harness/profile_interpolation.py) against revision 39 and the original revision 42 compiler.
- [x] Preserve package calls and skip redundant scans only for exact immutable input spans at the validated boundary. Preserve normal validation of partial and changed output, pre-entry scratch tracking and failure cleanup.
- [x] Verify on Windows, Linux WSL and macOS with malformed providers, split UTF-8, repeated scratch growth, suspension, allocation sweeps, compiler cleanup and runtime selection. Run ASan with leak detection and UBSan on WSL.

#### 9.6E — Enforce the string library boundary

[Revision 43 inventory and verification](../records/phase-9/phase-9-text-boundary.md)
cover Windows, Linux WSL and macOS. This milestone used paired revision 43 builds.
The module selector uses reachable externs. The package owns its adapters.
Keep the 9.8 discovery work and the 9.10 size and timing review open.

- [x] 9.6E.1 Inventory remaining text dependencies in handwritten frontend, semantics, runtime, code generation and build scripts. Link retained primitives to design guarantees and tests. Track package discovery and snapshot generalization separately in 9.8.
- [x] 9.6E.2 Add a regression check for hardcoded algorithm names and redirects, including `meo_text_append_char4`, `meo_text_append_uint`, `meo_text_append_int`, `meo_text_append_float`, `meo_text_append_bool` and `meo_text_join`. Check generated snapshot freshness separately. Prove the guard detects an injected violation in a disposable copy.
- [x] 9.6E.3 Rename each private helper in disposable package inputs and update its declarations. Test installed resolution with the unchanged compiler and regenerate the resolver-free bundle for embedded tests. Verify behavior, required symbols and omission of obsolete and dead helpers.
- [x] 9.6E.4 Add, replace and remove a fixture method using package files alone. Verify explicit, implicit and legacy resolution, private isolation, diagnostics and preservation of existing output on invalid metadata. Restore the original package and rerun.
- [x] 9.6E.5 Automate the boundary checks in the regular test harness. Run the string matrix, formatting, templates, join, compiler cleanup, runtime selection and C/C++ ABI checks. Compare allocation counts, C and executable bytes, emission, compile/link and runtime separately.
- [x] 9.6E.6 Repeat the 9.6D interpolation measurements and malformed-output checks. Publish per-host evidence, investigate regressions and remove the old shared bridge only after checking all consumers. Update AGENTS.md and the checks below. Carry remaining generic package work into 9.8 and the final audit into 9.10.

#### 9.6F — Consolidate std.text source files

[Grouped declaration design and measurements](../records/phase-9/phase-9-text-units.md)
cover Windows, Linux WSL and macOS. Install revision 44 compiler and stdlib together.

- [x] 9.6F.1 Inventory the 59 files and map every public wrapper and private sink declaration to its functional group. Preserve the module entry and UTF-8 API.
- [x] 9.6F.2 Share source units across the 57 default methods and 18 private roles. Resolve equal signatures by package label and reject malformed groups without exposing private names.
- [x] 9.6F.3 Validate the index once per build graph, cache checked declarations within the compiler arena and keep unrelated units lazy. Regenerate the resolver-free snapshot.
- [x] 9.6F.4 Check reordered groups, helper renames, missing files, sibling omission, replacement, restoration and rejected output preservation in the regular harness.
- [x] 9.6F.5 Compare revisions 39, 43 and 44. Verify the method matrix, formatting, templates, join, C/C++ ABI, selection, cleanup and allocation failures on all three hosts, plus WSL sanitizers.

#### 9.7 — Separate collection algorithms from storage

[Revision 44 results](../records/audits/collection-extraction.md#97-collection-decisions)
passed on Windows, Linux WSL and macOS. Keep join in std.text. The four
ordinary query helpers added one allocation attempt per call, so no
additional method qualified for extraction. All 28 runtime cases passed,
including the new [receiver checks](../../tests/fixtures/collection_queries.meo).
Eight WSL sanitizer cases passed with leak detection.

- [x] 9.7.1 Reconcile the 24 table entries and 23 names with the [collection review](../records/audits/collection-extraction.md). Identify value, weak and embedded receiver behavior for each candidate.
- [x] 9.7.2 Review the [9.6C borrow](#96c--extract-string-list-joining) against each collection candidate. Record which storage layouts and element lifetimes it can safely support.
- [x] 9.7.3 Rerun join controls alongside collection mutations and iteration guards. Compare separator evaluation, weak expiry, output cleanup and growth failures with 9.6C.
- [x] 9.7.4 Compare `isEmpty` and value-list `contains`, `indexOf` and `lastIndexOf` against ordinary implementations using [collection_cost.py](../../tests/harness/collection_cost.py). Measure costs separately from identity search.
- [x] 9.7.5 Move candidates that preserve complexity, equality, absence, iteration guards, allocation and rollback behavior. Record a measured reason for each retained operation.
- [x] 9.7.6 Verify weak expiry, staged mutation, alias-safe set algebra, stable embedded identities and partially initialized cursor cleanup.
- [x] 9.7.7 Run `list_join`, `list_identity_search`, `weak_expiration_nested_iteration`, `embedded_set_algebra_iteration_fault`, `iterator_guard_*` and `cursor_pair*`. Remove superseded helper selection after checking other consumers.

#### 9.8 — Make standard package discovery data driven

[Revision 45 discovery and verification](../records/phase-9/phase-9-catalog.md)
passed on Windows, Linux WSL and macOS. The [installed catalog](../../stdlib/providers.toml)
can publish a new package without rebuilding the CLI. Private siblings stay
outside the public list. Resolver-free hosts use the generated snapshot.
Carry the measured emission and executable size differences into 9.10.

- [x] 9.8.1 Generalize the pilot index to the six public providers. Define canonical paths, default declarations, aliases and target gates. Keep `textcase` private.
- [x] 9.8.2 Replace fixed package IDs, provider arrays and import slots with build-scoped identities and checked storage. Preserve deterministic native dependency order.
- [x] 9.8.3 Validate canonical containment, duplicates, collisions, cycles, entry modules and exact revision compatibility. Preserve lockfile behavior and lazy source reads.
- [x] 9.8.4 Resolve `std.*` and `builtin.*` according to each host contract. Test ordinary namesakes, scoped resolvers and resolver-free C callers.
- [x] 9.8.5 Generate embedded declarations, readiness data and native includes from the same package inputs. Remove text-specific generator branches and check snapshot freshness.
- [x] 9.8.6 Test missing, invalid and mismatched installed providers. Preserve explicit import diagnostics and prevent silent fallback after a failed resolution.
- [x] 9.8.7 Add, import and remove a public fixture package without rebuilding the installed compiler. Verify its private dependency stays private and a local namesake gains no privileges.
- [x] 9.8.8 Run distribution, package, mixed-provider and native selection suites. Compare graph cleanup, required and omitted symbols, and performance with the 9.1 baseline.

#### 9.9 — Narrow host and readiness dependencies

[Host services and verification](../records/phase-9/phase-9-host-services.md) cover revision 45 on Windows, Linux WSL and macOS. The signal provider exercises typed opening factories. Windows checks generated object references for Winsock and retains conservative executable linkage for opaque native inputs.

- [x] 9.9.1 Map each process, console, filesystem and network adapter to its host services. Document startup arguments, exit status, allocation failure, release reporting, readiness and event registration.
- [x] 9.9.2 Characterize the existing filesystem, process, child and callable feature flags on supported and unsupported targets. Preserve public flag values.
- [x] 9.9.3 Trace Windows executable and library link paths for empty, non-network and network programs. Distinguish a `-lws2_32` request from an actual linked dependency.
- [x] 9.9.4 Select system libraries from proven requirements where safe. Check direct source builds, package builds, mixed C providers, probes and library exports.
- [x] 9.9.5 Build a non-network readiness fixture with a factory signature outside the seven existing shapes. Record which checks or representations prevent it from working.
- [x] 9.9.6 Address demonstrated gaps through reusable typed operations. Preserve direct construction, suspension checks, deadlines, cancellation, disarm and final release.
- [x] 9.9.7 Run `tcp_flow`, `async_provider`, `async_capacity`, `async_stream`, `async_child`, `async_console` and `retained_callback`. Check worker joins and storage, handle and capacity accounting through final acknowledgement.
- [x] 9.9.8 Recheck process tree and reactor, console input and filesystem rollback fixtures on applicable targets. Document any remaining platform-specific requirements.

#### 9.10 — Remove superseded paths and verify V1 compatibility

[Phase 9 verification and migration](../records/phase-9/phase-9-verification.md) records the matched revision 45 distribution, retained intrinsic decisions and results on Windows, Linux WSL and macOS. All three additions worked with a single installed compiler per host. The [limitation register](urgent-refactor-limitations.md#limitations-after-8610) tracks remaining signature limits and text build costs under L5 and L8.

- [x] 9.10.1 Audit compiler sources, runtime fragments and generators for remaining package names, symbols and method tables. Link every retained intrinsic to a guarantee and regression case.
- [x] 9.10.2 Delete unused provider flags, dedicated text loading, direct helper selections and redundant compatibility branches after verifying their last callers have migrated.
- [x] 9.10.3 Repeat the independent author exercise with a new counted query, an owned transformation and an ordinary public package. Replace and restore each implementation without rebuilding the compiler.
- [x] 9.10.4 Verify empty and core-storage-only programs without stdlib. Repeat explicit import validation, unused dependency omission and snapshot parity with the final distribution.
- [x] 9.10.5 Run examples, rejection tests, generic matrices and the full [V1 compatibility suites](../records/audits/v1-library-baseline.md) against the retained reference. Investigate differences in source acceptance, diagnostics and output.
- [x] 9.10.6 Run counted allocation failures, compiler cleanup, cancellation races, native handle accounting, runtime validation, sanitizer and leak checks on supported hosts. Record coverage gaps.
- [x] 9.10.7 Run frozen C and C++ clients and embedding tests. Verify layouts, calling conventions, status codes, output ownership and release functions.
- [x] 9.10.8 Compare generated C size, compiler emission time, compile/link time, executable size and peak memory on each host. Keep timings separate from sanitizer runs.
- [x] 9.10.9 Update specifications, migration notes, distribution instructions, retained intrinsic decisions and the [limitation register](urgent-refactor-limitations.md#limitations-after-8610). Record the final matched compiler and stdlib revisions and rollback procedure.
- [x] 9.10.10 Publish verification evidence for Windows, Linux WSL and macOS. Reconcile roadmap checkboxes and `AGENTS.md` with the results.

### Phase 10 — Uniform native package architecture

**Phase 10 complete (61 of 61).** See [three-host verification and rollback](../records/phase-10/phase-10-verification.md). Make public standard library APIs discoverable in Meo source and usable by ordinary package authors. Preserve V1 callers, package identity, single ownership, deterministic cleanup and the public C ABI.

The [network readiness contract](../language/native-packages.md#network-readiness) uses [source declarations](../../stdlib/net/src/net/ready.meo) in revision 47. Legacy manifests remain supported. Unicode externs already live in `std.text`. Revision 46 consolidates their private native inputs in the same package and preserves selective loading. The [section 17 decision](#17-open-issues-and-approval-gates) covers the readiness block only. Preserve source compatibility.

| Steps | Milestone | Requires |
| --- | --- | --- |
| 10.1.1–10.1.6 | [Audit native package boundaries](#101--audit-native-package-boundaries) | None (complete) |
| 10.2.1–10.2.6 | [Define the native package contract](#102--define-the-native-package-contract) | 10.1 (complete) |
| 10.3.1–10.3.6 | [Consolidate Unicode implementation in std.text](#103--consolidate-unicode-implementation-in-stdtext) | 10.2 (complete) |
| 10.4.1–10.4.6 | [Design source declarations for native readiness](#104--design-source-declarations-for-native-readiness) | 10.2 (complete) |
| 10.5.1–10.5.6 | [Implement reusable readiness interoperability](#105--implement-reusable-readiness-interoperability) | 10.4 decision (complete) |
| 10.6.1–10.6.6 | [Declare TCP owners and operations in Meo](#106--declare-tcp-owners-and-operations-in-meo) | 10.5 (complete) |
| 10.7.1–10.7.6 | [Separate TCP native implementation](#107--separate-tcp-native-implementation) | 10.6 (complete) |
| 10.8.1–10.8.6 | [Review remaining host packages](#108--review-remaining-host-packages) | 10.2, 10.5 for migrations (complete) |
| 10.9.1–10.9.6 | [Retire superseded declaration paths](#109--retire-superseded-declaration-paths) | 10.3, 10.7, 10.8 (complete) |
| 10.10.1–10.10.7 | [Verify compatibility and publish evidence](#1010--verify-compatibility-and-publish-evidence) | 10.9 (complete) |

#### 10.1 — Audit native package boundaries

The [three-host audit](../records/phase-10/phase-10-native-audit.md) freezes 940f92b with revision 45. The [inventory](../records/phase-10/phase-10-inventory.md) maps 106 source entries and 109 private externs. Both TCP owners and eight operations are manifest-only. Unicode has checked externs in std.text and private implementations in textcase. [Baseline probes](../../tests/harness/phase10_baseline.py) captured C, diagnostics, output preservation, costs and allocation sweeps on Windows, Linux WSL and macOS. See the audit for commands, leak checks, limitations and rollback.

- [x] 10.1.1 Freeze the post-L8.6 compiler and revision 45 stdlib on each host. Record source and binary hashes, tool versions, build flags, local changes and rollback commands.
- [x] 10.1.2 Inventory every public entry and private provider. Map signatures, visibility, effects, ownership, errors, C symbols, selection rules and source locations. Flag APIs visible only in metadata.
- [x] 10.1.3 Trace both TCP owners and all eight operations from [net/meo.toml](../../stdlib/net/meo.toml) through resolution, lowering, scheduling and [TCP native inputs](../records/phase-10/phase-10-tcp-native.md). Save representative emitted C.
- [x] 10.1.4 Trace casing, folding and normalization from [case.meo](../../stdlib/text/src/text/case.meo) and [normalization.meo](../../stdlib/text/src/text/normalization.meo) to [the original textcase matrix](../records/phase-10/phase-10-native-audit.md#1014-unicode-trace). Inventory tables, generators, snapshots and consumers.
- [x] 10.1.5 Search handwritten compiler code, runtime fragments and generators for package-specific names, operation tables and flags. Link each retained rule to a language guarantee and regression test.
- [x] 10.1.6 Capture accepted and rejected callers, diagnostic locations, helper selection, output preservation, allocation counts and costs for empty, storage, console, Unicode, TCP and non-network programs.

#### 10.2 — Define the native package contract

The [native package contract](../language/native-packages.md#phase-10-native-package-contract) defines placement, discovery, ownership and selection. The [ordinary package exercise](../../tests/fixtures/package_independence_tests.py) and [three-host verification](../language/native-packages.md#102-verification) cover replacement, restoration, failure preservation and cleanup with revision 45. Source syntax remains a 10.4 decision.

- [x] 10.2.1 Publish a placement table in [native packages](../language/native-packages.md). Assign declarations, validation and errors to Meo, host calls to C and lifetime and scheduling enforcement to shared infrastructure.
- [x] 10.2.2 Classify each binding as an ordinary checked extern, scoped worker, event-driven operation or private implementation input. Identify guarantees V1 already expresses.
- [x] 10.2.3 Define which signatures, effects, lifetimes and result owners must be discoverable from source. Map native entry points to checked declarations or documented private callbacks.
- [x] 10.2.4 Specify acquisition, publication, partial failure, close, release failure and final acknowledgement. Identify who charges, retains and releases each buffer, handle and registration.
- [x] 10.2.5 Define manifest responsibilities for dependencies, input order, targets and selection. Preserve canonical package identity, aliases, local namesakes and resolver-free hosts.
- [x] 10.2.6 Specify an ordinary third-party package exercise. Require replacement and restoration with one compiler binary and no privilege tied to a package name.

#### 10.3 — Consolidate Unicode implementation in std.text

[Revision 46 verification](../records/phase-10/phase-10-unicode.md) covers Windows, Linux WSL and macOS. All nine private headers now belong to std.text. The [read trace](../../tests/harness/check_unicode_inputs.py) verifies selection across all twelve Unicode operations. Each host reproduced four generated headers and passed 402,625 Unicode checks, the 58-method suite and allocation sweeps. Keep the compiler and stdlib paired.

- [x] 10.3.1 Record input order and the per-symbol selection matrix for the private Unicode provider. Find direct consumers before changing its layout.
- [x] 10.3.2 Move case conversion, word rules, normalization, shared output code and data under `stdlib/text/native/unicode/`. Preserve linkage and cleanup dependencies.
- [x] 10.3.3 Update both Unicode generators. Verify reproducible Unicode 17 data and keep the existing checked externs and public signatures in Meo.
- [x] 10.3.4 Transfer selective inputs to [the text manifest](../../stdlib/text/meo.toml). Measure file reads and emitted bytes. Keep unrelated tables out of ordinary search, formatting and console builds.
- [x] 10.3.5 Update staging, snapshot generation and replacement tests. Remove the private dependency and empty module only after checking consumers. Preserve generic private dependency tests with an independent fixture.
- [x] 10.3.6 Run `run_unicode_conformance.py`, the 58-method matrix, `check_text_boundary.py` and fault sweeps. Check locale rules, exact equality, invalid inputs, partial sink cleanup and L8.6 costs.

#### 10.4 — Design source declarations for native readiness

The [approved design](../records/phase-10/phase-10-readiness.md) maps both input paths, caller signatures, diagnostics and lifetime rules. The [V1 experiment](../../tests/harness/check_ready_design.py) and manifest controls passed on Windows, Linux WSL and macOS. The design experiment used the 10.3 compiler. Source support landed in 10.5.

- [x] 10.4.1 Map all seven readiness shapes and typed factories to existing caller signatures. Include zero arguments, deadlines, counted strings and mutable versus read-only buffers.
- [x] 10.4.2 Prototype the [non-network fixture](../../tests/fixtures/ready_signal.h) with existing [interop](../language/io-and-native.md) and [native results](../language/native-results.md). Document each guarantee that cannot be expressed.
- [x] 10.4.3 Compare existing declarations plus metadata with a minimal general extension. Evaluate diagnostics, tooling, ABI, compilation cost and third-party usability.
- [x] 10.4.4 Specify direct strong-local construction, prohibited copies and escapes, weak access, captures, generic substitution, atomic restrictions and suspension analysis.
- [x] 10.4.5 Define step, arm, retry, disarm, cancellation races, absolute deadlines and release order. Limit borrowed arguments to one step and cover failure before and after acquisition.
- [x] 10.4.6 Publish accepted and rejected examples, locations and compatibility mapping. Obtain [section 17 approval](#17-open-issues-and-approval-gates) before adopting new language mechanisms or syntax. Record the decision before 10.5.

#### 10.5 — Implement reusable readiness interoperability

The [10.5 implementation and three-host results](../records/phase-10/phase-10-readiness-implementation.md) cover source and manifest parity, ordinary package replacement, callback checks, diagnostics and cleanup. The compiler accepts the [approved syntax](../language/syntax.md#native-readiness-declarations). The revision 46 net package used the manifest path.

**Hard acceptance gate for readiness changes.** Require the [memory checks](../records/phase-10/phase-10-readiness-implementation.md#1055-hard-memory-gate) before advancing. Windows, Linux WSL and macOS passed with 225 acquisitions and releases, 160 arms and disarms and zero outstanding resources after 32 rounds on each host.

- [x] 10.5.1 Add source fixtures for the approved design using Signal and a renamed ordinary package. Keep manifest-only controls.
- [x] 10.5.2 Resolve declarations through normal visibility and module rules. Translate both input paths into one checked operation description. Diagnose duplicate and conflicting declarations at their source.
- [x] 10.5.3 Check C signatures, receiver ownership, positional arguments, results, deadlines and suspension effects. Reject invalid inputs before publishing output.
- [x] 10.5.4 Lower through shared runtime operations. Evaluate operands once in source order, establish cleanup before acquisition and preserve counted values across retries without retaining step pointers.
- [x] 10.5.5 Test immediate completion, wakeup during registration, stale events, timeout, cancellation, partial acquisition, close during a wait, release errors and shutdown.
- [x] 10.5.6 Extend `check_ready_factory.py` with replacement, restoration and failure sweeps. Prove that a third-party provider requires no network-specific branch in compiler or runtime.

#### 10.6 — Declare TCP owners and operations in Meo

[Revision 47 implementation and memory checks](../records/phase-10/phase-10-tcp-source.md) cover the installed and embedded TCP provider. The [comparison](../../tests/harness/check_net_source.py) runs separate source and legacy builds and checks callback selection, diagnostic locations, preserved output and native error codes.

- [x] 10.6.1 Freeze callers using `std.net`, `builtin.net`, aliases, selective imports and renamed packages. Compare NetworkError identity, operation labels, codes and call sites.
- [x] 10.6.2 Declare TcpListener, listen, localPort and listener close under `stdlib/net/src/net`. Test failed bind, port zero, query after close and implicit cleanup.
- [x] 10.6.3 Declare TcpStream, connectAsync and acceptAsync. Check independent accepted-stream ownership, refused connections, deadlines and failures after acquisition.
- [x] 10.6.4 Declare readAsync, writeAsync and stream close. Preserve buffer bounds, EOF, short transfers, destination validation and partial writes. Never replay an uncertain transfer.
- [x] 10.6.5 Move public validation and error translation to Meo where permitted. Compare old and new paths in separate runs so one operation never creates two owners.
- [x] 10.6.6 Switch installed and embedded network providers together. Run TCP flow, async, ownership rejection and replacement suites. Check every public declaration and omitted callback.

#### 10.7 — Separate TCP native implementation

[Revision 48 implementation and verification](../records/phase-10/phase-10-tcp-native.md) covers eleven ordered inputs per target, one provider and shared cleanup. Windows, Linux WSL and macOS passed [64 TCP reuse rounds](../../tests/harness/check_tcp_split.py), stale completion checks, package replacement, embedded selection and the memory gate. [Windows link traces](../../tests/fixtures/windows_link_selection.py) matched all 12 PE images.

- [x] 10.7.1 Inventory symbols, macro dependencies, shared state, include order, startup, registrations and teardown. Identify one owner per handle and watch.
- [x] 10.7.2 Separate address conversion, listener creation, connect and accept steps, stream transfer and release into cohesive inputs. Preserve one provider identity and one release path.
- [x] 10.7.3 Isolate Winsock and POSIX differences using supported target selection. Preserve platform error codes, nonblocking behavior and readiness semantics.
- [x] 10.7.4 Separate registration, withdrawal and reactor drain from transfer logic. Test stale notifications, descriptor reuse and final access to watch storage.
- [x] 10.7.5 Update ordered inputs and helper selection for installed and embedded builds. Check mixed C units, duplicate providers, missing files, conflicts and Windows linker requests versus actual PE imports.
- [x] 10.7.6 Compare unchanged callers before and after the split. Stress open, cancel and close cycles. Require socket, worker, registration and memory counts to return to baseline.

#### 10.8 — Review remaining host packages

[Revision 49 review and results](../records/phase-10/phase-10-host-packages.md) cover 46 public entries and 52 private externs. The macOS process adapter now searches PATH without implicit shell execution. Windows, Linux WSL and macOS passed the provider, rollback, ownership and memory checks.

- [x] 10.8.1 Review console, process, filesystem and native conversions against the inventory. Classify hidden bindings and document any retained language guarantees.
- [x] 10.8.2 Check console encoding, partial writes, pending input, cancellation and worker shutdown with `console_input_tests.py` and provider replacement.
- [x] 10.8.3 Check process startup, exit status, child ownership, pipes and deferred reaping with `process_tree_tests.py` and `process_reactor_tests.py`.
- [x] 10.8.4 Review path handling, error precedence, short I/O and staged writes against [filesystem guarantees](../architecture/filesystem-adapters.md). Run Windows and POSIX rollback probes.
- [x] 10.8.5 Review native conversion policy, decoder state, borrowed views, callbacks and release. Preserve private runtime layouts, scope checks and independent package identity.
- [x] 10.8.6 Migrate only demonstrated gaps through approved shared mechanisms. Verify renamed providers, invalid APIs, removal, replacement and restoration for each change.

#### 10.9 — Retire superseded declaration paths

[Migration mapping and three-host evidence](../records/phase-10/phase-10-readiness-migration.md) cover revision 49. Resolution and creation lowering share readiness operations. The shipped snapshot omits empty declaration slots. V1 manifest support and public flags remain. Windows, WSL and macOS passed six boundary controls, nine TCP comparisons, 772 rejection checks and the memory gate.

- [x] 10.9.1 Inventory remaining readers and writers of `native.readiness`, including ordinary packages, fixtures, generators and embedding hosts. Separate public declarations from required native input metadata.
- [x] 10.9.2 Publish a migration mapping for every shape and typed factory. Define mixed-version behavior and deterministic diagnostics for conflicting sources.
- [x] 10.9.3 Run legacy-only, source-only and mixed distributions, locked applications and renamed providers. Check diagnostics and existing output on failure.
- [x] 10.9.4 Remove duplicate resolution, effect analysis, code generation and obsolete flags after caller migration. Retain a compatibility reader for supported V1 manifests unless a breaking change is explicitly approved.
- [x] 10.9.5 Remove obsolete snapshot and packaging references. Preserve `native.select`, target rules, cleanup dependencies and public C constants. Coordinate matched revisions for incompatible changes.
- [x] 10.9.6 Automate a boundary audit with deliberate violations. Detect new hard-coded provider operations and hidden public APIs. Recheck snapshot parity and unused helper omission.

#### 10.10 — Verify compatibility and publish evidence

The [L8.7 follow-up](../records/audits/v1-library-baseline.md#l87-tcp-compilation) recovered the TCP emission cost while retaining the eleven package inputs. All three hosts emitted byte-identical C against the previous revision 49 compiler. The [Windows package test guard](../records/audits/v1-library-baseline.md#windows-test-safeguards) is enabled by default. The cause of the workstation freeze remains undetermined.

[Final verification](../records/phase-10/phase-10-verification.md) compared revision 49 with revision 45 on Windows x64, Linux WSL x64 and macOS ARM64. All 772 rejection diagnostics matched after normalizing the installation root. The 19 async cases covered 2,065, 2,062 and 2,114 fault positions per mode respectively. Tracked final allocations were zero. The [paired measurements](../records/phase-10/phase-10-verification.md#10106-paired-performance) retain the TCP emission cost under L8.

- [x] 10.10.1 Compare examples, rejection diagnostics, generic matrices, imports and ordinary package tests with 10.1. Explain differences in acceptance, locations and output.
- [x] 10.10.2 Run the string matrix, Unicode conformance, readiness fixtures, TCP, console, filesystem, child process and full async audit. Repeat the independent author exercise.
- [x] 10.10.3 Run compiler cleanup and single and persistent allocation failures across migrated APIs. Exercise cancellation, shutdown races, weak expiry, partial results, release failures and resource reuse.
- [x] 10.10.4 Run frozen C and C++ clients, upgrade controls, resolver-free embedding, mixed libraries and platform linking tests. Verify layouts, calling conventions, status codes and output release.
- [x] 10.10.5 Run the memory checks below on final matched builds. Record peak and final live resources, failure counts, sanitizer reports, negative controls and unsupported coverage.
- [x] 10.10.6 Repeat paired L8.6 workloads plus Unicode and TCP. Separate emission, compile/link, C bytes, executable bytes, peak memory, throughput and allocations. Investigate regressions before closure.
- [x] 10.10.7 Publish the inventory, design decisions, author examples, migration and rollback instructions, matched revisions and three-host results. Reconcile this roadmap, AGENTS.md and the [limitation register](urgent-refactor-limitations.md#limitations-after-8610).

#### Phase 10 verification rules

- Follow [syntax](../language/syntax.md), [ownership](../language/ownership.md), [native package boundaries](../language/native-packages.md), [asynchronous operations](../language/async-runtime.md) and [host services](../records/phase-9/phase-9-host-services.md). Keep synchronous externs distinct from operations that can suspend.
- For each implementation milestone run applicable checks on Windows x64, Linux WSL and the configured macOS ARM64 host. Record commands, revisions, results, omissions and rollback steps. Design milestones require traceable decisions and executable examples for existing behavior.
- Inject failures at every measured allocation position, once and persistently. Require one release per acquired resource, no publication of partial results and intact previous output on rejected builds. Disarm before release and keep leases, charges and storage until final-access acknowledgement.
- With runtime validation enabled, compare live allocations, handles, sockets, subscriptions, workers and outstanding operations before and after repeated success, failure, cancellation and shutdown. Investigate any unexplained growth before marking the milestone complete.
- Use Windows allocation ledgers and handle probes, WSL ASan, UBSan and leak detection, and macOS ASan, UBSan and separate `leaks --atExit` checks where supported. Verify the probes detect intentional failures. Keep [timings](../records/audits/v1-library-baseline.md#l86-text-compilation) separate from instrumentation. Record unsupported paths explicitly.

### L8.8 TCP lifecycle and system resource hardening

**Closed by user decision on 23 December 2026.** The previous checkpoint closed 39 of 48 steps. The nine remaining steps are retired with their original scope recorded below. The [L8.8 evidence and rollback](../records/audits/l88-tcp-lifecycle.md), [L8.7 results](../records/audits/v1-library-baseline.md#l87-tcp-compilation), 61 Phase 10 steps and [L1–L36 register](urgent-refactor-limitations.md#limitations-after-8610) remain separate.

#### Windows 10.10 rerun and L8.8 closure

Windows x64 completed the suite from 11:47:27 to 12:09:51 local time
without freezing. The user requested direct execution without additional
memory caps or timeouts. The scripts retained their built-in checks.
Both compiler hashes and all 129 installed library files matched the
[revision 45 and 49 audits](../records/phase-10/phase-10-verification.md#results).

| Windows evidence | Result |
| --- | --- |
| Compatibility | Identical example logs, 803 generic cases accepted and 1,648 rejected per compiler, 772 paired diagnostics matched |
| Text and packages | 58 string methods, 73 diagnostics, four identical Unicode headers, 402,625 Unicode checks, catalog and readiness replacement passed |
| Host and ABI | Console, process, six filesystem suites, frozen C/C++ clients, ABI upgrade, library package and staging passed |
| Full async audit | TCP, async TCP and TCP flow passed 94, 121 and 189 fault positions respectively in each of the single and persistent modes |
| Saved programs | All nine baseline programs ended with zero tracked live bytes. Saved allocation audits and paired Unicode and 8 MiB TCP comparisons passed |

Local logs are under `tiny/phase10/raw-windows-1798055235897/`. See
`examples.log`, `stages.log`, `async.log`, `base.log`, `audit.log` and
`compare.log`. No VS Code or C++ indexing process appeared at the sampled
times. The [original freeze](../records/audits/v1-library-baseline.md#windows-test-safeguards)
remains unexplained. This Windows-only run used retained installations.
It did not verify the working-tree lifecycle changes, repeat WSL or macOS
testing or establish leak freedom beyond the measured programs.

Keep socket policy, platform calls and reactor state in [std.net](../../stdlib/net/meo.toml).
Keep generic scheduling, operation IDs and final-access accounting in the runtime.
Preserve [V1 syntax](../language/syntax.md), [single ownership](../language/ownership.md),
[readiness contracts](../language/native-packages.md#readiness-provider-contract),
the public C ABI, legacy manifests, event-driven waits and the eleven ordered
native inputs. Follow [section 17](#17-open-issues-and-approval-gates) for language changes.

#### Windows compilation and runtime measurement

Follow-up to the interrupted 10.10 rerun, tracked separately from the 48 lifecycle steps.
See [measurement evidence](../records/audits/l88-tcp-lifecycle.md#windows-compilation-and-runtime-measurement).

- [x] Separate calibration, build, runtime and recovery samples. Compare like build stages and check recovery without changing limits.
- [x] Log sampled job members by executable, PID and creation time with private bytes, working set and job peak commit.
- [x] Replay the saved active readings, test synthetic alarm cases and verify the Windows job, cleanup and recovery with a sleeping child.
- [x] Record [Windows background memory and TCP owners](../records/audits/l88-tcp-lifecycle.md#windows-background-memory-and-tcp-ownership) during calibration and recovery. Reconcile owner totals, protect against PID reuse and preserve all thresholds.
- Live recovery attribution remains unverified. Synthetic recovery passed. The earlier measured Windows attempt stopped during admission and the separate attribution check stopped on commit pressure.
- [x] The subsequent direct Windows 10.10 rerun passed. No further stress runs are scheduled.

#### L8.8 execution gates

The following safeguards remain available for future work. The historical
1318 MiB ceiling belongs to its original session. Preserve prior logs.

1. **No further stress tests requested.** Do not restart TCP loops, fault sweeps or aggregate audits automatically.
2. For any future authorized staged run, confirm recovery under L8.8.5A. Run one stage on one host at a time and separate Windows and WSL activity.
3. **Hard stop.** A missed required measurement, guard trip, hang, unexplained
   growth, unexpected close failure, surviving child, duplicate release or
   unreturned charge blocks advancement. Preserve logs and the last safe stage.
   Never retry automatically. The external guard may terminate its isolated test
   tree. Runtime cleanup must still await final access before freeing live state.

#### L8.8 offline checkpoint

The [fake lifecycle probe](../../tests/harness/check_tcp_lifecycle.py) passed on
Windows, WSL and macOS. The [resource checks](../../tests/harness/check_tcp_safety.py)
passed with synthetic inputs. [Stage preparation](../../tests/harness/tcp_stage_source.py)
produces one bounded source unit without launching it. Five variants passed
Windows emission only. No live workloads, sweeps or leak checks ran at this checkpoint.

The optional shutdown trace passed the fake event checks. A separate Windows
[withdrawal probe](../../tests/fixtures/readiness_withdraw_probe.c) verified the
real runtime charge and refund with a fake provider. The host inventory found Windows
sandbox counter restrictions. See [L8.8.5 guard results](../records/audits/l88-tcp-lifecycle.md#offline-guard-evidence).
The live stages were on hold at this checkpoint and were later retired at closure.

#### L8.8.1 Socket release accounting

- [x] L8.8.1.1 Trace creation, accept, setup failure, transfer, explicit close, deferred close and scope exit through [address.h](../../stdlib/net/native/address.h), [lifetime.h](../../stdlib/net/native/lifetime.h) and [the readiness runtime](../../runtime/async/readiness_runtime.h). Name each release owner.
- [x] L8.8.1.2 Count acquisitions, live owners, deferred releases, close attempts, successes and errors separately. Record peaks and distinguish successive uses of the same descriptor.
- [x] L8.8.1.3 Capture the OS error immediately. Preserve explicit errors and cleanup diagnostics. Retire the owner once and flag uncertain outcomes without retrying the descriptor.
- [x] L8.8.1.4 Update [the reuse probe](../../tests/harness/check_tcp_split.py) to observe the close result. Require one attempt per acquisition and one outcome per attempt. Require zero unexpected errors and outstanding owners at clean drain.
- [x] L8.8.1.5 Use fake results to cover setup failure, repeated close, deferred close, reuse and close failure. Make a missed and duplicated release fail validation even when totals balance.

#### L8.8.2 Windows socket events

Use L8.8.1 accounting in [connect.h](../../stdlib/net/native/connect.h) and
the [Windows reactor](../../stdlib/net/native/windows/reactor.h).

- [x] L8.8.2.1 Map pre-arm, connect, completion and cancellation phases to masks, owners and V1 errors.
- [x] L8.8.2.2 Check enumeration success and the event mask before reading any error slot. Define connect-only, close-only, combined and absent event behavior.
- [x] L8.8.2.3 Trace locked slot rechecks, event reset, ID publication, disarm and reuse. Verify late notices cannot wake a replacement owner or erase a new event.
- [x] L8.8.2.4 Cover partial event creation, worker start failure, exhausted slots and failed registration. Reserve the stop slot and account for every event and thread handle on rollback.
- [x] L8.8.2.5 Feed synthetic masks, stale IDs and API failures through deterministic controls. Require one terminal outcome, no invalid error-slot access and balanced registrations.

#### L8.8.3 Reactor shutdown diagnostics

Follow [shutdown semantics](../language/async-runtime.md#scheduling-failure-and-shutdown)
and [TCP shutdown order](../records/phase-10/phase-10-tcp-native.md#1074-registration-and-shutdown).

- [x] L8.8.3.1 Compare static installation and dynamic registration in [async operations](../../runtime/async/async_operation_runtime.h) and [isolate shutdown](../../runtime/concurrency/isolate_runtime.h). Identify when readiness-only programs lack a reporter.
- [x] L8.8.3.2 Cover static providers in the generic warning path. Allow reporting during a blocked drain without creating a worker during shutdown or holding the scheduler lock across a join.
- [x] L8.8.3.3 Record admission stop, cancellation, wake, acknowledgement, join and disposal. Report provider, phase, elapsed time, outstanding IDs and charges without retaining owner pointers or payloads.
- [x] L8.8.3.4 Review Windows stop events, Linux eventfd and macOS user events for lost wakeups, interrupted calls, failed startup, join errors and repeated drain. Dispose of queues and events only after worker exit.
- [x] L8.8.3.5 Use a fake clock and controlled provider to delay then acknowledge shutdown. Verify a bounded warning, eventual join and single disposal. A warning never authorizes forced cleanup.

#### L8.8.4 Cancellation and final access

Apply the [cancellation contract](../language/async-runtime.md#cancellation-and-shutdown-785)
using L8.8.1–3 accounting and diagnostics.

- [x] L8.8.4.1 Map ID, watch, socket, buffer and charge ownership at each suspension in connect, accept, read and write.
- [x] L8.8.4.2 Cover cancellation before arm, after partial arm, before park, during a wait and after publication. A result already published wins over expiry at deadline collection.
- [x] L8.8.4.3 Trace close during a wait through invalidation, wakeup, synchronous disarm, ID abandonment and deferred physical release. Reject duplicate delivery and stale notifications.
- [x] L8.8.4.4 Recheck buffer identity, isolate, bounds and resize epoch on retry. Preserve successful prefixes, prevent access after cancellation and end each borrow before waiting.
- [x] L8.8.4.5 Use deterministic callback ordering for weak expiry, partial writes, release failure and shutdown during withdrawal. Require zero retained watches, pending operations, leases, charges and live allocations after acknowledgement.

#### L8.8.5 System resource monitoring

Build on the [Windows job guard](../../tests/fixtures/windows_test_guard.py).

The [offline supervisor](../../tests/harness/check_tcp_guard.py) and
[host counters](../../tests/harness/tcp_host_counters.py) cover a fixed idle
child. L8.8.5A tracks the stricter admission and recovery decision.
Keep the [editor precautions](../records/audits/l88-tcp-lifecycle.md#editor-indexing-precautions).
The [Windows pool investigation](../records/audits/l88-tcp-lifecycle.md#windows-pool-investigation)
confirmed the guard's calculation and found stable file-related allocations
over a short observation window. The original baseline lacks per-tag data.

- [x] L8.8.5.1 Inventory available counters and permissions per host. Separate process-tree memory, handles or descriptors, threads, sockets and children from host memory, kernel pools where available, TCP states and ephemeral port usage.
- [x] L8.8.5.2 Record baseline, periodic samples, peak, post-drain and bounded recovery readings. Distinguish TIME_WAIT from live application sockets. Observe Windows host pressure during WSL runs.
- [x] L8.8.5.3 Publish numeric ceilings for time, CPU, memory, processes, handles, connection rate and traffic per stage. Define minimum headroom, sampling intervals and recovery thresholds before launch.
- [x] L8.8.5.4 Verify independent Windows Job Object, WSL cgroup and macOS process-tree controls. Flush stage markers and bounded telemetry. Refuse launch without required containment or monitoring.
- [x] L8.8.5.5 Validate alarms with synthetic readings and small non-network children. Check timeout, denied allocation, excess handles, lost telemetry and surviving descendants. Require cleanup, retained evidence and no automatic restart.

#### L8.8.5A Adaptive resource safety

Follow the [session rules](../records/audits/l88-tcp-lifecycle.md#l885a-adaptive-resource-safety)
and preserve [all three host results and stops](../records/audits/l88-tcp-lifecycle.md#three-host-l885a-evidence).

- [x] L8.8.5A.1 Preserve the original logs and freeze a 60-second idle median for each new host session. Require five quiet seconds before admission.
- [x] L8.8.5A.2 Record Windows paged, nonpaged and combined pools independently, including during WSL runs.
- [x] L8.8.5A.3 Detect sustained pressure and cumulative loss across stages. Never roll the baseline forward after a failure.
- [x] L8.8.5A.4 Exercise synthetic alarms, a missed heartbeat and bounded non-network children. Verify sticky stops and zero surviving processes.
- [x] L8.8.5A.5 Collect sequential Windows, WSL and macOS evidence. Record sampling gaps, containment, peaks and recovery separately.
- [x] L8.8.5A.6 Closed by user decision after review of containment, cleanup and watchdog evidence. Require fresh stable recovery before escalation. Post-reboot Windows and supervised WSL passed. Mac wired memory and subsequent admission stops remain under review. Stress remains paused.

#### L8.8.5B Memory attribution and recovery

See [post-reboot measurements and retained stops](../records/audits/l88-tcp-lifecycle.md#l885b-memory-attribution-and-recovery).

- [x] L8.8.5B.1 Record Windows commit limit, committed memory and headroom separately.
- [x] L8.8.5B.2 Sample accessible private bytes by PID and creation time. Count inaccessible processes.
- [x] L8.8.5B.3 Separate the child, supervisor and external processes in Windows observations.
- [x] L8.8.5B.4 Profile Windows without a test child and compare pool tags across the reboot.
- [x] L8.8.5B.5 Classify outstanding resources, limit drops, external growth and inconclusive observations without overriding alarms.
- [x] L8.8.5B.6 Exercise synthetic checks and bounded idle probes sequentially on three hosts. Retain stops and verify cleanup.
- [x] L8.8.5B.7 Closed by user decision with Mac admission and recovery failures unresolved. Carry the recovery check into the live execution gate.

#### L8.8.6 Bounded TCP workloads

The [one-byte source check](../../tests/harness/check_tcp_safety.py) passed offline. The user retired the remaining live stages at closure. Retired entries describe the original plan and carry no passing result.

- [x] L8.8.6.1 Make all stages opt-in. Bound rounds, simultaneous connections, bytes, deadlines and cooldown. Reject oversized settings and default to no stress.
- L8.8.6.2 **Retired.** Begin with one loopback listener, one connection, a one-byte transfer and orderly close. Compare the runtime ledger with independent host observations after drain.
- L8.8.6.3 **Retired.** Isolate one timeout, cancelled accept, cancelled transfer and close during a wait in separate invocations. Require recovery between cases.
- L8.8.6.4 **Retired.** Increase one dimension at a time within the published budgets. Record descriptor reuse, slot reuse, connection states, memory and shutdown latency at each level.
- L8.8.6.5 **Retired.** Review each stage before enabling the next. Split larger reuse, flow and fault workloads into bounded batches with cumulative limits. Keep unexecuted coverage open.

#### L8.8.7 Three-host verification

The user retired the planned three-host verification at closure. Preserve earlier platform evidence separately.

- L8.8.7.1 **Retired.** Record matched compiler and library revisions, host configuration, guard settings, commands and rollback pair. Verify source/manifest parity, package independence, target helper omission, embedded selection and Windows PE imports.
- L8.8.7.2 **Retired.** Run approved stages sequentially on Windows x64, Linux WSL x64 and macOS ARM64. Retain peak, final and recovery figures for each resource, including failed closes and shutdown warnings.
- L8.8.7.3 **Retired.** Cover every measured allocation position once and persistently in bounded batches. Reconcile exact readiness totals, negative controls, preserved output on failure and final release counts.
- L8.8.7.4 **Retired.** Run Windows allocation and handle probes, WSL ASan/UBSan with leak detection and macOS ASan/UBSan plus separate leaks checks. Separate instrumentation from timing. Record unsupported coverage.
- L8.8.7.5 **Retired.** Publish results, remaining risks and rollback instructions. Reconcile AGENTS.md, this roadmap and L8. Require zero unexplained live resources and successful control checks. Keep the freeze diagnosis open unless evidence establishes a cause.

## 17. Open issues and approval gates

**10.4.6 approved.** The project owner explicitly approved the [module-level `extern "C" readiness { ... }` block](../records/phase-10/phase-10-readiness.md) for Phase 10.5. Reuse provider, owner and operation clauses without globally reserving words. Preserve existing manifest packages, callers and public C ABI. Other grammar and ownership changes remain subject to approval.

- Validate the LLVM transition, C99 lowering, target ABI, native executable/shared-library generation, runtime atomics and platform support before changing the default backend.
- Allocation-free iterative destruction metadata/layout; compact header feasibility.
- Exact grammar, module resolution, file extension, generic ABI and ownership-qualified syntax, overload ranking, protected receiver/override visibility, compound computed properties and readonly embedding.
- Object-identity collection details: identity representation and address reuse, embedded set operations, automatic expiration and iteration, reentrancy, construction sequencing, argument revalidation, and failure cleanup.
- Further checkpoint tuning, recovery after actual stack guard faults and platform ABI/TLS migration.
- Initial [stack-switching probes](../records/platform/coroutine-platform.md#coroutine-platform-feasibility) expose optimizer-sensitive thread-state hazards during migration; production stack switching and migration are not yet established.
- L34 contains detected boundary and chain failures. Arbitrary native faults and recovery from damaged state remain outside cleanup guarantees.
- Future weak channel destinations, event cursor complexity, timer active cancellation/exception API.
- Native indefinite calls, callback and release contracts, safe buffer access without new syntax, platform-specific ABI details.
- Benchmarking and implementation verification remain outstanding. Any new language mechanism or syntax must be approved before adoption. Earlier speculative syntax is not automatic approval.
