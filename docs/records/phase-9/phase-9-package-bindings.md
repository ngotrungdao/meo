# Phase 9.3 package binding contract

> **Historical record.** This file preserves evidence or instructions for a past revision. Current installation and build commands are in the [installation guide](../../guides/installation.md); current language rules start at the [language specification](../../language/specification.md). Paths or commands below are historical.

For revision 45, use the [provider catalog](phase-9-catalog.md) and
[grouped default declarations](phase-9-text-units.md). The
[revision 38 contract](phase-9-text-migration.md#revision-38-declaration-only-method-bindings)
introduced declaration-only string method bindings.
Native helper records described in the pilot below are obsolete and rejected.

This is the implementation contract for the `string.contains` pilot. It does
not introduce extension-method syntax into Meo source. The package supplies
an ordinary, typed Meo function declaration; distribution metadata associates
that declaration with a receiver spelling. The declaration is the only source
of parameter and result types. Metadata supplies names and scope, never an
unchecked effect or a duplicate signature.

## Lookup and scope

For `receiver.method(arguments)`, resolve a declared member and a language
primitive first. For a `string` receiver, `byteLength` remains primitive.
Then consider bindings for the receiver's static type. A standard distribution
index exposes a small set of bindings without an import, preserving the V1
string spellings. An explicit import exposes bindings from that package only.
Private dependencies are never added to caller scope. An unrelated imported
package cannot replace a default V1 binding. Two eligible explicit bindings
at the same priority are ambiguous; report the call site and both declaration
locations. A qualified `package.function(receiver, arguments)` call remains
an ordinary function call and does not use the method binding.

V1 no-import names keep their positional, non-generic, non-null receiver
contract and existing diagnostic locations. An unavailable installed package
may leave a dead V1 call type-checkable from a generated compatibility
declaration, but a reachable call must fail if its provider cannot load. New
method names have no compatibility fallback. The index identifies the
canonical package, not an import alias or a same-named user module.

## Minimum package data

A binding record needs a version, canonical package identity, receiver type,
method name, module and function name, declaration location, and default or
explicit scope. Its target is a public Meo function with the receiver as the
first parameter. The compiler obtains its full signature from that function
through the normal type parser and argument binder. It checks that the
receiver and all argument types are concrete and that a default V1 spelling
matches the generated compatibility declaration exactly. A missing target,
duplicate record, conflicting signature, or inaccessible private target is an
error. Metadata cannot mark an ordinary function atomic safe, nonthrowing,
nonallocating, nonsuspending, or safe to borrow. Effects come from the checked
function body or a verified compiler primitive contract.

The first implementation may use a versioned distribution index plus binding
records in package manifests. The index contains only package identity and
default declaration locations; the installed package owns the declarations.
The manifest names the target, but does not repeat its signature. A generated
V1 compatibility set comes from the same checked declaration and is embedded
for resolver-free hosts. An invalid installed provider must produce an error,
never silently fall back to the embedded copy. This is a packaging mechanism;
it does not change Meo grammar. Any later source-level extension declaration
or public counted-borrow type requires the separate design decision in
[roadmap section 17](../../history/legacy-roadmap.md#17-open-issues-and-approval-gates).

## `contains` pilot constraints

`contains` has the checked signature `(string receiver, string pattern) ->
bool`. Its existing native algorithm receives two counted UTF-8 spans whose
storage remains live for the synchronous call. Both expressions are evaluated
once, left to right. A span cannot escape, be retained by a worker, or cross
suspension. The package's ordinary Meo function control uses normal call
lowering. A selected native binding uses the existing provider helper
selection by package identity and reachable target. It must not select the
helper for dead calls. Embedded zero bytes, multibyte text, owned locals,
temporaries, and throwing arguments are required parity cases. Successful and
failed builds must release compiler arena storage; runtime fault runs must
leave no owned string storage or native handles live.

## 9.3.3 distribution index

The [pilot index](../../../stdlib/default-bindings.toml) is version 1 and pins
stdlib revision 30. Its shipped default entry maps `string.contains` to the
canonical `std.text` identity. It contains no copied signature or private
`textcase` entry. The final index also records the native helper name for
`contains`; the generated resolver-free snapshot copies that package data.
The package graph resolves `std.text`
against the installed root, checks containment, manifest name and revision,
and keeps private dependencies out of ordinary import lookup. The
[index validator](../../../tests/harness/check_default_bindings.py) independently
checks the same identity and scope properties for this pilot. Compiler-side
loading of the declaration and use of this index begin in 9.3.4; this step
adds distribution data without changing the 9.2 compiler's behavior.

Validation command: `python3 tests/harness/check_default_bindings.py` from
the repository root. It passed on Windows, Linux WSL and macOS. On the Mac,
the index and validator were copied to the isolated 9.2 candidate source;
the retained 9.1.1 reference was not changed. The first Mac attempt exposed
Python 3.9's absence of `tomllib`; the validator now uses only the standard
library available on all three hosts.

## 9.3.4 typed declaration loading

The installed `string.contains` binding now reads the versioned index through
the package graph. The graph resolves canonical `std.text`, checks its
revision and reads [the contains declaration](../../../stdlib/text/src/text/search.meo)
from the contained module source directory. The compiler parses that file
with the ordinary Meo parser. It validates a public, non-generic,
non-external `bool contains(string, string)` target and rejects extra
overloads or unsupported effect claims. The resolved call takes its result
and argument types from this checked function. Its existing C helper and
lowering remain in place until the later pilot steps. Other string names and
resolver-free hosts retain their 9.2 resolution path.

At 9.3.4 the index accepted only `version`, `stdlib_revision` and one default
`string.contains = "std.text"` record. The final pilot also accepts a native
helper record and additional default names in a disposable distribution.
Extra effect metadata remains an error. The loader borrows source text and its path from the
package graph through compilation. The graph frees both on success and
failure. It constructs paths component by component so Windows module
discovery and the on-demand loader identify the same source file.

The new declaration is an ordinary package function as well as the checked
method signature. For this stage its body delegates to the V1 method; 9.3.6
will replace that bridge with the counted native borrow. The index is read
only when `contains` is resolved. Unrelated builds do not load text. A
missing installed root still follows the V1 fallback signature; explicit
live/dead missing-provider behavior is the 9.3.5 gate.

### Verification

Windows, Linux WSL and macOS each passed:

- `tests/harness/check_phase9_contains_declaration.py`: correct declaration,
  wrong result and parameter types, duplicate name, extra effect metadata,
  wrong provider identity, missing source, prior output preservation and
  restoration with one compiler binary.
- `tests/fixtures/string_method_tests.py`: 58 isolated string methods, the
  combined runtime case and 73 diagnostics.
- `tests/harness/compare_phase9_resolution.py --stdlib-from <9.3.4 stdlib>`:
  six byte-identical C programs and 73 exact diagnostics. Windows and WSL
  compared with the retained 9.2 compiler; macOS compared with the retained
  9.1.1 reference.
- `tests/harness/runtime_selection.py`: helper and package selection,
  Unicode, and benchmark allocation counts of 0, 11, 12 and 14.
- `tests/harness/run_phase9_compiler_probe.py`: repeated in-process builds
  and 354 injected allocation failures with no live compiler arena blocks.
- `tests/fixtures/phase9_contains_package.meo`: the default method and
  qualified `std.text.contains` call compiled to C and ran successfully.

The Linux installed-provider success and rejection sweep also passed with a
compiler built by `tests/harness/build_phase9_asan_compiler.py` and
`ASAN_OPTIONS=detect_leaks=1:halt_on_error=1`. This covers the new graph
buffers under LeakSanitizer. The macOS 9.3.4 compiler is retained under
`~/meo-baselines/9.3.4/macos/`; its comparison used the 9.1.1 reference
because staging this step replaced the earlier 9.2 candidate binary. The
9.1.1 matched pair remains available for rollback.

## 9.3.5 through 9.3.8 verification

The snapshot generator now copies the `contains` Meo declaration and native
helper identity from the same package distribution used by installed builds.
The compiler parses this declaration for resolver-free hosts and for a dead
V1 call when no installed stdlib exists. A live call without its provider
fails without changing an existing C output file. The handwritten string
`contains` row has been removed from semantic resolution. The native helper
name lives in [default-bindings.toml](../../../stdlib/default-bindings.toml) and
the generated snapshot, rather than a compiler source table. The package
loader rejects a helper absent from the provider's `native.select` catalog.

The native adapter still receives two `meo_text_span` values, each made from
the evaluated receiver or pattern. Both are synchronous borrows: no pointer
is retained after the helper returns. The [runtime fixture](../../../tests/fixtures/phase9_contains_counted.meo)
checks embedded zero bytes, multibyte text, owned locals, temporaries,
left-to-right evaluation and a throwing pattern after receiver evaluation.
The same C helper remains selected only for reachable calls.

For the ordinary-function control, a disposable copy of the distribution
adds `containsPilot = "std.text"` and a typed Meo function. The
[replacement harness](../../../tests/harness/check_phase9_package_replacement.py)
executes both `receiver.containsPilot(pattern)` and the qualified
`t.containsPilot(receiver, pattern)`, with and without an explicit import.
It changes the function's return from true to false and restores true,
using one unchanged compiler executable. C changes on replacement and is
byte-identical after restoration. To avoid asserting unproved exception and
suspension effects, this pilot accepts an extra ordinary binding only when
its body is a single literal Boolean return. General ordinary method bodies
need the shared effect analysis in a later milestone; this restriction adds
no Meo syntax.

On each of Windows, Linux WSL and macOS, the final candidate passed:

- `check_phase9_fallback.py`: dead `contains` without stdlib, live missing
  provider failure, omitted helper and preservation of the previous output.
- `run_phase9_compiler_probe.py --positive tests/fixtures/phase9_contains_embedded.meo`:
  resolver-free generation and 218 injected allocation failures with zero
  live compiler arena blocks. The general probe also passed 354 sites.
- `check_phase9_contains_runtime.py`: counted data, throwing argument,
  qualified call and same-named user function.
- `check_phase9_package_replacement.py`: no-import and explicit-import
  lookup, ordinary function call and true → false → true replacement. It also
  rejects wrong arity, argument type, named and generic calls while preserving
  the prior C output.
- `check_phase9_contains_declaration.py`: wrong signatures, duplicate names,
  unsupported index metadata, wrong provider identity and a missing helper.
- `string_method_tests.py`: 58 isolated methods and 73 rejection diagnostics.
  `compare_phase9_resolution.py --stdlib-from <9.3 stdlib>`: six byte-identical
  emitted C programs and 73 exact diagnostics. Windows and WSL used the 9.2
  reference; macOS used the retained 9.1.1 reference.
- `runtime_selection.py`: omitted dead dependencies and runtime allocation
  attempt counts 0, 11, 12 and 14 for minimal, list, case and task cases.

Linux AddressSanitizer with `ASAN_OPTIONS=detect_leaks=1:halt_on_error=1`
passed the installed declaration rejection and replacement runs. The counted
runtime fixture also passed AddressSanitizer and LeakSanitizer. The graph owns
and frees each copied declaration path, source and helper name, including on
failed builds. The compiler arena probe checks successful, rejected and
allocation-failed resolver-free builds on all three hosts. Mac candidates are
under `~/meo-baselines/9.3/macos/`; the retained 9.1.1 pair remains the Mac
rollback reference after the earlier 9.2 candidate was overwritten.

## Exit criteria

The pilot criteria above passed. Continue with the owned-result adapter in
9.4, retaining the previous compiler and revision-30 distribution for
comparisons.
